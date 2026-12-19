#include "hal_internal.h"
#include "tab5_accessories.h"
#include "tab5_capture.h"
#include "usb_formats.h"
#include "usb_export.h"
#include <Arduino.h>
#include <freertos/idf_additions.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <usb/usb_host.h>
#include <soc/usb_utmi_struct.h>
#include <usb/uvc_host.h>
#include <usb/uac_host.h>
#include <usb/msc_host.h>
#include <usb/msc_host_vfs.h>
#include <driver/jpeg_decode.h>

namespace accessories {
namespace {
Status displayed, state;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t worker;
std::atomic<bool> pending{}, exporting{}, testing{}, cameraFailed{}, micFailed{};
std::atomic<uint32_t> deviceId{}, videoDevice{}, audioDevice{}, disk{}, lastVideo{}, lastAudio{};
SemaphoreHandle_t videoLock, audioLock;
uvc_host_stream_hdl_t camera;
uvc_host_stream_format_t videoFormat{};
uac_host_device_handle_t mic;
uac_host_stream_config_t audioFormat{};
AudioConverter converter;
jpeg_decoder_handle_t decoder;
uint8_t *packet, *decoded;
size_t capacity, length, decodedSize;
uint32_t audioSince;
bool streaming;
int16_t pcm[256 * 3 * 2];

void publish() {
    portENTER_CRITICAL(&mux);
    displayed = state;
    portEXIT_CRITICAL(&mux);
}

void videoEvent(const uvc_host_driver_event_data_t *e, void *) {
    const auto &d = e->device_connected;
    if (d.frame_info_num && d.frame_info_num <= 256)
        videoDevice = d.dev_addr | (d.uvc_stream_index << 8) | (d.frame_info_num << 16);
}

void audioEvent(uint8_t addr, uint8_t iface, uac_host_driver_event_t event, void *) {
    if (event == UAC_HOST_DRIVER_EVENT_RX_CONNECTED) audioDevice = addr | (iface << 8);
}

void diskEvent(const msc_host_event_t *e, void *) {
    if (e->event == msc_host_event_t::MSC_DEVICE_CONNECTED) disk = e->device.address;
    if (e->event == msc_host_event_t::MSC_DEVICE_DISCONNECTED) disk = 0;
}

bool install() {
    static bool host, daemon, uvc, uac, msc;
    if (!videoLock) videoLock = xSemaphoreCreateMutex();
    if (!audioLock) audioLock = xSemaphoreCreateMutex();
    if (!videoLock || !audioLock) return false;
    usb_host_config_t cfg{};
    cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
#if CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
    // This SDK cancels enumeration if the filter is absent. Keep the default configuration.
    cfg.enum_filter_cb = [](const usb_device_desc_t *desc, uint8_t *) {
        deviceId = (uint32_t(desc->idVendor) << 16) | desc->idProduct;
        return true;
    };
#endif
    if (!host) host = usb_host_install(&cfg) == ESP_OK;
    if (!host) return false;
    // The Tab5 has 33-ohm series resistors on USB-A. The N5 failed its first
    // descriptor read at the default swing. Select the P4's 460 mV HS setting.
    USB_UTMI.fc_02.adj_vsw_hs = 7;
    if (!daemon) daemon = xTaskCreatePinnedToCoreWithCaps([](void *) {
        uint32_t flags;
        for (;;) usb_host_lib_handle_events(portMAX_DELAY, &flags);
    }, "usb-host", 4096, nullptr, 4, nullptr, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
    if (!daemon) return false;
    uvc_host_driver_config_t v{4608, 3, 0, true, videoEvent, nullptr};
    uac_host_driver_config_t a{true, 3, 4608, 0, audioEvent, nullptr};
    msc_host_driver_config_t d{true, 3, 4608, 0, diskEvent, nullptr};
    if (!uvc) uvc = uvc_host_install(&v) == ESP_OK;
    if (!uac) uac = uac_host_install(&a) == ESP_OK;
    if (!msc) msc = msc_host_install(&d) == ESP_OK;
    return uvc && uac && msc;
}

void selectVideo(uint32_t id) {
    videoFormat = {};
    state.hasCamera = false;
    strcpy(state.video, Status{}.video);
    if (!id) return;
    strcpy(state.video, "No compatible camera format.");
    size_t count = id >> 16;
    using Info = uvc_host_frame_info_t;
    std::unique_ptr<Info[]> list(new (std::nothrow) Info[count]);
    if (!list || uvc_host_get_frame_list(id & 255, (id >> 8) & 255,
            reinterpret_cast<Info (*)[]>(list.get()), &count) != ESP_OK || count > (id >> 16)) return;
    int best = -1;
    for (size_t i = 0; i < count; ++i) {
        auto &f = list[i];
        if (f.format != UVC_VS_FORMAT_YUY2 && f.format != UVC_VS_FORMAT_MJPEG) continue;
        int score = videoScore(f.h_res, f.v_res, f.format == UVC_VS_FORMAT_MJPEG);
        if (score <= best) continue;
        best = score;
        state.hasCamera = true;
        videoFormat = {f.h_res, f.v_res, 0.f, f.format};
        snprintf(state.video, sizeof(state.video), "UVC   %u x %u   %s", f.h_res, f.v_res,
                 f.format == UVC_VS_FORMAT_MJPEG ? "MJPEG" : "YUY2");
    }
}

bool receive(const uvc_host_frame_t *f, void *) {
    if (xSemaphoreTake(videoLock, 0)) {
        if (packet && f->data_len <= capacity && f->vs_format.h_res == videoFormat.h_res &&
            f->vs_format.v_res == videoFormat.v_res && f->vs_format.format == videoFormat.format) {
            memcpy(packet, f->data, f->data_len);
            length = f->data_len;
        }
        xSemaphoreGive(videoLock);
    }
    return true;
}

void stopVideo() {
    if (camera) {
        uvc_host_stream_stop(camera);
        uvc_host_stream_close(camera);
        camera = nullptr;
    }
    xSemaphoreTake(videoLock, portMAX_DELAY);
    if (decoder) jpeg_del_decoder_engine(decoder);
    decoder = nullptr;
    free(packet);
    free(decoded);
    packet = decoded = nullptr;
    length = lastVideo = 0;
    xSemaphoreGive(videoLock);
}

esp_err_t startVideo(uint32_t id) {
    auto &f = videoFormat;
    bool jpeg = f.format == UVC_VS_FORMAT_MJPEG;
    const size_t bytes = f.h_res * f.v_res * 2;
    capacity = jpeg ? std::min<size_t>(bytes + 4096, 512 * 1024) : bytes;
    decodedSize = jpeg ? ((f.h_res + 15) & ~15) * ((f.v_res + 15) & ~15) * 2 : 0;
    if (ESP.getFreePsram() < 2 * 1024 * 1024 + decodedSize + capacity * 3) return ESP_ERR_NO_MEM;
    packet = (uint8_t *)heap_caps_aligned_alloc(128, capacity, MALLOC_CAP_SPIRAM);
    if (!packet) return ESP_ERR_NO_MEM;
    if (jpeg) {
        jpeg_decode_engine_cfg_t engine{};
        engine.timeout_ms = 80;
        decoded = (uint8_t *)heap_caps_aligned_alloc(128, decodedSize, MALLOC_CAP_SPIRAM);
        if (!decoded) return ESP_ERR_NO_MEM;
        esp_err_t err = jpeg_new_decoder_engine(&engine, &decoder);
        if (err != ESP_OK) return err;
    }
    uvc_host_stream_config_t cfg{};
    cfg.usb.dev_addr = id & 255;
    cfg.usb.uvc_stream_index = (id >> 8) & 255;
    cfg.vs_format = f;
    cfg.advanced.number_of_frame_buffers = 2;
    cfg.advanced.frame_size = capacity;
    cfg.advanced.frame_heap_caps = MALLOC_CAP_SPIRAM;
    // Keep the three DMA transfers within the internal RAM budget.
    // The driver rounds each request up to a whole number of packets.
    cfg.advanced.number_of_urbs = 3;
    cfg.advanced.urb_size = 3072;
    cfg.user_ctx = reinterpret_cast<void *>(uintptr_t(id));
    cfg.event_cb = [](const uvc_host_stream_event_data_t *e, void *context) {
        if (e->type == UVC_HOST_DEVICE_DISCONNECTED) {
            uint32_t old = uintptr_t(context);
            videoDevice.compare_exchange_strong(old, 0);
        } else if (e->type == UVC_HOST_TRANSFER_ERROR) cameraFailed = true;
    };
    cfg.frame_cb = receive;
    esp_err_t err = uvc_host_stream_open(&cfg, 1000, &camera);
    return err == ESP_OK ? uvc_host_stream_start(camera) : err;
}

bool convert(uint16_t *dst) {
    const unsigned w = videoFormat.h_res, h = videoFormat.v_res;
    if (videoFormat.format == UVC_VS_FORMAT_YUY2) {
        if (length != w * h * 2) return false;
        renderFrame(dst, packet, w, h, w, true);
    } else {
        const size_t bytes = jpegLength(packet, length);
        if (!bytes) return false;
        jpeg_decode_picture_info_t info{};
        if (jpeg_decoder_get_info(packet, bytes, &info) != ESP_OK || info.width != w || info.height != h) return false;
        jpeg_decode_cfg_t cfg{};
        cfg.output_format = JPEG_DECODE_OUT_FORMAT_RGB565;
        cfg.rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR;
        cfg.conv_std = JPEG_YUV_RGB_CONV_STD_BT601;
        uint32_t size = 0;
        if (jpeg_decoder_process(decoder, &cfg, packet, bytes, decoded, decodedSize, &size) != ESP_OK ||
            size < w * h * 2) return false;
        if (w == TAB5_CAM_PREVIEW_W && h == TAB5_CAM_PREVIEW_H) {
            memcpy(dst, decoded, w * h * 2);
        } else {
            renderFrame(dst, decoded, w, h, (w + 15) & ~15u, false);
        }
    }
    return true;
}

void stopAudio() {
    xSemaphoreTake(audioLock, portMAX_DELAY);
    if (streaming) uac_host_device_stop(mic);
    streaming = false;
    converter = {};
    lastAudio = 0;
    xSemaphoreGive(audioLock);
}

void selectAudio(uint32_t id) {
    stopAudio();
    if (mic) uac_host_device_close(mic);
    mic = nullptr;
    audioFormat = {};
    strcpy(state.audio, Status{}.audio);
    if (!id) return;
    strcpy(state.audio, "No compatible microphone format.");
    uac_host_device_config_t cfg{};
    cfg.addr = id & 255;
    cfg.iface_num = id >> 8;
    cfg.buffer_size = 16384;
    cfg.buffer_heap_caps = MALLOC_CAP_SPIRAM;
    cfg.callback_arg = reinterpret_cast<void *>(uintptr_t(id));
    cfg.callback = [](uac_host_device_handle_t, uac_host_device_event_t event, void *context) {
        if (event == UAC_HOST_DRIVER_EVENT_DISCONNECTED) {
            uint32_t old = uintptr_t(context);
            audioDevice.compare_exchange_strong(old, 0);
        } else if (event == UAC_HOST_DEVICE_EVENT_TRANSFER_ERROR) micFailed = true;
    };
    uac_host_dev_info_t info{};
    if (uac_host_device_open(&cfg, &mic) != ESP_OK || uac_host_get_device_info(mic, &info) != ESP_OK) return;
    for (unsigned rate : {16000u, 48000u, 32000u, 44100u}) {
        for (int i = 1; i <= info.iface_alt_num; ++i) {
            uac_host_dev_alt_param_t p{};
            if (uac_host_get_device_alt_param(mic, i, &p) != ESP_OK || p.format != 1 ||
                p.bit_resolution != 16 || p.subframe_size != 2 || (p.channels != 1 && p.channels != 2)) continue;
            bool match = !p.sample_freq_type && p.sample_freq_lower <= rate && p.sample_freq_upper >= rate;
            for (int j = 0; j < p.sample_freq_type && j < UAC_FREQ_NUM_MAX; ++j)
                if (p.sample_freq[j] == rate) match = true;
            if (!match) continue;
            audioFormat = {p.channels, 16, rate, 0};
            snprintf(state.audio, sizeof(state.audio), "UAC   %u Hz   %s", rate, p.channels == 1 ? "Mono" : "Stereo");
            return;
        }
    }
}

void exportLatest() {
    capture::Session session{};
    if (capture::active() || !capture::session(0, session) || !session.id || session.id == UINT32_MAX) {
        strcpy(state.result, "Open Findings to load saved sessions first.");
        return;
    }
    msc_host_device_handle_t drive{};
    if (!disk || msc_host_install_device(disk.load(), &drive) != ESP_OK) {
        strcpy(state.result, "Cannot open the USB drive.");
        return;
    }
    esp_vfs_fat_mount_config_t cfg{};
    cfg.max_files = 4;
    cfg.format_if_mount_failed = false;
    msc_host_vfs_handle_t vfs{};
    const char *error = "Cannot mount drive. Use FAT32 or exFAT.";
    if (msc_host_vfs_register(drive, "/usb", &cfg, &vfs) == ESP_OK) {
        char src[48];
        snprintf(src, sizeof(src), "/sdcard/GT/%08u", unsigned(session.id));
        auto buffer = (char *)heap_caps_malloc(16384, MALLOC_CAP_SPIRAM);
        error = "Insufficient memory for this copy.";
        if (buffer) {
            hal_storage_io_lock();
            error = exportSession(src, "/usb/GT", session.id, buffer, 16384);
            hal_storage_io_unlock();
            free(buffer);
        }
        if (msc_host_vfs_unregister(vfs) != ESP_OK) error = "Cannot release drive. Restart the Tab5.";
    }
    if (msc_host_uninstall_device(drive) != ESP_OK) error = "Drive error. Check the copy.";
    if (error) strcpy(state.result, error);
    else snprintf(state.result, sizeof(state.result), "Saved to GT/%08u. Remove the drive.", unsigned(session.id));
}

void scan() {
    uint8_t addresses[16];
    int count = 0;
    if (usb_host_device_addr_list_fill(sizeof(addresses), addresses, &count) != ESP_OK) return;
    state.devices = count;
    for (auto item : {&videoDevice, &audioDevice, &disk}) {
        uint32_t value = item->load();
        if (value && !memchr(addresses, value & 255, count)) item->compare_exchange_strong(value, 0);
    }
    state.drive = disk != 0;
    strcpy(state.storage, state.drive ? "USB drive detected" : Status{}.storage);
    if (count) snprintf(state.host, sizeof(state.host), "Connected USB devices   %d", count);
    else strcpy(state.host, "Connect an accessory to USB-A.");
}

void streams() {
    static uint32_t video, audio;
    static bool triedVideo, triedAudio;
    const uint32_t v = videoDevice, a = audioDevice;
    const bool active = state.powered && capture::active();
    if (video != v || (!active && triedVideo)) {
        if (video != v && !strncmp(state.result, "Camera test ", 12)) state.result[0] = 0;
        stopVideo();
        selectVideo(video = v);
        triedVideo = cameraFailed = false;
    }
    // Closing a UAC interface removes it from the driver until the device reconnects.
    if (!active && triedAudio) {
        stopAudio();
        triedAudio = false;
    }
    if (audio != a) {
        selectAudio(audio = a);
        triedAudio = micFailed = false;
    }
    if (!active) return;
    if (state.microphone && audioFormat.channels && !triedAudio) {
        triedAudio = true;
        if (uac_host_device_start(mic, &audioFormat) == ESP_OK) {
            xSemaphoreTake(audioLock, portMAX_DELAY);
            audioSince = millis();
            streaming = true;
            xSemaphoreGive(audioLock);
        } else micFailed = true;
    }
    if (state.camera && videoFormat.h_res && !triedVideo) {
        triedVideo = true;
        if (startVideo(v) != ESP_OK) cameraFailed = true;
    }
    if (cameraFailed.exchange(false)) {
        stopVideo();
        strcpy(state.result, "USB camera failed. Check the connection.");
    }
    if (micFailed.exchange(false)) {
        stopAudio();
        strcpy(state.result, "USB microphone failed. Check the connection.");
    }
}

// Exercise the capture decoder without starting a session or accessing the card.
void testCamera() {
    const uint32_t id = videoDevice;
    if (!state.powered || !id || !state.hasCamera || capture::active()) {
        strcpy(state.result, "Connect a compatible USB camera first.");
        return;
    }
    auto pixels = (uint16_t *)heap_caps_malloc(TAB5_CAM_PREVIEW_W * TAB5_CAM_PREVIEW_H * 2, MALLOC_CAP_SPIRAM);
    cameraFailed = false;
    const esp_err_t err = pixels ? startVideo(id) : ESP_ERR_NO_MEM;
    unsigned frames = 0;
    const auto start = millis();
    while (err == ESP_OK && !cameraFailed && id == videoDevice && millis() - start < 4000) {
        if (videoInput(pixels)) ++frames;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    stopVideo();
    free(pixels);
    if (err != ESP_OK) snprintf(state.result, sizeof(state.result), "Camera error. %s", esp_err_to_name(err));
    else if (cameraFailed.exchange(false) || id != videoDevice) strcpy(state.result, "Camera stream stopped.");
    else snprintf(state.result, sizeof(state.result), "Camera test %s. %u frames in 4 seconds.",
                  frames >= 10 ? "passed" : "failed", frames);
}

void manage(void *) {
    for (;;) {
        uint32_t command = 0;
        bool handle = xTaskNotifyWait(0, UINT32_MAX, &command,
            state.powered ? pdMS_TO_TICKS(125) : portMAX_DELAY) == pdTRUE;
        if (handle) {
            state.result[0] = 0;
            switch (Action(command)) {
            case Action::Power:
                if (!state.powered) {
                    deviceId = 0;
                    if (install() && tab5_usb_host_set_5v(true)) {
                        state.powered = true;
                    } else strcpy(state.host, "Cannot start USB. Restart the Tab5.");
                } else {
                    if (!tab5_usb_host_set_5v(false)) {
                        strcpy(state.result, "Cannot turn off USB power.");
                        break;
                    }
                    state.powered = false;
                    videoDevice = audioDevice = disk = 0;
                    streams();
                    state.drive = false;
                    state.devices = 0;
                    strcpy(state.host, Status{}.host);
                    strcpy(state.storage, Status{}.storage);
                }
                break;
            case Action::Camera: state.camera = !state.camera; break;
            case Action::Microphone: state.microphone = !state.microphone; break;
            case Action::TestCamera: testCamera(); break;
            case Action::Export: exportLatest(); break;
            }
        }
        if (state.powered) { scan(); streams(); }
        publish();
        if (handle) { exporting = false; testing = false; pending = false; }
    }
}
}

Status status() {
    portENTER_CRITICAL(&mux);
    Status snapshot = displayed;
    portEXIT_CRITICAL(&mux);
    snapshot.deviceId = deviceId;
    snapshot.testing = testing;
    snapshot.copying = exporting;
    snapshot.starting = pending;
    return snapshot;
}

bool busy() { return pending; }

void request(Action action) {
    if (capture::active() || pending.exchange(true)) return;
    if (!worker && xTaskCreatePinnedToCoreWithCaps(manage, "usb-accessories", 12288, nullptr, 2, &worker, 1,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        portENTER_CRITICAL(&mux);
        strcpy(displayed.host, "Insufficient memory for USB.");
        portEXIT_CRITICAL(&mux);
        pending = false;
        return;
    }
    testing = action == Action::TestCamera;
    exporting = action == Action::Export;
    xTaskNotify(worker, uint32_t(action), eSetValueWithOverwrite);
}

bool usingCamera() {
    uint32_t t = lastVideo;
    return t && millis() - t < 500;
}

bool usingMic() {
    uint32_t t = lastAudio;
    return t && millis() - t < 150;
}

bool videoInput(uint16_t *dst) {
    if (!dst || !videoLock || !xSemaphoreTake(videoLock, 0)) return false;
    bool valid = length && convert(dst);
    if (valid) lastVideo = millis();
    length = 0;
    xSemaphoreGive(videoLock);
    return valid;
}

// The native microphone sets the block rate. Keep its samples if the USB block is incomplete.
bool audioInput(int16_t *dst, unsigned frames) {
    if (!frames || frames > 256 || !audioLock || !xSemaphoreTake(audioLock, 0)) return false;
    bool valid = false;
    if (streaming && millis() - audioSince >= 32) {
        unsigned channels = audioFormat.channels, rate = audioFormat.sample_freq;
        unsigned count = (frames * rate - converter.phase + 15999) / 16000;
        uint32_t bytes = count * channels * sizeof(int16_t), got = 0;
        if (uac_host_device_read(mic, (uint8_t *)pcm, bytes, &got, 0) == ESP_OK && got == bytes) {
            converter.append(pcm, count, channels, rate, [&](int16_t l, int16_t r) {
                *dst++ = l;
                *dst++ = r;
            });
            lastAudio = millis();
            valid = true;
        } else {
            converter = {};
            audioSince = millis();
        }
    }
    xSemaphoreGive(audioLock);
    return valid;
}
}

/**
 * @file hal_usb_transfer.cpp
 * @brief ESP32-P4 Non-Blocking !GTX Protocol v1 USB File Transfer Worker & Serial TX Guard.
 */

#include "tab5_usb_transfer.h"
#include "tab5_capture.h"
#include "tab5_hal.h"
#include "hal_internal.h"
#include "gtx_protocol.h"
#include "ui/ui_usb_banner.h"

#include <Arduino.h>
#include <driver/usb_serial_jtag.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace {

enum class EventType : uint8_t {
    Command      = 0,
    UiCancel     = 1,
    CaptureStart = 2
};

struct UsbEvent {
    EventType type     = EventType::Command;
    bool      too_long = false;
    char      line[gtx::kMaxCmdLine + 1]{};
};

SemaphoreHandle_t s_tx_mutex  = nullptr;
QueueHandle_t     s_cmd_queue = nullptr;
std::atomic<bool> s_diag_muted{false};
std::atomic<bool> s_started{false};

gtx::Workspace*   s_ws        = nullptr;
gtx::Engine*      s_engine    = nullptr;
uint8_t*          s_tx_buf    = nullptr;
char              s_device_id[24] = "TAB5-000000000000";

void init_device_id(void) {
    uint8_t mac[6]{};
    if (esp_efuse_mac_get_default(mac) != ESP_OK) {
        const uint64_t raw = ESP.getEfuseMac();
        for (int i = 0; i < 6; ++i) {
            mac[i] = static_cast<uint8_t>((raw >> (8 * i)) & 0xFFu);
        }
    }
    std::snprintf(s_device_id, sizeof(s_device_id),
                  "TAB5-%02X%02X%02X%02X%02X%02X",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void on_sd_io_error_cb(void*) {
    hal_storage_mark_unmounted();
}

void publish_banner(void) {
    if (!s_engine) return;
    const gtx::UiSnapshot src = s_engine->ui_snapshot();
    UiUsbBannerSnapshot dst{};
    dst.state                = src.state;
    dst.file_offset          = src.file_offset;
    dst.file_size            = src.file_size;
    dst.session_bytes_copied = src.session_bytes_copied;
    dst.files_completed      = src.files_completed;
    dst.can_cancel           = src.can_cancel;
    ui_usb_banner_set_state(dst);
}

/* Non-blocking paced transmission of one complete binary frame using Serial.availableForWrite().
 * Never blocks on USB disconnect or stalled host (Serial.setTxTimeoutMs(0)). */
void send_frame_nonblocking(const uint8_t* frame, size_t len) {
    if (!frame || len == 0u) return;
    size_t sent = 0;
    uint32_t last_progress_ms = millis();
    static constexpr uint32_t kTxStallTimeoutMs = 3000u;
    static constexpr size_t   kTxSliceMax       = 1024u;

    while (sent < len) {
        if (!usb_serial_jtag_is_connected()) {
            break;
        }
        size_t wrote = 0;
        tab5_usb_tx_lock();
        const int avail = Serial.availableForWrite();
        if (avail > 0) {
            const size_t remain = len - sent;
            const size_t chunk  = std::min<size_t>({remain, static_cast<size_t>(avail), kTxSliceMax});
            wrote = Serial.write(frame + sent, chunk);
        }
        tab5_usb_tx_unlock();

        if (wrote > 0u) {
            sent += wrote;
            last_progress_ms = millis();
        } else {
            if (static_cast<uint32_t>(millis() - last_progress_ms) >= kTxStallTimeoutMs) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
}

gtx::DeviceState snapshot_device_state(void) {
    gtx::DeviceState dev{};
    const tab5_power_state_t*   pwr = tab5_power_get_state();
    const tab5_storage_state_t* stg = tab5_storage_get_state();
    const uint32_t now_ms = millis();

    dev.sd_root        = "/sdcard";
    dev.fw_version     = TAB5_FW_VERSION;
    dev.device_id      = s_device_id;
    dev.capture_active = capture::active();
    dev.sd_mounted     = (stg && stg->sd_mounted);
    if (pwr && pwr->ina226_available) {
        int pct = static_cast<int>(pwr->battery_percent);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        dev.batt_pct = static_cast<uint8_t>(pct);
        dev.batt_mv  = (pwr->battery_voltage_v > 0.0f)
                           ? static_cast<uint32_t>(pwr->battery_voltage_v * 1000.0f + 0.5f)
                           : 0u;
    } else {
        dev.batt_pct = 0u;
        dev.batt_mv  = 0u;
    }
    dev.storage_epoch        = hal_storage_get_epoch();
    dev.uptime_s             = now_ms / 1000u;
    dev.now_ms               = now_ms;
    dev.cached_session_count = capture::cachedSessionCount();
    dev.on_sd_io_error       = on_sd_io_error_cb;
    dev.on_sd_io_ctx         = nullptr;
    return dev;
}

void usb_worker_task(void*) {
    UsbEvent ev{};
    for (;;) {
        const BaseType_t got = xQueueReceive(s_cmd_queue, &ev, pdMS_TO_TICKS(100));
        if (got == pdTRUE && s_engine && s_tx_buf) {
            if (ev.type == EventType::UiCancel) {
                hal_storage_io_lock_usb();
                s_engine->request_ui_cancel(millis());
                hal_storage_io_unlock();
                publish_banner();
            } else if (ev.type == EventType::CaptureStart) {
                const tab5_storage_state_t* stg = tab5_storage_get_state();
                hal_storage_io_lock_usb();
                s_engine->tick(millis(), true, stg && stg->sd_mounted, usb_serial_jtag_is_connected());
                hal_storage_io_unlock();
                s_diag_muted.store(s_engine->session_connected(), std::memory_order_release);
                publish_banner();
            } else {
                const bool needs_sd = gtx::Engine::command_uses_sd(ev.line, ev.too_long);
                size_t frame_len = 0;
                if (needs_sd) {
                    hal_storage_io_lock_usb();
                    const gtx::DeviceState dev = snapshot_device_state();
                    frame_len = s_engine->handle_line(ev.line, ev.too_long, dev, s_tx_buf, gtx::kMaxFrameSize);
                    hal_storage_io_unlock();
                } else {
                    const gtx::DeviceState dev = snapshot_device_state();
                    frame_len = s_engine->handle_line(ev.line, ev.too_long, dev, s_tx_buf, gtx::kMaxFrameSize);
                }

                if (frame_len > 0u) {
                    send_frame_nonblocking(s_tx_buf, frame_len);
                }
                s_diag_muted.store(s_engine->session_connected(), std::memory_order_release);
                publish_banner();
            }
        }

        if (s_engine) {
            const tab5_storage_state_t* stg = tab5_storage_get_state();
            hal_storage_io_lock_usb();
            s_engine->tick(millis(), capture::active(), stg && stg->sd_mounted, usb_serial_jtag_is_connected());
            hal_storage_io_unlock();
            s_diag_muted.store(s_engine->session_connected(), std::memory_order_release);
            publish_banner();
        }
    }
}

} // namespace

void hal_usb_release_sd_handle_locked(void) {
    if (s_engine) {
        s_engine->release_cached_file();
    }
}

extern "C" void tab5_usb_transfer_init_locks(void) {
    if (!s_tx_mutex) {
        s_tx_mutex = xSemaphoreCreateMutex();
    }
    hal_storage_sync_init();
}

extern "C" void tab5_usb_transfer_start(void) {
    if (s_started.exchange(true, std::memory_order_acq_rel)) return;
    tab5_usb_transfer_init_locks();
    init_device_id();

    s_ws = static_cast<gtx::Workspace*>(
        heap_caps_malloc(sizeof(gtx::Workspace), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!s_ws) {
        s_ws = new gtx::Workspace();
    } else {
        std::memset(s_ws, 0, sizeof(gtx::Workspace));
    }

    s_tx_buf = static_cast<uint8_t*>(
        heap_caps_malloc(gtx::kMaxFrameSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!s_tx_buf) {
        s_tx_buf = new uint8_t[gtx::kMaxFrameSize]();
    }

    s_engine = new gtx::Engine(s_ws);
    s_cmd_queue = xQueueCreate(4, sizeof(UsbEvent));
    ui_usb_banner_set_cancel_callback(tab5_usb_transfer_request_ui_cancel);

    if (s_cmd_queue) {
        xTaskCreatePinnedToCore(usb_worker_task, "tab5_usb_gtx", 6144, nullptr, 1, nullptr, 0);
    }
}

extern "C" bool tab5_usb_transfer_submit_line(const char* line, bool too_long) {
    if (!s_cmd_queue) return false;
    /* Mute periodic ASCII diagnostics immediately on !GTX arrival to avoid interleaving
     * before the Core-0 worker builds and transmits the binary response frame. */
    s_diag_muted.store(true, std::memory_order_release);

    UsbEvent ev{};
    ev.type     = EventType::Command;
    ev.too_long = too_long;
    if (!too_long && line) {
        std::snprintf(ev.line, sizeof(ev.line), "%s", line);
    }
    return xQueueSend(s_cmd_queue, &ev, 0) == pdTRUE;
}

extern "C" void tab5_usb_transfer_notify_capture_start(void) {
    if (!s_cmd_queue) return;
    UsbEvent ev{};
    ev.type = EventType::CaptureStart;
    xQueueSend(s_cmd_queue, &ev, 0);
}

extern "C" void tab5_usb_transfer_request_ui_cancel(void) {
    if (!s_cmd_queue) return;
    UsbEvent ev{};
    ev.type = EventType::UiCancel;
    xQueueSend(s_cmd_queue, &ev, 0);
}

extern "C" bool tab5_usb_diag_muted(void) {
    return s_diag_muted.load(std::memory_order_acquire);
}

extern "C" void tab5_usb_tx_lock(void) {
    if (s_tx_mutex) {
        xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
    }
}

extern "C" void tab5_usb_tx_unlock(void) {
    if (s_tx_mutex) {
        xSemaphoreGive(s_tx_mutex);
    }
}

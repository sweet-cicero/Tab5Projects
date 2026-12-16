/**
 * @file hal_usb_transfer.cpp
 * @brief ESP32-P4 Non-Blocking !GTX Protocol v1 USB File Transfer Worker & Serial TX Guard.
 */

#include "tab5_usb_transfer.h"
#include "tab5_capture.h"
#include "tab5_hal.h"
#include "hal_internal.h"
#include "gtx_protocol.h"
#include "ui/ui_common.h"
#include "ui/ui_review.h"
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
    Command       = 0,
    UiCancel      = 1,
    CaptureStart  = 2,
    DeleteConfirm = 3,
    DeleteCancel  = 4
};

struct UsbEvent {
    EventType type      = EventType::Command;
    bool      too_long  = false;
    uint32_t  modal_seq = 0;   /* DeleteConfirm/DeleteCancel: the exact modal request tapped */
    char      line[gtx::kMaxCmdLine + 1]{};
};

SemaphoreHandle_t s_tx_mutex     = nullptr;
QueueHandle_t     s_cmd_queue    = nullptr;
std::atomic<bool> s_diag_muted{false};
std::atomic<bool> s_started{false};

gtx::Workspace*   s_ws           = nullptr;
gtx::Engine*      s_engine       = nullptr;
uint8_t*          s_tx_buf       = nullptr;
uint8_t*          s_async_tx_buf = nullptr;
size_t            s_async_tx_len = 0u;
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
    dst.delete_modal         = src.delete_modal;
    ui_usb_banner_set_state(dst);
}

/* DeleteBackend callbacks bridging gtx::Engine to capture::* + Review UI (non-blocking). */
bool del_review_busy_cb(void*) {
    return ui_review_delete_busy();
}

bool del_is_temporary_review_cb(void*) {
    return capture::status().temporary;
}

bool del_probe_card_cb(void*, bool& mounted, uint64_t& card_sig) {
    uint64_t sig = 0;
    mounted  = hal_storage_probe_card(&sig);
    card_sig = sig;
    return true;
}

static_assert(static_cast<uint8_t>(capture::DeleteOutcome::None) == static_cast<uint8_t>(gtx::DeleteOutcome::None) &&
              static_cast<uint8_t>(capture::DeleteOutcome::Ok) == static_cast<uint8_t>(gtx::DeleteOutcome::Ok) &&
              static_cast<uint8_t>(capture::DeleteOutcome::Stale) == static_cast<uint8_t>(gtx::DeleteOutcome::Stale) &&
              static_cast<uint8_t>(capture::DeleteOutcome::NoSd) == static_cast<uint8_t>(gtx::DeleteOutcome::NoSd) &&
              static_cast<uint8_t>(capture::DeleteOutcome::NotFound) == static_cast<uint8_t>(gtx::DeleteOutcome::NotFound) &&
              static_cast<uint8_t>(capture::DeleteOutcome::BadReq) == static_cast<uint8_t>(gtx::DeleteOutcome::BadReq) &&
              static_cast<uint8_t>(capture::DeleteOutcome::IoErr) == static_cast<uint8_t>(gtx::DeleteOutcome::IoErr),
              "capture::DeleteOutcome must mirror gtx::DeleteOutcome");

gtx::DeleteOutcome del_last_delete_outcome_cb(void*) {
    return static_cast<gtx::DeleteOutcome>(capture::lastDeleteOutcome());
}

bool del_card_loading_cb(void*) {
    return capture::status().loading;
}

uint32_t del_selected_session_cb(void*) {
    return capture::status().selected;
}

bool del_selected_log_crc_cb(void*, uint32_t id, uint32_t& out_crc, bool& out_complete) {
    return capture::selectedLogCrc(id, out_crc, out_complete);
}

bool del_last_card_error_cb(void*, char* out_err, size_t cap) {
    const auto st = capture::status();
    if (!st.error[0]) {
        if (out_err && cap > 0u) out_err[0] = '\0';
        return false;
    }
    if (out_err && cap > 0u) {
        std::snprintf(out_err, cap, "%s", st.error);
    }
    return true;
}

bool del_open_session_cb(void*, uint32_t id) {
    hal_usb_release_sd_handle_locked();
    return capture::open(id);
}

bool del_preview_delete_cb(void*, uint32_t id, uint32_t at) {
    hal_usb_release_sd_handle_locked();
    return capture::previewDelete(id, at);
}

bool del_get_preview_cb(void*, uint32_t& out_id, uint32_t& out_at,
                        uint32_t& out_files, uint32_t& out_findings) {
    capture::DeletePreview p{};
    if (!capture::deletePreview(p)) return false;
    out_id       = p.id;
    out_at       = p.at;
    out_files    = p.files;
    out_findings = p.findings;
    return true;
}

bool del_confirm_delete_cb(void*, uint32_t id, uint32_t at) {
    hal_usb_release_sd_handle_locked();
    return capture::confirmDelete(id, at);
}

void del_cancel_delete_cb(void*) {
    capture::cancelDelete();
}

void del_on_committed_cb(void*, uint32_t hunt_id) {
    /* processDelete() already bumped storage_epoch exactly once for this commit. */
    ui_review_notify_external_change(hunt_id);
    ui_request_full_redraw();
}

void del_on_external_change_cb(void*, uint32_t hunt_id) {
    ui_review_notify_external_change(hunt_id);
    ui_request_full_redraw();
}

void del_emit_frame_cb(void*, const uint8_t* frame, size_t len) {
    if (!s_async_tx_buf || !frame || len == 0u || len > gtx::kMaxFrameSize) return;
    std::memcpy(s_async_tx_buf, frame, len);
    s_async_tx_len = len;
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

void flush_async_frame(void) {
    if (s_async_tx_len > 0u && s_async_tx_buf) {
        const size_t n = s_async_tx_len;
        s_async_tx_len = 0u;
        send_frame_nonblocking(s_async_tx_buf, n);
    }
}

void usb_worker_task(void*) {
    UsbEvent ev{};
    for (;;) {
        const TickType_t wait_ticks = (s_engine && s_engine->delete_pending())
                                          ? pdMS_TO_TICKS(25)
                                          : pdMS_TO_TICKS(100);
        const BaseType_t got = xQueueReceive(s_cmd_queue, &ev, wait_ticks);
        if (got == pdTRUE && s_engine && s_tx_buf) {
            if (ev.type == EventType::UiCancel) {
                hal_storage_io_lock_usb();
                s_engine->request_ui_cancel(millis());
                hal_storage_io_unlock();
                publish_banner();
            } else if (ev.type == EventType::DeleteConfirm) {
                hal_storage_io_lock_usb();
                s_engine->request_ui_delete_confirm(ev.modal_seq, millis());
                hal_storage_io_unlock();
                publish_banner();
            } else if (ev.type == EventType::DeleteCancel) {
                hal_storage_io_lock_usb();
                s_engine->request_ui_delete_cancel(ev.modal_seq, millis());
                hal_storage_io_unlock();
                publish_banner();
            } else if (ev.type == EventType::CaptureStart) {
                hal_storage_io_lock_usb();
                gtx::DeviceState dev = snapshot_device_state();
                dev.capture_active = true;
                s_engine->tick(dev, usb_serial_jtag_is_connected());
                hal_storage_io_unlock();
                flush_async_frame();
                s_diag_muted.store(s_engine->session_connected(), std::memory_order_release);
                publish_banner();
            } else {
                const bool needs_sd = !s_engine->delete_pending() &&
                                      gtx::Engine::command_uses_sd(ev.line, ev.too_long);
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

                /* Emit any async delete cancellation frame first, then this command's reply. */
                flush_async_frame();
                if (frame_len > 0u) {
                    send_frame_nonblocking(s_tx_buf, frame_len);
                }
                s_diag_muted.store(s_engine->session_connected(), std::memory_order_release);
                publish_banner();
            }
        }

        if (s_engine) {
            const tab5_storage_state_t* stg = tab5_storage_get_state();
            const bool usb_ok = usb_serial_jtag_is_connected();
            const bool card_busy = s_engine->delete_pending() && capture::status().loading &&
                                   usb_ok && !capture::active() && (stg && stg->sd_mounted);
            if (!card_busy) {
                hal_storage_io_lock_usb();
                const gtx::DeviceState dev = snapshot_device_state();
                s_engine->tick(dev, usb_ok);
                hal_storage_io_unlock();
                flush_async_frame();
                s_diag_muted.store(s_engine->session_connected(), std::memory_order_release);
                publish_banner();
            }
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

    s_async_tx_buf = static_cast<uint8_t*>(
        heap_caps_malloc(gtx::kMaxFrameSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!s_async_tx_buf) {
        s_async_tx_buf = new uint8_t[gtx::kMaxFrameSize]();
    }

    s_engine = new gtx::Engine(s_ws);
    gtx::DeleteBackend backend{};
    backend.review_delete_busy = del_review_busy_cb;
    backend.is_temporary_review = del_is_temporary_review_cb;
    backend.probe_card         = del_probe_card_cb;
    backend.last_delete_outcome = del_last_delete_outcome_cb;
    backend.card_loading       = del_card_loading_cb;
    backend.selected_session   = del_selected_session_cb;
    backend.selected_log_crc   = del_selected_log_crc_cb;
    backend.last_card_error    = del_last_card_error_cb;
    backend.open_session       = del_open_session_cb;
    backend.preview_delete     = del_preview_delete_cb;
    backend.get_delete_preview = del_get_preview_cb;
    backend.confirm_delete     = del_confirm_delete_cb;
    backend.cancel_delete      = del_cancel_delete_cb;
    backend.on_committed       = del_on_committed_cb;
    backend.on_external_change = del_on_external_change_cb;
    backend.emit_frame         = del_emit_frame_cb;
    s_engine->set_delete_backend(backend);

    s_cmd_queue = xQueueCreate(8, sizeof(UsbEvent));
    ui_usb_banner_set_cancel_callback(tab5_usb_transfer_request_ui_cancel);
    ui_usb_banner_set_delete_callbacks(tab5_usb_transfer_confirm_delete, tab5_usb_transfer_cancel_delete);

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

extern "C" void tab5_usb_transfer_confirm_delete(uint32_t modal_seq) {
    if (!s_cmd_queue) return;
    UsbEvent ev{};
    ev.type      = EventType::DeleteConfirm;
    ev.modal_seq = modal_seq;
    xQueueSend(s_cmd_queue, &ev, 0);
}

extern "C" void tab5_usb_transfer_cancel_delete(uint32_t modal_seq) {
    if (!s_cmd_queue) return;
    UsbEvent ev{};
    ev.type      = EventType::DeleteCancel;
    ev.modal_seq = modal_seq;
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

#include "gtx_capture_bridge.h"
#include "hal_internal.h"
#include "tab5_capture.h"

#include <atomic>
#include <cstdio>
#include <cstring>

static std::atomic<uint32_t> s_bridge_epoch{1u};

static uint32_t bridge_hal_storage_get_epoch() {
    return s_bridge_epoch.load(std::memory_order_acquire);
}
static void bridge_hal_storage_bump_epoch() {
    uint32_t next = s_bridge_epoch.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    if (next == 0u) s_bridge_epoch.fetch_add(1u, std::memory_order_acq_rel);
}

#define hal_storage_get_epoch bridge_hal_storage_get_epoch
#define hal_storage_bump_epoch bridge_hal_storage_bump_epoch
#include "capture.cpp"
#undef hal_storage_get_epoch
#undef hal_storage_bump_epoch

void vTaskDelay(int ms) {
    if (ms <= 1) return;
    nowUs += ms * 1000;
    if (capture::state.phase != capture::Phase::Running) return;
    const uint32_t s = capture::elapsedMs() / 1000;
    static uint16_t image[capture::Width * capture::Height];
    uint8_t cells[24 * 14];
    std::memset(cells, 80, sizeof(cells));
    if (s == 4u || s == 12u) std::memset(cells, 200, 80);
    capture::camera(capture::needsPhoto() ? image : nullptr, cells);
    int16_t samples[512]{};
    capture::microphone(samples, 256);
    capture::port(capture::Ncir, -12.5f);
}

namespace test_capture_bridge {

void init() {
    SD_MMC.sd_mounted = true;
    SD_MMC.card_present = true;
    s_bridge_epoch.store(1u, std::memory_order_release);
    capture::init();
    pump_worker();
}

void set_sd_mounted(bool mounted) {
    SD_MMC.sd_mounted = mounted;
    SD_MMC.card_present = mounted;
}

bool is_sd_mounted() {
    return SD_MMC.sd_mounted;
}

uint32_t storage_epoch() {
    return bridge_hal_storage_get_epoch();
}

void bump_epoch() {
    bridge_hal_storage_bump_epoch();
}

void pump_worker() {
    try {
        capture::worker(nullptr);
    } catch (int) {
    }
}

uint32_t record_real_hunt_two_findings() {
    const bool ok = capture::start(16, true, true, true);
    assert(ok);
    pump_worker();
    const auto st = capture::status();
    assert(!st.loading && !st.error[0] && st.selected != 0u);
    return st.selected;
}

uint32_t record_real_hunt_simple() {
    const bool ok = capture::start(8, false, false, false);
    assert(ok);
    pump_worker();
    const auto st = capture::status();
    assert(!st.loading && !st.error[0] && st.selected != 0u);
    return st.selected;
}

bool card_loading() {
    return capture::status().loading;
}

uint32_t selected_session() {
    return capture::status().selected;
}

bool selected_log_crc(uint32_t id, uint32_t& out_crc, bool& out_complete) {
    return capture::selectedLogCrc(id, out_crc, out_complete);
}

bool last_card_error(char* out_err, size_t cap) {
    const auto st = capture::status();
    if (!st.error[0]) {
        if (out_err && cap > 0u) out_err[0] = '\0';
        return false;
    }
    if (out_err && cap > 0u) std::snprintf(out_err, cap, "%s", st.error);
    return true;
}

bool open_session(uint32_t id) {
    return capture::open(id);
}

bool preview_delete(uint32_t id, uint32_t at) {
    return capture::previewDelete(id, at);
}

bool get_delete_preview(uint32_t& out_id, uint32_t& out_at, uint32_t& out_files, uint32_t& out_findings) {
    capture::DeletePreview p{};
    if (!capture::deletePreview(p)) return false;
    out_id       = p.id;
    out_at       = p.at;
    out_files    = p.files;
    out_findings = p.findings;
    return true;
}

bool confirm_delete(uint32_t id, uint32_t at) {
    return capture::confirmDelete(id, at);
}

void cancel_delete() {
    capture::cancelDelete();
}

int finding_count() {
    return capture::findingCount();
}

bool is_starred(uint32_t at) {
    return capture::isStarred(at);
}

bool set_starred(uint32_t at, bool starred) {
    const bool ok = capture::setStarred(at, starred);
    pump_worker();
    return ok;
}

bool reading_info(uint32_t at, uint16_t& out_available, uint16_t& out_sources,
                  bool& out_trail, bool& out_photo, bool& out_audio) {
    capture::Finding f{};
    if (!capture::reading(at, f)) return false;
    out_available = f.available;
    out_sources   = f.sources;
    out_trail     = f.trail;
    out_photo     = f.photo;
    out_audio     = f.audio;
    return true;
}

} // namespace test_capture_bridge

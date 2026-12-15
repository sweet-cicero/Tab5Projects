#pragma once

#include <cstddef>
#include <cstdint>

namespace test_capture_bridge {

void init();
void set_sd_mounted(bool mounted);
bool is_sd_mounted();
uint32_t storage_epoch();
void bump_epoch();

/* Create a real 16-second recorded hunt using hal_capture.cpp with findings at 4s and 12s
 * (real .GRD, .RGB, .BMP, .WAV media files + signed GT3 LOG.CSV). */
uint32_t record_real_hunt_two_findings();
/* Create a simple 8-second recorded hunt (for preserving other hunts check). */
uint32_t record_real_hunt_simple();

/* Pump one or all queued tab5_card worker jobs synchronously. */
void pump_worker();

bool card_loading();
uint32_t selected_session();
bool selected_log_crc(uint32_t id, uint32_t& out_crc, bool& out_complete);
bool last_card_error(char* out_err, size_t cap);

bool open_session(uint32_t id);
bool preview_delete(uint32_t id, uint32_t at);
bool get_delete_preview(uint32_t& out_id, uint32_t& out_at, uint32_t& out_files, uint32_t& out_findings);
bool confirm_delete(uint32_t id, uint32_t at);
void cancel_delete();

int finding_count();
bool is_starred(uint32_t at);
bool set_starred(uint32_t at, bool starred);
bool reading_info(uint32_t at, uint16_t& out_available, uint16_t& out_sources,
                  bool& out_trail, bool& out_photo, bool& out_audio);

} // namespace test_capture_bridge

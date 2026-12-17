/**
 * @file render_firmware_screens.cpp
 * @brief Native host C++ renderer compiling unmodified GhostTrap firmware UI
 *        (firmware/src/ui modules + ui_gfx.cpp + M5GFX bitmap fonts) against
 *        realistic simulated HAL & Capture telemetry, exporting pixel-exact
 *        24-bit PNGs from the native RGB565 `tab5_fb_get_backbuffer()`.
 */

#include "tab5_hal.h"
#include "tab5_capture.h"
#include "ui_common.h"
#include "ui_gfx.h"
#include "ui_help.h"
#include "ui_review.h"
#include "ui_trace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <zlib.h>

namespace {

/* ==========================================================================
 * 1. Minimal Lossless Truecolor RGB888 PNG Writer (using zlib)
 * ========================================================================== */

void write_be32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t((v >> 24) & 0xFF));
    out.push_back(uint8_t((v >> 16) & 0xFF));
    out.push_back(uint8_t((v >> 8) & 0xFF));
    out.push_back(uint8_t(v & 0xFF));
}

void write_png_chunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, size_t len) {
    write_be32(out, uint32_t(len));
    size_t crc_start = out.size();
    out.insert(out.end(), type, type + 4);
    if (len > 0 && data) {
        out.insert(out.end(), data, data + len);
    }
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, out.data() + crc_start, uInt(4 + len));
    write_be32(out, uint32_t(crc));
}

bool save_rgb565_as_png(const std::string& path, const uint16_t* fb, int w, int h) {
    const size_t stride = 1 + size_t(w) * 3;
    std::vector<uint8_t> raw(stride * size_t(h), 0);

    for (int y = 0; y < h; ++y) {
        uint8_t* row = raw.data() + size_t(y) * stride;
        row[0] = 0; // Filter type 0 (None)
        const uint16_t* src = fb + size_t(y) * size_t(w);
        for (int x = 0; x < w; ++x) {
            uint16_t px = src[x];
            uint8_t r5 = uint8_t((px >> 11) & 0x1Fu);
            uint8_t g6 = uint8_t((px >> 5) & 0x3Fu);
            uint8_t b5 = uint8_t(px & 0x1Fu);
            row[1 + x * 3 + 0] = uint8_t((r5 << 3) | (r5 >> 2));
            row[1 + x * 3 + 1] = uint8_t((g6 << 2) | (g6 >> 4));
            row[1 + x * 3 + 2] = uint8_t((b5 << 3) | (b5 >> 2));
        }
    }

    uLongf comp_cap = compressBound(uLong(raw.size()));
    std::vector<uint8_t> comp(comp_cap);
    if (compress2(comp.data(), &comp_cap, raw.data(), uLong(raw.size()), 9) != Z_OK) {
        return false;
    }

    std::vector<uint8_t> png;
    static constexpr uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    png.insert(png.end(), kSig, kSig + 8);

    uint8_t ihdr[13] = {};
    ihdr[0] = uint8_t((w >> 24) & 0xFF);
    ihdr[1] = uint8_t((w >> 16) & 0xFF);
    ihdr[2] = uint8_t((w >> 8) & 0xFF);
    ihdr[3] = uint8_t(w & 0xFF);
    ihdr[4] = uint8_t((h >> 24) & 0xFF);
    ihdr[5] = uint8_t((h >> 16) & 0xFF);
    ihdr[6] = uint8_t((h >> 8) & 0xFF);
    ihdr[7] = uint8_t(h & 0xFF);
    ihdr[8] = 8; // bit depth
    ihdr[9] = 2; // color type: Truecolor RGB
    write_png_chunk(png, "IHDR", ihdr, sizeof(ihdr));
    write_png_chunk(png, "IDAT", comp.data(), size_t(comp_cap));
    write_png_chunk(png, "IEND", nullptr, 0);

    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    size_t written = std::fwrite(png.data(), 1, png.size(), fp);
    std::fclose(fp);
    return written == png.size();
}

/* ==========================================================================
 * 2. Procedural Kid-Friendly Atmospheric Hallway & Evidence Frame Synthesis
 * ========================================================================== */

inline uint8_t clamp_u8(float v) {
    if (v < 0.0f) return 0;
    if (v > 255.0f) return 255;
    return uint8_t(v + 0.5f);
}

void render_hallway_scene(uint16_t* dst, int w, int h, int variant) {
    // Variant 0: Hallway + Neon Motion-Glow Silhouette Trail (Live Trap Cam & Evidence #1)
    // Variant 1: Hallway + Doorway Orb & Floorboard Footstep Glow (Evidence #2)
    // Variant 2: Hallway + Cold-Spot Thermal IR Overlay (Evidence #3)
    // Variant 3: Clean Night-Boosted Hallway Baseline (Evidence #4 & GTC2 base frame)
    for (int y = 0; y < h; ++y) {
        float ny = float(y) / float(h); // 0..1
        for (int x = 0; x < w; ++x) {
            float nx = float(x) / float(w); // 0..1

            // Perspective hallway geometry: back wall [0.32..0.68] x [0.16..0.72]
            float back_l = 0.32f, back_r = 0.68f, back_t = 0.16f, back_b = 0.72f;
            float r = 18.0f, g = 28.0f, b = 40.0f;

            // Slope lines from corners to back wall corners
            float tl_y = back_t * (nx / back_l);
            float tr_y = back_t * ((1.0f - nx) / (1.0f - back_r));
            float bl_y = 1.0f - (1.0f - back_b) * (nx / back_l);
            float br_y = 1.0f - (1.0f - back_b) * ((1.0f - nx) / (1.0f - back_r));

            bool is_ceiling = (nx < back_l && ny < tl_y) ||
                              (nx > back_r && ny < tr_y) ||
                              (nx >= back_l && nx <= back_r && ny < back_t);
            bool is_floor = (nx < back_l && ny > bl_y) ||
                            (nx > back_r && ny > br_y) ||
                            (nx >= back_l && nx <= back_r && ny > back_b);
            bool is_left_wall = !is_ceiling && !is_floor && nx < back_l;
            bool is_right_wall = !is_ceiling && !is_floor && nx > back_r;

            if (is_ceiling) {
                float depth = (back_t - ny) / back_t;
                r = 22.0f + 16.0f * depth;
                g = 34.0f + 22.0f * depth;
                b = 48.0f + 28.0f * depth;
                // Overhead ceiling fixture glow
                float dx = (nx - 0.50f) * 3.0f;
                float dy = (ny - 0.08f) * 7.5f;
                float lamp = std::exp(-(dx * dx + dy * dy));
                r += 135.0f * lamp;
                g += 155.0f * lamp;
                b += 165.0f * lamp;
            } else if (is_floor) {
                float t = (ny - back_b) / (1.0f - back_b);
                t = std::max(0.03f, t);
                r = 46.0f + 38.0f * t;
                g = 36.0f + 27.0f * t;
                b = 30.0f + 18.0f * t;
                // Perspective wood plank lines
                float persp_x = (nx - 0.5f) / (0.35f + 0.75f * t);
                float plank = std::fabs(std::fmod(persp_x * 10.0f + 20.0f, 1.0f) - 0.5f);
                if (plank < 0.045f) {
                    r *= 0.68f; g *= 0.68f; b *= 0.70f;
                }
            } else if (is_left_wall || is_right_wall) {
                float wall_u = is_left_wall ? (nx / back_l) : ((1.0f - nx) / (1.0f - back_r));
                float top_edge = back_t * wall_u;
                float bot_edge = 1.0f - (1.0f - back_b) * wall_u;
                float wall_v = (ny - top_edge) / std::max(0.01f, bot_edge - top_edge);

                // Upper painted wall vs lower wainscoting
                if (wall_v < 0.62f) {
                    r = 34.0f + 24.0f * (1.0f - wall_u);
                    g = 48.0f + 30.0f * (1.0f - wall_u);
                    b = 64.0f + 34.0f * (1.0f - wall_u);
                } else if (wall_v < 0.65f) {
                    // Chair rail molding
                    r = 88.0f; g = 96.0f; b = 108.0f;
                } else if (wall_v > 0.93f) {
                    // Baseboard
                    r = 72.0f; g = 62.0f; b = 56.0f;
                } else {
                    // Lower wood wainscoting panels
                    r = 28.0f + 18.0f * (1.0f - wall_u);
                    g = 38.0f + 22.0f * (1.0f - wall_u);
                    b = 52.0f + 26.0f * (1.0f - wall_u);
                    float panel_mod = std::fmod(wall_u * 4.0f, 1.0f);
                    if (panel_mod > 0.14f && panel_mod < 0.86f && wall_v > 0.70f && wall_v < 0.89f) {
                        r += 9.0f; g += 11.0f; b += 13.0f;
                    }
                }

                // Framed picture on left wall
                if (is_left_wall && wall_u > 0.34f && wall_u < 0.64f && wall_v > 0.22f && wall_v < 0.52f) {
                    bool frame = (wall_u < 0.38f || wall_u > 0.60f || wall_v < 0.26f || wall_v > 0.48f);
                    if (frame) {
                        r = 112.0f; g = 88.0f; b = 58.0f;
                    } else {
                        r = 44.0f; g = 68.0f; b = 88.0f;
                    }
                }
            } else {
                // Back wall + recessed wooden doorway [0.42..0.58] x [0.24..0.72]
                r = 32.0f; g = 45.0f; b = 60.0f;
                if (ny > 0.69f) {
                    r = 68.0f; g = 60.0f; b = 54.0f; // Back baseboard
                }
                if (nx >= 0.41f && nx <= 0.59f && ny >= 0.23f && ny <= 0.72f) {
                    bool trim = (nx < 0.425f || nx > 0.575f || ny < 0.25f);
                    if (trim) {
                        r = 96.0f; g = 92.0f; b = 86.0f;
                    } else {
                        // Paneled oak door
                        r = 72.0f; g = 50.0f; b = 38.0f;
                        bool in_col = (nx > 0.442f && nx < 0.492f) || (nx > 0.508f && nx < 0.558f);
                        bool in_row = (ny > 0.28f && ny < 0.45f) || (ny > 0.49f && ny < 0.67f);
                        if (in_col && in_row) {
                            r = 56.0f; g = 39.0f; b = 30.0f;
                        }
                        // Brass doorknob
                        float kx = (nx - 0.558f) * float(w);
                        float ky = (ny - 0.50f) * float(h);
                        if (kx * kx + ky * ky <= 18.0f) {
                            r = 235.0f; g = 188.0f; b = 88.0f;
                        }
                    }
                }
            }

            // Warm golden wall sconce on right wall (around nx=0.77, ny=0.34)
            {
                float dx = (nx - 0.77f) * 2.4f;
                float dy = (ny - 0.35f) * 1.9f;
                float glow = std::exp(-(dx * dx + dy * dy) * 3.4f);
                r += 140.0f * glow;
                g += 102.0f * glow;
                b += 46.0f * glow;
                if (std::fabs(nx - 0.77f) < 0.014f && ny > 0.31f && ny < 0.38f) {
                    r = 255.0f; g = 228.0f; b = 158.0f;
                }
            }

            // Variant-specific motion / anomaly overlays
            if (variant == 0) {
                // Multi-step sweeping Neon Cyan -> Emerald -> Amber Motion-Glow Trail!
                for (int step = 0; step < 5; ++step) {
                    float cx = 0.43f + 0.035f * float(step);
                    float cy = 0.49f - 0.008f * float(step);
                    float head_dx = (nx - cx) / 0.036f;
                    float head_dy = (ny - (cy - 0.13f)) / 0.068f;
                    float body_dx = (nx - cx) / 0.055f;
                    float body_dy = (ny - (cy + 0.05f)) / 0.16f;
                    float arm_dx  = (nx - (cx + 0.055f)) / 0.045f;
                    float arm_dy  = (ny - (cy - 0.05f)) / 0.055f;

                    float shape = std::exp(-(head_dx * head_dx + head_dy * head_dy)) +
                                  0.92f * std::exp(-(body_dx * body_dx + body_dy * body_dy)) +
                                  0.75f * std::exp(-(arm_dx * arm_dx + arm_dy * arm_dy));
                    float w_step = (step == 4) ? 0.85f : (0.18f + 0.12f * float(step));
                    float a = std::min(1.0f, shape * w_step);
                    if (step < 4) {
                        // Trailing neon cyan/mint motion glow
                        r = r * (1.0f - 0.55f * a) + 45.0f * a;
                        g = g * (1.0f - 0.75f * a) + 238.0f * a;
                        b = b * (1.0f - 0.75f * a) + 245.0f * a;
                    } else {
                        // Current motion edge highlight (bright mint-white + warm gold core)
                        r = r * (1.0f - 0.70f * a) + 165.0f * a;
                        g = g * (1.0f - 0.82f * a) + 252.0f * a;
                        b = b * (1.0f - 0.80f * a) + 225.0f * a;
                    }
                }
            } else if (variant == 1) {
                // Floating blue-green orb + floorboard footstep ripples
                float ox = (nx - 0.36f) / 0.055f, oy = (ny - 0.42f) / 0.095f;
                float orb = std::exp(-(ox * ox + oy * oy));
                r += 80.0f * orb; g += 225.0f * orb; b += 255.0f * orb;
                for (int f = 0; f < 3; ++f) {
                    float fx = (nx - (0.42f + 0.08f * f)) / 0.04f;
                    float fy = (ny - (0.78f + 0.05f * f)) / 0.025f;
                    float step_glow = std::exp(-(fx * fx + fy * fy));
                    r += 240.0f * step_glow; g += 175.0f * step_glow; b += 55.0f * step_glow;
                }
            } else if (variant == 2) {
                // Cold-Spot Thermal IR false-color wash
                float cx = (nx - 0.48f) / 0.11f, cy = (ny - 0.47f) / 0.19f;
                float cold = std::exp(-(cx * cx + cy * cy));
                float warm = std::exp(-(((nx - 0.77f) / 0.14f) * ((nx - 0.77f) / 0.14f) +
                                        ((ny - 0.36f) / 0.22f) * ((ny - 0.36f) / 0.22f)));
                r = r * 0.45f + 245.0f * warm + 20.0f * cold;
                g = g * 0.45f + 150.0f * warm + 185.0f * cold;
                b = b * 0.55f + 35.0f * warm + 255.0f * cold;
            }

            // Subtle lens vignette
            float vx = nx - 0.5f, vy = ny - 0.5f;
            float vig = std::max(0.62f, 1.0f - 0.65f * (vx * vx + vy * vy));
            dst[y * w + x] = BM_RGB565(clamp_u8(r * vig), clamp_u8(g * vig), clamp_u8(b * vig));
        }
    }
}

void downscale_4x(const uint16_t* src640, uint16_t* dst160) {
    for (int y = 0; y < 90; ++y) {
        for (int x = 0; x < 160; ++x) {
            uint32_t r = 0, g = 0, b = 0;
            for (int dy = 0; dy < 4; ++dy) {
                const uint16_t* row = src640 + (y * 4 + dy) * 640 + x * 4;
                for (int dx = 0; dx < 4; ++dx) {
                    uint16_t px = row[dx];
                    r += (px >> 11) & 0x1Fu;
                    g += (px >> 5) & 0x3Fu;
                    b += px & 0x1Fu;
                }
            }
            dst160[y * 160 + x] = uint16_t(((r >> 4) << 11) | ((g >> 4) << 5) | (b >> 4));
        }
    }
}

/* ==========================================================================
 * 3. Mocked M5Stack Tab5 HAL & Capture State
 * ========================================================================== */

uint16_t g_backbuffer[1280 * 1280];
int16_t g_disp_w = 1280;
int16_t g_disp_h = 720;
tab5_orientation_t g_orient = TAB5_ORIENT_LANDSCAPE;
bool g_orient_locked = false;
uint8_t g_brightness = 235;
uint32_t g_now_ms = 10000;
uint32_t g_dt_ms = 16;

tab5_touch_state_t g_touch{};
tab5_rtc_time_t g_rtc{true, 2026, 10, 31, 6, 21, 15, 24};
tab5_power_state_t g_power{true, 7.64f, 186.0f, 1420.0f, 94, false, true, false, false};
tab5_imu_state_t g_imu{true, 0.01f, -0.01f, 1.00f, 0.2f, -0.1f, 0.1f, 1.002f, 1.2f, -0.8f, 42.0f, 26.4f, false, 1};
tab5_storage_state_t g_storage{true, "SDHC", 32768, 1240, 31528, 4};
tab5_wireless_state_t g_wireless{};
tab5_camera_state_t g_camera{};
tab5_audio_state_t g_audio{};
tab5_evp_state_t g_evp{};
tab5_ghost_sensors_t g_ghost{};
tab5_grove_ghost_state_t g_grove{};

uint16_t g_cam_live_640[640 * 360];
uint16_t g_evid_full[4][640 * 360];
uint16_t g_evid_thumb[4][160 * 90];
uint16_t g_gtc2_base_160[160 * 90];
const char* g_evid_labels[4] = {
    "MOTION 21:14:08",
    "TRAP 21:11:42",
    "THERM 21:08:19",
    "MANUAL 21:04:55"
};

float g_cam_motion_score = 24.0f;
int g_evp_saved_idx = 1;
const char* g_evp_saved_files[4] = {
    "EVP_0001.WAV",
    "EVP_0002.WAV",
    "EVP_0003.WAV",
    "EVP_0004.WAV"
};

capture::Options g_cap_options{true, true, true};
capture::Thresholds g_cap_thresholds{};
capture::Status g_cap_status{};
capture::Finding g_cap_live{};
uint64_t g_starred_mask = (1ULL << 0) | (1ULL << 3); // Findings 0 and 3 starred!
capture::DeletePreview g_del_preview{};
bool g_del_pending = false;

struct MockSessionDef {
    capture::Session meta;
};

const capture::Session g_sessions[3] = {
    {7, 1840, 1840, 6, "2026-10-31 21:00:00", false},
    {6, 3600, 3600, 4, "2026-10-30 20:15:00", false},
    {5, 920,  900,  2, "2026-10-29 19:40:12", false},
};

capture::Finding make_review_finding(int idx) {
    capture::Finding f{};
    f.available = capture::Sound | capture::Vibration | capture::Motion |
                  capture::Wifi | capture::Ble;
    f.light = 58;
    f.wifiCount = 6;
    f.bleCount = 4;
    switch (idx) {
    case 0:
        f.at = 252; // 21:04:12
        f.sources = capture::Sound | capture::Motion;
        f.db = 68.4f; f.mg = 18.0f; f.motion = 34.0f; f.wifiDelta = 4.2f; f.bleDelta = 3.1f;
        f.emfMg = 0.0f; f.peak = 88;
        f.audio = true; f.photo = true; f.trail = true;
        break;
    case 1:
        f.at = 408; // 21:06:48
        f.sources = capture::Vibration | capture::Sound;
        f.db = 62.0f; f.mg = 74.5f; f.motion = 6.0f; f.wifiDelta = 2.5f; f.bleDelta = 2.0f;
        f.emfMg = 0.0f; f.peak = 76;
        f.audio = true; f.photo = false; f.trail = false;
        break;
    case 2:
        f.at = 695; // 21:11:35
        f.sources = capture::Motion;
        f.db = 41.0f; f.mg = 11.0f; f.motion = 28.0f; f.wifiDelta = 3.0f; f.bleDelta = 2.4f;
        f.emfMg = 0.0f; f.peak = 64;
        f.audio = false; f.photo = true; f.trail = true;
        break;
    case 3:
        f.at = 980; // 21:16:20
        f.sources = capture::Motion | capture::Wifi;
        f.db = 49.5f; f.mg = 22.0f; f.motion = 31.0f; f.wifiDelta = 8.4f; f.bleDelta = 5.6f;
        f.emfMg = 0.0f; f.peak = 91;
        f.audio = true; f.photo = true; f.trail = true;
        break;
    case 4:
        f.at = 1310; // 21:21:50
        f.sources = capture::Sound | capture::Vibration | capture::Motion;
        f.db = 65.8f; f.mg = 62.0f; f.motion = 24.0f; f.wifiDelta = 3.8f; f.bleDelta = 2.9f;
        f.emfMg = 0.0f; f.peak = 82;
        f.audio = true; f.photo = true; f.trail = true;
        break;
    default:
        f.at = 1620; // 21:27:00
        f.sources = capture::Wifi | capture::Ble;
        f.db = 39.2f; f.mg = 9.0f; f.motion = 4.0f; f.wifiDelta = 7.6f; f.bleDelta = 6.8f;
        f.emfMg = 0.0f; f.peak = 61;
        f.audio = false; f.photo = false; f.trail = false;
        break;
    }
    return f;
}

void init_mock_hardware() {
    // Synthesize 4 rich camera scenes + 160x90 thumbnails + GTC2 base frame
    render_hallway_scene(g_cam_live_640, 640, 360, 0);
    for (int i = 0; i < 4; ++i) {
        render_hallway_scene(g_evid_full[i], 640, 360, i);
        downscale_4x(g_evid_full[i], g_evid_thumb[i]);
    }
    downscale_4x(g_evid_full[3], g_gtc2_base_160);
    // Slightly dim the night-hallway base frame so Review's cyan & amber motion trails pop clearly
    for (int i = 0; i < 160 * 90; ++i) {
        g_gtc2_base_160[i] = bm_blend565(0x0000, g_gtc2_base_160[i], 76);
    }

    // Camera state
    g_camera = {};
    g_camera.available = true;
    g_camera.sensor_detected = true;
    g_camera.streaming_live = true;
    g_camera.sensor_pid = 0x2356;
    std::snprintf(g_camera.sensor_name, sizeof(g_camera.sensor_name), "SC2356 2MP CSI");
    g_camera.width = 640;
    g_camera.height = 360;
    g_camera.frame_rgb565 = g_cam_live_640;
    g_camera.raw_rgb565 = g_evid_full[3];
    g_camera.active_filter = TAB5_CAM_FILTER_NIGHT_MOTION;
    g_camera.fps = 30.0f;
    g_camera.frame_count = 120;
    g_camera.snapshot_count = 4;
    g_camera.last_snapshot_ok = true;
    std::snprintf(g_camera.last_snapshot_path, sizeof(g_camera.last_snapshot_path), "/sdcard/EVID_0004.BMP");

    // Wireless state
    g_wireless = {};
    g_wireless.c6_power_on = true;
    g_wireless.c6_link_ready = true;
    g_wireless.using_fallback_demo = false;
    g_wireless.external_antenna = false;
    g_wireless.wifi_count = 6;
    g_wireless.ble_count = 4;
    g_wireless.wifi_list[0].rssi = -52;
    std::snprintf(g_wireless.wifi_list[0].ssid, sizeof(g_wireless.wifi_list[0].ssid), "HallwayMesh_2G");

    // Audio & EVP state
    g_audio = {};
    g_audio.mic_available = true;
    g_audio.speaker_available = true;
    g_audio.headphones_inserted = true;
    g_audio.speaker_amp_enabled = false;
    g_audio.volume = 210;
    g_audio.mic_db = 48.0f;
    g_audio.mic_level_norm = 0.45f;

    g_evp = {};
    g_evp.mode = TAB5_EVP_IDLE;
    g_evp.has_clip = true;
    g_evp.live_hp_monitor = true;
    g_evp.progress_0_1 = 0.65f;
    g_evp.lr_balance = -0.44f;
    g_evp.anomaly_db_delta = 14.0f;
    g_evp.saved_wav_count = 4;
    std::snprintf(g_evp.last_wav_name, sizeof(g_evp.last_wav_name), "EVP_0002.WAV");

    // Ghost combined telemetry
    g_ghost = {};
    g_ghost.vibration_mg = 24.0f;
    g_ghost.peak_vibration_mg = 64.0f;
    g_ghost.imu_temp_c = 26.4f;
    g_ghost.imu_temp_delta_c = -1.8f;
    g_ghost.rf_baseline_locked = true;
    g_ghost.rf_disturbance_db = 4.8f;
    g_ghost.batt_drain_spike_mw = 180.0f;
    g_ghost.kii_level_0_5 = 5;
    g_ghost.pke_index_0_100 = 86.0f;

    // Optional Grove Port A state: unplugged out-of-the-box on Day 1!
    // (Simulated thermal/EMF/ToF data arrays are pre-filled so Port A's `Bench sim` preview renders richly.)
    g_grove = {};
    g_grove.live_hw_connected = false;
    g_grove.sim_enabled = false;
    g_grove.detected_i2c_mask = 0u;
    g_grove.active_module = TAB5_GROVE_MODULE_THERMAL;
    g_grove.emf_bx_ut = 0.0f;
    g_grove.emf_by_ut = 0.0f;
    g_grove.emf_bz_ut = 0.0f;
    g_grove.emf_mag_ut = 0.0f;
    g_grove.emf_delta_mg = 0.0f;
    g_grove.ambient_temp_c = 22.2f;
    g_grove.humidity_pct = 48.0f;
    g_grove.spot_temp_c = 16.4f;
    g_grove.cold_drop_c = 5.8f;
    g_grove.cold_spot_alert = true;
    g_grove.overlay_on_camera = false;
    g_grove.thermal_grid_valid = false;
    g_grove.ncir_connected = false;
    for (int r = 0; r < 24; ++r) {
        for (int c = 0; c < 32; ++c) {
            float u = (float(c) - 13.5f) / 5.2f;
            float v = (float(r) - 11.5f) / 6.0f;
            float cold_core = std::exp(-(u * u + v * v));
            float u2 = (float(c) - 13.5f) / 3.0f;
            float v2 = (float(r) - 5.8f) / 3.2f;
            float cold_head = 0.85f * std::exp(-(u2 * u2 + v2 * v2));
            float wx = (float(c) - 26.0f) / 5.0f;
            float wy = (float(r) - 8.0f) / 6.5f;
            float warm_lamp = std::exp(-(wx * wx + wy * wy));
            float temp = 22.2f - 5.8f * std::min(1.0f, cold_core + cold_head) + 3.4f * warm_lamp +
                         0.25f * std::sin(float(c) * 0.4f) * std::cos(float(r) * 0.4f);
            g_grove.thermal_grid_c[r * 32 + c] = temp;
        }
    }
    g_grove.tof_baseline_mm = 2650;
    g_grove.tof_distance_mm = 1480;
    g_grove.tripwire_armed = false;
    g_grove.tripwire_breached = false;
    g_grove.tripwire_breach_count = 0;

    // Capture status & live sample (4 built-in sensor groups active out of the box)
    g_cap_status = {};
    g_cap_status.phase = capture::Phase::Done;
    g_cap_status.id = 7;
    g_cap_status.selected = 7;
    g_cap_status.elapsed = 1840;
    g_cap_status.saved = 1840;
    g_cap_status.findings = 6;
    g_cap_status.available = capture::Sound | capture::Vibration | capture::Motion |
                             capture::Wifi | capture::Ble;
    g_cap_status.motionFrames = true;

    g_cap_live = {};
    g_cap_live.available = g_cap_status.available;
    g_cap_live.db = 42.0f;
    g_cap_live.mg = 14.0f;
    g_cap_live.motion = 16.0f;
    g_cap_live.wifiDelta = 3.8f;
    g_cap_live.bleDelta = 2.4f;
    g_cap_live.wifiCount = 6;
    g_cap_live.bleCount = 4;
    g_cap_live.emfMg = 0.0f;
}

} // namespace

/* ==========================================================================
 * 4. C HAL & C++ `capture::` Contract Implementations
 * ========================================================================== */

extern "C" {

uint32_t tab5_hal_millis(void) { return g_now_ms; }
uint32_t tab5_hal_frame_dt_ms(void) { return g_dt_ms; }
void tab5_display_set_brightness(uint8_t b) { g_brightness = b; }
uint16_t tab5_display_width(void) { return uint16_t(g_disp_w); }
uint16_t tab5_display_height(void) { return uint16_t(g_disp_h); }
tab5_orientation_t tab5_display_get_orientation(void) { return g_orient; }
bool tab5_display_is_orientation_locked(void) { return g_orient_locked; }
void tab5_display_set_orientation_lock(bool locked) { g_orient_locked = locked; }
uint16_t* tab5_fb_get_backbuffer(void) { return g_backbuffer; }
void tab5_fb_mark_dirty(int16_t, int16_t, int16_t, int16_t) {}
void tab5_fb_mark_all_dirty(void) {}
bool tab5_fb_present_preview(const uint16_t*, int, int, int, int) { return false; }
void tab5_fb_present_dirty(void) {}

const tab5_touch_state_t* tab5_touch_get_state(void) { return &g_touch; }
const tab5_imu_state_t* tab5_imu_get_state(void) { return &g_imu; }
const tab5_wireless_state_t* tab5_wireless_get_state(void) { return &g_wireless; }
bool tab5_wireless_copy_state(tab5_wireless_state_t* out) {
    if (!out) return false;
    *out = g_wireless;
    return true;
}
void tab5_wireless_trigger_full_scan(void) {}
void tab5_wireless_set_external_antenna(bool ext) { g_wireless.external_antenna = ext; }

const tab5_camera_state_t* tab5_camera_get_state(void) { return &g_camera; }
void tab5_camera_set_filter(tab5_cam_filter_t f) { g_camera.active_filter = f; }
tab5_cam_filter_t tab5_camera_get_filter(void) { return g_camera.active_filter; }
float tab5_camera_get_motion_score(void) { return g_cam_motion_score; }
uint32_t tab5_camera_trigger_evidence_snap(const char*) { return ++g_camera.snapshot_count; }
const uint16_t* tab5_camera_get_evidence_thumb(uint8_t slot, char out_label[24]) {
    if (slot >= 4) return nullptr;
    if (out_label) std::snprintf(out_label, 24, "%s", g_evid_labels[slot]);
    return g_evid_thumb[slot];
}
const uint16_t* tab5_camera_get_evidence_full(uint8_t slot) {
    if (slot >= 4) return nullptr;
    return g_evid_full[slot];
}
uint8_t tab5_camera_get_evidence_count(void) { return 4; }

const tab5_audio_state_t* tab5_audio_get_state(void) { return &g_audio; }
void tab5_audio_play_tone(uint16_t, uint16_t) {}
void tab5_audio_play_sfx(tab5_sfx_t) {}
bool tab5_audio_play_clip(const int16_t*, uint32_t) { return true; }
void tab5_audio_stop_clip(void) {}
uint32_t tab5_audio_clip_elapsed_ms(void) { return 0; }
bool tab5_audio_clip_playing(void) { return false; }
bool tab5_audio_clip_failed(void) { return false; }

const tab5_power_state_t* tab5_power_get_state(void) { return &g_power; }
const tab5_rtc_time_t* tab5_rtc_get_time(void) { return &g_rtc; }
const tab5_storage_state_t* tab5_storage_get_state(void) { return &g_storage; }

const tab5_evp_state_t* tab5_evp_get_state(void) { return &g_evp; }
void tab5_evp_start_record(uint16_t) { g_evp.mode = TAB5_EVP_RECORDING; }
void tab5_evp_play(tab5_evp_mode_t m) { g_evp.mode = m; }
void tab5_evp_stop(void) { g_evp.mode = TAB5_EVP_IDLE; }
void tab5_evp_set_hp_monitor(bool en) { g_evp.live_hp_monitor = en; }
int tab5_evp_saved_count(void) { return 4; }
bool tab5_evp_saved_name(int index, char out_name[40]) {
    if (index < 0 || index >= 4) return false;
    std::snprintf(out_name, 40, "%s", g_evp_saved_files[index]);
    return true;
}
int tab5_evp_selected_index(void) { return g_evp_saved_idx; }
bool tab5_evp_select_saved(int index) {
    if (index < 0 || index >= 4) return false;
    g_evp_saved_idx = index;
    g_evp.has_clip = true;
    std::snprintf(g_evp.last_wav_name, sizeof(g_evp.last_wav_name), "%s", g_evp_saved_files[index]);
    return true;
}

void tab5_ghost_play_geiger_click(uint8_t) {}
void tab5_ghost_play_music_box(void) {}

const tab5_ghost_sensors_t* tab5_ghost_get_sensors(void) { return &g_ghost; }
void tab5_ghost_lock_baselines(void) { g_ghost.rf_baseline_locked = true; }
void tab5_ghost_reset_baselines(void) { g_ghost.rf_baseline_locked = false; }

const tab5_grove_ghost_state_t* tab5_grove_ghost_get_state(void) { return &g_grove; }
void tab5_grove_ghost_set_sim(bool sim_on, tab5_grove_module_t focus) {
    g_grove.sim_enabled = sim_on;
    g_grove.active_module = focus;
}
void tab5_grove_ghost_trigger_sim_spike(void) {}
void tab5_grove_ghost_tare_emf(void) {}
void tab5_grove_ghost_set_cam_overlay(bool en) { g_grove.overlay_on_camera = en; }
void tab5_grove_ghost_arm_tripwire(bool armed) { g_grove.tripwire_armed = armed; }

} // extern "C"

namespace capture {

Thresholds thresholds() { return g_cap_thresholds; }
bool setThresholds(const Thresholds& limits) { g_cap_thresholds = limits; return true; }
Options options() { return g_cap_options; }
bool setOptions(const Options& value) { g_cap_options = value; return true; }

bool start(uint32_t, bool, bool, bool) {
    g_cap_status.phase = Phase::Running;
    return true;
}
bool testSensors() {
    g_cap_status.phase = Phase::Running;
    g_cap_status.temporary = true;
    return true;
}
void stop() { g_cap_status.phase = Phase::Done; }
bool active() { return g_cap_status.phase == Phase::Running; }
Status status() { return g_cap_status; }
Finding live() { return g_cap_live; }

void refresh() { g_cap_status.loading = false; }
bool open(uint32_t id) {
    g_cap_status.selected = id;
    g_cap_status.loading = false;
    return true;
}
int sessionCount() { return 3; }
bool session(int index, Session& out) {
    if (index < 0 || index >= 3) return false;
    out = g_sessions[index];
    return true;
}
int findingCount() { return 6; }
bool finding(int index, Finding& out) {
    if (index < 0 || index >= 6) return false;
    out = make_review_finding(index);
    return true;
}
bool reading(uint32_t at, Finding& out) {
    for (int i = 0; i < 6; ++i) {
        Finding f = make_review_finding(i);
        if (f.at == at) {
            out = f;
            return true;
        }
    }
    out = {};
    out.at = at;
    out.available = Sound | Vibration | Motion | Wifi | Ble;
    out.db = 39.5f + 4.0f * std::sin(float(at) * 0.25f);
    out.mg = 9.0f + 5.0f * std::cos(float(at) * 0.3f);
    out.motion = 4.0f + float(at % 7);
    out.wifiDelta = 2.1f;
    out.bleDelta = 1.8f;
    out.emfMg = 0.0f;
    out.light = 56;
    out.wifiCount = 6;
    out.bleCount = 4;
    out.peak = 24;
    return true;
}
bool isStarred(uint32_t at) {
    for (int i = 0; i < 6; ++i) {
        if (make_review_finding(i).at == at) {
            return (g_starred_mask & (1ULL << i)) != 0;
        }
    }
    return false;
}
bool setStarred(uint32_t at, bool starred) {
    for (int i = 0; i < 6; ++i) {
        if (make_review_finding(i).at == at) {
            if (starred) g_starred_mask |= (1ULL << i);
            else g_starred_mask &= ~(1ULL << i);
            return true;
        }
    }
    return false;
}
bool timeline(uint8_t out[320]) {
    for (int i = 0; i < 320; ++i) {
        int base = 8 + int(6.0f * std::sin(float(i) * 0.14f) + 6.0f);
        out[i] = uint8_t(std::clamp(base, 4, 95));
    }
    for (int i = 0; i < 6; ++i) {
        Finding f = make_review_finding(i);
        int bin = std::clamp(int(f.at * 319 / 1840), 0, 319);
        out[bin] = f.peak;
        if (bin > 0) out[bin - 1] = uint8_t(f.peak * 2 / 3);
        if (bin + 1 < 320) out[bin + 1] = uint8_t(f.peak * 2 / 3);
    }
    return true;
}
ReplayState replay(int, Replay& out) {
    out = {};
    out.steps = 60;
    out.fps = 15;
    out.trigger = 30;
    out.motionFrames = true;
    out.streamed = true;
    out.first = 0;
    out.last = 59;
    return ReplayState::Ready;
}
bool frame(int, int step, Frame& out) {
    if (step < 0 || step >= 60) return false;
    out = {};
    out.light = 58;
    // Fast horizontal sweep so `Earlier changes` (cyan, steps 18..29) separate cleanly from `Current changes` (orange, step 30)
    float center_col = 15.5f + 0.72f * float(step - 30);
    float center_row = 6.8f - 0.12f * std::sin(float(step) * 0.35f);
    float activity = (step >= 16 && step <= 44) ? 1.0f : 0.25f;
    int changed_sum = 0;
    for (int r = 0; r < 14; ++r) {
        for (int c = 0; c < 24; ++c) {
            float dx = (float(c) - center_col) / 1.55f;
            float dy = (float(r) - center_row) / 3.2f;
            float head_dx = (float(c) - center_col) / 1.15f;
            float head_dy = (float(r) - (center_row - 3.3f)) / 1.4f;
            float val = 1.35f * std::exp(-(dx * dx + dy * dy)) +
                        1.15f * std::exp(-(head_dx * head_dx + head_dy * head_dy));
            int cell = int(std::clamp(val * activity * 255.0f, 0.0f, 255.0f));
            if (cell < 28) cell = 0;
            out.cells[r * 24 + c] = uint8_t(cell);
            if (cell >= 40) ++changed_sum;
        }
    }
    out.level = (step == 30) ? 34 : uint8_t(std::clamp(4 + changed_sum * 100 / 90, 3, 48));
    return true;
}
bool motionFrame(int, int step, uint16_t* out) {
    if (!out || step < 0 || step >= 60) return false;
    std::memcpy(out, g_gtc2_base_160, 160 * 90 * sizeof(uint16_t));
    // Subtle luminous silhouette shift matching `step` in the 160x90 camera frame
    float cx = (15.5f + 0.72f * float(step - 30)) / 24.0f * 160.0f;
    float cy = 46.0f;
    float act = (step >= 16 && step <= 44) ? 0.85f : 0.2f;
    for (int y = 10; y < 84; ++y) {
        for (int x = 6; x < 154; ++x) {
            float dx = (float(x) - cx) / 9.5f;
            float dy = (float(y) - cy) / 21.0f;
            float s = std::exp(-(dx * dx + dy * dy)) * act;
            if (s > 0.08f) {
                uint16_t bg = out[y * 160 + x];
                uint16_t fg = BM_RGB565(215, 240, 255);
                out[y * 160 + x] = bm_blend565(fg, bg, uint8_t(std::min(130.0f, s * 140.0f)));
            }
        }
    }
    return true;
}
ReplayState fetchMotionFrame(int idx, int step, uint16_t* out) {
    return motionFrame(idx, step, out) ? ReplayState::Ready : ReplayState::Missing;
}
void mediaPath(uint32_t id, uint32_t at, bool audio, char out[48]) {
    std::snprintf(out, 48, "/GT/%08u/M00/%05u.%s", unsigned(id), unsigned(at), audio ? "WAV" : "BMP");
}
bool requestMedia(uint32_t, bool) { return true; }
ReplayState pollMedia(Media& out) {
    out.pixels.reset((uint16_t*)std::malloc(640 * 360 * sizeof(uint16_t)));
    std::memcpy(out.pixels.get(), g_evid_full[0], 640 * 360 * sizeof(uint16_t));
    return ReplayState::Ready;
}
void cancelMedia() {}

bool previewDelete(uint32_t id, uint32_t at) {
    g_del_pending = true;
    g_del_preview = {id, at, at == WholeSession ? 18u : 4u, at == WholeSession ? 6u : 1u};
    return true;
}
bool deletePreview(DeletePreview& out) {
    if (!g_del_pending) return false;
    out = g_del_preview;
    return true;
}
bool confirmDelete(uint32_t, uint32_t) {
    g_del_pending = false;
    return true;
}
void cancelDelete() { g_del_pending = false; }

} // namespace capture

/* ==========================================================================
 * 5. Deterministic Frame Stepping & Touch Helpers
 * ========================================================================== */

namespace {

void set_orientation(bool portrait) {
    g_orient = portrait ? TAB5_ORIENT_PORTRAIT : TAB5_ORIENT_LANDSCAPE;
    g_disp_w = portrait ? 720 : 1280;
    g_disp_h = portrait ? 1280 : 720;
    std::memset(g_backbuffer, 0, size_t(g_disp_w) * size_t(g_disp_h) * sizeof(uint16_t));
    ui_request_full_redraw();
}

void step_frame(uint32_t dt = 16) {
    g_dt_ms = dt;
    g_now_ms += dt;
    g_touch = {};
    tab5_ui_update();
}

void tap_at(int16_t x, int16_t y, uint32_t dt = 16) {
    g_dt_ms = dt;
    g_now_ms += dt;
    g_touch = {};
    g_touch.count = 1;
    g_touch.primary_down = true;
    g_touch.primary_just_pressed = true;
    g_touch.primary_x = x;
    g_touch.primary_y = y;
    g_touch.points[0].id = 0;
    g_touch.points[0].valid = true;
    g_touch.points[0].pressed = true;
    g_touch.points[0].just_pressed = true;
    g_touch.points[0].x = x;
    g_touch.points[0].y = y;
    tab5_ui_update();

    // Release frame
    g_now_ms += 16;
    g_touch = {};
    g_touch.primary_just_released = true;
    g_touch.primary_x = x;
    g_touch.primary_y = y;
    tab5_ui_update();
}

bool dump_screen(const std::string& out_dir, const char* filename) {
    std::string full = out_dir + "/" + filename;
    bool ok = save_rgb565_as_png(full, g_backbuffer, g_disp_w, g_disp_h);
    std::printf("[%s] %s (%dx%d)\n", ok ? "OK" : "FAIL", full.c_str(), int(g_disp_w), int(g_disp_h));
    return ok;
}

} // namespace

/* ==========================================================================
 * 6. Render All 17 Firmware Screens
 * ========================================================================== */

int main(int argc, char** argv) {
    std::string out_dir = (argc > 1) ? argv[1] : "docs/manual/screens";
    init_mock_hardware();

    set_orientation(false);
    tab5_ui_init();

    // ----------------------------------------------------------------------
    // 1 & 2. Home (`Trace View`) in Landscape (1280x720) & Portrait (720x1280)
    // Feed 510 x 16ms samples (~8.16 s) of lively 4-sensor waveforms + Port A EMF!
    // ----------------------------------------------------------------------
    for (int i = 0; i < 510; ++i) {
        float t = float(i) / 62.5f; // seconds 0..8.16
        float knock1 = std::exp(-((t - 2.4f) / 0.22f) * ((t - 2.4f) / 0.22f));
        float knock2 = std::exp(-((t - 5.7f) / 0.28f) * ((t - 5.7f) / 0.28f));
        float wave   = std::exp(-((t - 4.1f) / 0.55f) * ((t - 4.1f) / 0.55f));
        float rf_rip = std::exp(-((t - 6.6f) / 0.48f) * ((t - 6.6f) / 0.48f));

        g_cap_live.db = 38.0f + 2.5f * std::sin(t * 3.4f) + 18.0f * knock1 + 23.0f * knock2;
        g_cap_live.mg = 8.0f + 3.0f * std::fabs(std::sin(t * 4.2f)) + 36.0f * knock1 + 48.0f * knock2;
        g_cap_live.motion = 6.0f + 3.0f * std::sin(t * 2.1f) + 21.0f * wave + 9.0f * knock2;
        g_cap_live.wifiDelta = 1.8f + 0.7f * std::sin(t * 2.7f) + 3.4f * rf_rip;
        g_cap_live.bleDelta = 1.4f + 0.5f * std::cos(t * 2.2f);
        g_cap_live.emfMg = 0.0f;
        if (i == 509) {
            g_cap_live.db = 42.0f;
            g_cap_live.mg = 14.0f;
            g_cap_live.motion = 16.0f;
            g_cap_live.wifiDelta = 3.8f;
        }
        step_frame(16);
    }
    if (!dump_screen(out_dir, "fw_home_landscape.png")) return 1;

    set_orientation(true);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_home_portrait.png")) return 1;

    // ----------------------------------------------------------------------
    // 3. Home `Options` modal (1280x720)
    // ----------------------------------------------------------------------
    set_orientation(false);
    step_frame(16);
    // Tap Options button on Landscape Home: r.x=840, x=862, y=171+265=436, w=177, h=62
    tap_at(950, 467);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_options_modal.png")) return 1;

    // Close Options via Cancel (x=312+24=336, y=127+442=569)
    tap_at(480, 605);
    step_frame(16);

    // ----------------------------------------------------------------------
    // 4. Home `Alert limits` modal (1280x720)
    // ----------------------------------------------------------------------
    // Tap Alert limits button on Landscape Home: mid+6=1051, y=436
    tap_at(1135, 467);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_alert_limits.png")) return 1;

    // Close Alert limits via Cancel (x=300+24=324, y=96+506=602)
    tap_at(424, 640);
    step_frame(16);

    // ----------------------------------------------------------------------
    // 5 & 6. `PKE Meter` in Landscape (1280x720) & Portrait (720x1280)
    // ----------------------------------------------------------------------
    g_audio.mic_db = 41.0f;
    g_ghost.vibration_mg = 14.0f;
    g_cam_motion_score = 10.0f;
    g_ghost.rf_disturbance_db = 2.2f;
    g_ghost.pke_index_0_100 = 26.0f;
    g_ghost.kii_level_0_5 = 2;
    ui_navigate(TAB5_SCREEN_HOME, false);
    step_frame(16);
    // Enable `Geiger on` by tapping `l.geiger` ({1040, 510, 202, 80}), then wait >120ms to reset sweep cleanly!
    tap_at(1141, 550);
    g_now_ms += 200;

    // Feed 186 x 40ms samples so all 5 traces sweep smoothly up to 86/100 (Peak 91) with zero edge jumps!
    for (int i = 0; i < 186; ++i) {
        float t = float(i) * 0.04f; // 0 .. 7.40 s
        float wave1 = std::exp(-((t - 2.0f) / 0.50f) * ((t - 2.0f) / 0.50f));
        float peak1 = std::exp(-((t - 4.5f) / 0.65f) * ((t - 4.5f) / 0.65f));
        float crest = std::exp(-((t - 7.15f) / 0.58f) * ((t - 7.15f) / 0.58f));
        g_audio.mic_db = 39.0f + 2.5f * std::sin(t * 3.0f) + 12.0f * wave1 + 26.0f * peak1 + 22.5f * crest;
        g_ghost.vibration_mg = 12.0f + 3.5f * std::fabs(std::cos(t * 3.6f)) + 24.0f * wave1 + 62.0f * peak1 + 35.0f * crest;
        g_cam_motion_score = 8.0f + 2.5f * std::sin(t * 2.0f) + 14.0f * wave1 + 28.0f * peak1 + 21.0f * crest;
        g_ghost.rf_disturbance_db = 1.9f + 0.6f * std::sin(t * 2.5f) + 5.8f * peak1 + 4.3f * crest;
        g_ghost.pke_index_0_100 = std::clamp(22.0f + 5.0f * std::sin(t * 2.4f) + 25.0f * wave1 + 68.0f * peak1 + 74.0f * crest, 0.0f, 91.0f);
        g_ghost.kii_level_0_5 = (g_ghost.pke_index_0_100 >= 75.0f) ? 5 :
                                (g_ghost.pke_index_0_100 >= 55.0f) ? 4 : 3;
        g_grove.emf_delta_mg = 0.0f;
        step_frame(40);
    }
    ui_request_full_redraw();
    step_frame(1);
    if (!dump_screen(out_dir, "fw_pke_landscape.png")) return 1;

    set_orientation(true);
    step_frame(20);
    if (!dump_screen(out_dir, "fw_pke_portrait.png")) return 1;

    // ----------------------------------------------------------------------
    // 7. `EVP Lab` (1280x720) with waterfall spectrogram, L/R compass,
    //    `Headphone boost on`, saved clip browser `< Prev clip / Next clip >`
    // ----------------------------------------------------------------------
    set_orientation(false);
    ui_navigate(TAB5_SCREEN_EVP, false);
    g_audio.headphones_inserted = true;
    g_audio.mic_db = 48.0f;
    g_evp.live_hp_monitor = true;
    g_evp.has_clip = true;
    g_evp.mode = TAB5_EVP_IDLE;
    g_evp.progress_0_1 = 0.65f;
    g_evp.lr_balance = -0.44f;
    g_evp.anomaly_db_delta = 14.0f;
    g_evp_saved_idx = 1; // "Clip 2 / 4", "EVP_0002.WAV"

    // Step 320 frames to paint a rich, colorful voice-formant waterfall spectrogram!
    for (int col = 0; col < 320; ++col) {
        float t = float(col) / 45.0f;
        // Three syllable-like whisper formant packets
        float syl1 = std::exp(-((t - 1.4f) / 0.55f) * ((t - 1.4f) / 0.55f));
        float syl2 = std::exp(-((t - 3.3f) / 0.65f) * ((t - 3.3f) / 0.65f));
        float syl3 = std::exp(-((t - 5.2f) / 0.50f) * ((t - 5.2f) / 0.50f));
        float f1 = 5.5f + 1.8f * std::sin(t * 1.9f);
        float f2 = 13.5f + 3.0f * std::cos(t * 1.5f);
        float f3 = 22.0f + 2.2f * std::sin(t * 2.4f);

        for (int b = 0; b < TAB5_AUDIO_FFT_BANDS; ++b) {
            float fb = float(b);
            float floor_noise = 0.08f + 0.05f * std::sin(fb * 0.7f + t * 4.3f) +
                                0.08f * std::exp(-fb / 5.0f);
            float h1 = std::exp(-((fb - f1) / 2.0f) * ((fb - f1) / 2.0f));
            float h2 = 0.85f * std::exp(-((fb - f2) / 2.4f) * ((fb - f2) / 2.4f));
            float h3 = 0.65f * std::exp(-((fb - f3) / 2.2f) * ((fb - f3) / 2.2f));
            float env = 0.16f + 0.88f * syl1 + 0.95f * syl2 + 0.82f * syl3;
            g_audio.fft_bands[b] = std::clamp(floor_noise + env * (h1 + h2 + h3), 0.0f, 1.0f);
        }
        step_frame(16);
    }
    if (!dump_screen(out_dir, "fw_evp_lab.png")) return 1;

    // ----------------------------------------------------------------------
    // 8. `Music Box` (1280x720) with active footstep seismograph trace & Armed state
    // ----------------------------------------------------------------------
    ui_navigate(TAB5_SCREEN_SEISMO, false);
    g_ghost.vibration_mg = 12.0f;
    g_ghost.peak_vibration_mg = 64.0f;
    step_frame(16);
    // Tap `Arm music box` ({826, 494, 416, 96})
    tap_at(1034, 542);
    // Advance past the 3.0s arming countdown (60 frames x 60ms = 3.6s)
    for (int i = 0; i < 65; ++i) {
        g_ghost.vibration_mg = 8.0f + 2.5f * std::sin(float(i) * 0.3f);
        step_frame(60);
    }
    // Reset wiper cleanly by toggling sensitivity Medium -> Light -> Medium so trace starts from left
    tap_at(890, 348);  // Light
    tap_at(1034, 348); // Medium (45 mg)
    // Paint 330 columns of rhythmic footsteps (with one 64 mg trigger event that settles back to Armed!)
    for (int col = 0; col < 330; ++col) {
        float t = float(col) / 40.0f; // 0 .. 8.225 s
        float step1 = 34.0f * std::exp(-((t - 1.5f) / 0.18f) * ((t - 1.5f) / 0.18f));
        float step2 = 41.0f * std::exp(-((t - 3.1f) / 0.18f) * ((t - 3.1f) / 0.18f));
        float step3 = 64.0f * std::exp(-((t - 4.4f) / 0.16f) * ((t - 4.4f) / 0.16f));
        float step4 = 36.0f * std::exp(-((t - 6.3f) / 0.20f) * ((t - 6.3f) / 0.20f));
        float step5 = 24.0f * std::exp(-((t - 8.05f) / 0.28f) * ((t - 8.05f) / 0.28f));
        float ring  = std::fabs(std::cos(t * 14.0f));
        g_ghost.vibration_mg = 7.0f + 2.5f * std::fabs(std::sin(t * 2.5f)) +
                               (step1 + step2 + step3 + step4) * (0.45f + 0.55f * ring) + step5;
        step_frame(40);
    }
    if (!dump_screen(out_dir, "fw_music_box.png")) return 1;

    // ----------------------------------------------------------------------
    // 9 & 10. `Trap Cam` (1280x720) & `Trap Cam` 640x360 Photo Preview Modal
    // ----------------------------------------------------------------------
    g_camera.active_filter = TAB5_CAM_FILTER_NIGHT_MOTION;
    g_grove.live_hw_connected = false;
    g_grove.sim_enabled = false;
    g_grove.detected_i2c_mask = 0u;
    g_grove.thermal_grid_valid = false;
    g_grove.overlay_on_camera = false;
    g_cam_motion_score = 24.0f;
    ui_navigate(TAB5_SCREEN_CAMERA, false);
    step_frame(16);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_trap_cam.png")) return 1;

    // Tap Evidence Thumbnail 0 ({28, 558, 160, 130}) to open full-size 640x360 preview modal!
    tap_at(108, 610);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_trap_cam_preview.png")) return 1;

    // Close preview modal ({320+380=700, 109+66+360+18=553, 260, 74})
    tap_at(830, 590);
    step_frame(16);

    // ----------------------------------------------------------------------
    // 11. `RF & Drain` (1280x720) with locked baseline, multipath RF trace,
    //     power drain surge & chip cold-spot drop graphs
    // ----------------------------------------------------------------------
    g_wireless.external_antenna = false;
    g_wireless.wifi_list[0].rssi = -52;
    g_ghost.rf_baseline_locked = true;
    g_ghost.rf_disturbance_db = 2.4f;
    g_power.battery_voltage_v = 7.64f;
    g_power.power_mw = 1420.0f;
    g_imu.temp_c = 26.2f;
    ui_navigate(TAB5_SCREEN_RF, false);
    step_frame(16);

    // Step 236 x 105ms samples so all 3 plots sweep smoothly across without wrapping the 504px right panels!
    for (int i = 0; i < 236; ++i) {
        float t = float(i) / 32.0f; // 0 .. 7.34 s
        float wave  = std::exp(-((t - 2.0f) / 0.55f) * ((t - 2.0f) / 0.55f));
        float surge = std::exp(-((t - 4.4f) / 0.80f) * ((t - 4.4f) / 0.80f));
        float tail  = std::exp(-((t - 7.1f) / 0.65f) * ((t - 7.1f) / 0.65f));
        float chill = 1.0f / (1.0f + std::exp(-(t - 3.6f) * 1.8f));

        g_ghost.rf_disturbance_db = 2.2f + 0.7f * std::sin(t * 2.6f) + 4.2f * wave + 9.4f * surge + 5.6f * tail;
        g_power.power_mw = 1420.0f + 75.0f * std::sin(t * 2.1f) + 640.0f * wave + 2150.0f * surge + 310.0f * tail;
        g_imu.temp_c = 26.2f - 2.4f * chill + 0.12f * std::sin(t * 1.7f);
        step_frame(105);
    }
    if (!dump_screen(out_dir, "fw_rf_drain.png")) return 1;

    // ----------------------------------------------------------------------
    // 12 & 13. `Port A` in Landscape (1280x720) & 3-panel Portrait (720x1280)
    //          Show out-of-the-box `Bench sim` ON preview (no Port A add-on plugged in!)
    // ----------------------------------------------------------------------
    g_grove.live_hw_connected = false;
    g_grove.sim_enabled = true;
    g_grove.detected_i2c_mask = 0u;
    g_grove.emf_bx_ut = 18.4f;
    g_grove.emf_by_ut = -11.2f;
    g_grove.emf_bz_ut = 36.5f;
    g_grove.emf_mag_ut = 42.4f;
    g_grove.emf_delta_mg = 46.8f;
    g_grove.overlay_on_camera = true;
    g_grove.thermal_grid_valid = true;
    g_grove.tripwire_armed = true;
    g_grove.tripwire_breached = true;
    g_grove.tripwire_breach_count = 2;
    g_grove.tof_baseline_mm = 2650;
    g_grove.tof_distance_mm = 1480;

    ui_navigate(TAB5_SCREEN_GROVE, false);
    step_frame(200);
    // Select tab 1 (`Thermal sensor`, {438, 146, 404, 58}) in Landscape to showcase
    // the 32x24 Bench sim Cold-Spot heatmap alongside the `EMF meter` and `Tripwire` tabs!
    tap_at(640, 175);
    step_frame(200);
    if (!dump_screen(out_dir, "fw_port_a_landscape.png")) return 1;

    // Portrait mode simultaneously stacks Bench sim EMF meter + 32x24 Thermal heatmap + 4m Laser Tripwire!
    set_orientation(true);
    step_frame(200);
    if (!dump_screen(out_dir, "fw_port_a_portrait.png")) return 1;

    // Reset Bench sim back to default unplugged Day-1 state before Home / Review
    g_grove.sim_enabled = false;
    g_grove.overlay_on_camera = false;
    g_grove.thermal_grid_valid = false;
    g_grove.tripwire_armed = false;
    g_grove.tripwire_breached = false;
    g_grove.emf_bx_ut = 0.0f;
    g_grove.emf_by_ut = 0.0f;
    g_grove.emf_bz_ut = 0.0f;
    g_grove.emf_mag_ut = 0.0f;
    g_grove.emf_delta_mg = 0.0f;

    // ----------------------------------------------------------------------
    // 14, 15, 16. `Review`: Findings (`2+ sensors` + `Starred`), Motion Replay, & Delete
    // ----------------------------------------------------------------------
    set_orientation(false);
    ui_navigate(TAB5_SCREEN_TRACE, false);
    step_frame(16);

    // Tap `Last capture` on Home ({862, 615, 366, 76}) to open latest Review session!
    tap_at(1045, 653);
    step_frame(16);
    step_frame(16);

    // Tap `2+ sensors` filter button (column 5 of 7 in box(33, 92, 1214, 54) -> cx = 989, cy = 119)
    tap_at(989, 119);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_review_findings.png")) return 1;

    // Tap `Motion replay` button on right pane (event={575, 173, 672, 427}, bottom-right media button)
    tap_at(1080, 550);
    step_frame(16);
    step_frame(16);
    // Tap `At trigger` (column 1 of 4 in footer box(33, 618, 1214, 78) -> x ~ 485, y = 657)
    // so step = 30 (+0.00 s) with full 12-frame cyan trail + orange current motion overlay!
    tap_at(485, 657);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_review_motion_replay.png")) return 1;

    // Tap `Findings` button at top-right ({1065, 94, 182, 54}) to return to Findings
    tap_at(1156, 121);
    step_frame(16);

    // Tap `Delete` button (column 3 of 4 in right footer {575, 618, 672, 78} -> x ~ 1165, y = 657)
    tap_at(1165, 657);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_review_delete.png")) return 1;

    // ----------------------------------------------------------------------
    // 17. On-device `How to use` / `Ghost lore` guide lesson (1280x720)
    // ----------------------------------------------------------------------
    ui_navigate(TAB5_SCREEN_TRACE, false);
    step_frame(16);
    // Tap `How to use` pill in Home top bar ({452, 9, 176, 60})
    tap_at(540, 39);
    step_frame(16);
    if (!dump_screen(out_dir, "fw_guide_lesson.png")) return 1;

    std::printf("Successfully rendered all 17 native firmware screens!\n");
    return 0;
}

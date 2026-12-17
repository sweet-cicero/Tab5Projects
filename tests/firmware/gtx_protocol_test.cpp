#include "gtx_protocol.h"
#include "gtx_capture_bridge.h"
#include "tab5_serial.h"
#include "ui_usb_banner.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <sys/stat.h>
#include <utime.h>
#include <vector>

namespace fs = std::filesystem;

/* ==========================================================================
 * Minimal Bare-Metal UI Stubs for ui_usb_banner.cpp Verification
 * ========================================================================== */
UiGhostPalette g_pal{
    BM_RGB565(6, 15, 25),    BM_RGB565(11, 25, 39),   BM_RGB565(15, 32, 47),
    BM_RGB565(20, 45, 65),   BM_RGB565(6, 17, 28),    BM_RGB565(24, 51, 69),
    BM_RGB565(43, 72, 94),   BM_RGB565(235, 246, 255), BM_RGB565(161, 187, 206),
    BM_RGB565(4, 20, 32),    BM_RGB565(107, 214, 255), BM_RGB565(98, 235, 198),
    BM_RGB565(255, 194, 97), BM_RGB565(255, 105, 120)
};
int16_t g_fb_w = 1280;
int16_t g_fb_h = 720;

static std::vector<std::string> g_drawn_strings;
static int g_full_redraw_calls = 0;
static int g_dirty_calls = 0;
static int g_sfx_calls = 0;
static int g_cancel_cb_calls = 0;
static int g_del_confirm_cb_calls = 0;
static int g_del_cancel_cb_calls = 0;

void ui_request_full_redraw(void) { ++g_full_redraw_calls; }
void tab5_audio_play_sfx(tab5_sfx_t) { ++g_sfx_calls; }
void tab5_fb_mark_dirty(int16_t, int16_t, int16_t, int16_t) { ++g_dirty_calls; }

bool ui_rect_tapped(const UiRect& r, const tab5_touch_state_t* touch, int16_t pad) {
    if (!touch) return false;
    return touch->primary_just_pressed && r.contains_padded(touch->primary_x, touch->primary_y, pad);
}
void ui_draw_button(const UiRect&, const char* label, uint16_t, uint16_t, BmFontId, int16_t) {
    if (label) g_drawn_strings.emplace_back(label);
}
void ui_draw_gauge_bar(int16_t, int16_t, int16_t, int16_t, float, uint16_t, uint16_t) {}
void bm_draw_card(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t, uint16_t, uint16_t) {}
void bm_stroke_round_rect2(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_rect(int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_thick_line(int16_t, int16_t, int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_circle(int16_t, int16_t, int16_t, uint16_t) {}
void bm_fill_circle(int16_t, int16_t, int16_t, uint16_t) {}
void bm_draw_string(int16_t, int16_t, const char* str, uint16_t, uint32_t, BmFontId, BmTextAlign) {
    if (str) g_drawn_strings.emplace_back(str);
}

static bool has_drawn(const char* needle) {
    for (const auto& s : g_drawn_strings) {
        if (s.find(needle) != std::string::npos) return true;
    }
    return false;
}

/* ==========================================================================
 * Helpers for Valid Signed LOG.CSV Creation & Frame Parsing
 * ========================================================================== */

static std::string sign_csv_line(const std::string& body) {
    char tail[12];
    std::snprintf(tail, sizeof(tail), ",%08x\n", unsigned(gtx::crc32(body.data(), body.size())));
    return body + tail;
}

static void write_file_bytes(const fs::path& p, const void* data, size_t len) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    assert(out.good());
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(len));
    out.close();
    assert(out.good());
}

static void write_file_str(const fs::path& p, const std::string& s) {
    write_file_bytes(p, s.data(), s.size());
}

static std::string make_gt_log(unsigned ver, uint32_t id, const char* start_ts,
                               uint32_t seconds, uint32_t findings, bool ended) {
    std::string out;
    char hdr[160];
    std::snprintf(hdr, sizeof(hdr), "GT%u,%u,0,%s,15,45,10,6,8",
                  ver, unsigned(id), start_ts ? start_ts : "-");
    out += sign_csv_line(hdr);
    static const char* kBase =
        "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
        "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,";
    if (ver == 1 || ver == 2) {
        out += std::string(kBase) + "crc32\n";
    } else if (ver == 3) {
        out += std::string(kBase) + "cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n";
    } else {
        out += std::string(kBase) + "cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n";
    }
    uint32_t f_so_far = 0;
    for (uint32_t s = 0; s < seconds; ++s) {
        bool trig = (f_so_far < findings) && ((s == seconds - 1) || (s % 2 == 0));
        if (trig) ++f_so_far;
        char row[180];
        if (ver == 1 || ver == 2) {
            std::snprintf(row, sizeof(row),
                          "%u,31,%u,450,12,0,50,1,1,4,3,20,0,0,0,%u",
                          unsigned(s), trig ? 1u : 0u, unsigned(f_so_far));
        } else {
            std::snprintf(row, sizeof(row),
                          "%u,31,%u,450,12,0,50,1,1,4,3,20,0,0,0,%u,0,0,0,0,0",
                          unsigned(s), trig ? 1u : 0u, unsigned(f_so_far));
        }
        out += sign_csv_line(row);
    }
    if (ended) out += "END\n";
    return out;
}

struct Decoded {
    gtx::FrameHeader hdr{};
    std::vector<uint8_t> payload;
    std::string text() const {
        return std::string(reinterpret_cast<const char*>(payload.data()), payload.size());
    }
};

static Decoded run_cmd(gtx::Engine& eng, const char* line, const gtx::DeviceState& dev, bool too_long = false) {
    uint8_t frame[gtx::kMaxFrameSize];
    const size_t n = eng.handle_line(line, too_long, dev, frame, sizeof(frame));
    assert(n >= gtx::kHeaderSize + gtx::kCrcSize);
    Decoded d{};
    const uint8_t* p = nullptr;
    assert(gtx::decode_frame(frame, n, d.hdr, p));
    d.payload.assign(p, p + d.hdr.payload_len);
    return d;
}

static std::vector<std::string> split_lines(const std::string& s) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t nl = s.find('\n', pos);
        if (nl == std::string::npos) {
            out.push_back(s.substr(pos));
            break;
        }
        out.push_back(s.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return out;
}

static std::vector<std::string> split_tabs(const std::string& s) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (true) {
        size_t t = s.find('\t', pos);
        if (t == std::string::npos) {
            out.push_back(s.substr(pos));
            break;
        }
        out.push_back(s.substr(pos, t - pos));
        pos = t + 1;
    }
    return out;
}

/* ==========================================================================
 * Test 1: CRC-32 Vectors & Frame Layout / Corruption Detection
 * ========================================================================== */
static void test_crc_and_framing() {
    assert(gtx::crc32("", 0) == 0x00000000u);
    assert(gtx::crc32("123456789", 9) == 0xCBF43926u);

    uint32_t inc = gtx::crc32_update(0u, "1234", 4);
    inc = gtx::crc32_update(inc, "56789", 5);
    assert(inc == 0xCBF43926u);

    gtx::FrameHeader h{};
    h.msg_type    = static_cast<uint8_t>(gtx::MsgType::Data);
    h.status      = static_cast<uint8_t>(gtx::Status::Ok);
    h.flags       = gtx::kFlagEof | gtx::kFlagSdMounted;
    h.req_id      = 0x12345678u;
    h.payload_len = 5u;
    h.arg0        = 0xAABBCCDDu;
    h.arg1        = 0x00010203u;

    uint8_t buf[64]{};
    const size_t n = gtx::encode_frame(buf, sizeof(buf), h, "HELLO");
    assert(n == 24u + 5u + 4u);

    /* Verify exact little-endian wire offsets for Windows x64 MASM */
    assert(buf[0] == 'G' && buf[1] == 'T' && buf[2] == 'X' && buf[3] == 0x01);
    assert(buf[4] == 1u);
    assert(buf[5] == 0x07u);
    assert(buf[6] == 0x00u);
    assert(buf[7] == (gtx::kFlagEof | gtx::kFlagSdMounted));
    assert(gtx::get_le32(buf + 8)  == 0x12345678u);
    assert(gtx::get_le32(buf + 12) == 5u);
    assert(gtx::get_le32(buf + 16) == 0xAABBCCDDu);
    assert(gtx::get_le32(buf + 20) == 0x00010203u);
    assert(std::memcmp(buf + 24, "HELLO", 5) == 0);
    assert(gtx::get_le32(buf + 29) == gtx::crc32(buf, 29));

    gtx::FrameHeader dh{};
    const uint8_t* dp = nullptr;
    assert(gtx::decode_frame(buf, n, dh, dp));
    assert(dh.req_id == 0x12345678u && dh.payload_len == 5u && std::memcmp(dp, "HELLO", 5) == 0);

    /* Corruption detection: header flip, payload flip, CRC flip, truncation, bad magic */
    buf[7] ^= 0x01u;
    assert(!gtx::decode_frame(buf, n, dh, dp));
    buf[7] ^= 0x01u;

    buf[25] ^= 0x80u;
    assert(!gtx::decode_frame(buf, n, dh, dp));
    buf[25] ^= 0x80u;

    buf[n - 1] ^= 0x01u;
    assert(!gtx::decode_frame(buf, n, dh, dp));
    buf[n - 1] ^= 0x01u;

    assert(!gtx::decode_frame(buf, n - 1, dh, dp));
    buf[0] = 'X';
    assert(!gtx::decode_frame(buf, n, dh, dp));
}

/* ==========================================================================
 * Test 2: LineReader, Partial Reads, Oversized Lines & Legacy !GT<x> Coexistence
 * ========================================================================== */
static void test_line_reader_and_legacy_coexistence() {
    gtx::LineReader gr;
    Tab5Command legacy;
    char out[gtx::kMaxCmdLine + 1]{};

    int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
    bool parsed_clock = false;

    auto feed_stream = [&](const char* s, std::vector<std::string>& gtx_cmds,
                           int& gtx_too_long, std::vector<int>& leg_cmds) {
        for (const char* p = s; *p; ++p) {
            const int b = static_cast<unsigned char>(*p);
            const auto ev = gr.feed(b, out);
            if (ev == gtx::LineEvent::GtxCommand) {
                gtx_cmds.emplace_back(out);
                legacy = {};
                continue;
            }
            if (ev == gtx::LineEvent::GtxTooLong) {
                ++gtx_too_long;
                legacy = {};
                continue;
            }
            const int ch = legacy.read(b);
            if (ch >= 0 && ch != 'X') {
                leg_cmds.push_back(ch);
                if (ch == 'C') {
                    parsed_clock = legacy.parseClock(yr, mo, dy, hr, mn, sc);
                }
            }
        }
    };

    std::vector<std::string> gcmds;
    std::vector<int> lcmds;
    int over = 0;

    /* Partial reads + CRLF + LF + legacy !GT6 + !GTC + boot noise */
    feed_stream("ESP-ROM:esp32p4 boot\r\n!GT", gcmds, over, lcmds);
    assert(gcmds.empty() && lcmds.empty());
    feed_stream("6\r\n!GTX 7 HEL", gcmds, over, lcmds);
    assert(lcmds.size() == 1 && lcmds[0] == '6' && gcmds.empty());
    feed_stream("LO 1\r\n!GTC2026-12-15 14:30:00\n!GTX STATUS\n", gcmds, over, lcmds);
    assert(gcmds.size() == 2);
    assert(gcmds[0] == "!GTX 7 HELLO 1");
    assert(gcmds[1] == "!GTX STATUS");
    assert(lcmds.size() == 2 && lcmds[1] == 'C');
    assert(parsed_clock && yr == 2026 && mo == 12 && dy == 15 && hr == 14 && mn == 30 && sc == 0);

    /* Oversized !GTX line (>160 B) -> GtxTooLong, then clean recovery */
    std::string huge_gtx = "!GTX 9 READ S/00000001/" + std::string(180, 'A') + "\r\n";
    std::string huge_noise = "NOISE:" + std::string(220, 'Z') + "\n";
    feed_stream(huge_noise.c_str(), gcmds, over, lcmds);
    assert(over == 0);
    feed_stream(huge_gtx.c_str(), gcmds, over, lcmds);
    assert(over == 1);
    feed_stream("!GT0\n!GTX BYE\n", gcmds, over, lcmds);
    assert(lcmds.size() == 3 && lcmds[2] == '0');
    assert(gcmds.size() == 3 && gcmds[2] == "!GTX BYE");
}

/* ==========================================================================
 * Test 3: Allowlist Security Validation
 * ========================================================================== */
static void test_allowlist() {
    gtx::ParsedFileId pf{};

    /* Valid session files */
    assert(gtx::validate_file_id("S/00000001/LOG.CSV", pf) && !pf.is_root && pf.session_id == 1 &&
           std::strcmp(pf.rel_path, "GT/00000001/LOG.CSV") == 0 && std::strcmp(pf.kind, "log") == 0);
    assert(gtx::validate_file_id("S/00000001/LOG.BAK", pf) && std::strcmp(pf.kind, "log_bak") == 0);
    assert(gtx::validate_file_id("S/00000001/STARS.TXT", pf) && std::strcmp(pf.kind, "stars") == 0);
    assert(gtx::validate_file_id("S/00000001/STARS.BAK", pf) && std::strcmp(pf.kind, "stars_bak") == 0);
    assert(gtx::validate_file_id("S/00000042/M00/00000.WAV", pf) && std::strcmp(pf.kind, "audio") == 0);
    assert(gtx::validate_file_id("S/00000042/M47/28799.BMP", pf) && std::strcmp(pf.kind, "photo") == 0);
    assert(gtx::validate_file_id("S/00000042/M12/07200.GRD", pf) && std::strcmp(pf.kind, "grid") == 0);
    assert(gtx::validate_file_id("S/00000042/M03/01800.RGB", pf) && std::strcmp(pf.kind, "motion") == 0);
    for (int i = 1; i <= 8; ++i) {
        char fid[48];
        std::snprintf(fid, sizeof(fid), "S/00000042/M03/01800.RG%d", i);
        assert(gtx::validate_file_id(fid, pf) && std::strcmp(pf.kind, "motion_part") == 0);
    }
    /* Legacy direct session-root media */
    assert(gtx::validate_file_id("S/00000001/00012.WAV", pf) && std::strcmp(pf.rel_path, "GT/00000001/00012.WAV") == 0);
    assert(gtx::validate_file_id("S/00000001/00012.BMP", pf));
    assert(gtx::validate_file_id("S/00000001/00012.GRD", pf));
    assert(gtx::validate_file_id("S/00000001/00012.RGB", pf));

    /* Valid card-root evidence */
    assert(gtx::validate_file_id("R/EVP_20261215_120000.WAV", pf) && pf.is_root &&
           std::strcmp(pf.rel_path, "EVP_20261215_120000.WAV") == 0 && std::strcmp(pf.kind, "evp_audio") == 0);
    assert(gtx::validate_file_id("R/EVP_CLIP-001.WAV", pf));
    assert(gtx::validate_file_id("R/EVID_120000_01.BMP", pf) && pf.is_root && std::strcmp(pf.kind, "evid_photo") == 0);
    assert(gtx::validate_file_id("R/EVID_001.BMP", pf));

    /* Strictly rejected traversal, out-of-range, temp, and arbitrary files */
    const char* bad_ids[] = {
        "",
        "/etc/passwd",
        "../LOG.CSV",
        "GT/00000001/LOG.CSV",
        "S/00000000/LOG.CSV",
        "S/0000001/LOG.CSV",
        "S/000000001/LOG.CSV",
        "S/00000001/STARS.TMP",
        "S/00000001/LOG.TMP",
        "S/00000001/M48/00000.WAV",
        "S/00000001/M-1/00000.WAV",
        "S/00000001/M00/0000.WAV",
        "S/00000001/M00/00000.RG0",
        "S/00000001/M00/00000.RG9",
        "S/00000001/M00/00000.TXT",
        "S/00000001/00000.RG1",
        "S/00000001/M00/../LOG.CSV",
        "S/00000001\\LOG.CSV",
        "S/00000001/LOG.CSV/extra",
        "R/README.TXT",
        "R/EVP_.WAV",
        "R/EVID_.BMP",
        "R/EVP_../x.WAV",
        "R/EVP_a/b.WAV",
        "R/EVP_a b.WAV",
        "R/EVP_a.b.WAV",
        "R/TAB5_001.BMP",
        "R/EVID_001.WAV",
        "R/EVP_001.BMP",
        "R/../../etc/passwd",
    };
    for (const char* b : bad_ids) {
        assert(!gtx::validate_file_id(b, pf));
    }
}

/* ==========================================================================
 * Test 4: End-to-End Host Filesystem Protocol Simulation
 * ========================================================================== */
static void test_end_to_end_fs() {
    const fs::path sd = fs::current_path() / "sim_sd";
    fs::remove_all(sd);
    fs::create_directories(sd);

    gtx::Engine eng;
    gtx::DeviceState dev{};
    dev.sd_root       = sd.c_str();
    dev.fw_version    = "1.1.0";
    dev.device_id     = "TAB5-AABBCCDDEEFF";
    dev.sd_mounted    = true;
    dev.batt_pct      = 87;
    dev.batt_mv       = 8120;
    dev.storage_epoch = 10;
    dev.uptime_s      = 123;
    dev.now_ms        = 10000;

    /* 4a. Version negotiation & malformed commands */
    {
        auto r = run_cmd(eng, "!GTX 1 HELLO 99", dev);
        assert(r.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Error));
        assert(r.hdr.status == static_cast<uint8_t>(gtx::Status::UnsupportedVer));
        assert(r.hdr.proto_ver == 1u);
        assert(r.hdr.req_id == 1u && r.hdr.arg0 == 2u && r.hdr.arg1 == 99u);
        assert(!eng.session_connected());

        auto r2 = run_cmd(eng, "!GTX", dev);
        assert(r2.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));

        auto r3 = run_cmd(eng, "!GTX 5 DELETE S/00000001/LOG.CSV", dev);
        assert(r3.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq) && r3.hdr.req_id == 5u);

        auto r4 = run_cmd(eng, nullptr, dev, true);
        assert(r4.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));
        assert(r4.text().find("line too long") != std::string::npos);

        /* Shorthand HELLO (req_id=0) & explicit HELLO 1 */
        auto h0 = run_cmd(eng, "!GTX HELLO", dev);
        assert(h0.hdr.proto_ver == 1u);
        assert(h0.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Hello));
        assert(h0.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(h0.hdr.req_id == 0u && h0.hdr.arg0 == 1u && h0.hdr.arg1 == 4096u);
        assert(h0.text().find("proto=1\n") != std::string::npos);
        assert(h0.text().find("fw=1.1.0\n") != std::string::npos);
        assert(h0.text().find("device=GhostTrap-Tab5\n") != std::string::npos);
        assert(h0.text().find("id=TAB5-AABBCCDDEEFF\n") != std::string::npos);
        assert(h0.text().find("max_chunk=4096\n") != std::string::npos);
        assert(h0.text().find("caps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2\n") != std::string::npos);
        assert(eng.session_connected());
        assert(eng.ui_snapshot().state == gtx::BannerState::Connected);
    }

    /* 4b. Empty SD card */
    {
        auto l = run_cmd(eng, "!GTX 2 LIST", dev);
        assert(l.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::List));
        assert(l.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(l.hdr.payload_len == 0u && l.hdr.arg0 == 10u && l.hdr.arg1 == 0u);
        assert((l.hdr.flags & gtx::kFlagMoreChunks) == 0u);

        auto rt = run_cmd(eng, "!GTX 3 ROOT", dev);
        assert(rt.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Root) && rt.hdr.payload_len == 0u);

        auto s = run_cmd(eng, "!GTX 4 SESSION 00000001", dev);
        assert(s.hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));
    }

    /* 4c. Missing SD card -> NO_SD + UI "Check the memory card" */
    {
        gtx::DeviceState no_sd = dev;
        no_sd.sd_mounted = false;
        auto st = run_cmd(eng, "!GTX 5 STATUS", no_sd);
        assert(st.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert((st.hdr.flags & gtx::kFlagSdMounted) == 0u);
        assert(st.text().find("sd=0\n") != std::string::npos);

        auto l = run_cmd(eng, "!GTX 6 LIST", no_sd);
        assert(l.hdr.status == static_cast<uint8_t>(gtx::Status::NoSd));
        assert(eng.ui_snapshot().state == gtx::BannerState::CheckCard);
    }

    /* 4d. Populate diverse sessions:
     *   00000001: GT1 legacy complete + legacy direct media (00002.WAV, 00002.BMP) + STARS.TXT
     *   00000002: GT2 interrupted + STARS.BAK only (0-byte corrupt STARS.TXT -> recovers STARS.BAK!)
     *   00000003: GT3 complete + M00 multipart RGB + RG1..RG8 + WAV + BMP + GRD + ignored temp/junk files
     *   00000004: Damaged LOG.CSV + valid GT3 LOG.BAK -> status=backup_only
     *   00000005: Damaged LOG.CSV + no LOG.BAK -> status=damaged
     *   Card root: EVP_20261215_120000.WAV, EVID_120000_01.BMP + ignored README.TXT, TAB5_001.BMP */
    write_file_str(sd / "GT/00000001/LOG.CSV", make_gt_log(1, 1, "2026-12-10 20:00:00", 6, 2, true));
    write_file_str(sd / "GT/00000001/STARS.TXT", "0\n4\n0\n"); /* duplicate 0 -> 2 unique stars */
    write_file_str(sd / "GT/00000001/00002.WAV", std::string(200, 'W'));
    write_file_str(sd / "GT/00000001/00002.BMP", std::string(300, 'B'));

    write_file_str(sd / "GT/00000002/LOG.CSV", make_gt_log(2, 2, "-", 4, 1, false));
    write_file_str(sd / "GT/00000002/STARS.TXT", ""); /* corrupt empty */
    write_file_str(sd / "GT/00000002/STARS.BAK", "2\n");

    write_file_str(sd / "GT/00000003/LOG.CSV", make_gt_log(3, 3, "2026-12-15 01:02:03", 10, 3, true));
    write_file_str(sd / "GT/00000003/STARS.TXT", "0\n2\n4\n");
    write_file_str(sd / "GT/00000003/STARS.TMP", "99\n"); /* MUST be ignored */
    write_file_str(sd / "GT/00000003/M00/00000.GRD", std::string(120, 'G'));
    write_file_str(sd / "GT/00000003/M00/00000.RGB", std::string(256, 'R'));
    for (int part = 1; part <= 8; ++part) {
        char nm[48];
        std::snprintf(nm, sizeof(nm), "GT/00000003/M00/00000.RG%d", part);
        write_file_str(sd / nm, std::string(100 + part, static_cast<char>('0' + part)));
    }
    /* Large 14,500-byte WAV for chunked streaming & resume verification */
    std::vector<uint8_t> big_wav(14500);
    for (size_t i = 0; i < big_wav.size(); ++i) big_wav[i] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
    write_file_bytes(sd / "GT/00000003/M00/00000.WAV", big_wav.data(), big_wav.size());
    write_file_str(sd / "GT/00000003/M00/00000.BMP", std::string(500, 'P'));
    write_file_str(sd / "GT/00000003/M00/NOTES.TXT", "ignore me");

    write_file_str(sd / "GT/00000004/LOG.CSV", "CORRUPTED GARBAGE\n");
    write_file_str(sd / "GT/00000004/LOG.BAK", make_gt_log(3, 4, "2026-12-15 03:04:05", 5, 2, true));

    write_file_str(sd / "GT/00000005/LOG.CSV", "GT3,bad,header\n");

    write_file_str(sd / "EVP_20261215_120000.WAV", std::string(512, 'E'));
    write_file_str(sd / "EVID_120000_01.BMP", std::string(640, 'I'));
    write_file_str(sd / "README.TXT", "ignore");
    write_file_str(sd / "TAB5_001.BMP", "ignore");

    /* 4e. LIST & SESSION checks */
    {
        auto l = run_cmd(eng, "!GTX 20 LIST", dev);
        assert(l.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        auto lines = split_lines(l.text());
        assert(lines.size() == 5u);
        /* Sorted descending: 5, 4, 3, 2, 1 */
        auto c5 = split_tabs(lines[0]);
        assert(c5.size() == 9u && c5[0] == "00000005" && c5[1] == "GT3" && c5[6] == "damaged" && c5[7] == "0");
        auto c4 = split_tabs(lines[1]);
        assert(c4.size() == 9u && c4[0] == "00000004" && c4[1] == "GT3" && c4[6] == "backup_only" && c4[7] == "1");
        auto c3 = split_tabs(lines[2]);
        assert(c3.size() == 9u && c3[0] == "00000003" && c3[1] == "GT3" && c3[2] == "2026-12-15 01:02:03" &&
               c3[3] == "10" && c3[4] == "3" && c3[5] == "3" && c3[6] == "complete" && c3[7] == "0");
        auto c2 = split_tabs(lines[3]);
        assert(c2.size() == 9u && c2[0] == "00000002" && c2[1] == "GT2" && c2[2] == "-" &&
               c2[5] == "1" && c2[6] == "interrupted");
        auto c1 = split_tabs(lines[4]);
        assert(c1.size() == 9u && c1[0] == "00000001" && c1[1] == "GT1" && c1[5] == "2" && c1[6] == "complete");

        auto s3 = run_cmd(eng, "!GTX 21 SESSION 00000003", dev);
        assert(s3.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Session));
        assert(s3.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(s3.hdr.arg0 == 10u && s3.hdr.arg1 == 14u); /* LOG.CSV + STARS.TXT + GRD + RGB + RG1..RG8 + WAV + BMP = 14 */
        assert(s3.text().find("id=00000003\n") != std::string::npos);
        assert(s3.text().find("log_ver=GT3\n") != std::string::npos);
        assert(s3.text().find("starred=3\n") != std::string::npos);
        assert(s3.text().find("has_log=1\n") != std::string::npos);
        assert(s3.text().find("has_bak=0\n") != std::string::npos);
        assert(s3.text().find("has_stars=1\n") != std::string::npos);
        assert(s3.text().find("has_stars_bak=0\n") != std::string::npos);
        assert(s3.text().find("file_count=14\n") != std::string::npos);
        assert(s3.text().find("epoch=10\n") != std::string::npos);

        auto s4 = run_cmd(eng, "!GTX 22 SESSION 00000004", dev);
        assert(s4.text().find("status=backup_only\n") != std::string::npos);
        assert(s4.text().find("has_log=1\n") != std::string::npos);
        assert(s4.text().find("has_bak=1\n") != std::string::npos);
    }

    /* 4f. FILES check (multipart RGB + RG1..RG8, legacy media, ignores STARS.TMP & NOTES.TXT) */
    std::string wav_etag;
    {
        auto f3 = run_cmd(eng, "!GTX 23 FILES 00000003", dev);
        assert(f3.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Files));
        auto lines = split_lines(f3.text());
        assert(lines.size() == 14u);
        assert(f3.text().find("STARS.TMP") == std::string::npos);
        assert(f3.text().find("NOTES.TXT") == std::string::npos);
        assert(f3.text().find("S/00000003/M00/00000.RG1\t") != std::string::npos);
        assert(f3.text().find("S/00000003/M00/00000.RG8\t") != std::string::npos);
        for (const auto& ln : lines) {
            auto cols = split_tabs(ln);
            assert(cols.size() == 6u);
            if (cols[0] == "S/00000003/M00/00000.WAV") {
                assert(cols[1] == "GT/00000003/M00/00000.WAV");
                assert(cols[2] == "14500");
                assert(cols[4].size() == 8u);
                assert(cols[5] == "audio");
                wav_etag = cols[4];
            }
        }
        assert(!wav_etag.empty());

        /* Legacy session 1 includes 00002.BMP and 00002.WAV */
        auto f1 = run_cmd(eng, "!GTX 24 FILES 00000001", dev);
        assert(f1.text().find("S/00000001/00002.BMP\tGT/00000001/00002.BMP\t") != std::string::npos);
        assert(f1.text().find("S/00000001/00002.WAV\tGT/00000001/00002.WAV\t") != std::string::npos);
    }

    /* 4g. ROOT check */
    {
        auto rt = run_cmd(eng, "!GTX 25 ROOT", dev);
        assert(rt.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Root));
        auto lines = split_lines(rt.text());
        assert(lines.size() == 2u);
        assert(rt.text().find("R/EVP_20261215_120000.WAV\tEVP_20261215_120000.WAV\t512\t") != std::string::npos);
        assert(rt.text().find("R/EVID_120000_01.BMP\tEVID_120000_01.BMP\t640\t") != std::string::npos);
        assert(rt.text().find("README") == std::string::npos);
        assert(rt.text().find("TAB5_") == std::string::npos);
    }

    /* 4h. Chunked READ streaming + EOF + Resume + Range/Size/Stale checks */
    {
        std::vector<uint8_t> assembled;
        uint32_t off = 0;
        uint32_t req = 100;
        bool saw_eof = false;
        while (!saw_eof) {
            char cmd[128];
            std::snprintf(cmd, sizeof(cmd), "!GTX %u READ S/00000003/M00/00000.WAV %u 4096 %s",
                          unsigned(req++), unsigned(off), wav_etag.c_str());
            dev.now_ms += 20;
            auto d = run_cmd(eng, cmd, dev);
            assert(d.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Data));
            assert(d.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
            assert(d.hdr.arg0 == off && d.hdr.arg1 == 14500u);
            assembled.insert(assembled.end(), d.payload.begin(), d.payload.end());
            off += d.hdr.payload_len;
            saw_eof = (d.hdr.flags & gtx::kFlagEof) != 0u;
            assert(eng.ui_snapshot().state == gtx::BannerState::Copying);
        }
        assert(assembled == big_wav);

        /* Settle -> Copy complete toast -> Connected */
        eng.tick(dev.now_ms + gtx::kCopySettleMs, false, true, true);
        assert(eng.ui_snapshot().state == gtx::BannerState::Complete);
        eng.tick(dev.now_ms + gtx::kCopySettleMs + gtx::kToastDurationMs, false, true, true);
        assert(eng.ui_snapshot().state == gtx::BannerState::Connected);

        /* Resume from mid-file offset */
        char resume_cmd[128];
        std::snprintf(resume_cmd, sizeof(resume_cmd), "!GTX 110 READ S/00000003/M00/00000.WAV 5000 1000 %s",
                      wav_etag.c_str());
        auto dr = run_cmd(eng, resume_cmd, dev);
        assert(dr.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(dr.hdr.payload_len == 1000u && dr.hdr.arg0 == 5000u && dr.hdr.arg1 == 14500u);
        assert((dr.hdr.flags & gtx::kFlagEof) == 0u);
        assert(std::memcmp(dr.payload.data(), big_wav.data() + 5000, 1000) == 0);

        /* TOO_LARGE (> 4096) & BAD_RANGE (> size) & exact EOF read (offset == size) */
        auto tl = run_cmd(eng, "!GTX 111 READ S/00000003/M00/00000.WAV 0 4097", dev);
        assert(tl.hdr.status == static_cast<uint8_t>(gtx::Status::TooLarge));
        auto br = run_cmd(eng, "!GTX 112 READ S/00000003/M00/00000.WAV 14501 100", dev);
        assert(br.hdr.status == static_cast<uint8_t>(gtx::Status::BadRange));
        auto z = run_cmd(eng, "!GTX 113 READ S/00000003/M00/00000.WAV 14500 100", dev);
        assert(z.hdr.status == static_cast<uint8_t>(gtx::Status::Ok) && z.hdr.payload_len == 0u &&
               (z.hdr.flags & gtx::kFlagEof) != 0u);

        /* STALE after epoch bump */
        gtx::DeviceState bumped = dev;
        bumped.storage_epoch = 11;
        auto st_ep = run_cmd(eng, resume_cmd, bumped);
        assert(st_ep.hdr.status == static_cast<uint8_t>(gtx::Status::Stale));

        /* STALE after file modification (same epoch, changed size) */
        write_file_str(sd / "GT/00000003/M00/00000.WAV", std::string(14501, 'X'));
        auto st_mod = run_cmd(eng, resume_cmd, dev);
        assert(st_mod.hdr.status == static_cast<uint8_t>(gtx::Status::Stale));

        /* Missing file: NOT_FOUND without etag, STALE with etag */
        auto nf = run_cmd(eng, "!GTX 114 READ S/00000003/M00/00099.WAV 0 64", dev);
        assert(nf.hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));
        auto stl = run_cmd(eng, "!GTX 115 READ S/00000003/M00/00099.WAV 0 64 12345678", dev);
        assert(stl.hdr.status == static_cast<uint8_t>(gtx::Status::Stale));
    }

    /* 4i. CANCEL & On-device UI Cancel */
    {
        auto c0 = run_cmd(eng, "!GTX 200 READ S/00000003/M00/00000.WAV 0 512", dev);
        assert(c0.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(eng.transfer_state() == gtx::TransferState::Busy);

        auto cc = run_cmd(eng, "!GTX 201 CANCEL", dev);
        assert(cc.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        assert(eng.transfer_state() == gtx::TransferState::Idle);
        assert(eng.ui_snapshot().state == gtx::BannerState::Connected);

        /* Start copy, then tap UI Cancel */
        auto c1 = run_cmd(eng, "!GTX 202 READ S/00000003/M00/00000.WAV 0 512", dev);
        assert(c1.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        eng.request_ui_cancel(dev.now_ms + 10);
        auto st = run_cmd(eng, "!GTX 203 STATUS", dev);
        assert(st.text().find("transfer=canceled\n") != std::string::npos);

        auto c2 = run_cmd(eng, "!GTX 204 READ S/00000003/M00/00000.WAV 512 512", dev);
        assert(c2.hdr.status == static_cast<uint8_t>(gtx::Status::Canceled));

        auto ack = run_cmd(eng, "!GTX 205 CANCEL", dev);
        assert(ack.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        auto st2 = run_cmd(eng, "!GTX 206 STATUS", dev);
        assert(st2.text().find("transfer=idle\n") != std::string::npos);

        /* Subsequent READ works cleanly after cancel */
        auto c3 = run_cmd(eng, "!GTX 207 READ S/00000003/M00/00000.WAV 0 512", dev);
        assert(c3.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
    }

    /* 4j. Active Capture Priority (HELLO/STATUS/CANCEL/BYE allowed, data commands -> BUSY) */
    {
        /* Simulate hunt starting while copying -> aborts read & shows HuntActive */
        eng.tick(dev.now_ms + 50, true, true, true);
        assert(eng.ui_snapshot().state == gtx::BannerState::HuntActive);

        gtx::DeviceState cap = dev;
        cap.capture_active = true;
        cap.now_ms += 60;

        auto h = run_cmd(eng, "!GTX 300 HELLO", cap);
        assert(h.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert((h.hdr.flags & gtx::kFlagCaptureActive) != 0u);

        auto s = run_cmd(eng, "!GTX 301 STATUS", cap);
        assert(s.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(s.text().find("capture=1\n") != std::string::npos);

        auto b1 = run_cmd(eng, "!GTX 302 LIST", cap);
        assert(b1.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        auto b2 = run_cmd(eng, "!GTX 303 SESSION 00000003", cap);
        assert(b2.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        auto b3 = run_cmd(eng, "!GTX 304 FILES 00000003", cap);
        assert(b3.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        auto b4 = run_cmd(eng, "!GTX 305 ROOT", cap);
        assert(b4.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        auto b5 = run_cmd(eng, "!GTX 306 READ S/00000003/LOG.CSV 0 64", cap);
        assert(b5.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        assert(eng.ui_snapshot().state == gtx::BannerState::HuntActive);

        auto ca = run_cmd(eng, "!GTX 307 CANCEL", cap);
        assert(ca.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        auto bye = run_cmd(eng, "!GTX 308 BYE", cap);
        assert(bye.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        assert(!eng.session_connected());
        assert(eng.ui_snapshot().state == gtx::BannerState::Disconnected);

        /* Toast expires cleanly after 3 s */
        eng.tick(cap.now_ms + gtx::kToastDurationMs, false, true, true);
        assert(eng.ui_snapshot().state == gtx::BannerState::Hidden);
    }

    /* 4k. Idle Timeout (15 s) & USB Disconnect Reset */
    {
        dev.now_ms = 50000;
        auto h = run_cmd(eng, "!GTX HELLO", dev);
        assert(h.hdr.status == static_cast<uint8_t>(gtx::Status::Ok) && eng.session_connected());
        eng.tick(dev.now_ms + gtx::kIdleTimeoutMs - 1, false, true, true);
        assert(eng.session_connected());
        eng.tick(dev.now_ms + gtx::kIdleTimeoutMs, false, true, true);
        assert(!eng.session_connected());
        assert(eng.ui_snapshot().state == gtx::BannerState::Disconnected);

        /* Physical USB cable disconnect */
        dev.now_ms = 80000;
        run_cmd(eng, "!GTX HELLO", dev);
        assert(eng.session_connected());
        eng.tick(dev.now_ms + 100, false, true, false);
        assert(!eng.session_connected());
        assert(eng.ui_snapshot().state == gtx::BannerState::Disconnected);
    }

    /* 4l. Pagination for LIST (80 sessions) and FILES (90 media files) */
    {
        dev.now_ms = 100000;
        for (uint32_t sid = 10; sid < 90; ++sid) {
            char p[64];
            std::snprintf(p, sizeof(p), "GT/%08u/LOG.CSV", unsigned(sid));
            write_file_str(sd / p, make_gt_log(3, sid, "2026-12-15 10:00:00", 2, 1, true));
        }
        uint32_t cursor = 0;
        int pages = 0;
        size_t total_rows = 0;
        do {
            char cmd[64];
            std::snprintf(cmd, sizeof(cmd), "!GTX 400 LIST %u", unsigned(cursor));
            auto l = run_cmd(eng, cmd, dev);
            assert(l.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
            assert(l.hdr.payload_len <= gtx::kMaxPayload);
            auto lines = split_lines(l.text());
            total_rows += lines.size();
            ++pages;
            if (l.hdr.flags & gtx::kFlagMoreChunks) {
                assert(l.hdr.arg1 > cursor);
                cursor = l.hdr.arg1;
            } else {
                assert(l.hdr.arg1 == 0u);
                cursor = 0;
            }
        } while (cursor != 0u);
        assert(pages >= 2 && total_rows == 85u); /* 5 original + 80 added */

        /* 90 media files in session 00000010 across M00 and M01 -> paginated FILES */
        for (uint32_t i = 0; i < 45; ++i) {
            char p0[64], p1[64];
            std::snprintf(p0, sizeof(p0), "GT/00000010/M00/%05u.BMP", unsigned(i * 10));
            std::snprintf(p1, sizeof(p1), "GT/00000010/M01/%05u.WAV", unsigned(600 + i * 10));
            write_file_str(sd / p0, "bmp");
            write_file_str(sd / p1, "wav");
        }
        cursor = 0;
        pages = 0;
        size_t total_files = 0;
        do {
            char cmd[64];
            std::snprintf(cmd, sizeof(cmd), "!GTX 410 FILES 00000010 %u", unsigned(cursor));
            auto f = run_cmd(eng, cmd, dev);
            assert(f.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
            assert(f.hdr.payload_len <= gtx::kMaxPayload);
            auto lines = split_lines(f.text());
            total_files += lines.size();
            ++pages;
            if (f.hdr.flags & gtx::kFlagMoreChunks) {
                assert(f.hdr.arg1 > cursor);
                cursor = f.hdr.arg1;
            } else {
                assert(f.hdr.arg1 == 0u);
                cursor = 0;
            }
        } while (cursor != 0u);
        assert(pages >= 2 && total_files == 91u); /* LOG.CSV + 90 media */
    }

    fs::remove_all(sd);
}

/* ==========================================================================
 * Test 5: Bare-Metal Connection Indicator (Landscape + Portrait + Cancel)
 * ========================================================================== */
static void test_ui_usb_banner() {
    g_cancel_cb_calls = 0;
    g_del_confirm_cb_calls = 0;
    g_del_cancel_cb_calls = 0;
    ui_usb_banner_set_cancel_callback([]() { ++g_cancel_cb_calls; });
    ui_usb_banner_set_delete_callbacks([](uint32_t) { ++g_del_confirm_cb_calls; },
                                       [](uint32_t) { ++g_del_cancel_cb_calls; });

    const UiGhostPalette normal_pal = g_pal;
    const UiGhostPalette night_pal{
        BM_RGB565(0x0B, 0x02, 0x04), BM_RGB565(0x18, 0x04, 0x07), BM_RGB565(0x21, 0x06, 0x0A),
        BM_RGB565(0x36, 0x0B, 0x12), BM_RGB565(0x06, 0x01, 0x02), BM_RGB565(0x2D, 0x09, 0x0F),
        BM_RGB565(0x62, 0x15, 0x20), BM_RGB565(0xFF, 0xD4, 0xD8), BM_RGB565(0xC8, 0x64, 0x70),
        BM_RGB565(0x10, 0x02, 0x03), BM_RGB565(0xFF, 0x2E, 0x44), BM_RGB565(0xFF, 0x70, 0x24),
        BM_RGB565(0xFF, 0x9E, 0x18), BM_RGB565(0xFF, 0x48, 0x62)
    };

    const struct { int16_t w, h; bool main; } modes[] = {
        {1280, 720, true},
        {1280, 720, false},
        {720, 1280, true},
        {720, 1280, false},
    };
    const struct { gtx::BannerState st; const char* expected; bool cancel; } states[] = {
        {gtx::BannerState::Connected,    "Computer connected",             false},
        {gtx::BannerState::Copying,      "Copying findings",               true},
        {gtx::BannerState::Complete,     "Copy complete",                  false},
        {gtx::BannerState::Disconnected, "Computer disconnected",          false},
        {gtx::BannerState::HuntActive,   "Finish the hunt before copying", false},
        {gtx::BannerState::CheckCard,    "Check the memory card",          false},
    };

    for (const auto& m : modes) {
        g_fb_w = m.w;
        g_fb_h = m.h;
        g_pal  = normal_pal;
        const UiRect r = ui_usb_banner_rect(m.main);
        assert(r.y >= UI_TOPBAR_H);
        assert(r.x >= 0 && r.x + r.w <= m.w);
        assert(r.y + r.h <= m.h);
        if (m.h > m.w && !m.main) {
            /* Never overlap the portrait bottom dock */
            assert(r.y + r.h <= m.h - UI_PORTRAIT_DOCK_H);
        }

        const UiRect cancel = ui_usb_banner_cancel_rect(r);
        assert(cancel.h >= 48);
        assert(cancel.x >= r.x && cancel.x + cancel.w <= r.x + r.w);
        assert(cancel.y >= r.y && cancel.y + cancel.h <= r.y + r.h);

        for (const auto& s : states) {
            UiUsbBannerSnapshot snap{};
            snap.state                = s.st;
            snap.file_offset          = 2048;
            snap.file_size            = 4096;
            snap.session_bytes_copied = 8192;
            snap.files_completed      = 2;
            snap.can_cancel           = s.cancel;
            ui_usb_banner_set_state(snap);

            g_drawn_strings.clear();
            g_dirty_calls = 0;
            ui_usb_banner_draw(false, m.main);
            assert(g_dirty_calls == 1);
            assert(has_drawn(s.expected));
            if (s.st == gtx::BannerState::Connected) assert(has_drawn("Ready to copy"));
            if (s.cancel) assert(has_drawn("Cancel"));
            /* No technical error codes on child UI */
            assert(!has_drawn("BAD_REQ") && !has_drawn("NO_SD") && !has_drawn("0x0"));
        }

        /* Touch Cancel button while Copying */
        UiUsbBannerSnapshot copy_snap{};
        copy_snap.state      = gtx::BannerState::Copying;
        copy_snap.can_cancel = true;
        ui_usb_banner_set_state(copy_snap);

        tab5_touch_state_t t{};
        t.primary_just_pressed = true;
        t.primary_x = static_cast<int16_t>(cancel.x + cancel.w / 2);
        t.primary_y = static_cast<int16_t>(cancel.y + cancel.h / 2);
        const int before = g_cancel_cb_calls;
        assert(ui_usb_banner_touch(&t, m.main));
        assert(g_cancel_cb_calls == before + 1);

        /* Tap outside Cancel is not consumed */
        t.primary_x = static_cast<int16_t>(r.x + 10);
        assert(!ui_usb_banner_touch(&t, m.main));

        /* Test v2 local confirmation modal in BOTH Normal & Red Night-Watch palettes */
        for (int pal_idx = 0; pal_idx < 2; ++pal_idx) {
            g_pal = (pal_idx == 0) ? normal_pal : night_pal;

            const UiRect modal    = ui_usb_delete_modal_rect();
            const UiRect m_cancel = ui_usb_delete_cancel_rect(modal);
            const UiRect m_del    = ui_usb_delete_confirm_rect(modal);
            assert(modal.y >= UI_TOPBAR_H);
            assert(modal.x >= 0 && modal.x + modal.w <= m.w);
            assert(modal.y + modal.h <= m.h);
            assert(m_cancel.h >= 54 && m_del.h >= 54);
            assert(m_cancel.x + m_cancel.w < m_del.x); /* Separated buttons */

            UiUsbBannerSnapshot msnap{};
            msnap.state                     = gtx::BannerState::Connected;
            msnap.delete_modal.active       = true;
            msnap.delete_modal.committing   = false;
            msnap.delete_modal.hunt_id      = 1u;
            msnap.delete_modal.elapsed_s    = 75u;
            msnap.delete_modal.file_count   = 3u;
            msnap.delete_modal.remaining_ms = 22400u;
            msnap.delete_modal.total_ms     = 30000u;
            msnap.delete_modal.seq          = static_cast<uint32_t>(40u + pal_idx);
            ui_usb_banner_set_state(msnap);
            assert(ui_usb_banner_modal_active());

            g_drawn_strings.clear();
            g_dirty_calls = 0;
            ui_usb_banner_draw(false, m.main);
            assert(g_dirty_calls == 1);
            assert(has_drawn("Hunt #00000001"));
            assert(has_drawn("01:15"));
            assert(has_drawn("(75s)"));
            assert(has_drawn("3 files"));
            assert(has_drawn("Cancel"));
            assert(has_drawn("Delete finding"));
            assert(has_drawn("Auto-cancels in 23s"));
            assert(!has_drawn("BAD_REQ") && !has_drawn("STALE"));

            /* Taps outside modal are BLOCKED (consumed=true) without firing callbacks */
            tab5_touch_state_t mt{};
            mt.primary_just_pressed = true;
            mt.primary_x = 10;
            mt.primary_y = 10;
            const int cb_c0 = g_del_cancel_cb_calls;
            const int cb_d0 = g_del_confirm_cb_calls;
            assert(ui_usb_banner_touch(&mt, m.main));
            assert(g_del_cancel_cb_calls == cb_c0 && g_del_confirm_cb_calls == cb_d0);

            /* Tap Cancel button */
            mt.primary_x = static_cast<int16_t>(m_cancel.x + m_cancel.w / 2);
            mt.primary_y = static_cast<int16_t>(m_cancel.y + m_cancel.h / 2);
            assert(ui_usb_banner_touch(&mt, m.main));
            assert(g_del_cancel_cb_calls == cb_c0 + 1);
            assert(g_del_confirm_cb_calls == cb_d0);

            /* Tap Delete finding button: requires the drawn modal + all fingers lifted first */
            mt.primary_x = static_cast<int16_t>(m_del.x + m_del.w / 2);
            mt.primary_y = static_cast<int16_t>(m_del.y + m_del.h / 2);
            mt.count     = 1;
            const tab5_touch_state_t lifted{};
            assert(ui_usb_banner_touch(&lifted, m.main));
            assert(ui_usb_banner_modal_armed_seq() == msnap.delete_modal.seq);
            assert(ui_usb_banner_touch(&mt, m.main));
            assert(g_del_confirm_cb_calls == cb_d0 + 1);

            /* While committing, touches remain blocked and buttons do not re-fire */
            msnap.delete_modal.committing = true;
            ui_usb_banner_set_state(msnap);
            g_drawn_strings.clear();
            ui_usb_banner_draw(false, m.main);
            assert(has_drawn("Deleting finding..."));
            assert(ui_usb_banner_touch(&mt, m.main));
            assert(g_del_confirm_cb_calls == cb_d0 + 1);
        }
        g_pal = normal_pal;

        /* Closing modal & hiding banner requests a full redraw to clear underlying area */
        UiUsbBannerSnapshot hidden{};
        hidden.state = gtx::BannerState::Hidden;
        ui_usb_banner_set_state(hidden);
        assert(!ui_usb_banner_modal_active());
        const int redraws_before = g_full_redraw_calls;
        g_drawn_strings.clear();
        ui_usb_banner_draw(false, m.main);
        assert(g_drawn_strings.empty());
        assert(g_full_redraw_calls >= redraws_before + 1);
    }
}

/* ==========================================================================
 * Test 6: Protocol v2 Negotiation, Strict Validation, Preconditions & Reset
 * ========================================================================== */
static std::string file_crc_upper_hex(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    assert(in.good());
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    char hex[12];
    std::snprintf(hex, sizeof(hex), "%08X", unsigned(gtx::crc32(data.data(), data.size())));
    return hex;
}

static void test_v2_negotiation_and_validation() {
    const fs::path sd = fs::current_path() / "sim_sd_v2";
    fs::remove_all(sd);
    fs::create_directories(sd);

    gtx::Engine eng;
    bool mock_review_busy = false;
    gtx::DeleteBackend bk{};
    bk.ctx = &mock_review_busy;
    bk.review_delete_busy = [](void* c) { return *static_cast<bool*>(c); };
    eng.set_delete_backend(bk);

    gtx::DeviceState dev{};
    dev.sd_root       = sd.c_str();
    dev.fw_version    = "1.1.0";
    dev.device_id     = "TAB5-AABBCCDDEEFF";
    dev.sd_mounted    = true;
    dev.storage_epoch = 5;
    dev.now_ms        = 1000;

    /* Create disposable test hunts:
     *   00000001: complete GT3 log with findings at 0, 2, 4 (6 s)
     *   00000002: interrupted GT3 log (missing END\n)
     *   00000003: damaged GT3 log (corrupted row CRC)
     *   00000004: complete GT3 log with unrecovered LOG.BAK
     *   00000005: complete GT3 log with unrecovered LOG.TMP
     *   00000006: LOG.BAK only (missing LOG.CSV) */
    write_file_str(sd / "GT/00000001/LOG.CSV", make_gt_log(3, 1, "2026-12-15 10:00:00", 6, 3, true));
    write_file_str(sd / "GT/00000002/LOG.CSV", make_gt_log(3, 2, "2026-12-15 10:01:00", 6, 2, false));
    {
        std::string dmg = make_gt_log(3, 3, "2026-12-15 10:02:00", 4, 1, true);
        size_t pos = dmg.find("1,31,0,");
        assert(pos != std::string::npos);
        dmg[pos + 5] = '9'; /* breaks row CRC */
        write_file_str(sd / "GT/00000003/LOG.CSV", dmg);
    }
    write_file_str(sd / "GT/00000004/LOG.CSV", make_gt_log(3, 4, "2026-12-15 10:03:00", 6, 2, true));
    write_file_str(sd / "GT/00000004/LOG.BAK", "old backup\n");
    write_file_str(sd / "GT/00000005/LOG.CSV", make_gt_log(3, 5, "2026-12-15 10:04:00", 6, 2, true));
    write_file_str(sd / "GT/00000005/LOG.TMP", "staging\n");
    write_file_str(sd / "GT/00000006/LOG.BAK", make_gt_log(3, 6, "2026-12-15 10:05:00", 6, 2, true));

    const std::string crc1 = file_crc_upper_hex(sd / "GT/00000001/LOG.CSV");
    const std::string crc2 = file_crc_upper_hex(sd / "GT/00000002/LOG.CSV");
    const std::string crc3 = file_crc_upper_hex(sd / "GT/00000003/LOG.CSV");
    const std::string crc4 = file_crc_upper_hex(sd / "GT/00000004/LOG.CSV");
    const std::string crc5 = file_crc_upper_hex(sd / "GT/00000005/LOG.CSV");

    /* 1. v1 HELLO advertises DELETE_V2 and strictly refuses DEL_FINDING */
    auto h1 = run_cmd(eng, "!GTX 1 HELLO 1", dev);
    assert(h1.hdr.proto_ver == 1u && h1.hdr.arg0 == 1u && h1.hdr.arg1 == 4096u);
    assert(h1.text().find("caps=READONLY,RESUME,PAGINATE,CRC32,DELETE_V2\n") != std::string::npos);

    char cmd[160];
    std::snprintf(cmd, sizeof(cmd), "!GTX 50 DEL_FINDING 00000001 2 %s", crc1.c_str());
    auto ref1 = run_cmd(eng, cmd, dev);
    assert(ref1.hdr.proto_ver == 1u);
    assert(ref1.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Error));
    assert(ref1.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));
    assert(ref1.hdr.req_id == 50u);
    assert(ref1.text() == "BAD_REQ: DEL_FINDING requires protocol v2");

    /* Unsupported versions in v1 leave version unchanged */
    for (const char* bad_hello : {"!GTX 2 HELLO 0", "!GTX 3 HELLO 3", "!GTX 4 HELLO abc", "!GTX 5 HELLO -1"}) {
        auto u = run_cmd(eng, bad_hello, dev);
        assert(u.hdr.proto_ver == 1u && u.hdr.status == static_cast<uint8_t>(gtx::Status::UnsupportedVer));
        assert(eng.negotiated_proto_ver() == 1u);
    }

    /* 2. Negotiate v2 (explicit req_id and shorthand) */
    auto h2 = run_cmd(eng, "!GTX 10 HELLO 2", dev);
    assert(h2.hdr.proto_ver == 2u && h2.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Hello));
    assert(h2.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
    assert(h2.hdr.req_id == 10u && h2.hdr.arg0 == 2u && h2.hdr.arg1 == 4096u);
    assert(h2.text().find("proto=2\n") != std::string::npos);
    assert(h2.text().find("caps=RESUME,PAGINATE,CRC32,DELETE_V2\n") != std::string::npos);
    assert(h2.text().find("READONLY") == std::string::npos);
    assert(eng.negotiated_proto_ver() == 2u);

    /* Shorthand !GTX HELLO 2 -> req_id=0 */
    auto h2s = run_cmd(eng, "!GTX HELLO 2", dev);
    assert(h2s.hdr.proto_ver == 2u && h2s.hdr.req_id == 0u && h2s.hdr.arg0 == 2u);

    /* Unsupported versions in v2 keep version = 2 and reply with byte-4 = 2 */
    for (const char* bad_hello : {"!GTX 11 HELLO 0", "!GTX 12 HELLO 3", "!GTX 13 HELLO v2"}) {
        auto u = run_cmd(eng, bad_hello, dev);
        assert(u.hdr.proto_ver == 2u && u.hdr.status == static_cast<uint8_t>(gtx::Status::UnsupportedVer));
        assert(eng.negotiated_proto_ver() == 2u);
    }

    /* Subsequent v2 commands carry offset-4 byte = 2 */
    auto st2 = run_cmd(eng, "!GTX 14 STATUS", dev);
    assert(st2.hdr.proto_ver == 2u && st2.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
    auto ls2 = run_cmd(eng, "!GTX 15 LIST", dev);
    assert(ls2.hdr.proto_ver == 2u && ls2.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));

    /* 3. Strict argument validation rejections (all BAD_REQ with proto_ver = 2) */
    std::string lower_crc = crc1;
    for (char& ch : lower_crc) {
        if (ch >= 'A' && ch <= 'F') ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (lower_crc == crc1) lower_crc = "aabbccdd";

    const std::vector<std::string> bad_del_cmds = {
        "!GTX 20 DEL_FINDING",
        "!GTX 21 DEL_FINDING 00000001 2",
        "!GTX 22 DEL_FINDING 00000001 2 " + crc1 + " extra",
        "!GTX 23 DEL_FINDING 00000000 2 " + crc1,
        "!GTX 24 DEL_FINDING 0000001 2 " + crc1,
        "!GTX 25 DEL_FINDING 000000001 2 " + crc1,
        "!GTX 26 DEL_FINDING 4294967295 2 " + crc1,
        "!GTX 27 DEL_FINDING ../00000001 2 " + crc1,
        "!GTX 28 DEL_FINDING 00000001/LOG.CSV 2 " + crc1,
        "!GTX 29 DEL_FINDING 0000000* 2 " + crc1,
        "!GTX 30 DEL_FINDING 00000001 4294967295 " + crc1,  /* WholeSession rejected! */
        "!GTX 31 DEL_FINDING 00000001 28800 " + crc1,       /* >= kMaxSessionPartSec */
        "!GTX 32 DEL_FINDING 00000001 -1 " + crc1,
        "!GTX 33 DEL_FINDING 00000001 +2 " + crc1,
        "!GTX 34 DEL_FINDING 00000001 00002.WAV " + crc1,
        "!GTX 35 DEL_FINDING 00000001 * " + crc1,
        "!GTX 36 DEL_FINDING 00000001 2 " + lower_crc,      /* lowercase hex rejected! */
        "!GTX 37 DEL_FINDING 00000001 2 1234567",
        "!GTX 38 DEL_FINDING 00000001 2 123456789",
        "!GTX 39 DEL_FINDING 00000001 2 0x12345678",
        "!GTX 40 DEL_FINDING 00000001 2 ZZZZZZZZ",
    };
    for (const auto& c : bad_del_cmds) {
        auto res = run_cmd(eng, c.c_str(), dev);
        assert(res.hdr.proto_ver == 2u);
        assert(res.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));
    }

    /* 4. Preconditions: active capture BUSY, local Review delete BUSY, missing SD NO_SD */
    {
        gtx::DeviceState cap = dev;
        cap.capture_active = true;
        auto b = run_cmd(eng, cmd, cap);
        assert(b.hdr.proto_ver == 2u && b.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));

        mock_review_busy = true;
        auto rb = run_cmd(eng, cmd, dev);
        assert(rb.hdr.proto_ver == 2u && rb.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        mock_review_busy = false;

        gtx::DeviceState nosd = dev;
        nosd.sd_mounted = false;
        auto ns = run_cmd(eng, cmd, nosd);
        assert(ns.hdr.proto_ver == 2u && ns.hdr.status == static_cast<uint8_t>(gtx::Status::NoSd));
    }

    /* 5. Missing hunt / missing LOG.CSV -> NOT_FOUND; wrong CRC -> STALE */
    {
        auto nf1 = run_cmd(eng, "!GTX 60 DEL_FINDING 99999999 0 AABBCCDD", dev);
        assert(nf1.hdr.proto_ver == 2u && nf1.hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));

        auto nf2 = run_cmd(eng, "!GTX 61 DEL_FINDING 00000006 0 AABBCCDD", dev);
        assert(nf2.hdr.proto_ver == 2u && nf2.hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));

        std::string wrong_crc = (crc1 == "11223344") ? "55667788" : "11223344";
        std::snprintf(cmd, sizeof(cmd), "!GTX 62 DEL_FINDING 00000001 2 %s", wrong_crc.c_str());
        auto st = run_cmd(eng, cmd, dev);
        assert(st.hdr.proto_ver == 2u && st.hdr.status == static_cast<uint8_t>(gtx::Status::Stale));
        assert(st.hdr.arg0 == static_cast<uint32_t>(std::strtoul(wrong_crc.c_str(), nullptr, 16)));
        assert(st.hdr.arg1 == static_cast<uint32_t>(std::strtoul(crc1.c_str(), nullptr, 16)));
    }

    /* 6. Interrupted, damaged, LOG.BAK, LOG.TMP -> BAD_REQ; quiet/missing finding -> NOT_FOUND */
    {
        std::snprintf(cmd, sizeof(cmd), "!GTX 70 DEL_FINDING 00000002 0 %s", crc2.c_str());
        auto r = run_cmd(eng, cmd, dev);
        assert(r.hdr.proto_ver == 2u && r.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));

        std::snprintf(cmd, sizeof(cmd), "!GTX 71 DEL_FINDING 00000003 0 %s", crc3.c_str());
        r = run_cmd(eng, cmd, dev);
        assert(r.hdr.proto_ver == 2u && r.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));

        std::snprintf(cmd, sizeof(cmd), "!GTX 72 DEL_FINDING 00000004 0 %s", crc4.c_str());
        r = run_cmd(eng, cmd, dev);
        assert(r.hdr.proto_ver == 2u && r.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));

        std::snprintf(cmd, sizeof(cmd), "!GTX 73 DEL_FINDING 00000005 0 %s", crc5.c_str());
        r = run_cmd(eng, cmd, dev);
        assert(r.hdr.proto_ver == 2u && r.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));

        /* Quiet second (elapsed_s = 1 has sources == 0) & out-of-range (elapsed_s = 50) -> NOT_FOUND */
        std::snprintf(cmd, sizeof(cmd), "!GTX 74 DEL_FINDING 00000001 1 %s", crc1.c_str());
        r = run_cmd(eng, cmd, dev);
        assert(r.hdr.proto_ver == 2u && r.hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));

        std::snprintf(cmd, sizeof(cmd), "!GTX 75 DEL_FINDING 00000001 50 %s", crc1.c_str());
        r = run_cmd(eng, cmd, dev);
        assert(r.hdr.proto_ver == 2u && r.hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));
    }

    /* 7. Version reset back to 1 on BYE, HELLO 1, 15s idle timeout, and USB disconnect */
    {
        /* Reset via BYE */
        auto bye = run_cmd(eng, "!GTX 80 BYE", dev);
        assert(bye.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        assert(bye.hdr.proto_ver == 1u);
        assert(eng.negotiated_proto_ver() == 1u);
        std::snprintf(cmd, sizeof(cmd), "!GTX 81 DEL_FINDING 00000001 2 %s", crc1.c_str());
        auto refused = run_cmd(eng, cmd, dev);
        assert(refused.hdr.proto_ver == 1u && refused.hdr.status == static_cast<uint8_t>(gtx::Status::BadReq));

        /* Reset via HELLO 1 */
        assert(run_cmd(eng, "!GTX 82 HELLO 2", dev).hdr.proto_ver == 2u);
        auto back1 = run_cmd(eng, "!GTX 83 HELLO 1", dev);
        assert(back1.hdr.proto_ver == 1u && eng.negotiated_proto_ver() == 1u);

        /* Reset via 15s idle timeout */
        dev.now_ms = 20000;
        assert(run_cmd(eng, "!GTX 84 HELLO 2", dev).hdr.proto_ver == 2u);
        gtx::DeviceState tdev = dev;
        tdev.now_ms = 20000 + gtx::kIdleTimeoutMs;
        eng.tick(tdev, true);
        assert(!eng.session_connected() && eng.negotiated_proto_ver() == 1u);

        /* Reset via USB disconnect */
        dev.now_ms = 50000;
        assert(run_cmd(eng, "!GTX 85 HELLO 2", dev).hdr.proto_ver == 2u);
        tdev = dev;
        tdev.now_ms = 50100;
        eng.tick(tdev, false);
        assert(!eng.session_connected() && eng.negotiated_proto_ver() == 1u);
    }

    fs::remove_all(sd);
}

/* ==========================================================================
 * Test 7: Async Workflow, Cancel/Timeout/Abort Paths & Real End-to-End Delete
 *         (wired to REAL hal_capture.cpp via gtx_capture_bridge!)
 * ========================================================================== */
static void test_v2_async_and_real_e2e_delete() {
    /* Capture bridge writes to ./GT/ relative to current working directory (isolated temp card dir). */
    const fs::path card_root = fs::current_path();
    fs::remove_all(card_root / "GT");
    test_capture_bridge::init();

    const uint32_t hunt1 = test_capture_bridge::record_real_hunt_two_findings();
    assert(hunt1 == 1u);
    assert(test_capture_bridge::finding_count() == 2);
    /* Star BOTH findings (at 4s and 12s) so we can verify star at 4s is removed and star at 12s stays! */
    assert(test_capture_bridge::set_starred(4u, true));
    assert(test_capture_bridge::set_starred(12u, true));
    assert(test_capture_bridge::is_starred(4u) && test_capture_bridge::is_starred(12u));

    /* Add a second hunt (00000002) and root evidence files to confirm they remain untouched. */
    const uint32_t hunt2 = test_capture_bridge::record_real_hunt_simple();
    assert(hunt2 == 2u);
    write_file_str(card_root / "EVP_20261215_120000.WAV", "ROOT_EVP_DATA");
    write_file_str(card_root / "EVID_120000_01.BMP", "ROOT_EVID_DATA");

    const fs::path log1_path = card_root / "GT/00000001/LOG.CSV";
    const fs::path log2_path = card_root / "GT/00000002/LOG.CSV";
    const std::string log2_before = [&]() {
        std::ifstream in(log2_path, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }();
    const std::string crc1 = file_crc_upper_hex(log1_path);

    struct AsyncSink {
        std::vector<Decoded> frames;
        int committed_calls = 0;
        int external_change_calls = 0;
        uint32_t last_committed_hunt = 0;
        bool review_busy = false;
    } sink{};

    gtx::DeleteBackend bk{};
    bk.ctx = &sink;
    bk.review_delete_busy = [](void* c) { return static_cast<AsyncSink*>(c)->review_busy; };
    bk.card_loading       = [](void*) { return test_capture_bridge::card_loading(); };
    bk.selected_session   = [](void*) { return test_capture_bridge::selected_session(); };
    bk.selected_log_crc   = [](void*, uint32_t id, uint32_t& crc, bool& comp) {
        return test_capture_bridge::selected_log_crc(id, crc, comp);
    };
    bk.last_card_error    = [](void*, char* out, size_t cap) {
        return test_capture_bridge::last_card_error(out, cap);
    };
    bk.open_session       = [](void*, uint32_t id) { return test_capture_bridge::open_session(id); };
    bk.preview_delete     = [](void*, uint32_t id, uint32_t at) { return test_capture_bridge::preview_delete(id, at); };
    bk.get_delete_preview = [](void*, uint32_t& id, uint32_t& at, uint32_t& files, uint32_t& findings) {
        return test_capture_bridge::get_delete_preview(id, at, files, findings);
    };
    bk.confirm_delete     = [](void*, uint32_t id, uint32_t at) { return test_capture_bridge::confirm_delete(id, at); };
    bk.cancel_delete      = [](void*) { test_capture_bridge::cancel_delete(); };
    bk.on_committed       = [](void* c, uint32_t hid) {
        /* processDelete() owns the single storage_epoch bump for a commit. */
        auto* s = static_cast<AsyncSink*>(c);
        s->committed_calls++;
        s->last_committed_hunt = hid;
    };
    bk.on_external_change = [](void* c, uint32_t) {
        static_cast<AsyncSink*>(c)->external_change_calls++;
    };
    bk.emit_frame         = [](void* c, const uint8_t* buf, size_t len) {
        Decoded d{};
        const uint8_t* p = nullptr;
        assert(gtx::decode_frame(buf, len, d.hdr, p));
        d.payload.assign(p, p + d.hdr.payload_len);
        static_cast<AsyncSink*>(c)->frames.push_back(std::move(d));
    };
    bk.is_temporary_review = [](void*) { return test_capture_bridge::is_temporary_review(); };
    bk.probe_card          = [](void*, bool& m, uint64_t& sig) { return test_capture_bridge::probe_card(m, sig); };
    bk.last_delete_outcome = [](void*) {
        return static_cast<gtx::DeleteOutcome>(test_capture_bridge::last_delete_outcome());
    };

    gtx::Engine eng;
    eng.set_delete_backend(bk);

    auto make_dev = [&](uint32_t now_ms, bool cap = false) {
        gtx::DeviceState d{};
        d.sd_root        = card_root.c_str();
        d.fw_version     = "1.1.0";
        d.device_id      = "TAB5-AABBCCDDEEFF";
        d.capture_active = cap;
        d.sd_mounted     = test_capture_bridge::is_sd_mounted();
        d.storage_epoch  = test_capture_bridge::storage_epoch();
        d.now_ms         = now_ms;
        return d;
    };

    auto start_pending_delete = [&](uint32_t req_id, uint32_t now_ms) {
        sink.frames.clear();
        auto dev = make_dev(now_ms);
        assert(run_cmd(eng, "!GTX 1 HELLO 2", dev).hdr.proto_ver == 2u);
        /* Open a cached read handle on hunt 1 first so DEL_FINDING must close it cleanly. */
        auto r0 = run_cmd(eng, "!GTX 2 READ S/00000001/LOG.CSV 0 64", dev);
        assert(r0.hdr.proto_ver == 2u && r0.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));

        char cmd[128];
        std::snprintf(cmd, sizeof(cmd), "!GTX %u DEL_FINDING 00000001 4 %s", unsigned(req_id), crc1.c_str());
        uint8_t frame[gtx::kMaxFrameSize];
        const size_t n = eng.handle_line(cmd, false, dev, frame, sizeof(frame));
        assert(n == 0u); /* NEVER an intermediate ACK! */
        assert(sink.frames.empty());
        assert(eng.delete_pending());

        /* Pump worker through LoadingSession -> Previewing -> AwaitingConfirm */
        for (int i = 0; i < 6 && eng.delete_phase() != gtx::DeletePhase::AwaitingConfirm; ++i) {
            test_capture_bridge::pump_worker();
            eng.tick(make_dev(now_ms + static_cast<uint32_t>(i * 20)), true);
        }
        assert(eng.delete_phase() == gtx::DeletePhase::AwaitingConfirm);
        assert(sink.frames.empty());
        const auto modal = eng.ui_snapshot().delete_modal;
        assert(modal.active && !modal.committing);
        assert(modal.hunt_id == 1u && modal.elapsed_s == 4u && modal.file_count == 4u);
    };

    /* 7a. Idle timeout SUSPENDED during 30s wait + concurrent commands -> BUSY without canceling + local Cancel */
    {
        start_pending_delete(500u, 1000u);
        /* Advance 20 seconds (> 15s idle timeout, < 30s confirm timeout) -> stays connected & awaiting! */
        eng.tick(make_dev(21000u), true);
        assert(eng.session_connected() && eng.negotiated_proto_ver() == 2u);
        assert(eng.delete_phase() == gtx::DeletePhase::AwaitingConfirm);
        assert(eng.ui_snapshot().delete_modal.remaining_ms <= 11000u);

        /* STATUS still works cleanly */
        auto st = run_cmd(eng, "!GTX 501 STATUS", make_dev(21100u));
        assert(st.hdr.proto_ver == 2u && st.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(st.text().find("transfer=busy\n") != std::string::npos);

        /* Repeated DEL_FINDING and data commands immediately reply BUSY without canceling */
        const char* busy_cmds[] = {
            "!GTX 502 LIST",
            "!GTX 503 SESSION 00000001",
            "!GTX 504 FILES 00000001",
            "!GTX 505 ROOT",
            "!GTX 506 READ S/00000001/LOG.CSV 0 32",
        };
        for (const char* bc : busy_cmds) {
            auto b = run_cmd(eng, bc, make_dev(21200u));
            assert(b.hdr.proto_ver == 2u && b.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        }
        char dup_del[128];
        std::snprintf(dup_del, sizeof(dup_del), "!GTX 507 DEL_FINDING 00000001 12 %s", crc1.c_str());
        auto dup = run_cmd(eng, dup_del, make_dev(21250u));
        assert(dup.hdr.proto_ver == 2u && dup.hdr.req_id == 507u &&
               dup.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        assert(eng.delete_phase() == gtx::DeletePhase::AwaitingConfirm);
        assert(sink.frames.empty());

        /* Local tap on Cancel -> CANCELED for original req_id=500 */
        eng.request_ui_delete_cancel(eng.ui_snapshot().delete_modal.seq, 21300u);
        eng.tick(make_dev(21300u), true);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(!eng.ui_snapshot().delete_modal.active);
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 500u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Canceled));
    }

    /* 7b. USB CANCEL while awaiting confirmation -> CANCELED(orig), then ACK(cancel) */
    {
        start_pending_delete(510u, 30000u);
        auto ack = run_cmd(eng, "!GTX 511 CANCEL", make_dev(31000u));
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 510u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Canceled));
        assert(ack.hdr.proto_ver == 2u && ack.hdr.req_id == 511u &&
               ack.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        assert(eng.delete_phase() == gtx::DeletePhase::Idle && eng.negotiated_proto_ver() == 2u);
    }

    /* 7c. 30-second confirmation timeout -> CANCELED(orig) */
    {
        start_pending_delete(520u, 40000u);
        eng.tick(make_dev(40000u + gtx::kDeleteConfirmTimeoutMs + 100u), true);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 520u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Canceled));
    }

    /* 7d. BYE while awaiting confirmation -> CANCELED(orig, v2), reset to v1, then BYE ACK(v1) */
    {
        start_pending_delete(530u, 80000u);
        auto bye = run_cmd(eng, "!GTX 531 BYE", make_dev(81000u));
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 530u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Canceled));
        assert(bye.hdr.proto_ver == 1u && bye.hdr.req_id == 531u &&
               bye.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        assert(eng.negotiated_proto_ver() == 1u && !eng.session_connected());
    }

    /* 7e. HELLO 1 while awaiting confirmation -> CANCELED(orig, v2), reset to v1, then HELLO 1(v1) */
    {
        start_pending_delete(540u, 90000u);
        auto h1 = run_cmd(eng, "!GTX 541 HELLO 1", make_dev(91000u));
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 540u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Canceled));
        assert(h1.hdr.proto_ver == 1u && h1.hdr.req_id == 541u &&
               h1.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Hello));
        assert(eng.negotiated_proto_ver() == 1u);
    }

    /* 7f. USB disconnect while awaiting confirmation -> cancels & resets to v1 */
    {
        start_pending_delete(550u, 100000u);
        eng.tick(make_dev(101000u), false);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(!eng.ui_snapshot().delete_modal.active);
        assert(!eng.session_connected() && eng.negotiated_proto_ver() == 1u);
    }

    /* 7g. Capture starts while awaiting confirmation -> BUSY(orig) */
    {
        start_pending_delete(560u, 110000u);
        eng.tick(make_dev(111000u, true), true);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 560u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
    }

    /* 7h. SD card removed while awaiting confirmation -> NO_SD(orig) */
    {
        start_pending_delete(570u, 120000u);
        test_capture_bridge::set_sd_mounted(false);
        eng.tick(make_dev(121000u), true);
        test_capture_bridge::set_sd_mounted(true);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 570u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::NoSd));
    }

    /* 7i. Storage epoch changed (card swapped) while awaiting confirmation -> STALE(orig) */
    {
        start_pending_delete(580u, 130000u);
        test_capture_bridge::bump_epoch();
        eng.tick(make_dev(131000u), true);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u && sink.frames[0].hdr.req_id == 580u &&
               sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Stale));
    }

    /* 7j. END-TO-END REAL SUCCESSFUL SINGLE-FINDING DELETION on disposable hunt 00000001 @ 4s */
    {
        const uint32_t epoch_before = test_capture_bridge::storage_epoch();
        const int commits_before    = sink.committed_calls;
        start_pending_delete(900u, 150000u);

        /* User deliberately taps "Delete finding" on the Tab5 modal */
        eng.request_ui_delete_confirm(eng.ui_snapshot().delete_modal.seq, 152000u);
        eng.tick(make_dev(152000u), true);
        assert(eng.delete_phase() == gtx::DeletePhase::Committing);
        assert(eng.ui_snapshot().delete_modal.active && eng.ui_snapshot().delete_modal.committing);
        assert(sink.frames.empty()); /* Still ZERO intermediate frames! */

        /* Real hal_capture.cpp worker commits the deletion atomically on disk */
        test_capture_bridge::pump_worker();
        eng.tick(make_dev(152200u), true);

        /* Exactly ONE single final reply: empty v2 ACK for req_id=900 */
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(!eng.ui_snapshot().delete_modal.active);
        assert(sink.frames.size() == 1u);
        assert(sink.frames[0].hdr.proto_ver == 2u);
        assert(sink.frames[0].hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        assert(sink.frames[0].hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(sink.frames[0].hdr.req_id == 900u);
        assert(sink.frames[0].hdr.payload_len == 0u);
        assert(sink.frames[0].hdr.arg0 == 0u && sink.frames[0].hdr.arg1 == 0u);
        assert(sink.committed_calls == commits_before + 1 && sink.last_committed_hunt == 1u);
        /* A starred single-finding deletion bumps storage_epoch exactly ONCE. */
        assert(test_capture_bridge::storage_epoch() == epoch_before + 1u);
        assert(test_capture_bridge::last_delete_outcome() == static_cast<uint8_t>(gtx::DeleteOutcome::Ok));

        /* Verify ALL remaining LOG.CSV rows & preserved finding at 12s & cleared finding at 4s */
        assert(test_capture_bridge::finding_count() == 1);
        uint16_t avail = 0, src = 0;
        bool tr = false, ph = false, au = false;
        assert(test_capture_bridge::reading_info(4u, avail, src, tr, ph, au));
        assert(avail != 0u && src == 0u && !tr && !ph && !au);
        assert(test_capture_bridge::reading_info(12u, avail, src, tr, ph, au));
        assert(avail != 0u && src != 0u && tr && ph && au);
        /* Verify all 16 elapsed seconds (0..15) remain in LOG.CSV */
        for (uint32_t s = 0; s < 16u; ++s) {
            assert(test_capture_bridge::reading_info(s, avail, src, tr, ph, au));
        }

        /* Verify stars: deleted finding 4 unstarred, other finding 12 still starred */
        assert(!test_capture_bridge::is_starred(4u));
        assert(test_capture_bridge::is_starred(12u));
        {
            std::ifstream stf(card_root / "GT/00000001/STARS.TXT");
            std::string stars_txt((std::istreambuf_iterator<char>(stf)), std::istreambuf_iterator<char>());
            assert(stars_txt == "12\n");
        }

        /* Verify media: deleted finding 4 media removed, other finding 12 media preserved */
        for (const char* ext : {"GRD", "RGB", "BMP", "WAV"}) {
            char p4[64], p12[64];
            std::snprintf(p4, sizeof(p4), "GT/00000001/M00/00004.%s", ext);
            std::snprintf(p12, sizeof(p12), "GT/00000001/M00/00012.%s", ext);
            assert(!fs::exists(card_root / p4));
            assert(fs::exists(card_root / p12));
        }
        assert(!fs::exists(card_root / "GT/00000001/LOG.TMP"));
        assert(!fs::exists(card_root / "GT/00000001/LOG.BAK"));

        /* Verify other hunt 00000002 & root files untouched */
        {
            std::ifstream in2(log2_path, std::ios::binary);
            std::string log2_after((std::istreambuf_iterator<char>(in2)), std::istreambuf_iterator<char>());
            assert(log2_after == log2_before);
        }
        assert(fs::exists(card_root / "EVP_20261215_120000.WAV"));
        assert(fs::exists(card_root / "EVID_120000_01.BMP"));

        /* Verify refreshed SESSION metadata via !GTX v2 */
        auto sess = run_cmd(eng, "!GTX 901 SESSION 00000001", make_dev(152500u));
        assert(sess.hdr.proto_ver == 2u && sess.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(sess.text().find("findings=1\n") != std::string::npos);
        assert(sess.text().find("starred=1\n") != std::string::npos);
        assert(sess.text().find("status=complete\n") != std::string::npos);

        /* Re-issuing DEL_FINDING with old CRC -> STALE; with new CRC for 4s -> NOT_FOUND */
        char retry_cmd[128];
        std::snprintf(retry_cmd, sizeof(retry_cmd), "!GTX 902 DEL_FINDING 00000001 4 %s", crc1.c_str());
        assert(run_cmd(eng, retry_cmd, make_dev(152600u)).hdr.status == static_cast<uint8_t>(gtx::Status::Stale));

        const std::string new_crc1 = file_crc_upper_hex(log1_path);
        assert(new_crc1 != crc1);
        std::snprintf(retry_cmd, sizeof(retry_cmd), "!GTX 903 DEL_FINDING 00000001 4 %s", new_crc1.c_str());
        assert(run_cmd(eng, retry_cmd, make_dev(152700u)).hdr.status == static_cast<uint8_t>(gtx::Status::NotFound));
    }

    fs::remove_all(card_root / "GT");
    fs::remove(card_root / "EVP_20261215_120000.WAV");
    fs::remove(card_root / "EVID_120000_01.BMP");
}

/* ==========================================================================
 * Test 8: v2 delete hardening regressions
 * ========================================================================== */
using TreeSnap = std::map<std::string, std::string>;

static std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    assert(in.is_open());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/* Every directory and file (with exact bytes) below root: proves a card was not changed. */
static TreeSnap snap_tree(const fs::path& root) {
    TreeSnap out;
    if (!fs::exists(root)) return out;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        const std::string rel = fs::relative(e.path(), root).generic_string();
        if (e.is_directory()) {
            out[rel + "/"] = "";
        } else {
            out[rel] = read_all(e.path());
        }
    }
    return out;
}

static fs::path hunt_dir(const fs::path& root, uint32_t hunt) {
    char rel[24];
    std::snprintf(rel, sizeof(rel), "GT/%08u", unsigned(hunt));
    return root / rel;
}

static fs::path media_path(const fs::path& root, uint32_t hunt, uint32_t at, const char* ext) {
    char rel[48];
    std::snprintf(rel, sizeof(rel), "M%02u/%05u.%s", unsigned(at / 600u), unsigned(at), ext);
    return hunt_dir(root, hunt) / rel;
}

struct V2Harness {
    struct Sink {
        std::vector<Decoded> frames;
        int open_calls      = 0;
        int committed_calls = 0;
    };
    Sink        sink{};
    gtx::Engine eng;
    fs::path    root;
    std::string root_str;

    explicit V2Harness(const fs::path& r) : root(r), root_str(r.string()) {
        gtx::DeleteBackend bk{};
        bk.ctx                 = &sink;
        bk.review_delete_busy  = [](void*) { return false; };
        bk.is_temporary_review = [](void*) { return test_capture_bridge::is_temporary_review(); };
        bk.probe_card          = [](void*, bool& m, uint64_t& sig) { return test_capture_bridge::probe_card(m, sig); };
        bk.last_delete_outcome = [](void*) {
            return static_cast<gtx::DeleteOutcome>(test_capture_bridge::last_delete_outcome());
        };
        bk.card_loading       = [](void*) { return test_capture_bridge::card_loading(); };
        bk.selected_session   = [](void*) { return test_capture_bridge::selected_session(); };
        bk.selected_log_crc   = [](void*, uint32_t id, uint32_t& crc, bool& comp) {
            return test_capture_bridge::selected_log_crc(id, crc, comp);
        };
        bk.last_card_error    = [](void*, char* out, size_t cap) { return test_capture_bridge::last_card_error(out, cap); };
        bk.open_session       = [](void* c, uint32_t id) {
            static_cast<Sink*>(c)->open_calls++;
            return test_capture_bridge::open_session(id);
        };
        bk.preview_delete     = [](void*, uint32_t id, uint32_t at) { return test_capture_bridge::preview_delete(id, at); };
        bk.get_delete_preview = [](void*, uint32_t& id, uint32_t& at, uint32_t& files, uint32_t& findings) {
            return test_capture_bridge::get_delete_preview(id, at, files, findings);
        };
        bk.confirm_delete     = [](void*, uint32_t id, uint32_t at) { return test_capture_bridge::confirm_delete(id, at); };
        bk.cancel_delete      = [](void*) { test_capture_bridge::cancel_delete(); };
        bk.on_committed       = [](void* c, uint32_t) { static_cast<Sink*>(c)->committed_calls++; };
        bk.on_external_change = [](void*, uint32_t) {};
        bk.emit_frame         = [](void* c, const uint8_t* buf, size_t len) {
            Decoded d{};
            const uint8_t* p = nullptr;
            assert(gtx::decode_frame(buf, len, d.hdr, p));
            d.payload.assign(p, p + d.hdr.payload_len);
            static_cast<Sink*>(c)->frames.push_back(std::move(d));
        };
        eng.set_delete_backend(bk);
    }

    gtx::DeviceState dev(uint32_t now_ms, bool cap = false) const {
        gtx::DeviceState d{};
        d.sd_root        = root_str.c_str();
        d.fw_version     = "1.1.0";
        d.device_id      = "TAB5-AABBCCDDEEFF";
        d.capture_active = cap;
        d.sd_mounted     = test_capture_bridge::is_sd_mounted();
        d.storage_epoch  = test_capture_bridge::storage_epoch();
        d.now_ms         = now_ms;
        return d;
    }

    std::string crc_of(uint32_t hunt) const { return file_crc_upper_hex(hunt_dir(root, hunt) / "LOG.CSV"); }

    /* HELLO 2 (+ optional partial or complete READ of LOG.CSV), then DEL_FINDING pumped into
     * AwaitingConfirm. read_mode: 0 = none, 1 = partial READ, 2 = complete READ (EOF). */
    void start(uint32_t req_id, uint32_t hunt, uint32_t at, uint32_t now_ms, int read_mode = 1) {
        sink.frames.clear();
        const auto d = dev(now_ms);
        assert(run_cmd(eng, "!GTX 1 HELLO 2", d).hdr.proto_ver == 2u);
        char cmd[128];
        if (read_mode != 0) {
            const uint64_t size = fs::file_size(hunt_dir(root, hunt) / "LOG.CSV");
            assert(size > 64u);
            const uint64_t limit = read_mode == 2 ? size : 64u;
            for (uint64_t offset = 0; offset < limit; ) {
                const unsigned chunk = unsigned(std::min<uint64_t>(limit - offset, gtx::kMaxPayload));
                std::snprintf(cmd, sizeof(cmd), "!GTX 2 READ S/%08u/LOG.CSV %u %u", unsigned(hunt),
                              unsigned(offset), chunk);
                const auto r = run_cmd(eng, cmd, d);
                assert(r.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
                assert(r.hdr.payload_len == chunk);
                offset += chunk;
                assert(((r.hdr.flags & gtx::kFlagEof) != 0) == (offset == size));
            }
            assert(eng.ui_snapshot().state == gtx::BannerState::Copying);
            assert(eng.transfer_state() == gtx::TransferState::Busy);
        }
        std::snprintf(cmd, sizeof(cmd), "!GTX %u DEL_FINDING %08u %u %s", unsigned(req_id), unsigned(hunt),
                      unsigned(at), crc_of(hunt).c_str());
        uint8_t frame[gtx::kMaxFrameSize];
        assert(eng.handle_line(cmd, false, d, frame, sizeof(frame)) == 0u);
        assert(eng.delete_pending() && sink.frames.empty());
        for (int i = 0; i < 6 && eng.delete_phase() != gtx::DeletePhase::AwaitingConfirm; ++i) {
            test_capture_bridge::pump_worker();
            eng.tick(dev(now_ms + static_cast<uint32_t>(i * 20)), true);
        }
        assert(eng.delete_phase() == gtx::DeletePhase::AwaitingConfirm);
        assert(sink.frames.empty());
        const auto modal = eng.ui_snapshot().delete_modal;
        assert(modal.active && !modal.committing && modal.seq != 0u && modal.seq == eng.delete_modal_seq());
        assert(modal.hunt_id == hunt && modal.elapsed_s == at);
        /* The banner left Copying: no settle timer may flip transfer back to idle. */
        assert(eng.ui_snapshot().state == gtx::BannerState::Connected);
    }

    void confirm(uint32_t now_ms) {
        eng.request_ui_delete_confirm(eng.ui_snapshot().delete_modal.seq, now_ms);
        eng.tick(dev(now_ms), true);
    }

    const Decoded& only_frame(uint32_t req_id, gtx::Status st) const {
        assert(sink.frames.size() == 1u);
        const Decoded& f = sink.frames[0];
        assert(f.hdr.proto_ver == 2u && f.hdr.req_id == req_id);
        assert(f.hdr.status == static_cast<uint8_t>(st));
        assert(f.hdr.msg_type == static_cast<uint8_t>(st == gtx::Status::Ok ? gtx::MsgType::Ack : gtx::MsgType::Error));
        return f;
    }

    std::string status_text(uint32_t now_ms) {
        auto st = run_cmd(eng, "!GTX 77 STATUS", dev(now_ms));
        assert(st.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        return st.text();
    }
};

/* 8a. UI: "Delete finding" needs a fresh tap after THIS modal rendered (Landscape + Portrait). */
static uint32_t g_last_confirm_seq = 0;
static uint32_t g_last_cancel_seq  = 0;

static tab5_touch_state_t make_touch(const UiRect& r, uint8_t count, bool just_pressed) {
    tab5_touch_state_t t{};
    t.count                = count;
    t.primary_down         = true;
    t.primary_just_pressed = just_pressed;
    t.primary_x            = static_cast<int16_t>(r.x + r.w / 2);
    t.primary_y            = static_cast<int16_t>(r.y + r.h / 2);
    for (uint8_t i = 0; i < count && i < TAB5_MAX_TOUCH_POINTS; ++i) {
        t.points[i].valid        = true;
        t.points[i].pressed      = true;
        t.points[i].just_pressed = just_pressed && (static_cast<unsigned>(i) + 1u == static_cast<unsigned>(count));
        t.points[i].x            = t.primary_x;
        t.points[i].y            = t.primary_y;
    }
    return t;
}

static void test_v2_modal_fresh_tap_ui() {
    g_del_confirm_cb_calls = 0;
    g_del_cancel_cb_calls  = 0;
    ui_usb_banner_set_delete_callbacks(
        [](uint32_t s) { ++g_del_confirm_cb_calls; g_last_confirm_seq = s; },
        [](uint32_t s) { ++g_del_cancel_cb_calls; g_last_cancel_seq = s; });

    const struct { int16_t w, h; bool main; } modes[] = {{1280, 720, true}, {720, 1280, false}};
    uint32_t seq = 1000u;
    for (const auto& m : modes) {
        g_fb_w = m.w;
        g_fb_h = m.h;
        const UiRect modal = ui_usb_delete_modal_rect();
        const UiRect del   = ui_usb_delete_confirm_rect(modal);
        const UiRect can   = ui_usb_delete_cancel_rect(modal);
        const tab5_touch_state_t lifted{};
        auto publish = [](uint32_t s) {
            UiUsbBannerSnapshot snap{};
            snap.state                     = gtx::BannerState::Connected;
            snap.delete_modal.active       = true;
            snap.delete_modal.seq          = s;
            snap.delete_modal.hunt_id      = 1u;
            snap.delete_modal.elapsed_s    = 4u;
            snap.delete_modal.file_count   = 4u;
            snap.delete_modal.remaining_ms = 30000u;
            ui_usb_banner_set_state(snap);
        };
        const int c0 = g_del_confirm_cb_calls;

        /* 1. Press on Delete in the frame the modal first appears (touch runs BEFORE draw). */
        const uint32_t s1 = ++seq;
        publish(s1);
        auto press = make_touch(del, 1, true);
        assert(ui_usb_banner_touch(&press, m.main));
        assert(g_del_confirm_cb_calls == c0);
        ui_usb_banner_draw(false, m.main);
        assert(ui_usb_banner_modal_drawn_seq() == s1 && ui_usb_banner_modal_armed_seq() != s1);

        /* 2. That finger stays held across several drawn frames: never arms, never confirms. */
        auto held = make_touch(del, 1, false);
        for (int i = 0; i < 5; ++i) {
            assert(ui_usb_banner_touch(&held, m.main));
            ui_usb_banner_draw(false, m.main);
        }
        assert(ui_usb_banner_modal_armed_seq() != s1 && g_del_confirm_cb_calls == c0);

        /* 3. A 2nd finger lands on Delete while the 1st is still down: rejected (before AND after arming). */
        auto second = make_touch(del, 2, true);
        assert(ui_usb_banner_touch(&second, m.main));
        assert(g_del_confirm_cb_calls == c0);
        assert(ui_usb_banner_touch(&lifted, m.main));
        assert(ui_usb_banner_modal_armed_seq() == s1);
        assert(ui_usb_banner_touch(&second, m.main));
        assert(ui_usb_banner_touch(&held, m.main));
        assert(g_del_confirm_cb_calls == c0);

        /* 4. A new request replaces the old one before it is drawn: the earlier arm never carries over. */
        const uint32_t s2 = ++seq;
        publish(s2);
        assert(ui_usb_banner_touch(&press, m.main));
        assert(ui_usb_banner_touch(&lifted, m.main));
        assert(ui_usb_banner_modal_armed_seq() != s2 && g_del_confirm_cb_calls == c0);
        ui_usb_banner_draw(false, m.main);
        assert(ui_usb_banner_modal_drawn_seq() == s2 && ui_usb_banner_modal_armed_seq() == 0u);

        /* 5. Deliberate new single-finger press after every finger lifted: exactly one confirm(s2). */
        assert(ui_usb_banner_touch(&lifted, m.main));
        assert(ui_usb_banner_modal_armed_seq() == s2);
        assert(ui_usb_banner_touch(&press, m.main));
        assert(g_del_confirm_cb_calls == c0 + 1 && g_last_confirm_seq == s2);
        assert(ui_usb_banner_touch(&held, m.main));
        assert(g_del_confirm_cb_calls == c0 + 1);

        /* 6. Cancel works immediately, even before a new request is drawn; outside taps stay blocked. */
        const uint32_t s3 = ++seq;
        publish(s3);
        const int k0 = g_del_cancel_cb_calls;
        auto cancel = make_touch(can, 1, true);
        assert(ui_usb_banner_touch(&cancel, m.main));
        assert(g_del_cancel_cb_calls == k0 + 1 && g_last_cancel_seq == s3);
        tab5_touch_state_t outside{};
        outside.count = 1;
        outside.primary_down = outside.primary_just_pressed = true;
        outside.primary_x = 4;
        outside.primary_y = static_cast<int16_t>(m.h - 4);
        assert(ui_usb_banner_touch(&outside, m.main));
        assert(g_del_confirm_cb_calls == c0 + 1);

        UiUsbBannerSnapshot hidden{};
        ui_usb_banner_set_state(hidden);
        ui_usb_banner_draw(false, m.main);
        assert(ui_usb_banner_modal_drawn_seq() == 0u && ui_usb_banner_modal_armed_seq() == 0u);
    }
    g_fb_w = 1280;
    g_fb_h = 720;
}

/* 8b. Engine: modal seq, transfer=busy after READ, card probe, typed STALE on LOG.CSV change. */
static void test_v2_hardening_e2e() {
    const fs::path root = fs::current_path();
    fs::remove_all(root / "GT");
    fs::remove_all(root / "GT_cardA");
    fs::remove_all(root / "GT_cardB");
    test_capture_bridge::init();
    const uint32_t hunt = test_capture_bridge::record_real_hunt_two_findings();
    assert(test_capture_bridge::set_starred(4u, true) && test_capture_bridge::set_starred(12u, true));
    V2Harness h(root);
    auto& eng = h.eng;

    /* Queued confirmation from an EARLIER request is discarded. */
    {
        h.start(600u, hunt, 4u, 1000u);
        const uint32_t seq_a = eng.delete_modal_seq();
        run_cmd(eng, "!GTX 601 CANCEL", h.dev(1200u));
        h.only_frame(600u, gtx::Status::Canceled);

        h.start(610u, hunt, 4u, 2000u);
        const uint32_t seq_b = eng.delete_modal_seq();
        assert(seq_b != 0u && seq_b != seq_a);
        eng.request_ui_delete_confirm(seq_a, 2300u);   /* late tap aimed at request A */
        eng.tick(h.dev(2300u), true);
        eng.request_ui_delete_confirm(0u, 2310u);
        eng.tick(h.dev(2310u), true);
        eng.request_ui_delete_cancel(seq_a, 2320u);
        eng.tick(h.dev(2320u), true);
        assert(eng.delete_phase() == gtx::DeletePhase::AwaitingConfirm && h.sink.frames.empty());
        eng.request_ui_delete_cancel(seq_b, 2400u);
        eng.tick(h.dev(2400u), true);
        h.only_frame(610u, gtx::Status::Canceled);
    }

    /* STATUS stays transfer=busy during confirmation after a partial AND a complete READ. */
    for (int read_mode = 1; read_mode <= 2; ++read_mode) {
        const uint32_t t0 = 5000u + static_cast<uint32_t>(read_mode) * 10000u;
        const uint32_t req = 620u + static_cast<uint32_t>(read_mode);
        h.start(req, hunt, 4u, t0, read_mode);
        eng.tick(h.dev(t0 + gtx::kCopySettleMs + 400u), true);
        eng.tick(h.dev(t0 + 2u * gtx::kCopySettleMs + 900u), true);
        assert(eng.delete_phase() == gtx::DeletePhase::AwaitingConfirm);
        assert(eng.transfer_state() == gtx::TransferState::Busy);
        assert(eng.ui_snapshot().state == gtx::BannerState::Connected);
        assert(h.status_text(t0 + 2u * gtx::kCopySettleMs + 950u).find("transfer=busy\n") != std::string::npos);
        eng.request_ui_delete_cancel(eng.delete_modal_seq(), t0 + 3000u);
        eng.tick(h.dev(t0 + 3000u), true);
        h.only_frame(req, gtx::Status::Canceled);
        assert(h.status_text(t0 + 3100u).find("transfer=idle\n") != std::string::npos);
    }

    /* Card pulled during the modal, with NO other SD operation: the probe reports NO_SD. */
    {
        h.start(630u, hunt, 4u, 40000u);
        const TreeSnap before = snap_tree(root / "GT");
        test_capture_bridge::set_card_present(false);
        assert(test_capture_bridge::is_sd_mounted()); /* nothing else noticed yet */
        eng.tick(h.dev(40000u + gtx::kCardProbeIntervalMs + 50u), true);
        h.only_frame(630u, gtx::Status::NoSd);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle && !eng.ui_snapshot().delete_modal.active);
        assert(!test_capture_bridge::is_sd_mounted());
        test_capture_bridge::set_card_present(true);
        assert(test_capture_bridge::remount());
        assert(snap_tree(root / "GT") == before);
    }

    /* Card swapped during the modal for a card holding the SAME hunt number (identical bytes, so
     * LOG.CSV CRC matches): the periodic probe reports STALE and neither card changes. */
    const uint64_t sig_a = test_capture_bridge::inserted_card_sig();
    const uint64_t sig_b = sig_a ^ 0xB0B0B0B0ull;
    {
        h.start(640u, hunt, 4u, 50000u);
        const TreeSnap card = snap_tree(root / "GT");
        fs::rename(root / "GT", root / "GT_cardA");
        fs::copy(root / "GT_cardA", root / "GT", fs::copy_options::recursive);
        test_capture_bridge::insert_card(sig_b);
        char rel_log[32];
        std::snprintf(rel_log, sizeof(rel_log), "%08u/LOG.CSV", unsigned(hunt));
        assert(h.crc_of(hunt) == file_crc_upper_hex(root / "GT_cardA" / rel_log)); /* same hunt, same CRC */
        eng.tick(h.dev(50000u + gtx::kCardProbeIntervalMs + 50u), true);
        h.only_frame(640u, gtx::Status::Stale);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(snap_tree(root / "GT_cardA") == card);
        assert(snap_tree(root / "GT") == card);
        assert(test_capture_bridge::remount()); /* card B is now the mounted card */
    }

    /* Swap back right before the tap: the pre-commit recheck (inside one probe interval) catches it. */
    {
        h.start(650u, hunt, 4u, 60000u);  /* pending against card B */
        const TreeSnap card = snap_tree(root / "GT");
        fs::rename(root / "GT", root / "GT_cardB");
        fs::rename(root / "GT_cardA", root / "GT");
        test_capture_bridge::insert_card(sig_a);
        h.confirm(60000u + gtx::kCardProbeIntervalMs - 50u);
        h.only_frame(650u, gtx::Status::Stale);
        assert(eng.delete_phase() == gtx::DeletePhase::Idle);
        assert(snap_tree(root / "GT") == card);
        assert(snap_tree(root / "GT_cardB") == card);
        fs::remove_all(root / "GT_cardB");
        assert(test_capture_bridge::remount());
    }

    /* LOG.CSV rewritten (valid re-signed header) AFTER the tap, before the card task commits:
     * typed STALE (5) and every media file stays. */
    {
        h.start(660u, hunt, 4u, 70000u);
        const fs::path log = hunt_dir(root, hunt) / "LOG.CSV";
        const std::string original = read_all(log);
        const TreeSnap before = snap_tree(root / "GT");
        h.confirm(70500u);
        assert(eng.delete_phase() == gtx::DeletePhase::Committing);

        const size_t nl = original.find('\n');
        assert(nl != std::string::npos && nl > 10u);
        std::string body = original.substr(0, nl - 9u);  /* strip ",xxxxxxxx" */
        assert(body.back() == '8');
        body.back() = '9';                                /* interval 8 -> 9 */
        const std::string modified = sign_csv_line(body) + original.substr(nl + 1u);
        write_file_str(log, modified);

        test_capture_bridge::pump_worker();
        eng.tick(h.dev(70700u), true);
        h.only_frame(660u, gtx::Status::Stale);
        assert(test_capture_bridge::last_delete_outcome() == static_cast<uint8_t>(gtx::DeleteOutcome::Stale));
        TreeSnap after = snap_tree(root / "GT");
        char rel[32];
        std::snprintf(rel, sizeof(rel), "%08u/LOG.CSV", unsigned(hunt));
        assert(after[rel] == modified);
        after[rel] = before.at(rel);
        assert(after == before);   /* media + stars untouched, no LOG.TMP/LOG.BAK */
        write_file_str(log, original);
    }

    fs::remove_all(root / "GT");
    fs::remove_all(root / "GT_cardA");
    fs::remove_all(root / "GT_cardB");
}

/* 8c. Failed STARS.TXT updates are reported (never ACK) and never reach another card; a completed
 *     memory-only "1 min test" survives DEL_FINDING. */
static void test_v2_star_failures_and_memory_test() {
    const fs::path root = fs::current_path();
    fs::remove_all(root / "GT");
    fs::remove_all(root / "GT_cardA");
    test_capture_bridge::init();
    test_capture_bridge::refresh_review();
    V2Harness h(root);
    auto& eng = h.eng;

    /* Two stars; the STARS.TXT rewrite after the commit fails. */
    {
        const uint32_t hunt = test_capture_bridge::record_real_hunt_two_findings();
        assert(test_capture_bridge::set_starred(4u, true) && test_capture_bridge::set_starred(12u, true));
        const fs::path hdir = hunt_dir(root, hunt);
        assert(read_all(hdir / "STARS.TXT") == "4\n12\n");
        const std::string crc0 = h.crc_of(hunt);
        h.start(800u, hunt, 4u, 1000u);
        const uint32_t epoch0 = test_capture_bridge::storage_epoch();
        fs::create_directories(hdir / "STARS.TMP" / "blocker");   /* STARS.TMP cannot be created */
        h.confirm(1500u);
        assert(eng.delete_phase() == gtx::DeletePhase::Committing);
        test_capture_bridge::pump_worker();
        eng.tick(h.dev(1700u), true);
        h.only_frame(800u, gtx::Status::IoErr);                 /* NEVER ACK */
        assert(h.sink.committed_calls == 0);
        assert(test_capture_bridge::last_delete_outcome() == static_cast<uint8_t>(gtx::DeleteOutcome::IoErr));
        assert(test_capture_bridge::storage_epoch() == epoch0 + 1u);
        for (const char* ext : {"GRD", "RGB", "BMP", "WAV"}) {
            assert(!fs::exists(media_path(root, hunt, 4u, ext)));
            assert(fs::exists(media_path(root, hunt, 12u, ext)));
        }
        assert(h.crc_of(hunt) != crc0);                         /* updated LOG.CSV kept */
        assert(!fs::exists(hdir / "LOG.TMP") && !fs::exists(hdir / "LOG.BAK"));
        assert(read_all(hdir / "STARS.TXT") == "4\n12\n");
        assert(test_capture_bridge::stars_dirty());

        /* A different card with the SAME hunt number must never receive the pending stars. */
        fs::rename(root / "GT", root / "GT_cardA");
        fs::copy(root / "GT_cardA", root / "GT", fs::copy_options::recursive);
        fs::remove_all(hdir / "STARS.TMP");                    /* card B would accept a write */
        const TreeSnap card_b = snap_tree(root / "GT");
        const uint64_t sig_a = test_capture_bridge::inserted_card_sig();
        test_capture_bridge::insert_card(sig_a ^ 0x5A5A5A5Aull);
        test_capture_bridge::refresh_review();                  /* remount + pending-star flush */
        assert(test_capture_bridge::is_sd_mounted());
        assert(!test_capture_bridge::stars_dirty());
        assert(snap_tree(root / "GT") == card_b);

        /* Recovery on the original card: Review reloads the updated log; the stale star on the
         * deleted row is ignored and the other star stays. */
        fs::remove_all(root / "GT");
        fs::rename(root / "GT_cardA", root / "GT");
        fs::remove_all(hdir / "STARS.TMP");
        test_capture_bridge::insert_card(sig_a);
        test_capture_bridge::refresh_review();
        assert(test_capture_bridge::open_session(hunt));
        test_capture_bridge::pump_worker();
        assert(test_capture_bridge::selected_session() == hunt);
        assert(test_capture_bridge::finding_count() == 1);
        assert(!test_capture_bridge::is_starred(4u) && test_capture_bridge::is_starred(12u));
        char cmd[64];
        std::snprintf(cmd, sizeof(cmd), "!GTX 801 SESSION %08u", unsigned(hunt));
        const auto sess = run_cmd(eng, cmd, h.dev(2000u));
        assert(sess.text().find("findings=1\n") != std::string::npos);
        assert(sess.text().find("status=complete\n") != std::string::npos);
    }

    /* Removing the LAST star fails: reported, then retried only on the same card. */
    uint32_t hunt2 = 0;
    {
        hunt2 = test_capture_bridge::record_real_hunt_two_findings();
        assert(test_capture_bridge::set_starred(4u, true));
        const fs::path hdir = hunt_dir(root, hunt2);
        assert(read_all(hdir / "STARS.TXT") == "4\n");
        h.start(810u, hunt2, 4u, 10000u);
        fs::create_directories(hdir / "STARS.TMP" / "blocker");
        h.confirm(10500u);
        test_capture_bridge::pump_worker();
        eng.tick(h.dev(10700u), true);
        h.only_frame(810u, gtx::Status::IoErr);
        assert(read_all(hdir / "STARS.TXT") == "4\n");
        assert(!fs::exists(media_path(root, hunt2, 4u, "GRD")));
        assert(test_capture_bridge::stars_dirty());

        fs::remove_all(hdir / "STARS.TMP");
        const uint32_t session0 = test_capture_bridge::card_session();
        test_capture_bridge::refresh_review();                  /* same card remounts: retry */
        assert(test_capture_bridge::card_session() == session0);
        assert(!test_capture_bridge::stars_dirty());
        assert(!fs::exists(hdir / "STARS.TXT") && !fs::exists(hdir / "STARS.TMP") &&
               !fs::exists(hdir / "STARS.BAK"));
        assert(test_capture_bridge::open_session(hunt2));
        test_capture_bridge::pump_worker();
        assert(test_capture_bridge::finding_count() == 1);
        assert(!test_capture_bridge::is_starred(4u) && !test_capture_bridge::is_starred(12u));
    }

    /* Completed memory-only 1 min test with 2 starred findings stays intact. */
    {
        assert(test_capture_bridge::run_memory_test());
        auto check_intact = [&]() {
            bool temporary = false;
            uint32_t selected = 0, findings = 0;
            assert(test_capture_bridge::review_status(temporary, selected, findings));
            assert(temporary && findings == 2u);
            assert(test_capture_bridge::finding_count() == 2);
            assert(test_capture_bridge::is_starred(4u) && test_capture_bridge::is_starred(12u));
        };
        assert(test_capture_bridge::set_starred(4u, true) && test_capture_bridge::set_starred(12u, true));
        check_intact();
        const int opens0 = h.sink.open_calls;
        h.sink.frames.clear();
        assert(run_cmd(eng, "!GTX 1 HELLO 2", h.dev(20000u)).hdr.proto_ver == 2u);
        char cmd[96];
        std::snprintf(cmd, sizeof(cmd), "!GTX 820 DEL_FINDING %08u 4 %s", unsigned(hunt2), h.crc_of(hunt2).c_str());
        const auto busy = run_cmd(eng, cmd, h.dev(20010u));
        assert(busy.hdr.proto_ver == 2u && busy.hdr.req_id == 820u);
        assert(busy.hdr.status == static_cast<uint8_t>(gtx::Status::Busy));
        assert(!eng.delete_pending() && h.sink.open_calls == opens0 && h.sink.frames.empty());
        check_intact();
        assert(run_cmd(eng, "!GTX 821 CANCEL", h.dev(20100u)).hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Ack));
        check_intact();
        eng.tick(h.dev(20010u + gtx::kDeleteConfirmTimeoutMs + 1000u), true);   /* timeout window */
        check_intact();
        eng.tick(h.dev(20010u + gtx::kDeleteConfirmTimeoutMs + 2000u), false);  /* USB unplugged */
        assert(!eng.session_connected());
        check_intact();
        assert(h.sink.frames.empty() && h.sink.open_calls == opens0);
        test_capture_bridge::refresh_review();
    }

    fs::remove_all(root / "GT");
    fs::remove_all(root / "GT_cardA");
}

int main() {
    test_crc_and_framing();
    test_line_reader_and_legacy_coexistence();
    test_allowlist();
    test_end_to_end_fs();
    test_ui_usb_banner();
    test_v2_negotiation_and_validation();
    test_v2_async_and_real_e2e_delete();
    test_v2_modal_fresh_tap_ui();
    test_v2_hardening_e2e();
    test_v2_star_failures_and_memory_test();
    std::printf("gtx_protocol_test: ALL PASS\n");
    return 0;
}

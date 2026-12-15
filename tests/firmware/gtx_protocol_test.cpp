#include "gtx_protocol.h"
#include "tab5_serial.h"
#include "ui_usb_banner.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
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
        assert(r.hdr.req_id == 1u && r.hdr.arg0 == 1u && r.hdr.arg1 == 99u);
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
        assert(h0.hdr.msg_type == static_cast<uint8_t>(gtx::MsgType::Hello));
        assert(h0.hdr.status == static_cast<uint8_t>(gtx::Status::Ok));
        assert(h0.hdr.req_id == 0u && h0.hdr.arg0 == 1u && h0.hdr.arg1 == 4096u);
        assert(h0.text().find("proto=1\n") != std::string::npos);
        assert(h0.text().find("fw=1.1.0\n") != std::string::npos);
        assert(h0.text().find("device=GhostTrap-Tab5\n") != std::string::npos);
        assert(h0.text().find("id=TAB5-AABBCCDDEEFF\n") != std::string::npos);
        assert(h0.text().find("max_chunk=4096\n") != std::string::npos);
        assert(h0.text().find("caps=READONLY,RESUME,PAGINATE,CRC32\n") != std::string::npos);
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
    ui_usb_banner_set_cancel_callback([]() { ++g_cancel_cb_calls; });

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

        /* Hiding after visible requests a full redraw to clear underlying area */
        UiUsbBannerSnapshot hidden{};
        hidden.state = gtx::BannerState::Hidden;
        ui_usb_banner_set_state(hidden);
        const int redraws_before = g_full_redraw_calls;
        g_drawn_strings.clear();
        ui_usb_banner_draw(false, m.main);
        assert(g_drawn_strings.empty());
        assert(g_full_redraw_calls == redraws_before + 1);
    }
}

int main() {
    test_crc_and_framing();
    test_line_reader_and_legacy_coexistence();
    test_allowlist();
    test_end_to_end_fs();
    test_ui_usb_banner();
    std::printf("gtx_protocol_test: ALL PASS\n");
    return 0;
}

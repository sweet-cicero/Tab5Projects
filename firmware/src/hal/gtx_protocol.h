/**
 * @file gtx_protocol.h
 * @brief Pure host-testable C++17 !GTX Protocol v1/v2 core (USB file transfer + v2 confirmed single-finding delete).
 *
 * Zero Arduino / ESP-IDF / FreeRTOS dependencies: compiles identically on ESP32-P4 and host g++.
 *
 * Wire Format (Little-Endian, optimized for Windows x64 MASM):
 *   ASCII Command Line (LF or CRLF terminated, max 160 bytes excluding CR/LF):
 *     !GTX <req_id> <CMD> [args...]   (explicit decimal uint32 req_id)
 *     !GTX <CMD> [args...]            (shorthand, implicit req_id = 0)
 *
 *   Uniform 24-Byte Binary Response Header + Payload + 4-Byte IEEE 802.3 CRC-32:
 *     Offset  Size  Field
 *     0       4     magic       = 0x01585447 LE ('G','T','X',0x01)
 *     4       1     proto_ver   = 1 (v1 read-only) or 2 (v2 negotiated)
 *     5       1     msg_type    = 0x01..0x08, 0x7F
 *     6       1     status      = 0x00..0x0A
 *     7       1     flags       = bit0=EOF, bit1=MORE_CHUNKS, bit2=CAPTURE_ACTIVE, bit3=SD_MOUNTED
 *     8       4     req_id      = uint32 LE
 *     12      4     payload_len = uint32 LE (0..4096)
 *     16      4     arg0        = uint32 LE
 *     20      4     arg1        = uint32 LE
 *     24      N     payload     = N raw bytes (N = payload_len)
 *     24+N    4     frame_crc32 = uint32 LE (IEEE 802.3 CRC-32 over bytes 0..(24+N-1))
 */

#pragma once

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include "tab5_measurements.h"
#include <sys/stat.h>

namespace gtx {

/* ==========================================================================
 * 1. Wire Constants & Enumerations
 * ========================================================================== */

static constexpr uint32_t kMagic                  = 0x01585447u; /* 'G','T','X',0x01 LE */
static constexpr uint8_t  kProtoVer               = 1u;
static constexpr uint8_t  kProtoVer2              = 2u;
static constexpr size_t   kHeaderSize             = 24u;
static constexpr size_t   kCrcSize                = 4u;
static constexpr size_t   kMaxPayload             = 4096u;
static constexpr size_t   kMaxFrameSize           = kHeaderSize + kMaxPayload + kCrcSize; /* 4124 */
static constexpr size_t   kMaxCmdLine             = 160u;
static constexpr uint32_t kIdleTimeoutMs          = 15000u;
static constexpr uint32_t kDeleteConfirmTimeoutMs = 30000u;
static constexpr uint32_t kToastDurationMs        = 3000u;
static constexpr uint32_t kCopySettleMs           = 800u;
static constexpr uint32_t kCardProbeIntervalMs    = 200u;  /* Card presence/identity poll while a delete is pending */
static constexpr uint32_t kMaxSessionPartSec      = 8u * 3600u;

enum class MsgType : uint8_t {
    Hello   = 0x01,
    Status  = 0x02,
    List    = 0x03,
    Session = 0x04,
    Files   = 0x05,
    Root    = 0x06,
    Data    = 0x07,
    Ack     = 0x08,
    Error   = 0x7F
};

enum class Status : uint8_t {
    Ok             = 0x00,
    Busy           = 0x01,
    NoSd           = 0x02,
    NotFound       = 0x03,
    BadReq         = 0x04,
    Stale          = 0x05,
    BadRange       = 0x06,
    IoErr          = 0x07,
    Canceled       = 0x08,
    UnsupportedVer = 0x09,
    TooLarge       = 0x0A
};

static constexpr uint8_t kFlagEof           = 0x01u;
static constexpr uint8_t kFlagMoreChunks    = 0x02u;
static constexpr uint8_t kFlagCaptureActive = 0x04u;
static constexpr uint8_t kFlagSdMounted     = 0x08u;

enum class TransferState : uint8_t {
    Idle     = 0,
    Busy     = 1,
    Canceled = 2
};

enum class BannerState : uint8_t {
    Hidden       = 0,
    Connected    = 1, /* "Computer connected" / "Ready to copy" */
    Copying      = 2, /* "Copying findings" + progress + Cancel button */
    Complete     = 3, /* "Copy complete" (~3 s toast) */
    Disconnected = 4, /* "Computer disconnected" (~3 s toast) */
    HuntActive   = 5, /* "Finish the hunt before copying" */
    CheckCard    = 6  /* "Check the memory card" */
};

inline const char* status_name(Status st) {
    switch (st) {
        case Status::Ok:             return "OK";
        case Status::Busy:           return "BUSY";
        case Status::NoSd:           return "NO_SD";
        case Status::NotFound:       return "NOT_FOUND";
        case Status::BadReq:         return "BAD_REQ";
        case Status::Stale:          return "STALE";
        case Status::BadRange:       return "BAD_RANGE";
        case Status::IoErr:          return "IO_ERR";
        case Status::Canceled:       return "CANCELED";
        case Status::UnsupportedVer: return "UNSUPPORTED_VER";
        case Status::TooLarge:       return "TOO_LARGE";
        default:                     return "UNKNOWN";
    }
}

inline const char* transfer_state_name(TransferState ts) {
    switch (ts) {
        case TransferState::Busy:     return "busy";
        case TransferState::Canceled: return "canceled";
        default:                      return "idle";
    }
}

/* ==========================================================================
 * 2. IEEE 802.3 CRC-32 (poly 0xEDB88320, init 0xFFFFFFFF, xorout 0xFFFFFFFF)
 *    Test vectors: "" -> 0x00000000, "123456789" -> 0xCBF43926
 * ========================================================================== */

namespace detail {
struct Crc32Table {
    uint32_t t[256]{};
    constexpr Crc32Table() {
        for (uint32_t i = 0; i < 256u; ++i) {
            uint32_t c = i;
            for (int b = 0; b < 8; ++b) {
                c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
            }
            t[i] = c;
        }
    }
};
inline constexpr Crc32Table kCrc32Table{};
} // namespace detail

inline uint32_t crc32_update(uint32_t running_crc, const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint32_t c = ~running_crc;
    for (size_t i = 0; i < len; ++i) {
        c = (c >> 8) ^ detail::kCrc32Table.t[(c ^ p[i]) & 0xFFu];
    }
    return ~c;
}

inline uint32_t crc32(const void* data, size_t len) {
    return crc32_update(0u, data, len);
}

/* ==========================================================================
 * 3. Little-Endian Frame Encoding & Decoding
 * ========================================================================== */

inline void put_le32(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

inline void put_le64(uint8_t* dst, uint64_t v) {
    put_le32(dst, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    put_le32(dst + 4, static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFu));
}

inline uint32_t get_le32(const uint8_t* src) {
    return static_cast<uint32_t>(src[0]) |
           (static_cast<uint32_t>(src[1]) << 8) |
           (static_cast<uint32_t>(src[2]) << 16) |
           (static_cast<uint32_t>(src[3]) << 24);
}

struct FrameHeader {
    uint32_t magic       = kMagic;
    uint8_t  proto_ver   = kProtoVer;
    uint8_t  msg_type    = 0;
    uint8_t  status      = 0;
    uint8_t  flags       = 0;
    uint32_t req_id      = 0;
    uint32_t payload_len = 0;
    uint32_t arg0        = 0;
    uint32_t arg1        = 0;
};

inline size_t encode_frame(uint8_t* out_buf, size_t out_cap, const FrameHeader& hdr, const void* payload) {
    if (!out_buf || hdr.payload_len > kMaxPayload) return 0u;
    const size_t total = kHeaderSize + hdr.payload_len + kCrcSize;
    if (out_cap < total) return 0u;

    put_le32(out_buf + 0, hdr.magic);
    out_buf[4] = hdr.proto_ver;
    out_buf[5] = hdr.msg_type;
    out_buf[6] = hdr.status;
    out_buf[7] = hdr.flags;
    put_le32(out_buf + 8,  hdr.req_id);
    put_le32(out_buf + 12, hdr.payload_len);
    put_le32(out_buf + 16, hdr.arg0);
    put_le32(out_buf + 20, hdr.arg1);

    if (hdr.payload_len > 0 && payload != nullptr && payload != out_buf + kHeaderSize) {
        std::memcpy(out_buf + kHeaderSize, payload, hdr.payload_len);
    }

    const uint32_t f_crc = crc32(out_buf, kHeaderSize + hdr.payload_len);
    put_le32(out_buf + kHeaderSize + hdr.payload_len, f_crc);
    return total;
}

inline bool decode_frame(const uint8_t* buf, size_t len, FrameHeader& out_hdr, const uint8_t*& out_payload) {
    out_payload = nullptr;
    if (!buf || len < kHeaderSize + kCrcSize) return false;
    out_hdr.magic       = get_le32(buf + 0);
    out_hdr.proto_ver   = buf[4];
    out_hdr.msg_type    = buf[5];
    out_hdr.status      = buf[6];
    out_hdr.flags       = buf[7];
    out_hdr.req_id      = get_le32(buf + 8);
    out_hdr.payload_len = get_le32(buf + 12);
    out_hdr.arg0        = get_le32(buf + 16);
    out_hdr.arg1        = get_le32(buf + 20);

    if (out_hdr.magic != kMagic) return false;
    if (out_hdr.proto_ver != kProtoVer && out_hdr.proto_ver != kProtoVer2) return false;
    if (out_hdr.payload_len > kMaxPayload) return false;
    if (len != kHeaderSize + out_hdr.payload_len + kCrcSize) return false;

    const uint32_t expected_crc = get_le32(buf + kHeaderSize + out_hdr.payload_len);
    const uint32_t actual_crc   = crc32(buf, kHeaderSize + out_hdr.payload_len);
    if (expected_crc != actual_crc) return false;

    out_payload = buf + kHeaderSize;
    return true;
}

/* ==========================================================================
 * 4. Streaming Line Reader (Handles partial reads, LF/CRLF, >160B overflow)
 * ========================================================================== */

enum class LineEvent : uint8_t {
    None       = 0,
    GtxCommand = 1,
    GtxTooLong = 2
};

class LineReader {
    char   buf_[kMaxCmdLine + 1]{};
    size_t len_      = 0;
    bool   overflow_ = false;
    bool   gtx_pref_ = false;

public:
    void reset() {
        len_      = 0;
        overflow_ = false;
        gtx_pref_ = false;
        buf_[0]   = '\0';
    }

    LineEvent feed(int byte, char out_line[kMaxCmdLine + 1]) {
        if (byte < 0) return LineEvent::None;
        const char ch = static_cast<char>(byte & 0xFF);
        if (ch == '\r' || ch == '\n') {
            if (len_ == 0 && !overflow_) {
                return LineEvent::None;
            }
            const bool is_gtx = gtx_pref_;
            const bool over   = overflow_;
            if (is_gtx && !over && out_line) {
                std::memcpy(out_line, buf_, len_);
                out_line[len_] = '\0';
            } else if (out_line) {
                out_line[0] = '\0';
            }
            reset();
            if (!is_gtx) return LineEvent::None;
            return over ? LineEvent::GtxTooLong : LineEvent::GtxCommand;
        }

        if (ch == '\0') {
            /* NUL bytes inside an ASCII command line mark it invalid if !GTX */
            if (len_ < kMaxCmdLine) {
                buf_[len_++] = '\x01'; /* non-space invalid char */
            } else {
                overflow_ = true;
            }
            return LineEvent::None;
        }

        if (!overflow_) {
            if (len_ < kMaxCmdLine) {
                buf_[len_++] = ch;
                if (len_ == 4u) {
                    gtx_pref_ = (buf_[0] == '!' && buf_[1] == 'G' && buf_[2] == 'T' && buf_[3] == 'X');
                }
            } else {
                overflow_ = true;
            }
        }
        return LineEvent::None;
    }
};

/* ==========================================================================
 * 5. Strict Allowlist Validation & Deterministic ETag
 * ========================================================================== */

struct ParsedFileId {
    bool        is_root    = false;
    uint32_t    session_id = 0;
    char        rel_path[80]{};
    const char* kind       = "";
};

inline bool is_ascii_digit(char c) {
    return c >= '0' && c <= '9';
}

inline bool is_root_stem_char(char c) {
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
}

inline bool parse_u32_decimal(const char* s, uint32_t& out) {
    if (!s || !*s) return false;
    uint64_t val = 0;
    size_t digits = 0;
    for (const char* p = s; *p; ++p) {
        if (!is_ascii_digit(*p)) return false;
        val = val * 10u + static_cast<uint64_t>(*p - '0');
        if (val > 0xFFFFFFFFULL) return false;
        if (++digits > 10u) return false;
    }
    out = static_cast<uint32_t>(val);
    return true;
}

inline bool parse_session_id8(const char* s, uint32_t& out) {
    if (!s || std::strlen(s) != 8u) return false;
    uint32_t val = 0;
    for (int i = 0; i < 8; ++i) {
        if (!is_ascii_digit(s[i])) return false;
        val = val * 10u + static_cast<uint32_t>(s[i] - '0');
    }
    if (val == 0u) return false;
    out = val;
    return true;
}

inline bool parse_etag_hex8(const char* s, uint32_t& out) {
    if (!s || std::strlen(s) != 8u) return false;
    uint32_t v = 0;
    for (int i = 0; i < 8; ++i) {
        const char c = s[i];
        uint32_t nib = 0;
        if (c >= '0' && c <= '9')      nib = static_cast<uint32_t>(c - '0');
        else if (c >= 'A' && c <= 'F') nib = static_cast<uint32_t>(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') nib = static_cast<uint32_t>(c - 'a' + 10);
        else return false;
        v = (v << 4) | nib;
    }
    out = v;
    return true;
}

inline bool parse_upper_hex8(const char* s, uint32_t& out) {
    if (!s || std::strlen(s) != 8u) return false;
    uint32_t v = 0;
    for (int i = 0; i < 8; ++i) {
        const char c = s[i];
        uint32_t nib = 0;
        if (c >= '0' && c <= '9')      nib = static_cast<uint32_t>(c - '0');
        else if (c >= 'A' && c <= 'F') nib = static_cast<uint32_t>(c - 'A' + 10);
        else return false;
        v = (v << 4) | nib;
    }
    out = v;
    return true;
}

/* Deterministic 32-bit ETag via IEEE 802.3 CRC-32 over (epoch_le32, size_le64, mtime_le64, file_id_ascii). */
inline uint32_t compute_etag(uint32_t storage_epoch, uint64_t file_size, uint64_t mtime, const char* file_id) {
    uint8_t meta[20];
    put_le32(meta + 0,  storage_epoch);
    put_le64(meta + 4,  file_size);
    put_le64(meta + 12, mtime);
    uint32_t c = crc32_update(0u, meta, sizeof(meta));
    if (file_id) {
        c = crc32_update(c, file_id, std::strlen(file_id));
    }
    return c;
}

/* Media extension indexing (canonical alphabetical order for deterministic FILES pagination) */
enum MediaExt : uint8_t {
    ExtBmp = 0,
    ExtGrd = 1,
    ExtRg1 = 2,
    ExtRg2 = 3,
    ExtRg3 = 4,
    ExtRg4 = 5,
    ExtRg5 = 6,
    ExtRg6 = 7,
    ExtRg7 = 8,
    ExtRg8 = 9,
    ExtRgb = 10,
    ExtWav = 11,
    ExtInvalid = 0xFF
};

inline const char* media_ext_name(uint8_t ext) {
    static constexpr const char* kNames[12] = {
        "BMP", "GRD", "RG1", "RG2", "RG3", "RG4",
        "RG5", "RG6", "RG7", "RG8", "RGB", "WAV"
    };
    return ext < 12u ? kNames[ext] : "";
}

inline const char* media_ext_kind(uint8_t ext) {
    switch (ext) {
        case ExtBmp: return "photo";
        case ExtGrd: return "grid";
        case ExtRgb: return "motion";
        case ExtWav: return "audio";
        case ExtRg1:
        case ExtRg2:
        case ExtRg3:
        case ExtRg4:
        case ExtRg5:
        case ExtRg6:
        case ExtRg7:
        case ExtRg8: return "motion_part";
        default:     return "";
    }
}

inline uint8_t match_media_filename(const char* name, bool allow_multipart, uint32_t& out_at) {
    /* Strictly 5 digits + '.' + 3-char uppercase extension = 9 bytes */
    if (!name || std::strlen(name) != 9u || name[5] != '.') return ExtInvalid;
    uint32_t at = 0;
    for (int i = 0; i < 5; ++i) {
        if (!is_ascii_digit(name[i])) return ExtInvalid;
        at = at * 10u + static_cast<uint32_t>(name[i] - '0');
    }
    const char* ext = name + 6;
    uint8_t idx = ExtInvalid;
    if (std::strcmp(ext, "BMP") == 0) idx = ExtBmp;
    else if (std::strcmp(ext, "GRD") == 0) idx = ExtGrd;
    else if (std::strcmp(ext, "RGB") == 0) idx = ExtRgb;
    else if (std::strcmp(ext, "WAV") == 0) idx = ExtWav;
    else if (allow_multipart && ext[0] == 'R' && ext[1] == 'G' && ext[2] >= '1' && ext[2] <= '8') {
        idx = static_cast<uint8_t>(ExtRg1 + (ext[2] - '1'));
    }
    if (idx != ExtInvalid) out_at = at;
    return idx;
}

inline bool match_root_evidence_filename(const char* name, const char*& out_kind) {
    out_kind = "";
    if (!name) return false;
    const size_t len = std::strlen(name);
    if (len < 9u || len > 63u) return false;

    size_t prefix_len = 0;
    if (std::strncmp(name, "EVP_", 4u) == 0 && std::strcmp(name + len - 4u, ".WAV") == 0) {
        prefix_len = 4u;
        out_kind = "evp_audio";
    } else if (std::strncmp(name, "EVID_", 5u) == 0 && len >= 10u && std::strcmp(name + len - 4u, ".BMP") == 0) {
        prefix_len = 5u;
        out_kind = "evid_photo";
    } else {
        return false;
    }

    const size_t stem_end = len - 4u;
    if (stem_end <= prefix_len) return false; /* empty stem rejected */
    for (size_t i = prefix_len; i < stem_end; ++i) {
        if (!is_root_stem_char(name[i])) return false;
    }
    return true;
}

inline bool validate_file_id(const char* file_id, ParsedFileId& out) {
    out = {};
    if (!file_id) return false;
    const size_t len = std::strlen(file_id);
    if (len < 6u || len > 72u) return false;

    /* Reject any path traversal, backslash, control chars, or whitespace up front */
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(file_id[i]);
        if (c <= 0x20u || c >= 0x7Fu || c == '\\') return false;
        if (c == '.' && i + 1u < len && file_id[i + 1u] == '.') return false;
    }

    if (file_id[0] == 'R' && file_id[1] == '/') {
        const char* name = file_id + 2;
        if (std::strchr(name, '/') != nullptr) return false;
        const char* kind = "";
        if (!match_root_evidence_filename(name, kind)) return false;
        out.is_root = true;
        out.session_id = 0;
        out.kind = kind;
        std::snprintf(out.rel_path, sizeof(out.rel_path), "%s", name);
        return true;
    }

    if (file_id[0] == 'S' && file_id[1] == '/') {
        if (len < 12u || file_id[10] != '/') return false;
        char id_str[9];
        std::memcpy(id_str, file_id + 2, 8u);
        id_str[8] = '\0';
        uint32_t sid = 0;
        if (!parse_session_id8(id_str, sid)) return false;

        const char* rem = file_id + 11;
        const char* kind = nullptr;
        if (std::strcmp(rem, "LOG.CSV") == 0)        kind = "log";
        else if (std::strcmp(rem, "LOG.BAK") == 0)   kind = "log_bak";
        else if (std::strcmp(rem, "STARS.TXT") == 0) kind = "stars";
        else if (std::strcmp(rem, "STARS.BAK") == 0) kind = "stars_bak";
        else if (rem[0] == 'M' && std::strlen(rem) == 13u && rem[3] == '/' &&
                 is_ascii_digit(rem[1]) && is_ascii_digit(rem[2])) {
            const int bucket = (rem[1] - '0') * 10 + (rem[2] - '0');
            if (bucket < 0 || bucket > 47) return false;
            uint32_t at = 0;
            const uint8_t ext = match_media_filename(rem + 4, true, at);
            if (ext == ExtInvalid) return false;
            kind = media_ext_kind(ext);
        } else if (std::strchr(rem, '/') == nullptr) {
            uint32_t at = 0;
            const uint8_t ext = match_media_filename(rem, false, at);
            if (ext == ExtInvalid) return false;
            kind = media_ext_kind(ext);
        } else {
            return false;
        }

        out.is_root = false;
        out.session_id = sid;
        out.kind = kind;
        std::snprintf(out.rel_path, sizeof(out.rel_path), "GT/%08u/%s", unsigned(sid), rem);
        return true;
    }

    return false;
}

/* ==========================================================================
 * 6. Read-Only Session & File Inspection (Bounded Memory, POSIX VFS)
 * ========================================================================== */

struct SessionMeta {
    uint32_t id            = 0;
    char     log_ver[10]{};     /* "GT1".."GT4" or "UNKNOWN" */
    char     start[20]{};       /* "YYYY-MM-DD HH:MM:SS" or "-" */
    uint32_t duration_s    = 0;
    uint32_t findings      = 0;
    uint32_t starred       = 0;
    char     status[16]{};      /* "complete", "interrupted", "backup_only", "damaged" */
    bool     has_log       = false;
    bool     has_bak       = false;
    bool     has_stars     = false;
    bool     has_stars_bak = false;
    uint32_t file_count    = 0;
    uint64_t total_bytes   = 0;
};

struct MediaKey {
    uint32_t at  = 0;
    uint8_t  ext = ExtInvalid;
};

struct RootEntry {
    char        name[64]{};
    const char* kind = "";
};

struct Workspace {
    static constexpr size_t kMaxSessionIds   = 256u;
    static constexpr size_t kMaxBucketKeys   = 1024u;
    static constexpr size_t kMaxRootEntries  = 256u;
    static constexpr size_t kStarBitBytes    = (kMaxSessionPartSec + 7u) / 8u;

    uint8_t   payload_buf[kMaxPayload]{};
    uint32_t  session_ids[kMaxSessionIds]{};
    MediaKey  bucket_keys[kMaxBucketKeys]{};
    RootEntry root_entries[kMaxRootEntries]{};
    uint8_t   star_bits[kStarBitBytes]{};
};

namespace detail {

inline bool join_path(char* out, size_t cap, const char* root, const char* rel) {
    if (!out || cap == 0 || !root || !rel) return false;
    const size_t rlen = std::strlen(root);
    const bool has_slash = (rlen > 0 && root[rlen - 1] == '/');
    const int n = has_slash ? std::snprintf(out, cap, "%s%s", root, rel)
                            : std::snprintf(out, cap, "%s/%s", root, rel);
    return n > 0 && static_cast<size_t>(n) < cap;
}

inline bool verify_csv_line_inplace(char* line) {
    const size_t len = std::strlen(line);
    if (len < 11u || line[len - 1u] != '\n' || line[len - 10u] != ',') return false;
    char expected[11];
    std::snprintf(expected, sizeof(expected), ",%08x\n", unsigned(crc32(line, len - 10u)));
    if (std::strcmp(expected, line + len - 10u) != 0) return false;
    line[len - 10u] = '\0';
    return true;
}

inline bool valid_column_header(const char* line, unsigned version, int& out_cols) {
    static constexpr char kBasePrefix[] =
        "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
        "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,";
    static constexpr char kPortCols[]    = "cool_C10,warm_C10,spot_C10,distance_mm,crc32\n";
    static constexpr char kPortEmfCols[] = "cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n";
    const size_t plen = sizeof(kBasePrefix) - 1u;
    if (std::strncmp(line, kBasePrefix, plen) != 0) return false;
    const char* suffix = line + plen;
    if (version == 1u || version == 2u) {
        if (std::strcmp(suffix, "crc32\n") != 0) return false;
        out_cols = 16;
        return true;
    }
    if (version == 4u && std::strcmp(suffix, capture::MeasurementColumns) == 0) {
        out_cols = capture::LogFields;
        return true;
    }
    if (version == 3u && std::strcmp(suffix, kPortCols) == 0) {
        out_cols = 20;
        return true;
    }
    if ((version == 3u || version == 4u) && std::strcmp(suffix, kPortEmfCols) == 0) {
        out_cols = 21;
        return true;
    }
    return false;
}

inline bool decode_row_summary(char* line, int num_cols, uint32_t& out_at, uint32_t& out_findings) {
    if (!verify_csv_line_inplace(line)) return false;
    const char* p = line;
    int f0 = 0;
    int f15 = 0;
    for (int i = 0; i < num_cols; ++i) {
        const bool neg = (((i >= 16 && i <= 18) || i >= 21) && *p == '-');
        if (neg) ++p;
        if (!is_ascii_digit(*p)) return false;
        int val = 0;
        do {
            val = val * 10 + (*p++ - '0');
            if (val > 99999) return false;
        } while (is_ascii_digit(*p));
        if (neg) val = -val;
        if (i >= 21 && (val < INT16_MIN || val > INT16_MAX)) return false;
        if (*p++ != (i == num_cols - 1 ? '\0' : ',')) return false;
        if (i == 0) f0 = val;
        else if (i == 15) f15 = val;
    }
    if (f0 < 0 || static_cast<uint32_t>(f0) >= kMaxSessionPartSec || f15 < 0) return false;
    out_at = static_cast<uint32_t>(f0);
    out_findings = static_cast<uint32_t>(f15);
    return true;
}

struct ParsedLogResult {
    bool     valid       = false;
    bool     complete    = false;
    bool     io_error    = false;
    unsigned version     = 0;
    char     start[20]{};
    uint32_t duration_s  = 0;
    uint32_t findings    = 0;
};

inline ParsedLogResult inspect_log_file(const char* path, uint32_t expected_id) {
    ParsedLogResult res{};
    res.start[0] = '-';
    res.start[1] = '\0';

    std::FILE* fp = std::fopen(path, "rb");
    if (!fp) {
        if (errno != ENOENT) res.io_error = true;
        return res;
    }

    char line[512];
    if (!std::fgets(line, sizeof(line), fp)) {
        if (std::ferror(fp)) res.io_error = true;
        std::fclose(fp);
        return res;
    }

    /* Sniff version prefix even if CRC/body is damaged */
    if (line[0] == 'G' && line[1] == 'T' && line[2] >= '1' && line[2] <= '4' && line[3] == ',') {
        res.version = static_cast<unsigned>(line[2] - '0');
    }

    unsigned ver = 0, id = 0, dur = 0;
    char stamp[20]{};
    if (!verify_csv_line_inplace(line) ||
        std::sscanf(line, "GT%1u,%8u,%5u,%19[0-9: -]", &ver, &id, &dur, stamp) != 4 ||
        ver < 1u || ver > 4u || id != expected_id || dur > kMaxSessionPartSec) {
        std::fclose(fp);
        return res;
    }
    res.version = ver;
    if (std::strlen(stamp) == 19u) {
        std::snprintf(res.start, sizeof(res.start), "%s", stamp);
    }

    int num_cols = 0;
    if (!std::fgets(line, sizeof(line), fp) || !valid_column_header(line, ver, num_cols)) {
        if (std::ferror(fp)) res.io_error = true;
        std::fclose(fp);
        return res;
    }

    const long first_row_pos = std::ftell(fp);
    bool seeked_tail = false;
    if (first_row_pos >= 0 && std::fseek(fp, -512L, SEEK_END) == 0 && std::ftell(fp) > first_row_pos) {
        if (!std::fgets(line, sizeof(line), fp)) {
            if (std::ferror(fp)) res.io_error = true;
        }
        seeked_tail = true;
    } else if (first_row_pos < 0 || std::fseek(fp, first_row_pos, SEEK_SET) != 0) {
        res.io_error = true;
        std::fclose(fp);
        return res;
    }

    auto scan_rows = [&]() {
        while (std::fgets(line, sizeof(line), fp)) {
            if (std::strcmp(line, "END\n") == 0) {
                res.complete = (std::fgetc(fp) == EOF);
                break;
            }
            uint32_t at = 0, findings = 0;
            if (!decode_row_summary(line, num_cols, at, findings)) break;
            res.duration_s = at + 1u;
            res.findings   = findings;
        }
    };

    scan_rows();
    if (seeked_tail && !res.complete && res.duration_s == 0u && !std::ferror(fp) &&
        std::fseek(fp, first_row_pos, SEEK_SET) == 0) {
        scan_rows();
    }

    if (std::ferror(fp)) {
        res.io_error = true;
        std::fclose(fp);
        return res;
    }
    std::fclose(fp);
    res.valid = true;
    return res;
}

inline uint32_t count_stars_file(const char* path, uint8_t* star_bits, size_t star_bits_len, bool& out_io_err) {
    out_io_err = false;
    std::FILE* fp = std::fopen(path, "rb");
    if (!fp) {
        if (errno != ENOENT) out_io_err = true;
        return 0u;
    }
    if (star_bits && star_bits_len >= Workspace::kStarBitBytes) {
        std::memset(star_bits, 0, Workspace::kStarBitBytes);
    }
    uint32_t count = 0;
    uint32_t last_seen = UINT32_MAX;
    char line[32];
    while (std::fgets(line, sizeof(line), fp)) {
        char* end = nullptr;
        const unsigned long v = std::strtoul(line, &end, 10);
        if (end == line || (*end != '\n' && *end != '\r' && *end != '\0')) continue;
        if (v >= kMaxSessionPartSec) continue;
        const uint32_t sec = static_cast<uint32_t>(v);
        if (star_bits && star_bits_len >= Workspace::kStarBitBytes) {
            const uint8_t mask = static_cast<uint8_t>(1u << (sec & 7u));
            if (!(star_bits[sec >> 3] & mask)) {
                star_bits[sec >> 3] |= mask;
                ++count;
            }
        } else if (sec != last_seen) {
            ++count;
            last_seen = sec;
        }
    }
    if (std::ferror(fp)) out_io_err = true;
    std::fclose(fp);
    return count;
}

inline bool is_regular_file(const char* path, struct stat& st, bool& out_io_err) {
    out_io_err = false;
    if (::stat(path, &st) == 0) {
        return S_ISREG(st.st_mode);
    }
    if (errno != ENOENT && errno != ENOTDIR) out_io_err = true;
    return false;
}

inline bool inspect_session_meta(const char* sd_root, uint32_t id, Workspace* ws, SessionMeta& out, bool& out_io_err) {
    out = {};
    out_io_err = false;
    out.id = id;
    std::snprintf(out.log_ver, sizeof(out.log_ver), "UNKNOWN");
    std::snprintf(out.start, sizeof(out.start), "-");
    std::snprintf(out.status, sizeof(out.status), "damaged");

    char dir_rel[32];
    std::snprintf(dir_rel, sizeof(dir_rel), "GT/%08u", unsigned(id));
    char dir_path[160];
    if (!join_path(dir_path, sizeof(dir_path), sd_root, dir_rel)) return false;

    struct stat dst{};
    if (::stat(dir_path, &dst) != 0) {
        if (errno != ENOENT && errno != ENOTDIR) out_io_err = true;
        return false;
    }
    if (!S_ISDIR(dst.st_mode)) return false;

    auto stat_aux = [&](const char* name, bool& flag, uint64_t& out_size) -> bool {
        char rel[48], full[176];
        std::snprintf(rel, sizeof(rel), "GT/%08u/%s", unsigned(id), name);
        if (!join_path(full, sizeof(full), sd_root, rel)) return false;
        struct stat st{};
        bool ioe = false;
        if (is_regular_file(full, st, ioe)) {
            flag = true;
            out_size = st.st_size > 0 ? static_cast<uint64_t>(st.st_size) : 0u;
            out.file_count++;
            out.total_bytes += out_size;
            return true;
        }
        if (ioe) out_io_err = true;
        return false;
    };

    uint64_t sz_log = 0, sz_bak = 0, sz_stars = 0, sz_stars_bak = 0;
    stat_aux("LOG.CSV",   out.has_log,       sz_log);
    stat_aux("LOG.BAK",   out.has_bak,       sz_bak);
    stat_aux("STARS.TXT", out.has_stars,     sz_stars);
    stat_aux("STARS.BAK", out.has_stars_bak, sz_stars_bak);
    if (out_io_err) return false;

    /* Inspect LOG.CSV, falling back to LOG.BAK when missing or damaged */
    ParsedLogResult log_res{};
    if (out.has_log) {
        char full[176], rel[48];
        std::snprintf(rel, sizeof(rel), "GT/%08u/LOG.CSV", unsigned(id));
        if (join_path(full, sizeof(full), sd_root, rel)) {
            log_res = inspect_log_file(full, id);
            if (log_res.io_error) {
                out_io_err = true;
                return false;
            }
        }
    }

    if (log_res.valid) {
        std::snprintf(out.log_ver, sizeof(out.log_ver), "GT%u", log_res.version);
        std::snprintf(out.start, sizeof(out.start), "%s", log_res.start);
        out.duration_s = log_res.duration_s;
        out.findings   = log_res.findings;
        std::snprintf(out.status, sizeof(out.status), "%s", log_res.complete ? "complete" : "interrupted");
    } else {
        if (log_res.version >= 1u && log_res.version <= 4u) {
            std::snprintf(out.log_ver, sizeof(out.log_ver), "GT%u", log_res.version);
        }
        if (out.has_bak) {
            char full[176], rel[48];
            std::snprintf(rel, sizeof(rel), "GT/%08u/LOG.BAK", unsigned(id));
            if (join_path(full, sizeof(full), sd_root, rel)) {
                ParsedLogResult bak_res = inspect_log_file(full, id);
                if (bak_res.io_error) {
                    out_io_err = true;
                    return false;
                }
                if (bak_res.valid) {
                    std::snprintf(out.log_ver, sizeof(out.log_ver), "GT%u", bak_res.version);
                    std::snprintf(out.start, sizeof(out.start), "%s", bak_res.start);
                    out.duration_s = bak_res.duration_s;
                    out.findings   = bak_res.findings;
                    std::snprintf(out.status, sizeof(out.status), "backup_only");
                } else if (bak_res.version >= 1u && bak_res.version <= 4u && std::strcmp(out.log_ver, "UNKNOWN") == 0) {
                    std::snprintf(out.log_ver, sizeof(out.log_ver), "GT%u", bak_res.version);
                }
            }
        }
    }

    /* Count starred findings (prefer non-empty STARS.TXT, fallback to STARS.BAK per Milestone 1 recovery) */
    uint8_t* sbits = ws ? ws->star_bits : nullptr;
    const size_t sbits_len = ws ? Workspace::kStarBitBytes : 0u;
    if (out.has_stars && (sz_stars > 0u || !out.has_stars_bak)) {
        char full[176], rel[48];
        std::snprintf(rel, sizeof(rel), "GT/%08u/STARS.TXT", unsigned(id));
        if (join_path(full, sizeof(full), sd_root, rel)) {
            out.starred = count_stars_file(full, sbits, sbits_len, out_io_err);
            if (out_io_err) return false;
        }
    } else if (out.has_stars_bak) {
        char full[176], rel[48];
        std::snprintf(rel, sizeof(rel), "GT/%08u/STARS.BAK", unsigned(id));
        if (join_path(full, sizeof(full), sd_root, rel)) {
            out.starred = count_stars_file(full, sbits, sbits_len, out_io_err);
            if (out_io_err) return false;
        }
    }

    /* Sum legacy root media and M00..M47 bucket media sizes */
    auto scan_media_dir = [&](const char* sub_rel, bool allow_multipart) -> bool {
        char sub_path[176];
        if (!join_path(sub_path, sizeof(sub_path), sd_root, sub_rel)) return true;
        DIR* d = ::opendir(sub_path);
        if (!d) {
            if (errno != ENOENT && errno != ENOTDIR) {
                out_io_err = true;
                return false;
            }
            return true;
        }
        errno = 0;
        while (dirent* ent = ::readdir(d)) {
            uint32_t at = 0;
            if (match_media_filename(ent->d_name, allow_multipart, at) == ExtInvalid) continue;
            char fpath[208];
            const int n = std::snprintf(fpath, sizeof(fpath), "%s/%s", sub_path, ent->d_name);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(fpath)) continue;
            struct stat st{};
            bool ioe = false;
            if (is_regular_file(fpath, st, ioe)) {
                out.file_count++;
                out.total_bytes += (st.st_size > 0 ? static_cast<uint64_t>(st.st_size) : 0u);
            } else if (ioe) {
                out_io_err = true;
                ::closedir(d);
                return false;
            }
            errno = 0;
        }
        const int err = errno;
        ::closedir(d);
        if (err != 0) {
            out_io_err = true;
            return false;
        }
        return true;
    };

    if (!scan_media_dir(dir_rel, false)) return false;

    /* Check which M00..M47 subdirectories exist by scanning the session directory once */
    uint64_t bucket_mask = 0;
    DIR* sdir = ::opendir(dir_path);
    if (!sdir) {
        if (errno != ENOENT) out_io_err = true;
        return false;
    }
    errno = 0;
    while (dirent* ent = ::readdir(sdir)) {
        const char* nm = ent->d_name;
        if (nm[0] == 'M' && is_ascii_digit(nm[1]) && is_ascii_digit(nm[2]) && nm[3] == '\0') {
            const int b = (nm[1] - '0') * 10 + (nm[2] - '0');
            if (b >= 0 && b <= 47) bucket_mask |= (uint64_t(1) << b);
        }
    }
    const int serr = errno;
    ::closedir(sdir);
    if (serr != 0) {
        out_io_err = true;
        return false;
    }

    for (int b = 0; b <= 47; ++b) {
        if (!(bucket_mask & (uint64_t(1) << b))) continue;
        char mrel[40];
        std::snprintf(mrel, sizeof(mrel), "GT/%08u/M%02d", unsigned(id), b);
        if (!scan_media_dir(mrel, true)) return false;
    }

    return true;
}

inline int lstat_or_stat(const char* path, struct stat& st) {
    std::memset(&st, 0, sizeof(st));
#ifdef ESP_PLATFORM
    return ::stat(path, &st);
#else
    return ::lstat(path, &st);
#endif
}

inline bool compute_file_crc32(const char* path, uint32_t& out_crc, bool& out_missing, bool& out_io_err) {
    out_crc     = 0;
    out_missing = false;
    out_io_err  = false;
    struct stat st{};
    if (lstat_or_stat(path, st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) out_missing = true;
        else out_io_err = true;
        return false;
    }
    if (!S_ISREG(st.st_mode)) return false;

    std::FILE* fp = std::fopen(path, "rb");
    if (!fp) {
        if (errno == ENOENT || errno == ENOTDIR) out_missing = true;
        else out_io_err = true;
        return false;
    }
    uint8_t buf[512];
    uint32_t running = 0;
    while (const size_t n = std::fread(buf, 1u, sizeof(buf), fp)) {
        running = crc32_update(running, buf, n);
    }
    const bool ok = !std::ferror(fp);
    if (std::fclose(fp) != 0 || !ok) {
        out_io_err = true;
        return false;
    }
    out_crc = running;
    return true;
}

inline bool decode_row_for_delete(char* line, int num_cols,
                                  uint32_t& out_at, uint32_t& out_sources, uint32_t& out_findings) {
    if (!verify_csv_line_inplace(line)) return false;
    int v[capture::LogFields]{};
    if (num_cols > capture::LogFields) return false;
    const char* p = line;
    for (int i = 0; i < num_cols; ++i) {
        const bool neg = (((i >= 16 && i <= 18) || i >= 21) && *p == '-');
        if (neg) ++p;
        if (!is_ascii_digit(*p)) return false;
        int val = 0;
        do {
            val = val * 10 + (*p++ - '0');
            if (val > 99999) return false;
        } while (is_ascii_digit(*p));
        if (neg) val = -val;
        if (i >= 21 && (val < INT16_MIN || val > INT16_MAX)) return false;
        if (*p++ != (i == num_cols - 1 ? '\0' : ',')) return false;
        v[i] = val;
    }
    const int max_avail = (num_cols >= 21) ? 511 : (num_cols == 20 ? 255 : 31);
    if (v[0] < 0 || static_cast<uint32_t>(v[0]) >= kMaxSessionPartSec ||
        v[1] < 0 || v[1] > max_avail || v[2] < 0 || (v[2] & ~v[1]) != 0 ||
        v[3] > 1000 || v[4] > 10000 || v[5] > 100 || v[6] > 100 ||
        v[7] > 128 || v[8] > 128 || v[9] > 16 || v[10] > 16 ||
        v[11] > 100 || v[12] > 1 || v[13] > 1 || v[14] > 1 || v[15] < 0) {
        return false;
    }
    if (v[16] < -400 || v[16] > v[17] || v[17] > 3000 || v[18] < -700 || v[18] > 3800 ||
        (!(v[1] & 32) && (v[16] || v[17])) || (!(v[1] & 64) && v[18]) ||
        ((v[1] & 128) ? (v[19] < 30 || v[19] > 4000) : v[19] != 0) ||
        v[20] < 0 || v[20] > 50000 || (!(v[1] & 256) && v[20] != 0)) {
        return false;
    }
    out_at       = static_cast<uint32_t>(v[0]);
    out_sources  = static_cast<uint32_t>(v[2]);
    out_findings = static_cast<uint32_t>(v[15]);
    return true;
}

enum class DeleteLogStatus : uint8_t {
    Ok       = 0,
    NotFound = 1,
    Stale    = 2,
    BadReq   = 3,
    IoErr    = 4
};

struct DeleteLogCheck {
    DeleteLogStatus status     = DeleteLogStatus::BadReq;
    uint32_t        actual_crc = 0;
    const char*     reason     = "";
};

inline DeleteLogCheck inspect_log_for_delete(const char* sd_root, uint32_t hunt_id,
                                             uint32_t elapsed_s, uint32_t expected_crc) {
    DeleteLogCheck res{};
    char rel[48], dir_path[176], log_path[192], aux_path[192];
    std::snprintf(rel, sizeof(rel), "GT/%08u", unsigned(hunt_id));
    if (!join_path(dir_path, sizeof(dir_path), sd_root, rel)) {
        res.status = DeleteLogStatus::BadReq;
        res.reason = "path overflow";
        return res;
    }
    struct stat dst{};
    if (lstat_or_stat(dir_path, dst) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) {
            res.status = DeleteLogStatus::NotFound;
            res.reason = "hunt not found";
        } else {
            res.status = DeleteLogStatus::IoErr;
            res.reason = "cannot access hunt";
        }
        return res;
    }
    if (!S_ISDIR(dst.st_mode)) {
        res.status = DeleteLogStatus::NotFound;
        res.reason = "hunt not found";
        return res;
    }

    std::snprintf(rel, sizeof(rel), "GT/%08u/LOG.CSV", unsigned(hunt_id));
    if (!join_path(log_path, sizeof(log_path), sd_root, rel)) {
        res.status = DeleteLogStatus::BadReq;
        res.reason = "path overflow";
        return res;
    }

    bool missing = false, io_err = false;
    if (!compute_file_crc32(log_path, res.actual_crc, missing, io_err)) {
        if (missing) {
            res.status = DeleteLogStatus::NotFound;
            res.reason = "LOG.CSV not found";
        } else if (io_err) {
            res.status = DeleteLogStatus::IoErr;
            res.reason = "failed to read LOG.CSV";
        } else {
            res.status = DeleteLogStatus::BadReq;
            res.reason = "invalid LOG.CSV";
        }
        return res;
    }

    if (res.actual_crc != expected_crc) {
        res.status = DeleteLogStatus::Stale;
        res.reason = "LOG.CSV checksum mismatch";
        return res;
    }

    /* Reject unrecovered LOG.BAK or LOG.TMP */
    const char* recovery_names[2] = {"LOG.BAK", "LOG.TMP"};
    for (const char* rname : recovery_names) {
        std::snprintf(rel, sizeof(rel), "GT/%08u/%s", unsigned(hunt_id), rname);
        if (!join_path(aux_path, sizeof(aux_path), sd_root, rel)) {
            res.status = DeleteLogStatus::BadReq;
            res.reason = "path overflow";
            return res;
        }
        struct stat ast{};
        if (lstat_or_stat(aux_path, ast) == 0) {
            res.status = DeleteLogStatus::BadReq;
            res.reason = (rname[4] == 'B') ? "unrecovered LOG.BAK present" : "unrecovered LOG.TMP present";
            return res;
        }
        if (errno != ENOENT && errno != ENOTDIR) {
            res.status = DeleteLogStatus::IoErr;
            res.reason = "cannot check recovery files";
            return res;
        }
    }

    /* Full structural & per-line CRC-32 validation of LOG.CSV */
    std::FILE* fp = std::fopen(log_path, "rb");
    if (!fp) {
        res.status = (errno == ENOENT) ? DeleteLogStatus::NotFound : DeleteLogStatus::IoErr;
        res.reason = (errno == ENOENT) ? "LOG.CSV not found" : "failed to open LOG.CSV";
        return res;
    }

    char line[512];
    unsigned ver = 0, id = 0, dur = 0;
    char stamp[20]{};
    int num_cols = 0;
    if (!std::fgets(line, sizeof(line), fp) ||
        !verify_csv_line_inplace(line) ||
        std::sscanf(line, "GT%1u,%8u,%5u,%19[0-9: -]", &ver, &id, &dur, stamp) != 4 ||
        ver < 1u || ver > 4u || id != hunt_id || dur > kMaxSessionPartSec) {
        const bool ferr = std::ferror(fp) != 0;
        std::fclose(fp);
        res.status = ferr ? DeleteLogStatus::IoErr : DeleteLogStatus::BadReq;
        res.reason = ferr ? "failed to read LOG.CSV" : "damaged LOG.CSV header";
        return res;
    }
    if (!std::fgets(line, sizeof(line), fp) || !valid_column_header(line, ver, num_cols)) {
        const bool ferr = std::ferror(fp) != 0;
        std::fclose(fp);
        res.status = ferr ? DeleteLogStatus::IoErr : DeleteLogStatus::BadReq;
        res.reason = ferr ? "failed to read LOG.CSV" : "damaged LOG.CSV columns";
        return res;
    }

    uint32_t expected_sec = 0;
    uint32_t prev_findings = 0;
    bool complete = false;
    bool valid = true;
    bool found_finding = false;

    while (std::fgets(line, sizeof(line), fp)) {
        if (std::strcmp(line, "END\n") == 0) {
            complete = (std::fgetc(fp) == EOF) && !std::ferror(fp);
            break;
        }
        uint32_t at = 0, sources = 0, findings = 0;
        if (!decode_row_for_delete(line, num_cols, at, sources, findings) ||
            at != expected_sec ||
            findings != prev_findings + (sources ? 1u : 0u)) {
            valid = false;
            break;
        }
        if (at == elapsed_s && sources != 0u) {
            found_finding = true;
        }
        expected_sec  = at + 1u;
        prev_findings = findings;
    }
    const bool ferr = std::ferror(fp) != 0;
    std::fclose(fp);

    if (ferr) {
        res.status = DeleteLogStatus::IoErr;
        res.reason = "failed to verify LOG.CSV";
        return res;
    }
    if (!valid || !complete) {
        res.status = DeleteLogStatus::BadReq;
        res.reason = "log is damaged or incomplete";
        return res;
    }
    if (!found_finding) {
        res.status = DeleteLogStatus::NotFound;
        res.reason = "finding not found";
        return res;
    }

    res.status = DeleteLogStatus::Ok;
    res.reason = "";
    return res;
}

} // namespace detail

/* ==========================================================================
 * 7. Device Context & UI Snapshot Interfaces
 * ========================================================================== */

struct DeviceState {
    const char* sd_root              = "/sdcard";
    const char* fw_version           = "1.1.0";
    const char* device_id            = "TAB5-000000000000";
    bool        capture_active       = false;
    bool        sd_mounted           = false;
    uint8_t     batt_pct             = 0;     /* 0..100 */
    uint32_t    batt_mv              = 0;
    uint32_t    storage_epoch        = 1;
    uint32_t    uptime_s             = 0;
    uint32_t    now_ms               = 0;
    int32_t     cached_session_count = -1;    /* >= 0 to use fast count for STATUS; < 0 scans GT/ */
    void      (*on_sd_io_error)(void* ctx) = nullptr;
    void*       on_sd_io_ctx         = nullptr;
};

struct DeleteModalSnapshot {
    bool     active       = false;
    bool     committing   = false;
    uint32_t seq          = 0;   /* Monotonic non-zero ID of this confirmation request (0 = none) */
    uint32_t hunt_id      = 0;
    uint32_t elapsed_s    = 0;
    uint32_t file_count   = 0;
    uint32_t remaining_ms = 0;
    uint32_t total_ms     = kDeleteConfirmTimeoutMs;
};

struct UiSnapshot {
    BannerState         state                = BannerState::Hidden;
    uint32_t            file_offset          = 0;
    uint32_t            file_size            = 0;
    uint64_t            session_bytes_copied = 0;
    uint32_t            files_completed      = 0;
    bool                can_cancel           = false;
    uint32_t            state_since_ms       = 0;
    DeleteModalSnapshot delete_modal{};
};

enum class DeletePhase : uint8_t {
    Idle            = 0,
    LoadingSession  = 1,
    Previewing      = 2,
    AwaitingConfirm = 3,
    Committing      = 4
};

/* Typed result of the card task's last delete preview/commit (mirrors capture::DeleteOutcome). */
enum class DeleteOutcome : uint8_t {
    None     = 0,
    Ok       = 1,
    Stale    = 2,
    NoSd     = 3,
    NotFound = 4,
    BadReq   = 5,
    IoErr    = 6
};

struct DeleteBackend {
    void* ctx = nullptr;

    bool     (*review_delete_busy)(void* ctx) = nullptr;
    /* True while Review holds a completed memory-only "1 min test" (never touch it). */
    bool     (*is_temporary_review)(void* ctx) = nullptr;
    /* Lightweight physical card probe: present/readable + identity signature (0 = unknown). */
    bool     (*probe_card)(void* ctx, bool& mounted, uint64_t& card_sig) = nullptr;
    /* Typed outcome of the most recent card-task delete commit. */
    DeleteOutcome (*last_delete_outcome)(void* ctx) = nullptr;
    bool     (*card_loading)(void* ctx) = nullptr;
    uint32_t (*selected_session)(void* ctx) = nullptr;
    bool     (*selected_log_crc)(void* ctx, uint32_t id, uint32_t& out_crc, bool& out_complete) = nullptr;
    bool     (*last_card_error)(void* ctx, char* out_err, size_t cap) = nullptr;

    bool (*open_session)(void* ctx, uint32_t id) = nullptr;
    bool (*preview_delete)(void* ctx, uint32_t id, uint32_t at) = nullptr;
    bool (*get_delete_preview)(void* ctx, uint32_t& out_id, uint32_t& out_at,
                               uint32_t& out_files, uint32_t& out_findings) = nullptr;
    bool (*confirm_delete)(void* ctx, uint32_t id, uint32_t at) = nullptr;
    void (*cancel_delete)(void* ctx) = nullptr;

    void (*on_committed)(void* ctx, uint32_t hunt_id) = nullptr;
    void (*on_external_change)(void* ctx, uint32_t hunt_id) = nullptr;
    void (*emit_frame)(void* ctx, const uint8_t* frame, size_t len) = nullptr;
};

/* ==========================================================================
 * 8. !GTX Protocol v1/v2 State Machine & Engine
 * ========================================================================== */

class Engine {
    Workspace*    ws_               = nullptr;
    bool          owns_ws_          = false;

    bool          connected_        = false;
    uint8_t       proto_ver_        = kProtoVer;
    uint32_t      last_activity_ms_ = 0;
    TransferState transfer_         = TransferState::Idle;
    bool          ui_cancel_pending_= false;
    bool          eof_pending_      = false;
    uint32_t      eof_at_ms_        = 0;

    UiSnapshot    ui_{};
    bool          prev_capture_     = false;

    struct PendingDelete {
        DeletePhase phase            = DeletePhase::Idle;
        uint32_t    req_id           = 0;
        uint32_t    hunt_id          = 0;
        uint32_t    elapsed_s        = 0;
        uint32_t    expected_crc     = 0;
        uint32_t    storage_epoch    = 0;
        uint32_t    file_count       = 0;
        uint32_t    confirm_start_ms = 0;
        bool        user_confirmed   = false;
        bool        user_canceled    = false;
        bool        opened_session   = false;
        bool        disconnected     = false;
        uint32_t    modal_seq        = 0;
        uint64_t    card_sig         = 0;
        uint32_t    last_probe_ms    = 0;
    };
    PendingDelete del_{};
    DeleteBackend del_backend_{};
    uint32_t      modal_seq_counter_ = 0;

    uint32_t next_modal_seq() {
        ++modal_seq_counter_;
        if (modal_seq_counter_ == 0u) ++modal_seq_counter_;
        return modal_seq_counter_;
    }

    /* Single reusable read-only FILE* cache for O(1) sequential chunk streaming */
    std::FILE*    cached_fp_        = nullptr;
    char          cached_file_id_[80]{};
    uint32_t      cached_epoch_     = 0;
    uint32_t      cached_etag_      = 0;
    uint64_t      cached_size_      = 0;
    uint64_t      cached_pos_       = 0;

    static uint8_t device_flags(const DeviceState& dev, uint8_t extra = 0) {
        uint8_t f = extra;
        if (dev.capture_active) f |= kFlagCaptureActive;
        if (dev.sd_mounted)     f |= kFlagSdMounted;
        return f;
    }

    void set_banner(BannerState st, uint32_t now_ms) {
        if (ui_.state != st) {
            ui_.state = st;
            ui_.state_since_ms = now_ms;
        }
        ui_.can_cancel = (st == BannerState::Copying);
    }

    void clear_progress() {
        ui_.file_offset = 0;
        ui_.file_size   = 0;
        ui_.session_bytes_copied = 0;
        ui_.files_completed      = 0;
        eof_pending_ = false;
    }

    void notify_sd_io_error(const DeviceState& dev) {
        release_cached_file();
        if (dev.on_sd_io_error) {
            dev.on_sd_io_error(dev.on_sd_io_ctx);
        }
        set_banner(BannerState::CheckCard, dev.now_ms);
    }

    size_t send_error(uint8_t* out_frame, size_t out_cap, uint32_t req_id, Status st,
                      const char* reason, const DeviceState& dev,
                      uint32_t arg0 = 0, uint32_t arg1 = 0, bool force_sd_off = false,
                      uint8_t proto_override = 0u) {
        char msg[128];
        const int n = std::snprintf(msg, sizeof(msg), "%s: %s", status_name(st), reason ? reason : "");
        const uint32_t plen = (n > 0) ? static_cast<uint32_t>(std::min<size_t>(static_cast<size_t>(n), sizeof(msg) - 1u)) : 0u;
        FrameHeader hdr{};
        hdr.proto_ver   = proto_override ? proto_override : proto_ver_;
        hdr.msg_type    = static_cast<uint8_t>(MsgType::Error);
        hdr.status      = static_cast<uint8_t>(st);
        hdr.flags       = device_flags(dev);
        if (force_sd_off) hdr.flags &= static_cast<uint8_t>(~kFlagSdMounted);
        hdr.req_id      = req_id;
        hdr.payload_len = plen;
        hdr.arg0        = arg0;
        hdr.arg1        = arg1;
        return encode_frame(out_frame, out_cap, hdr, msg);
    }

    size_t send_ok(uint8_t* out_frame, size_t out_cap, MsgType type, uint32_t req_id,
                   const DeviceState& dev, const void* payload, uint32_t payload_len,
                   uint32_t arg0 = 0, uint32_t arg1 = 0, uint8_t extra_flags = 0,
                   uint8_t proto_override = 0u) {
        FrameHeader hdr{};
        hdr.proto_ver   = proto_override ? proto_override : proto_ver_;
        hdr.msg_type    = static_cast<uint8_t>(type);
        hdr.status      = static_cast<uint8_t>(Status::Ok);
        hdr.flags       = device_flags(dev, extra_flags);
        hdr.req_id      = req_id;
        hdr.payload_len = payload_len;
        hdr.arg0        = arg0;
        hdr.arg1        = arg1;
        return encode_frame(out_frame, out_cap, hdr, payload);
    }

    void clear_delete_modal() {
        ui_.delete_modal = {};
    }

    void clear_pending_delete(bool notify_external) {
        const uint32_t hunt_id = del_.hunt_id;
        const bool opened      = del_.opened_session;
        del_ = {};
        clear_delete_modal();
        if (transfer_ == TransferState::Busy) {
            transfer_ = TransferState::Idle;
        }
        if (notify_external && opened && del_backend_.on_external_change) {
            del_backend_.on_external_change(del_backend_.ctx, hunt_id);
        }
    }

    void emit_async_error(const DeviceState& dev, uint32_t req_id, Status st,
                          const char* reason, uint32_t arg0 = 0, uint32_t arg1 = 0,
                          bool force_sd_off = false) {
        if (!del_backend_.emit_frame) return;
        uint8_t frame[256];
        const size_t n = send_error(frame, sizeof(frame), req_id, st, reason, dev,
                                    arg0, arg1, force_sd_off, kProtoVer2);
        if (n > 0u) {
            del_backend_.emit_frame(del_backend_.ctx, frame, n);
        }
    }

    void emit_async_ack(const DeviceState& dev, uint32_t req_id) {
        if (!del_backend_.emit_frame) return;
        uint8_t frame[kHeaderSize + kCrcSize];
        const size_t n = send_ok(frame, sizeof(frame), MsgType::Ack, req_id, dev,
                                 nullptr, 0u, 0u, 0u, 0u, kProtoVer2);
        if (n > 0u) {
            del_backend_.emit_frame(del_backend_.ctx, frame, n);
        }
    }

    void abort_pending_delete(const DeviceState& dev, Status st, const char* reason,
                              bool do_cancel_backend, uint32_t arg0 = 0, uint32_t arg1 = 0,
                              bool force_sd_off = false) {
        if (del_.phase == DeletePhase::Idle) return;
        const uint32_t orig_req_id = del_.req_id;
        const bool silent          = del_.disconnected;
        if (do_cancel_backend && del_backend_.cancel_delete) {
            del_backend_.cancel_delete(del_backend_.ctx);
        }
        clear_pending_delete(true);
        last_activity_ms_ = dev.now_ms;
        if (!silent) {
            emit_async_error(dev, orig_req_id, st, reason, arg0, arg1, force_sd_off);
        }
    }

    /* Probe the physical card (presence + identity). On removal -> NO_SD, on a different card
     * (even one holding the same hunt number) -> STALE. Neither card is touched. */
    bool probe_pending_card(const DeviceState& dev) {
        if (!del_backend_.probe_card) return true;
        bool present  = false;
        uint64_t sig  = 0;
        const bool ok = del_backend_.probe_card(del_backend_.ctx, present, sig);
        del_.last_probe_ms = dev.now_ms;
        if (!ok || !present) {
            abort_pending_delete(dev, Status::NoSd, "microSD removed", true, 0u, 0u, true);
            set_banner(BannerState::CheckCard, dev.now_ms);
            return false;
        }
        if (sig != del_.card_sig) {
            abort_pending_delete(dev, Status::Stale, "microSD card changed", true);
            return false;
        }
        return true;
    }

    static Status status_for_outcome(DeleteOutcome o) {
        switch (o) {
            case DeleteOutcome::Ok:       return Status::Ok;
            case DeleteOutcome::Stale:    return Status::Stale;
            case DeleteOutcome::NoSd:     return Status::NoSd;
            case DeleteOutcome::NotFound: return Status::NotFound;
            case DeleteOutcome::BadReq:   return Status::BadReq;
            default:                      return Status::IoErr;
        }
    }

    bool collect_session_ids(const char* sd_root, uint32_t* ids, size_t max_ids, size_t& out_count, bool& out_io_err) {
        out_count  = 0;
        out_io_err = false;
        char gt_path[144];
        if (!detail::join_path(gt_path, sizeof(gt_path), sd_root, "GT")) return false;
        DIR* d = ::opendir(gt_path);
        if (!d) {
            if (errno == ENOENT || errno == ENOTDIR) return true; /* Empty card / no GT yet */
            out_io_err = true;
            return false;
        }
        errno = 0;
        while (dirent* ent = ::readdir(d)) {
            uint32_t sid = 0;
            if (!parse_session_id8(ent->d_name, sid)) continue;
            /* Check directory has LOG.CSV or LOG.BAK so non-session 8-digit dirs are ignored */
            char fpath[192];
            struct stat st{};
            bool has_gt_log = false;
            std::snprintf(fpath, sizeof(fpath), "%s/%08u/LOG.CSV", gt_path, unsigned(sid));
            if (::stat(fpath, &st) == 0 && S_ISREG(st.st_mode)) {
                has_gt_log = true;
            } else {
                std::snprintf(fpath, sizeof(fpath), "%s/%08u/LOG.BAK", gt_path, unsigned(sid));
                if (::stat(fpath, &st) == 0 && S_ISREG(st.st_mode)) {
                    has_gt_log = true;
                }
            }
            if (!has_gt_log) continue;

            /* Insert newest-first (descending ID) */
            size_t pos = out_count;
            while (pos > 0 && ids[pos - 1] < sid) {
                if (pos < max_ids) ids[pos] = ids[pos - 1];
                --pos;
            }
            if (pos < max_ids) ids[pos] = sid;
            if (out_count < max_ids) ++out_count;
            errno = 0;
        }
        const int err = errno;
        ::closedir(d);
        if (err != 0) {
            out_io_err = true;
            return false;
        }
        return true;
    }

    uint32_t count_sessions_for_status(const DeviceState& dev) {
        if (!dev.sd_mounted) return 0u;
        if (dev.cached_session_count >= 0) return static_cast<uint32_t>(dev.cached_session_count);
        size_t n = 0;
        bool ioe = false;
        if (!collect_session_ids(dev.sd_root, ws_->session_ids, Workspace::kMaxSessionIds, n, ioe)) {
            return 0u;
        }
        return static_cast<uint32_t>(n);
    }

    size_t handle_hello(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                        uint8_t* out_frame, size_t out_cap) {
        if (argc > 1) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "HELLO takes 0 or 1 arg", dev);
        }
        uint32_t client_ver = kProtoVer;
        if (argc == 1) {
            if (!parse_u32_decimal(argv[0], client_ver)) {
                return send_error(out_frame, out_cap, req_id, Status::UnsupportedVer,
                                  "supported proto=1,2", dev, kProtoVer2, 0u);
            }
            if (client_ver != kProtoVer && client_ver != kProtoVer2) {
                return send_error(out_frame, out_cap, req_id, Status::UnsupportedVer,
                                  "supported proto=1,2", dev, kProtoVer2, client_ver);
            }
        }
        if (client_ver == kProtoVer && del_.phase != DeletePhase::Idle) {
            if (del_.phase == DeletePhase::Committing) {
                return send_error(out_frame, out_cap, req_id, Status::Busy,
                                  "delete commit in progress", dev);
            }
            abort_pending_delete(dev, Status::Canceled, "canceled by HELLO 1", true);
        }
        connected_        = true;
        proto_ver_        = static_cast<uint8_t>(client_ver);
        last_activity_ms_ = dev.now_ms;
        if (ui_.state == BannerState::Hidden || ui_.state == BannerState::Disconnected) {
            set_banner(BannerState::Connected, dev.now_ms);
        }

        const char* caps = (proto_ver_ == kProtoVer2)
                               ? "RESUME,PAGINATE,CRC32,DELETE_V2"
                               : "READONLY,RESUME,PAGINATE,CRC32,DELETE_V2";
        char* p = reinterpret_cast<char*>(ws_->payload_buf);
        const int n = std::snprintf(
            p, kMaxPayload,
            "proto=%u\n"
            "fw=%s\n"
            "device=GhostTrap-Tab5\n"
            "id=%s\n"
            "max_chunk=%u\n"
            "caps=%s\n",
            unsigned(proto_ver_),
            dev.fw_version ? dev.fw_version : "1.1.0",
            dev.device_id ? dev.device_id : "TAB5-000000000000",
            unsigned(kMaxPayload),
            caps);
        const uint32_t plen = (n > 0) ? static_cast<uint32_t>(std::min<size_t>(static_cast<size_t>(n), kMaxPayload)) : 0u;
        return send_ok(out_frame, out_cap, MsgType::Hello, req_id, dev, p, plen, proto_ver_, kMaxPayload);
    }

    size_t handle_status(uint32_t req_id, int argc, const DeviceState& dev,
                         uint8_t* out_frame, size_t out_cap) {
        if (argc != 0) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "STATUS takes no args", dev);
        }
        connected_        = true;
        last_activity_ms_ = dev.now_ms;
        if (ui_.state == BannerState::Hidden || ui_.state == BannerState::Disconnected) {
            set_banner(BannerState::Connected, dev.now_ms);
        }

        const uint32_t sess_cnt = count_sessions_for_status(dev);
        const uint32_t pct      = dev.batt_pct > 100u ? 100u : dev.batt_pct;
        char* p = reinterpret_cast<char*>(ws_->payload_buf);
        const int n = std::snprintf(
            p, kMaxPayload,
            "capture=%u\n"
            "sd=%u\n"
            "batt_pct=%u\n"
            "batt_mv=%u\n"
            "sessions=%u\n"
            "epoch=%u\n"
            "transfer=%s\n"
            "uptime_s=%u\n",
            dev.capture_active ? 1u : 0u,
            dev.sd_mounted ? 1u : 0u,
            unsigned(pct),
            unsigned(dev.batt_mv),
            unsigned(sess_cnt),
            unsigned(dev.storage_epoch),
            transfer_state_name(transfer_),
            unsigned(dev.uptime_s));
        const uint32_t plen = (n > 0) ? static_cast<uint32_t>(std::min<size_t>(static_cast<size_t>(n), kMaxPayload)) : 0u;
        return send_ok(out_frame, out_cap, MsgType::Status, req_id, dev, p, plen, dev.storage_epoch, sess_cnt);
    }

    size_t handle_cancel(uint32_t req_id, int argc, const DeviceState& dev,
                         uint8_t* out_frame, size_t out_cap) {
        if (argc != 0) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "CANCEL takes no args", dev);
        }
        if (del_.phase != DeletePhase::Idle) {
            if (del_.phase == DeletePhase::Committing) {
                return send_error(out_frame, out_cap, req_id, Status::Busy,
                                  "delete commit in progress", dev);
            }
            abort_pending_delete(dev, Status::Canceled, "canceled by host", true);
        }
        connected_         = true;
        last_activity_ms_  = dev.now_ms;
        release_cached_file();
        ui_cancel_pending_ = false;
        transfer_          = TransferState::Idle;
        clear_progress();
        if (ui_.state == BannerState::Copying || ui_.state == BannerState::Hidden ||
            ui_.state == BannerState::Disconnected) {
            set_banner(BannerState::Connected, dev.now_ms);
        }
        return send_ok(out_frame, out_cap, MsgType::Ack, req_id, dev, nullptr, 0u, 0u, 0u);
    }

    size_t handle_bye(uint32_t req_id, int argc, const DeviceState& dev,
                      uint8_t* out_frame, size_t out_cap) {
        if (argc != 0) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "BYE takes no args", dev);
        }
        if (del_.phase != DeletePhase::Idle) {
            if (del_.phase == DeletePhase::Committing) {
                return send_error(out_frame, out_cap, req_id, Status::Busy,
                                  "delete commit in progress", dev);
            }
            abort_pending_delete(dev, Status::Canceled, "canceled by BYE", true);
        }
        release_cached_file();
        connected_         = false;
        proto_ver_         = kProtoVer;
        ui_cancel_pending_ = false;
        transfer_          = TransferState::Idle;
        clear_progress();
        set_banner(BannerState::Disconnected, dev.now_ms);
        return send_ok(out_frame, out_cap, MsgType::Ack, req_id, dev, nullptr, 0u, 0u, 0u);
    }

    bool check_data_preconditions(uint32_t req_id, const DeviceState& dev,
                                  uint8_t* out_frame, size_t out_cap, size_t& out_len) {
        connected_        = true;
        last_activity_ms_ = dev.now_ms;
        if (del_.phase != DeletePhase::Idle) {
            out_len = send_error(out_frame, out_cap, req_id, Status::Busy,
                                 "delete confirmation pending", dev);
            return false;
        }
        if (dev.capture_active) {
            release_cached_file();
            transfer_ = TransferState::Idle;
            set_banner(BannerState::HuntActive, dev.now_ms);
            out_len = send_error(out_frame, out_cap, req_id, Status::Busy, "capture active", dev);
            return false;
        }
        if (!dev.sd_mounted) {
            release_cached_file();
            transfer_ = TransferState::Idle;
            set_banner(BannerState::CheckCard, dev.now_ms);
            out_len = send_error(out_frame, out_cap, req_id, Status::NoSd, "microSD not mounted", dev);
            return false;
        }
        if (ui_.state == BannerState::Hidden || ui_.state == BannerState::Disconnected ||
            ui_.state == BannerState::CheckCard || ui_.state == BannerState::HuntActive) {
            set_banner(BannerState::Connected, dev.now_ms);
        }
        return true;
    }

    size_t handle_del_finding(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                              uint8_t* out_frame, size_t out_cap) {
        /* Keep every v1 session strictly read-only. */
        if (proto_ver_ != kProtoVer2) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq,
                              "DEL_FINDING requires protocol v2", dev);
        }
        connected_        = true;
        last_activity_ms_ = dev.now_ms;

        /* Repeated DEL_FINDING while another USB delete is pending -> BUSY without canceling. */
        if (del_.phase != DeletePhase::Idle) {
            return send_error(out_frame, out_cap, req_id, Status::Busy,
                              "delete confirmation pending", dev);
        }

        /* Strict argument validation: exact 3 tokens <hunt8> <elapsed_s> <log_crc32>. */
        if (argc != 3) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq,
                              "DEL_FINDING requires hunt8 elapsed_s log_crc32", dev);
        }
        uint32_t hunt_id = 0;
        if (!parse_session_id8(argv[0], hunt_id) || hunt_id == 0xFFFFFFFFu) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid hunt8", dev);
        }
        uint32_t elapsed_s = 0;
        if (!parse_u32_decimal(argv[1], elapsed_s) || elapsed_s >= kMaxSessionPartSec) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid elapsed_s", dev);
        }
        uint32_t expected_crc = 0;
        if (!parse_upper_hex8(argv[2], expected_crc)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid log_crc32", dev);
        }

        /* Preconditions: capture active, local Review delete/card busy, SD mount. */
        if (dev.capture_active) {
            release_cached_file();
            transfer_ = TransferState::Idle;
            set_banner(BannerState::HuntActive, dev.now_ms);
            return send_error(out_frame, out_cap, req_id, Status::Busy, "capture active", dev);
        }
        /* A completed memory-only "1 min test" lives only in Review RAM: opening a saved hunt
         * would discard it, so refuse BEFORE touching the Review selection. */
        if (del_backend_.is_temporary_review && del_backend_.is_temporary_review(del_backend_.ctx)) {
            return send_error(out_frame, out_cap, req_id, Status::Busy, "memory-only test in Review", dev);
        }
        if (del_backend_.review_delete_busy && del_backend_.review_delete_busy(del_backend_.ctx)) {
            return send_error(out_frame, out_cap, req_id, Status::Busy, "local delete active", dev);
        }
        if (del_backend_.card_loading && del_backend_.card_loading(del_backend_.ctx)) {
            return send_error(out_frame, out_cap, req_id, Status::Busy, "storage busy", dev);
        }
        if (!dev.sd_mounted) {
            release_cached_file();
            transfer_ = TransferState::Idle;
            set_banner(BannerState::CheckCard, dev.now_ms);
            return send_error(out_frame, out_cap, req_id, Status::NoSd, "microSD not mounted", dev);
        }

        /* Close any cached USB FILE* read handle before inspecting or changing a hunt. */
        release_cached_file();

        /* Record the physical card identity so a removal or swap during the wait is detected. */
        uint64_t card_sig = 0;
        if (del_backend_.probe_card) {
            bool present = false;
            if (!del_backend_.probe_card(del_backend_.ctx, present, card_sig) || !present) {
                transfer_ = TransferState::Idle;
                set_banner(BannerState::CheckCard, dev.now_ms);
                return send_error(out_frame, out_cap, req_id, Status::NoSd, "microSD not mounted", dev,
                                  0u, 0u, true);
            }
        }

        const detail::DeleteLogCheck chk = detail::inspect_log_for_delete(
            sd_root_or(dev), hunt_id, elapsed_s, expected_crc);
        if (chk.status == detail::DeleteLogStatus::NotFound) {
            return send_error(out_frame, out_cap, req_id, Status::NotFound, chk.reason, dev);
        }
        if (chk.status == detail::DeleteLogStatus::Stale) {
            return send_error(out_frame, out_cap, req_id, Status::Stale, chk.reason, dev,
                              expected_crc, chk.actual_crc);
        }
        if (chk.status == detail::DeleteLogStatus::IoErr) {
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, chk.reason, dev, 0u, 0u, true);
        }
        if (chk.status != detail::DeleteLogStatus::Ok) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, chk.reason, dev);
        }

        if (!del_backend_.open_session || !del_backend_.preview_delete ||
            !del_backend_.get_delete_preview || !del_backend_.confirm_delete ||
            !del_backend_.cancel_delete || !del_backend_.card_loading ||
            !del_backend_.selected_session || !del_backend_.emit_frame) {
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "delete backend unavailable", dev);
        }

        del_ = {};
        del_.req_id        = req_id;
        del_.hunt_id       = hunt_id;
        del_.elapsed_s     = elapsed_s;
        del_.expected_crc  = expected_crc;
        del_.storage_epoch = dev.storage_epoch;
        del_.card_sig      = card_sig;
        del_.last_probe_ms = dev.now_ms;

        bool already_loaded = false;
        if (del_backend_.selected_session(del_backend_.ctx) == hunt_id && del_backend_.selected_log_crc) {
            uint32_t sel_crc = 0;
            bool sel_complete = false;
            if (del_backend_.selected_log_crc(del_backend_.ctx, hunt_id, sel_crc, sel_complete) &&
                sel_complete && sel_crc == expected_crc) {
                already_loaded = true;
            }
        }

        if (already_loaded) {
            if (!del_backend_.preview_delete(del_backend_.ctx, hunt_id, elapsed_s)) {
                del_ = {};
                return send_error(out_frame, out_cap, req_id, Status::Busy, "cannot start delete preview", dev);
            }
            del_.phase = DeletePhase::Previewing;
        } else {
            if (!del_backend_.open_session(del_backend_.ctx, hunt_id)) {
                del_ = {};
                return send_error(out_frame, out_cap, req_id, Status::Busy, "cannot open hunt", dev);
            }
            del_.phase = DeletePhase::LoadingSession;
            del_.opened_session = true;
        }

        transfer_ = TransferState::Busy;
        /* A finished READ must not settle the banner/transfer back to idle while deleting. */
        eof_pending_ = false;
        if (ui_.state == BannerState::Hidden || ui_.state == BannerState::Disconnected ||
            ui_.state == BannerState::CheckCard || ui_.state == BannerState::HuntActive ||
            ui_.state == BannerState::Copying || ui_.state == BannerState::Complete) {
            set_banner(BannerState::Connected, dev.now_ms);
        }
        /* Non-blocking: send ONE final reply asynchronously once confirmed/canceled/failed. */
        return 0u;
    }

    void tick_pending_delete(const DeviceState& dev, bool usb_connected) {
        if (del_.phase == DeletePhase::Idle) return;

        /* 1. Physical USB disconnect */
        if (!usb_connected) {
            if (del_.phase != DeletePhase::Committing) {
                if (del_backend_.cancel_delete) del_backend_.cancel_delete(del_backend_.ctx);
                clear_pending_delete(true);
                return;
            }
            /* Commit already running on card task: finish quietly without emitting frames */
            del_.disconnected = true;
        }

        /* 2. Active capture started while waiting for load/preview/confirmation */
        if (dev.capture_active && del_.phase != DeletePhase::Committing) {
            abort_pending_delete(dev, Status::Busy, "capture active", true);
            set_banner(BannerState::HuntActive, dev.now_ms);
            return;
        }

        /* 3. Card removed while waiting for load/preview/confirmation */
        if (!dev.sd_mounted && del_.phase != DeletePhase::Committing) {
            abort_pending_delete(dev, Status::NoSd, "microSD not mounted", true, 0u, 0u, true);
            set_banner(BannerState::CheckCard, dev.now_ms);
            return;
        }

        /* 4. Storage epoch changed externally while waiting for load/preview/confirmation */
        if (dev.storage_epoch != del_.storage_epoch && del_.phase != DeletePhase::Committing) {
            abort_pending_delete(dev, Status::Stale, "storage changed", true);
            return;
        }

        /* 5. Periodic lightweight card probe: catches a pulled or swapped card without waiting
         *    for another SD operation to fail (the hunt number alone proves nothing). */
        if (del_.phase != DeletePhase::Committing &&
            static_cast<uint32_t>(dev.now_ms - del_.last_probe_ms) >= kCardProbeIntervalMs) {
            if (!probe_pending_card(dev)) return;
        }

        if (del_.phase == DeletePhase::LoadingSession) {
            if (del_backend_.card_loading(del_backend_.ctx)) return;
            char err[64]{};
            if (del_backend_.last_card_error && del_backend_.last_card_error(del_backend_.ctx, err, sizeof(err))) {
                abort_pending_delete(dev, dev.sd_mounted ? Status::IoErr : Status::NoSd,
                                     err[0] ? err : "failed to open hunt", false, 0u, 0u, !dev.sd_mounted);
                return;
            }
            if (del_backend_.selected_session(del_backend_.ctx) != del_.hunt_id) {
                abort_pending_delete(dev, Status::IoErr, "hunt did not load", false);
                return;
            }
            if (del_backend_.selected_log_crc) {
                uint32_t sel_crc = 0;
                bool sel_complete = false;
                if (!del_backend_.selected_log_crc(del_backend_.ctx, del_.hunt_id, sel_crc, sel_complete)) {
                    abort_pending_delete(dev, Status::IoErr, "cannot read hunt checksum", false);
                    return;
                }
                if (sel_crc != del_.expected_crc) {
                    abort_pending_delete(dev, Status::Stale, "LOG.CSV checksum mismatch", false,
                                         del_.expected_crc, sel_crc);
                    return;
                }
                if (!sel_complete) {
                    abort_pending_delete(dev, Status::BadReq, "log is damaged or incomplete", false);
                    return;
                }
            }
            release_cached_file();
            if (!del_backend_.preview_delete(del_backend_.ctx, del_.hunt_id, del_.elapsed_s)) {
                abort_pending_delete(dev, Status::NotFound, "finding not found", false);
                return;
            }
            del_.phase = DeletePhase::Previewing;
            return;
        }

        if (del_.phase == DeletePhase::Previewing) {
            if (del_backend_.card_loading(del_backend_.ctx)) return;
            char err[64]{};
            const bool has_err = del_backend_.last_card_error &&
                                 del_backend_.last_card_error(del_backend_.ctx, err, sizeof(err));
            uint32_t pid = 0, pat = 0, pfiles = 0, pfindings = 0;
            const bool got_preview = !has_err &&
                                     del_backend_.get_delete_preview(del_backend_.ctx, pid, pat, pfiles, pfindings) &&
                                     pid == del_.hunt_id && pat == del_.elapsed_s && pfindings == 1u;
            if (!got_preview) {
                if (!dev.sd_mounted) {
                    abort_pending_delete(dev, Status::NoSd, "microSD not mounted", true, 0u, 0u, true);
                    set_banner(BannerState::CheckCard, dev.now_ms);
                    return;
                }
                /* Re-check LOG.CSV to distinguish STALE vs damaged/invalid finding media */
                char rel[48], log_path[192];
                std::snprintf(rel, sizeof(rel), "GT/%08u/LOG.CSV", unsigned(del_.hunt_id));
                uint32_t cur_crc = 0;
                bool missing = false, io_err = false;
                if (detail::join_path(log_path, sizeof(log_path), sd_root_or(dev), rel) &&
                    detail::compute_file_crc32(log_path, cur_crc, missing, io_err) &&
                    cur_crc != del_.expected_crc) {
                    abort_pending_delete(dev, Status::Stale, "LOG.CSV checksum mismatch", true,
                                         del_.expected_crc, cur_crc);
                    return;
                }
                if (io_err) {
                    notify_sd_io_error(dev);
                    abort_pending_delete(dev, Status::IoErr, "preview I/O error", true, 0u, 0u, true);
                    return;
                }
                abort_pending_delete(dev, Status::BadReq,
                                     err[0] ? err : "cannot verify finding files", true);
                return;
            }
            del_.file_count       = pfiles;
            del_.confirm_start_ms = dev.now_ms;
            del_.user_confirmed   = false;
            del_.user_canceled    = false;
            del_.phase            = DeletePhase::AwaitingConfirm;
            del_.modal_seq        = next_modal_seq();

            ui_.delete_modal.active       = true;
            ui_.delete_modal.committing   = false;
            ui_.delete_modal.seq          = del_.modal_seq;
            ui_.delete_modal.hunt_id      = del_.hunt_id;
            ui_.delete_modal.elapsed_s    = del_.elapsed_s;
            ui_.delete_modal.file_count   = del_.file_count;
            ui_.delete_modal.remaining_ms = kDeleteConfirmTimeoutMs;
            ui_.delete_modal.total_ms     = kDeleteConfirmTimeoutMs;
            return;
        }

        if (del_.phase == DeletePhase::AwaitingConfirm) {
            if (del_.user_canceled) {
                abort_pending_delete(dev, Status::Canceled, "canceled on device", true);
                return;
            }
            const uint32_t waited = static_cast<uint32_t>(dev.now_ms - del_.confirm_start_ms);
            if (waited >= kDeleteConfirmTimeoutMs) {
                abort_pending_delete(dev, Status::Canceled, "confirmation timed out", true);
                return;
            }
            if (del_.user_confirmed) {
                /* Recheck preview, card mount, storage_epoch, and exact LOG.CSV CRC-32 BEFORE commit! */
                release_cached_file();
                if (!dev.sd_mounted) {
                    abort_pending_delete(dev, Status::NoSd, "microSD not mounted", true, 0u, 0u, true);
                    set_banner(BannerState::CheckCard, dev.now_ms);
                    return;
                }
                if (dev.storage_epoch != del_.storage_epoch) {
                    abort_pending_delete(dev, Status::Stale, "storage changed", true);
                    return;
                }
                uint32_t pid = 0, pat = 0, pfiles = 0, pfindings = 0;
                if (!del_backend_.get_delete_preview(del_backend_.ctx, pid, pat, pfiles, pfindings) ||
                    pid != del_.hunt_id || pat != del_.elapsed_s || pfindings != 1u) {
                    abort_pending_delete(dev, Status::Stale, "delete preview invalidated", true);
                    return;
                }
                char rel[48], log_path[192];
                std::snprintf(rel, sizeof(rel), "GT/%08u/LOG.CSV", unsigned(del_.hunt_id));
                uint32_t cur_crc = 0;
                bool missing = false, io_err = false;
                if (!detail::join_path(log_path, sizeof(log_path), sd_root_or(dev), rel) ||
                    !detail::compute_file_crc32(log_path, cur_crc, missing, io_err)) {
                    if (missing) {
                        abort_pending_delete(dev, Status::Stale, "LOG.CSV removed", true, del_.expected_crc, 0u);
                    } else {
                        notify_sd_io_error(dev);
                        abort_pending_delete(dev, Status::IoErr, "failed to recheck LOG.CSV", true, 0u, 0u, true);
                    }
                    return;
                }
                if (cur_crc != del_.expected_crc) {
                    abort_pending_delete(dev, Status::Stale, "LOG.CSV changed before commit", true,
                                         del_.expected_crc, cur_crc);
                    return;
                }
                /* Final physical card presence + identity recheck right before the commit. */
                if (!probe_pending_card(dev)) return;
                if (!del_backend_.confirm_delete(del_backend_.ctx, del_.hunt_id, del_.elapsed_s)) {
                    abort_pending_delete(dev, Status::Stale, "cannot start delete commit", true);
                    return;
                }
                del_.phase                  = DeletePhase::Committing;
                ui_.delete_modal.committing = true;
                return;
            }
            ui_.delete_modal.remaining_ms = kDeleteConfirmTimeoutMs - waited;
            return;
        }

        if (del_.phase == DeletePhase::Committing) {
            if (del_backend_.card_loading(del_backend_.ctx)) return;
            char err[64]{};
            const bool has_err = del_backend_.last_card_error &&
                                 del_backend_.last_card_error(del_backend_.ctx, err, sizeof(err));
            const uint32_t orig_req_id = del_.req_id;
            const uint32_t hunt_id     = del_.hunt_id;
            const bool silent          = del_.disconnected;

            /* Typed card-task outcome (never parse error text). Legacy backends fall back to
             * "any card error -> IO_ERR". */
            DeleteOutcome outcome = del_backend_.last_delete_outcome
                                        ? del_backend_.last_delete_outcome(del_backend_.ctx)
                                        : DeleteOutcome::None;
            if (outcome == DeleteOutcome::None) {
                outcome = has_err ? DeleteOutcome::IoErr : DeleteOutcome::Ok;
            }

            if (outcome != DeleteOutcome::Ok) {
                const Status st   = status_for_outcome(outcome);
                const bool sd_off = (st == Status::NoSd) || !dev.sd_mounted;
                clear_pending_delete(true);
                last_activity_ms_ = dev.now_ms;
                if (!silent) {
                    emit_async_error(dev, orig_req_id, st, err[0] ? err : "delete commit failed",
                                     0u, 0u, sd_off);
                }
                if (sd_off) set_banner(BannerState::CheckCard, dev.now_ms);
                return;
            }

            /* Commit succeeded: bump epoch & refresh Review, then emit ONE empty v2 ACK! */
            clear_pending_delete(false);
            last_activity_ms_ = dev.now_ms;
            if (del_backend_.on_committed) {
                del_backend_.on_committed(del_backend_.ctx, hunt_id);
            }
            if (!silent) {
                emit_async_ack(dev, orig_req_id);
            }
            return;
        }
    }

    size_t handle_list(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                       uint8_t* out_frame, size_t out_cap) {
        size_t err_len = 0;
        if (!check_data_preconditions(req_id, dev, out_frame, out_cap, err_len)) return err_len;
        if (argc > 1) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "LIST takes 0 or 1 arg", dev);
        }
        uint32_t cursor = 0;
        if (argc == 1 && !parse_u32_decimal(argv[0], cursor)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid cursor", dev);
        }

        size_t total = 0;
        bool ioe = false;
        if (!collect_session_ids(dev.sd_root, ws_->session_ids, Workspace::kMaxSessionIds, total, ioe)) {
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "failed to scan GT directory", dev, 0, 0, true);
        }

        char* out = reinterpret_cast<char*>(ws_->payload_buf);
        size_t pos = 0;
        uint32_t next_cursor = 0;
        uint8_t extra_flags = 0;

        for (size_t idx = cursor; idx < total; ++idx) {
            SessionMeta meta{};
            bool mio = false;
            if (!detail::inspect_session_meta(dev.sd_root, ws_->session_ids[idx], ws_, meta, mio)) {
                if (mio) {
                    notify_sd_io_error(dev);
                    return send_error(out_frame, out_cap, req_id, Status::IoErr, "session read error", dev, 0, 0, true);
                }
                continue;
            }
            char line[160];
            const int n = std::snprintf(
                line, sizeof(line),
                "%08u\t%s\t%s\t%u\t%u\t%u\t%s\t%u\t%llu\n",
                unsigned(meta.id),
                meta.log_ver,
                meta.start,
                unsigned(meta.duration_s),
                unsigned(meta.findings),
                unsigned(meta.starred),
                meta.status,
                meta.has_bak ? 1u : 0u,
                static_cast<unsigned long long>(meta.total_bytes));
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(line)) continue;
            if (pos + static_cast<size_t>(n) > kMaxPayload) {
                extra_flags |= kFlagMoreChunks;
                next_cursor = static_cast<uint32_t>(idx);
                break;
            }
            std::memcpy(out + pos, line, static_cast<size_t>(n));
            pos += static_cast<size_t>(n);
        }

        return send_ok(out_frame, out_cap, MsgType::List, req_id, dev, out,
                       static_cast<uint32_t>(pos), dev.storage_epoch, next_cursor, extra_flags);
    }

    size_t handle_session(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                          uint8_t* out_frame, size_t out_cap) {
        size_t err_len = 0;
        if (!check_data_preconditions(req_id, dev, out_frame, out_cap, err_len)) return err_len;
        if (argc != 1) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "SESSION requires 8-digit id", dev);
        }
        uint32_t sid = 0;
        if (!parse_session_id8(argv[0], sid)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid session id", dev);
        }

        SessionMeta meta{};
        bool ioe = false;
        if (!detail::inspect_session_meta(dev.sd_root, sid, ws_, meta, ioe)) {
            if (ioe) {
                notify_sd_io_error(dev);
                return send_error(out_frame, out_cap, req_id, Status::IoErr, "session read error", dev, 0, 0, true);
            }
            return send_error(out_frame, out_cap, req_id, Status::NotFound, "session not found", dev);
        }

        char* out = reinterpret_cast<char*>(ws_->payload_buf);
        const int n = std::snprintf(
            out, kMaxPayload,
            "id=%08u\n"
            "log_ver=%s\n"
            "start=%s\n"
            "duration_s=%u\n"
            "findings=%u\n"
            "starred=%u\n"
            "status=%s\n"
            "has_log=%u\n"
            "has_bak=%u\n"
            "has_stars=%u\n"
            "has_stars_bak=%u\n"
            "file_count=%u\n"
            "total_bytes=%llu\n"
            "epoch=%u\n",
            unsigned(meta.id),
            meta.log_ver,
            meta.start,
            unsigned(meta.duration_s),
            unsigned(meta.findings),
            unsigned(meta.starred),
            meta.status,
            meta.has_log ? 1u : 0u,
            meta.has_bak ? 1u : 0u,
            meta.has_stars ? 1u : 0u,
            meta.has_stars_bak ? 1u : 0u,
            unsigned(meta.file_count),
            static_cast<unsigned long long>(meta.total_bytes),
            unsigned(dev.storage_epoch));
        const uint32_t plen = (n > 0) ? static_cast<uint32_t>(std::min<size_t>(static_cast<size_t>(n), kMaxPayload)) : 0u;
        return send_ok(out_frame, out_cap, MsgType::Session, req_id, dev, out, plen,
                       dev.storage_epoch, meta.file_count);
    }

    size_t handle_files(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                        uint8_t* out_frame, size_t out_cap) {
        size_t err_len = 0;
        if (!check_data_preconditions(req_id, dev, out_frame, out_cap, err_len)) return err_len;
        if (argc < 1 || argc > 2) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "FILES requires id [cursor]", dev);
        }
        uint32_t sid = 0;
        if (!parse_session_id8(argv[0], sid)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid session id", dev);
        }
        uint32_t cursor = 0;
        if (argc == 2 && !parse_u32_decimal(argv[1], cursor)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid cursor", dev);
        }

        char dir_rel[32], dir_path[160];
        std::snprintf(dir_rel, sizeof(dir_rel), "GT/%08u", unsigned(sid));
        if (!detail::join_path(dir_path, sizeof(dir_path), sd_root_or(dev), dir_rel)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "path overflow", dev);
        }
        struct stat dst{};
        if (::stat(dir_path, &dst) != 0) {
            if (errno != ENOENT && errno != ENOTDIR) {
                notify_sd_io_error(dev);
                return send_error(out_frame, out_cap, req_id, Status::IoErr, "cannot access session", dev, 0, 0, true);
            }
            return send_error(out_frame, out_cap, req_id, Status::NotFound, "session not found", dev);
        }
        if (!S_ISDIR(dst.st_mode)) {
            return send_error(out_frame, out_cap, req_id, Status::NotFound, "session not found", dev);
        }

        char* out = reinterpret_cast<char*>(ws_->payload_buf);
        size_t pos = 0;
        uint32_t seen = 0;
        bool full = false;
        uint32_t next_cursor = 0;
        uint8_t extra_flags = 0;
        bool io_err = false;

        auto emit_file = [&](const char* file_id, const char* rel_path, const char* full_path, const char* kind) -> bool {
            if (seen < cursor) {
                ++seen;
                return true;
            }
            if (full) {
                /* We already filled the page and now proved at least 1 more file exists */
                extra_flags |= kFlagMoreChunks;
                next_cursor = seen;
                return false;
            }
            struct stat st{};
            bool ioe = false;
            if (!detail::is_regular_file(full_path, st, ioe)) {
                if (ioe) {
                    io_err = true;
                    return false;
                }
                return true;
            }
            const uint64_t fsz   = st.st_size > 0 ? static_cast<uint64_t>(st.st_size) : 0u;
            const uint64_t mtime = st.st_mtime > 0 ? static_cast<uint64_t>(st.st_mtime) : 0u;
            const uint32_t etag  = compute_etag(dev.storage_epoch, fsz, mtime, file_id);
            char line[192];
            const int n = std::snprintf(
                line, sizeof(line),
                "%s\t%s\t%llu\t%llu\t%08X\t%s\n",
                file_id, rel_path,
                static_cast<unsigned long long>(fsz),
                static_cast<unsigned long long>(mtime),
                unsigned(etag),
                kind);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(line)) return true;
            if (pos + static_cast<size_t>(n) > kMaxPayload) {
                extra_flags |= kFlagMoreChunks;
                next_cursor = seen;
                full = true;
                return false;
            }
            std::memcpy(out + pos, line, static_cast<size_t>(n));
            pos += static_cast<size_t>(n);
            ++seen;
            return true;
        };

        /* 1. Session metadata files in canonical order */
        struct AuxSpec { const char* name; const char* kind; };
        static constexpr AuxSpec kAux[4] = {
            {"LOG.CSV",   "log"},
            {"LOG.BAK",   "log_bak"},
            {"STARS.TXT", "stars"},
            {"STARS.BAK", "stars_bak"},
        };
        for (const auto& a : kAux) {
            char fid[48], rel[48], fpath[192];
            std::snprintf(fid, sizeof(fid), "S/%08u/%s", unsigned(sid), a.name);
            std::snprintf(rel, sizeof(rel), "GT/%08u/%s", unsigned(sid), a.name);
            if (!detail::join_path(fpath, sizeof(fpath), sd_root_or(dev), rel)) continue;
            struct stat st{};
            bool ioe = false;
            if (!detail::is_regular_file(fpath, st, ioe)) {
                if (ioe) { io_err = true; break; }
                continue;
            }
            if (!emit_file(fid, rel, fpath, a.kind)) break;
        }
        if (io_err) {
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "file stat error", dev, 0, 0, true);
        }

        /* 2. Scan session root once for legacy media AND M00..M47 bucket presence */
        uint64_t bucket_mask = 0;
        size_t legacy_count = 0;
        if (!full) {
            DIR* sdir = ::opendir(dir_path);
            if (!sdir) {
                notify_sd_io_error(dev);
                return send_error(out_frame, out_cap, req_id, Status::IoErr, "cannot open session dir", dev, 0, 0, true);
            }
            errno = 0;
            while (dirent* ent = ::readdir(sdir)) {
                const char* nm = ent->d_name;
                if (nm[0] == 'M' && is_ascii_digit(nm[1]) && is_ascii_digit(nm[2]) && nm[3] == '\0') {
                    const int b = (nm[1] - '0') * 10 + (nm[2] - '0');
                    if (b >= 0 && b <= 47) bucket_mask |= (uint64_t(1) << b);
                    continue;
                }
                uint32_t at = 0;
                const uint8_t ext = match_media_filename(nm, false, at);
                if (ext != ExtInvalid && legacy_count < Workspace::kMaxBucketKeys) {
                    ws_->bucket_keys[legacy_count++] = {at, ext};
                }
            }
            const int serr = errno;
            ::closedir(sdir);
            if (serr != 0) {
                notify_sd_io_error(dev);
                return send_error(out_frame, out_cap, req_id, Status::IoErr, "session readdir error", dev, 0, 0, true);
            }

            std::sort(ws_->bucket_keys, ws_->bucket_keys + legacy_count,
                      [](const MediaKey& a, const MediaKey& b) {
                          return (a.at != b.at) ? (a.at < b.at) : (a.ext < b.ext);
                      });

            for (size_t i = 0; i < legacy_count; ++i) {
                const auto& k = ws_->bucket_keys[i];
                char fid[48], rel[48], fpath[192];
                std::snprintf(fid, sizeof(fid), "S/%08u/%05u.%s", unsigned(sid), unsigned(k.at), media_ext_name(k.ext));
                std::snprintf(rel, sizeof(rel), "GT/%08u/%05u.%s", unsigned(sid), unsigned(k.at), media_ext_name(k.ext));
                if (!detail::join_path(fpath, sizeof(fpath), sd_root_or(dev), rel)) continue;
                if (!emit_file(fid, rel, fpath, media_ext_kind(k.ext))) break;
            }
        }
        if (io_err) {
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "legacy media stat error", dev, 0, 0, true);
        }

        /* 3. Enumerate M00..M47 buckets in deterministic ascending order */
        for (int b = 0; b <= 47 && !full && !io_err; ++b) {
            if (!(bucket_mask & (uint64_t(1) << b))) continue;
            char mrel[40], mpath[176];
            std::snprintf(mrel, sizeof(mrel), "GT/%08u/M%02d", unsigned(sid), b);
            if (!detail::join_path(mpath, sizeof(mpath), sd_root_or(dev), mrel)) continue;
            DIR* mdir = ::opendir(mpath);
            if (!mdir) {
                if (errno != ENOENT && errno != ENOTDIR) {
                    io_err = true;
                    break;
                }
                continue;
            }
            size_t bcount = 0;
            errno = 0;
            while (dirent* ent = ::readdir(mdir)) {
                uint32_t at = 0;
                const uint8_t ext = match_media_filename(ent->d_name, true, at);
                if (ext != ExtInvalid && bcount < Workspace::kMaxBucketKeys) {
                    ws_->bucket_keys[bcount++] = {at, ext};
                }
            }
            const int merr = errno;
            ::closedir(mdir);
            if (merr != 0) {
                io_err = true;
                break;
            }
            if (seen + bcount <= cursor) {
                seen += static_cast<uint32_t>(bcount);
                continue;
            }
            std::sort(ws_->bucket_keys, ws_->bucket_keys + bcount,
                      [](const MediaKey& a, const MediaKey& b) {
                          return (a.at != b.at) ? (a.at < b.at) : (a.ext < b.ext);
                      });
            for (size_t i = 0; i < bcount; ++i) {
                const auto& k = ws_->bucket_keys[i];
                char fid[56], rel[56], fpath[208];
                std::snprintf(fid, sizeof(fid), "S/%08u/M%02d/%05u.%s",
                              unsigned(sid), b, unsigned(k.at), media_ext_name(k.ext));
                std::snprintf(rel, sizeof(rel), "GT/%08u/M%02d/%05u.%s",
                              unsigned(sid), b, unsigned(k.at), media_ext_name(k.ext));
                if (!detail::join_path(fpath, sizeof(fpath), sd_root_or(dev), rel)) continue;
                if (!emit_file(fid, rel, fpath, media_ext_kind(k.ext))) break;
            }
        }
        if (io_err) {
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "media scan error", dev, 0, 0, true);
        }

        return send_ok(out_frame, out_cap, MsgType::Files, req_id, dev, out,
                       static_cast<uint32_t>(pos), dev.storage_epoch, next_cursor, extra_flags);
    }

    size_t handle_root(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                       uint8_t* out_frame, size_t out_cap) {
        size_t err_len = 0;
        if (!check_data_preconditions(req_id, dev, out_frame, out_cap, err_len)) return err_len;
        if (argc > 1) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "ROOT takes 0 or 1 arg", dev);
        }
        uint32_t cursor = 0;
        if (argc == 1 && !parse_u32_decimal(argv[0], cursor)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid cursor", dev);
        }

        DIR* rdir = ::opendir(sd_root_or(dev));
        if (!rdir) {
            if (errno == ENOENT) {
                return send_ok(out_frame, out_cap, MsgType::Root, req_id, dev, nullptr, 0u, dev.storage_epoch, 0u);
            }
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "cannot open card root", dev, 0, 0, true);
        }

        size_t count = 0;
        errno = 0;
        while (dirent* ent = ::readdir(rdir)) {
            const char* kind = "";
            if (!match_root_evidence_filename(ent->d_name, kind)) continue;
            if (count < Workspace::kMaxRootEntries) {
                const size_t nlen = std::strlen(ent->d_name);
                if (nlen < sizeof(ws_->root_entries[count].name)) {
                    std::memcpy(ws_->root_entries[count].name, ent->d_name, nlen + 1u);
                    ws_->root_entries[count].kind = kind;
                    ++count;
                }
            }
        }
        const int rerr = errno;
        ::closedir(rdir);
        if (rerr != 0) {
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "root readdir error", dev, 0, 0, true);
        }

        /* Sort descending by filename (newest timestamp first, matching Tab5 EVP/EVID browser) */
        std::sort(ws_->root_entries, ws_->root_entries + count,
                  [](const RootEntry& a, const RootEntry& b) {
                      return std::strcmp(a.name, b.name) > 0;
                  });

        char* out = reinterpret_cast<char*>(ws_->payload_buf);
        size_t pos = 0;
        uint32_t next_cursor = 0;
        uint8_t extra_flags = 0;

        for (size_t idx = cursor; idx < count; ++idx) {
            const auto& e = ws_->root_entries[idx];
            char fid[80], fpath[192];
            std::snprintf(fid, sizeof(fid), "R/%s", e.name);
            if (!detail::join_path(fpath, sizeof(fpath), sd_root_or(dev), e.name)) continue;
            struct stat st{};
            bool ioe = false;
            if (!detail::is_regular_file(fpath, st, ioe)) {
                if (ioe) {
                    notify_sd_io_error(dev);
                    return send_error(out_frame, out_cap, req_id, Status::IoErr, "root file stat error", dev, 0, 0, true);
                }
                continue;
            }
            const uint64_t fsz   = st.st_size > 0 ? static_cast<uint64_t>(st.st_size) : 0u;
            const uint64_t mtime = st.st_mtime > 0 ? static_cast<uint64_t>(st.st_mtime) : 0u;
            const uint32_t etag  = compute_etag(dev.storage_epoch, fsz, mtime, fid);
            char line[192];
            const int n = std::snprintf(
                line, sizeof(line),
                "%s\t%s\t%llu\t%llu\t%08X\t%s\n",
                fid, e.name,
                static_cast<unsigned long long>(fsz),
                static_cast<unsigned long long>(mtime),
                unsigned(etag),
                e.kind);
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(line)) continue;
            if (pos + static_cast<size_t>(n) > kMaxPayload) {
                extra_flags |= kFlagMoreChunks;
                next_cursor = static_cast<uint32_t>(idx);
                break;
            }
            std::memcpy(out + pos, line, static_cast<size_t>(n));
            pos += static_cast<size_t>(n);
        }

        return send_ok(out_frame, out_cap, MsgType::Root, req_id, dev, out,
                       static_cast<uint32_t>(pos), dev.storage_epoch, next_cursor, extra_flags);
    }

    size_t handle_read(uint32_t req_id, int argc, char** argv, const DeviceState& dev,
                       uint8_t* out_frame, size_t out_cap) {
        size_t err_len = 0;
        if (!check_data_preconditions(req_id, dev, out_frame, out_cap, err_len)) return err_len;
        if (argc < 3 || argc > 4) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq,
                              "READ requires file_id offset length [etag]", dev);
        }

        const char* file_id = argv[0];
        ParsedFileId parsed{};
        if (!validate_file_id(file_id, parsed)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid file_id", dev);
        }
        uint32_t offset = 0, req_len = 0;
        if (!parse_u32_decimal(argv[1], offset) || !parse_u32_decimal(argv[2], req_len)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid offset or length", dev);
        }
        if (req_len > kMaxPayload) {
            return send_error(out_frame, out_cap, req_id, Status::TooLarge,
                              "length exceeds max_chunk=4096", dev, req_len, kMaxPayload);
        }

        bool has_etag = false;
        uint32_t expected_etag = 0;
        if (argc == 4) {
            if (!parse_etag_hex8(argv[3], expected_etag)) {
                return send_error(out_frame, out_cap, req_id, Status::BadReq, "invalid etag hex8", dev);
            }
            has_etag = true;
        }

        /* Respect child's on-device Cancel button immediately */
        if (ui_cancel_pending_) {
            ui_cancel_pending_ = false;
            transfer_          = TransferState::Canceled;
            release_cached_file();
            return send_error(out_frame, out_cap, req_id, Status::Canceled,
                              "canceled on device", dev);
        }

        char full_path[192];
        if (!detail::join_path(full_path, sizeof(full_path), sd_root_or(dev), parsed.rel_path)) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "path overflow", dev);
        }

        struct stat st{};
        if (::stat(full_path, &st) != 0) {
            if (errno == ENOENT || errno == ENOTDIR) {
                release_cached_file();
                if (has_etag) {
                    return send_error(out_frame, out_cap, req_id, Status::Stale,
                                      "file removed", dev, expected_etag, 0u);
                }
                return send_error(out_frame, out_cap, req_id, Status::NotFound, "file not found", dev);
            }
            notify_sd_io_error(dev);
            return send_error(out_frame, out_cap, req_id, Status::IoErr, "stat failed", dev, 0, 0, true);
        }
        if (!S_ISREG(st.st_mode)) {
            return send_error(out_frame, out_cap, req_id, Status::NotFound, "not a regular file", dev);
        }
        if (st.st_size < 0 || static_cast<uint64_t>(st.st_size) > 0xFFFFFFFFULL) {
            return send_error(out_frame, out_cap, req_id, Status::TooLarge, "file exceeds 4 GiB", dev);
        }

        const uint32_t file_size   = static_cast<uint32_t>(st.st_size);
        const uint64_t mtime       = st.st_mtime > 0 ? static_cast<uint64_t>(st.st_mtime) : 0u;
        const uint32_t actual_etag = compute_etag(dev.storage_epoch, file_size, mtime, file_id);

        if (has_etag && expected_etag != actual_etag) {
            release_cached_file();
            return send_error(out_frame, out_cap, req_id, Status::Stale,
                              "file modified or remounted", dev, expected_etag, actual_etag);
        }
        if (offset > file_size) {
            return send_error(out_frame, out_cap, req_id, Status::BadRange,
                              "offset past EOF", dev, offset, file_size);
        }

        const uint32_t remaining = file_size - offset;
        const uint32_t to_read   = std::min<uint32_t>(req_len, remaining);

        if (to_read > 0u) {
            const bool cache_hit = (cached_fp_ != nullptr) &&
                                   (cached_epoch_ == dev.storage_epoch) &&
                                   (cached_etag_ == actual_etag) &&
                                   (cached_size_ == file_size) &&
                                   (std::strcmp(cached_file_id_, file_id) == 0);
            if (!cache_hit) {
                release_cached_file();
                cached_fp_ = std::fopen(full_path, "rb");
                if (!cached_fp_) {
                    if (errno == ENOENT) {
                        return send_error(out_frame, out_cap, req_id, has_etag ? Status::Stale : Status::NotFound,
                                          "file vanished", dev);
                    }
                    notify_sd_io_error(dev);
                    return send_error(out_frame, out_cap, req_id, Status::IoErr, "fopen failed", dev, 0, 0, true);
                }
                std::snprintf(cached_file_id_, sizeof(cached_file_id_), "%s", file_id);
                cached_epoch_ = dev.storage_epoch;
                cached_etag_  = actual_etag;
                cached_size_  = file_size;
                cached_pos_   = 0;
            }

            if (cached_pos_ != offset) {
                if (std::fseek(cached_fp_, static_cast<long>(offset), SEEK_SET) != 0) {
                    notify_sd_io_error(dev);
                    return send_error(out_frame, out_cap, req_id, Status::IoErr, "fseek failed", dev, 0, 0, true);
                }
                cached_pos_ = offset;
            }

            const size_t got = std::fread(ws_->payload_buf, 1u, to_read, cached_fp_);
            if (got != to_read || std::ferror(cached_fp_)) {
                notify_sd_io_error(dev);
                return send_error(out_frame, out_cap, req_id, Status::IoErr, "fread failed", dev, 0, 0, true);
            }
            cached_pos_ += got;
        }

        const bool is_eof = (offset + to_read == file_size);
        if (is_eof) {
            release_cached_file();
        }

        /* Update transfer progress and child-friendly UI banner state */
        transfer_                = TransferState::Busy;
        ui_.file_offset          = offset + to_read;
        ui_.file_size            = file_size;
        ui_.session_bytes_copied += to_read;
        set_banner(BannerState::Copying, dev.now_ms);
        if (is_eof) {
            ui_.files_completed++;
            eof_pending_ = true;
            eof_at_ms_   = dev.now_ms;
        } else {
            eof_pending_ = false;
        }

        return send_ok(out_frame, out_cap, MsgType::Data, req_id, dev,
                       ws_->payload_buf, to_read, offset, file_size,
                       is_eof ? kFlagEof : 0u);
    }

    static const char* sd_root_or(const DeviceState& dev) {
        return (dev.sd_root && dev.sd_root[0]) ? dev.sd_root : "/sdcard";
    }

public:
    explicit Engine(Workspace* external_ws = nullptr) {
        if (external_ws) {
            ws_ = external_ws;
            owns_ws_ = false;
        } else {
            ws_ = new Workspace();
            owns_ws_ = true;
        }
    }

    ~Engine() {
        release_cached_file();
        if (owns_ws_) delete ws_;
    }

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void reset() {
        release_cached_file();
        if (del_.phase != DeletePhase::Idle && del_backend_.cancel_delete) {
            del_backend_.cancel_delete(del_backend_.ctx);
        }
        del_               = {};
        connected_         = false;
        proto_ver_         = kProtoVer;
        last_activity_ms_  = 0;
        transfer_          = TransferState::Idle;
        ui_cancel_pending_ = false;
        eof_pending_       = false;
        eof_at_ms_         = 0;
        prev_capture_      = false;
        ui_                = {};
    }

    void set_delete_backend(const DeleteBackend& backend) {
        del_backend_ = backend;
    }

    void release_cached_file() {
        if (cached_fp_) {
            std::fclose(cached_fp_);
            cached_fp_ = nullptr;
        }
        cached_file_id_[0] = '\0';
        cached_epoch_      = 0;
        cached_etag_       = 0;
        cached_size_       = 0;
        cached_pos_        = 0;
    }

    bool session_connected() const { return connected_; }
    uint8_t negotiated_proto_ver() const { return proto_ver_; }
    DeletePhase delete_phase() const { return del_.phase; }
    bool delete_pending() const { return del_.phase != DeletePhase::Idle; }
    TransferState transfer_state() const { return transfer_; }
    UiSnapshot ui_snapshot() const { return ui_; }

    /* Triggered when the child taps Cancel on the Tab5 banner while copying */
    void request_ui_cancel(uint32_t now_ms) {
        release_cached_file();
        if (del_.phase != DeletePhase::Idle) return; /* The delete modal owns the screen. */
        if (connected_ && (transfer_ == TransferState::Busy || ui_.state == BannerState::Copying)) {
            ui_cancel_pending_ = true;
            transfer_          = TransferState::Canceled;
            clear_progress();
            set_banner(BannerState::Connected, now_ms);
        }
    }

    /* Triggered when the user taps "Delete finding" on the local confirmation modal.
     * `modal_seq` identifies the exact confirmation request that was drawn and tapped; a
     * queued tap from an earlier request (or seq 0) is discarded. */
    void request_ui_delete_confirm(uint32_t modal_seq, uint32_t now_ms) {
        (void)now_ms;
        if (del_.phase == DeletePhase::AwaitingConfirm && !del_.user_canceled &&
            modal_seq != 0u && modal_seq == del_.modal_seq) {
            del_.user_confirmed = true;
        }
    }

    /* Triggered when the user taps "Cancel" on the local confirmation modal */
    void request_ui_delete_cancel(uint32_t modal_seq, uint32_t now_ms) {
        (void)now_ms;
        if (del_.phase == DeletePhase::AwaitingConfirm &&
            modal_seq != 0u && modal_seq == del_.modal_seq) {
            del_.user_canceled = true;
        }
    }

    /* Sequence number of the confirmation modal currently awaiting a tap (0 = none). */
    uint32_t delete_modal_seq() const {
        return (del_.phase == DeletePhase::AwaitingConfirm) ? del_.modal_seq : 0u;
    }

    /* Periodic maintenance: pending v2 delete, capture abort, USB unplug, idle timeout, UI toast expiry */
    void tick(const DeviceState& dev, bool usb_connected) {
        const uint32_t now_ms        = dev.now_ms;
        const bool     capture_active = dev.capture_active;
        const bool     sd_mounted     = dev.sd_mounted;

        /* 0. Advance non-blocking v2 DEL_FINDING state machine */
        tick_pending_delete(dev, usb_connected);

        /* 1. If a hunt starts while a computer is connected/copying, abort read immediately */
        if (capture_active && !prev_capture_) {
            release_cached_file();
            if (connected_) {
                const bool was_copying = (transfer_ == TransferState::Busy || ui_.state == BannerState::Copying);
                transfer_ = TransferState::Idle;
                clear_progress();
                if (was_copying || ui_.state == BannerState::Connected || ui_.state == BannerState::Complete) {
                    set_banner(BannerState::HuntActive, now_ms);
                }
            }
        }
        prev_capture_ = capture_active;

        /* 2. Detect physical USB disconnect or 15 s companion inactivity timeout (suspended while delete pending) */
        if (connected_) {
            const bool delete_active = (del_.phase != DeletePhase::Idle);
            if (delete_active) {
                last_activity_ms_ = now_ms;
            }
            const bool timed_out = !delete_active &&
                                   (static_cast<uint32_t>(now_ms - last_activity_ms_) >= kIdleTimeoutMs);
            if (!usb_connected || timed_out) {
                release_cached_file();
                connected_         = false;
                proto_ver_         = kProtoVer;
                ui_cancel_pending_ = false;
                transfer_          = TransferState::Idle;
                clear_progress();
                set_banner(BannerState::Disconnected, now_ms);
            }
        }

        /* 3. Settle Copying -> "Copy complete" after final EOF chunk finishes (never while a
         *    v2 delete is pending: STATUS must keep reporting transfer=busy until it ends). */
        if (connected_ && del_.phase == DeletePhase::Idle && ui_.state == BannerState::Copying &&
            eof_pending_ && static_cast<uint32_t>(now_ms - eof_at_ms_) >= kCopySettleMs) {
            eof_pending_ = false;
            transfer_    = TransferState::Idle;
            set_banner(BannerState::Complete, now_ms);
        }

        /* 4. Handle SD removal mid-copy cleanly */
        if (connected_ && !sd_mounted && ui_.state == BannerState::Copying) {
            release_cached_file();
            transfer_ = TransferState::Idle;
            clear_progress();
            set_banner(BannerState::CheckCard, now_ms);
        }

        /* 5. Expire ~3 s toast states cleanly */
        const uint32_t age = static_cast<uint32_t>(now_ms - ui_.state_since_ms);
        if (ui_.state == BannerState::Disconnected && age >= kToastDurationMs) {
            set_banner(BannerState::Hidden, now_ms);
        } else if (ui_.state == BannerState::Complete && age >= kToastDurationMs) {
            clear_progress();
            set_banner(connected_ ? BannerState::Connected : BannerState::Hidden, now_ms);
        } else if (ui_.state == BannerState::HuntActive && !capture_active && age >= kToastDurationMs) {
            set_banner(connected_ ? BannerState::Connected : BannerState::Hidden, now_ms);
        } else if (ui_.state == BannerState::CheckCard && sd_mounted && age >= kToastDurationMs) {
            set_banner(connected_ ? BannerState::Connected : BannerState::Hidden, now_ms);
        }
    }

    void tick(uint32_t now_ms, bool capture_active, bool sd_mounted, bool usb_connected) {
        DeviceState dev{};
        dev.now_ms         = now_ms;
        dev.capture_active = capture_active;
        dev.sd_mounted     = sd_mounted;
        dev.storage_epoch  = (del_.phase != DeletePhase::Idle) ? del_.storage_epoch : 1u;
        tick(dev, usb_connected);
    }

    /* Inspect whether a line requires SD storage lock (used by firmware worker before calling handle_line) */
    static bool command_uses_sd(const char* line, bool too_long) {
        if (too_long || !line) return false;
        char copy[kMaxCmdLine + 1];
        std::snprintf(copy, sizeof(copy), "%s", line);
        char* toks[6]{};
        int ntok = tokenize(copy, toks, 6);
        if (ntok < 2 || std::strcmp(toks[0], "!GTX") != 0) return false;
        uint32_t dummy = 0;
        const int cmd_idx = parse_u32_decimal(toks[1], dummy) ? 2 : 1;
        if (cmd_idx >= ntok) return false;
        const char* cmd = toks[cmd_idx];
        return std::strcmp(cmd, "LIST") == 0 ||
               std::strcmp(cmd, "SESSION") == 0 ||
               std::strcmp(cmd, "FILES") == 0 ||
               std::strcmp(cmd, "ROOT") == 0 ||
               std::strcmp(cmd, "READ") == 0 ||
               std::strcmp(cmd, "DEL_FINDING") == 0;
    }

    size_t handle_line(const char* line, bool too_long, const DeviceState& dev,
                       uint8_t* out_frame, size_t out_cap) {
        if (!ws_ || !out_frame || out_cap < kHeaderSize + kCrcSize) return 0u;
        prev_capture_ = dev.capture_active;

        if (too_long) {
            return send_error(out_frame, out_cap, 0u, Status::BadReq, "line too long", dev);
        }
        if (!line || std::strlen(line) > kMaxCmdLine) {
            return send_error(out_frame, out_cap, 0u, Status::BadReq, "line too long", dev);
        }

        char work[kMaxCmdLine + 1];
        std::snprintf(work, sizeof(work), "%s", line);

        char* toks[8]{};
        const int ntok = tokenize(work, toks, 8);
        if (ntok > 8) {
            return send_error(out_frame, out_cap, 0u, Status::BadReq, "too many arguments", dev);
        }
        if (ntok < 1 || std::strcmp(toks[0], "!GTX") != 0) {
            return send_error(out_frame, out_cap, 0u, Status::BadReq, "malformed prefix", dev);
        }
        if (ntok < 2) {
            return send_error(out_frame, out_cap, 0u, Status::BadReq, "missing command", dev);
        }

        uint32_t req_id = 0;
        int cmd_idx = 1;
        if (all_digits(toks[1])) {
            if (!parse_u32_decimal(toks[1], req_id)) {
                return send_error(out_frame, out_cap, 0u, Status::BadReq, "invalid req_id", dev);
            }
            cmd_idx = 2;
        }
        if (cmd_idx >= ntok) {
            return send_error(out_frame, out_cap, req_id, Status::BadReq, "missing command", dev);
        }

        const char* cmd = toks[cmd_idx];
        const int argc  = ntok - (cmd_idx + 1);
        char** argv     = &toks[cmd_idx + 1];

        if (std::strcmp(cmd, "HELLO") == 0)       return handle_hello(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "STATUS") == 0)      return handle_status(req_id, argc, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "LIST") == 0)        return handle_list(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "SESSION") == 0)     return handle_session(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "FILES") == 0)       return handle_files(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "ROOT") == 0)        return handle_root(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "READ") == 0)        return handle_read(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "DEL_FINDING") == 0) return handle_del_finding(req_id, argc, argv, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "CANCEL") == 0)      return handle_cancel(req_id, argc, dev, out_frame, out_cap);
        if (std::strcmp(cmd, "BYE") == 0)         return handle_bye(req_id, argc, dev, out_frame, out_cap);

        return send_error(out_frame, out_cap, req_id, Status::BadReq, "unknown command", dev);
    }

private:
    static bool all_digits(const char* s) {
        if (!s || !*s) return false;
        for (const char* p = s; *p; ++p) {
            if (!is_ascii_digit(*p)) return false;
        }
        return true;
    }

    static int tokenize(char* buf, char** out, int max_toks) {
        int n = 0;
        char* p = buf;
        while (*p) {
            while (*p == ' ' || *p == '\t') ++p;
            if (!*p) break;
            if (n >= max_toks) {
                return max_toks + 1;
            }
            out[n++] = p;
            while (*p && *p != ' ' && *p != '\t') ++p;
            if (*p) *p++ = '\0';
        }
        return n;
    }
};

} // namespace gtx

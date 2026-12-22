#pragma once

#include <stdint.h>
#include <cstdlib>
#include <memory>
#include <initializer_list>
#include "tab5_measurements.h"

struct CameraSource;

namespace capture {

struct Thresholds {
    int sound = 15;      // Rise above ambient sound in dB.
    int vibration = 45;  // Acceleration in mg.
    int motion = 10;     // Percent of the image that changed.
    int radio = 6;       // Excess change above per-peer jitter in dB.
    int interval = 8;    // Wait between triggers from the same sensor.
};
constexpr Thresholds MinThresholds{5, 5, 1, 1, 1};
constexpr Thresholds MaxThresholds{40, 500, 80, 40, 120};
// One finding can contain all the triggers for one second.
constexpr int MaxFindings = 8 * 3600;
Thresholds thresholds();
bool setThresholds(const Thresholds &limits);

struct Options {
    bool motionFrames = true;
    bool photos = true;
    bool soundClips = true;
    bool bright30 = false;
    bool fahrenheit = false;
};
Options options();
bool setOptions(const Options &value);

enum class Phase : uint8_t { Idle, Starting, Running, Stopping, Done, Error };
enum Source : uint16_t {
    Sound = 1, Vibration = 2, Motion = 4, Wifi = 8, Ble = 16,
    Thermal = 32, Ncir = 64, Distance = 128, Emf = 256
};

struct Status {
    Phase phase;
    // Timers count seconds across all log files. Only a successful card flush advances saved.
    uint32_t id, elapsed, duration, saved, findings;
    uint16_t available;
    bool loading, mediaFull, temporary, motionFrames, lowBatteryStop;
    uint32_t selected;
    char error[64];
};

struct Session {
    uint32_t id, elapsed, duration, findings;
    char start[20];  // Local YYYY-MM-DD HH:MM:SS. An empty string indicates an unavailable clock.
    bool interrupted;
};

struct Finding {
    uint32_t at;  // Seconds from the start of this file.
    // A source bit identifies a trigger. An availability bit identifies a fresh reading.
    uint16_t sources, available;
    // Relative sound level, above-floor vibration, percent of changed cells, and excess radio changes in dB.
    float db, mg, motion, wifiDelta, bleDelta;
    float coolC, warmC, spotC, distanceMm;
    uint8_t peak, light, wifiCount, bleCount;
    bool trail, photo, audio;
    float emfMg = 0.0f;
    Measurements readings;
};

struct Frame {
    uint8_t cells[24 * 14];  // Change from 0 to 255, in row order from the top left.
    uint8_t level, light;    // Percent.
};

enum class ReplayState { Loading, Ready, Missing };
constexpr int MotionWidth = 160, MotionHeight = 90;
struct Replay {
    int steps, fps, trigger;
    bool motionFrames = false;
    bool streamed = false;
    int first = 0, last = -1;
};

struct Media {
    struct Free {
        void operator()(void *p) const { std::free(p); }
    };
    // A photo uses RGB565 in camera preview dimensions, from the top row to the bottom row.
    std::unique_ptr<uint16_t[], Free> pixels;
    std::unique_ptr<int16_t[], Free> samples;  // Mono PCM at 16 kHz.
    uint32_t count = 0;  // Number of audio samples.
};

// ==========================================================================
// Environmental Baselining, Live Readiness, Guided Learn Room & Batch Delete
// ==========================================================================

enum ChannelIndex : uint8_t { ChSound = 0, ChVibration = 1, ChMotion = 2, ChRadio = 3, ChCount = 4 };

struct LiveChannelStats {
    float current = 0;        // Trigger metric: Sound=rise dB, Vib=above-floor mg, Motion=above-floor %, Radio=max excess dB
    float floor = 0;          // Ambient floor: Sound=ambient dB, Vib=vibFloor mg, Motion=noiseFloor %, Radio=active jitter allowance dB
    float peak8s = 0;         // Rolling 8 s peak of `current`
    float effectiveLimit = 0; // Active limit (user threshold + any Tier 2 residual / Tier 3 flood step)
    bool available = false;
    bool muted = false;       // Set in RoomConfig::mutedMask
    bool standby = false;     // True for Motion while SC2356 is in LP-11 standby
    uint8_t state = 0;        // 0=unavailable/standby, 1=calm (<70% limit), 2=near (>=70%), 3=triggering (>=100%)
};

struct LiveSnapshot {
    LiveChannelStats ch[ChCount];
    float soundRawDb = 0;
    bool radioWarmingUp = false; // True while active RF peers have hits < 4
    uint8_t wifiFreshScans = 0;
    uint8_t bleFreshScans = 0;
};

LiveSnapshot liveSnapshot();
void requestCameraPreview(bool enable); // Wakes SC2356 on demand (e.g., Home Motion tap / Match Room); auto-expires after 15 s idle
bool cameraPreviewActive();
void notifyScreenDim();                 // Called by ui_manager.cpp on auto-dim (235->5); blanks Motion triggers for 1.5 s

enum class RoomPreset : uint8_t { Quiet = 0, Normal = 1, Noisy = 2, Custom = 3 };

struct RoomConfig {
    RoomPreset preset = RoomPreset::Normal;
    uint16_t mutedMask = 0; // Source bitmask muted for Capture (0 = all enabled)
    bool autoQuiet = true;  // Default ON: auto-apply learned residual margins during Learn Room
    bool learnOnArm = true; // Default ON: ARM ALL SENSORS runs StepBack -> Sampling -> Arm
};

RoomConfig roomConfig();
bool setRoomConfig(const RoomConfig &cfg);
Thresholds presetThresholds(RoomPreset preset);

enum class LearnPhase : uint8_t { Idle, StepBack, Sampling, Verdict, Done };

struct LearnChannelVerdict {
    bool sampled = false;
    bool noisy = false;       // Residual spikes exceeded limit, or camera too dark (<8%)
    bool tooDark = false;     // Motion only: light < 8%
    float floor = 0;          // Learned ambient floor
    float residualPeak = 0;   // Peak of Tier 1 excess metric during Sampling
    int suggestedLimit = 0;   // Only raised above current limit when residual spikes require it (no double-cushioning)
};

struct LearnStatus {
    LearnPhase phase = LearnPhase::Idle;
    bool armAfter = false;
    uint32_t targetSeconds = 0;
    uint16_t elapsedMs = 0;        // Elapsed in current phase
    uint16_t phaseDurationMs = 0;  // 5000 StepBack; 10000..20000 Sampling; 4000 Verdict
    bool waitingForRadio = false;  // True when elapsed >= 10 s waiting for >= 5 fresh scans/active radio (20 s cap)
    uint8_t wifiScans = 0;
    uint8_t bleScans = 0;
    bool anyNoisy = false;
    bool autoAdjusted = false;
    LearnChannelVerdict ch[ChCount];
    Thresholds suggested{};        // Ready to copy into Alert Limits draft or auto-apply
    char summary[64]{};            // Plain-English kid-friendly verdict
};

bool startLearn(bool armAfter, uint32_t armSeconds = 0);
void skipStepBack();
void skipVerdictArmNow();
void cancelLearn();
LearnStatus learnStatus();

struct ArmedDiagnostics {
    uint16_t lastSources = 0;      // Source bitmask of most recent finding
    uint16_t floodGuardedMask = 0; // Sources where session-sticky Flood Guard stepped up
    uint16_t earlyFloodMask = 0;   // Sources that fired >= 3x in first 30 s
    uint32_t perSourceCount[9]{};  // Per-Source finding counts (0=Sound..8=Emf) in current session
};

struct SessionNote {
    uint32_t id = 0;
    uint16_t floodGuardedMask = 0;
    uint16_t autoAdjustedMask = 0;
    uint16_t dominantSource = 0;   // Set when totalFindings > 30 and >75% are from one channel
    uint32_t dominantCount = 0;
    uint32_t totalFindings = 0;
    int recommendedLimit = 0;      // Suggested new Thresholds value for dominantSource (0 if none)
    bool valid = false;
};

ArmedDiagnostics armedDiagnostics();
bool sessionNote(uint32_t sessionId, SessionNote &out);
bool analyzeOpenSession(SessionNote &out);

// Call init after HAL startup. Call update after each HAL update.
void init();
void update();
// Zero selects continuous capture. A true return value means the card task accepted the request.
bool start(uint32_t seconds, bool photos, bool audio = false, bool motionFrames = false);
inline bool start(uint32_t seconds) {
    const auto selected = options();
    return start(seconds, selected.photos, selected.soundClips, selected.motionFrames);
}
// A one-minute sensor test uses memory only. Review shows the results once.
bool testSensors();
void stop();
void batterySample(int percent, int currentMa, bool charging);
bool active();
Status status();
Finding live();

// Card operations run in the background. Wait until status().loading is false.
void refresh();
bool open(uint32_t id);
int sessionCount();
int cachedSessionCount();
bool session(int index, Session &out);
int findingCount();
bool finding(int index, Finding &out);
bool reading(uint32_t at, Finding &out);
bool isStarred(uint32_t at);
bool setStarred(uint32_t at, bool starred);
bool timeline(uint8_t out[320]);  // Each bin contains the peak score or 255 for a gap.
// Request a replay by finding index. Poll until the card worker finishes.
ReplayState replay(int index, Replay &out);
bool frame(int index, int step, Frame &out);
// Supply space for MotionWidth * MotionHeight RGB565 pixels. A missing step leaves the buffer unchanged.
bool motionFrame(int index, int step, uint16_t *out);
// Loading and Missing both leave the previous camera picture intact.
ReplayState fetchMotionFrame(int index, int step, uint16_t *out);
void mediaPath(uint32_t id, uint32_t at, bool audio, char out[48]);
// A new request replaces the previous request. Use elapsed seconds in the selected session.
bool requestMedia(uint32_t at, bool audio);
// Ready transfers ownership to out once. Cancellation does not change a previous result.
ReplayState pollMedia(Media &out);
void cancelMedia();

constexpr uint32_t WholeSession = UINT32_MAX;
struct DeletePreview {
    uint32_t id, at, files, findings;
};
// Wait for status().loading to clear before you read the preview or the result.
bool previewDelete(uint32_t id, uint32_t at);
bool deletePreview(DeletePreview &out);
bool confirmDelete(uint32_t id, uint32_t at);
void cancelDelete();
bool selectedLogCrc(uint32_t id, uint32_t &outCrc, bool &outComplete);
// Typed result of the most recent preview/commit on the card task (None until one finishes).
// Ok means the on-card commit completed. Stale: LOG.CSV or the verified files changed. NoSd: the
// card is not mounted. NotFound: the hunt or finding is missing. BadReq: a damaged/incomplete log
// or leftover LOG.BAK/LOG.TMP. IoErr: a read, write, or STARS.TXT update failed.
enum class DeleteOutcome : uint8_t { None, Ok, Stale, NoSd, NotFound, BadReq, IoErr };
DeleteOutcome lastDeleteOutcome();

struct DeleteAllStatus {
    bool running = false;
    bool done = false;
    uint32_t deletedCount = 0;
    uint32_t failedCount = 0;
    uint32_t totalCount = 0;
    DeleteOutcome lastOutcome = DeleteOutcome::None;
};

bool startDeleteAllSessions();
DeleteAllStatus deleteAllStatus();
void clearDeleteAllStatus();

// Only the hardware workers supply samples. Never pass simulated or repeated data.
void microphone(const int16_t *stereo, uint32_t frames);
struct Sample { Measurement field; float value; };
void measure(std::initializer_list<Sample> samples);
void acceleration(float x, float y, float z);
bool needsPhoto();
// Supply the grid and the small color frame together, even when photos are enabled.
bool needsMotionFrame();
bool needsFastExposure();
// Hardware worker coordination helpers for Learn Room & on-demand preview.
bool needsCameraActive();
bool needsFastRadio();
bool silenceAudio();
void cameraExposure(uint16_t lines, uint16_t gain);
void camera(const uint16_t *rgb565, const uint8_t *levels = nullptr, uint8_t orientation = 0,
            const uint16_t *motionFrame = nullptr, const CameraSource *source = nullptr);
struct RadioSample {
    uint64_t id;
    int8_t rssi;
    bool fresh = true;
};
void radio(bool ble, bool valid, uint8_t count, int8_t strongest);
void radioSamples(bool ble, bool valid, uint8_t count, const RadioSample *samples, uint8_t sampleCount);
// For Thermal, supply the lowest and highest temperatures in the same grid.
void port(Source source, float value, float high = 0);

} // namespace capture

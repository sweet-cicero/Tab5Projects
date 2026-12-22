#include "capture.cpp"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace capture;
namespace fs = std::filesystem;

namespace {

enum class SimMode {
    Idle,
    MutedLog,
    DimBlank,
    FanWavCheck,
    FloodSoloWifi,
    NoDoubleCountNote,
};

SimMode simMode = SimMode::Idle;
bool dimTriggered = false;

void makeToneBlock(int16_t *stereo, uint32_t frames, int16_t amp) {
    for (uint32_t i = 0; i < frames; ++i) {
        const int16_t v = (i & 2) ? amp : int16_t(-amp);
        stereo[i * 2] = v;
        stereo[i * 2 + 1] = v;
    }
}

void waitWorker(bool expectError = false) {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && (status().error[0] != '\0') == expectError);
}

void checkRfTrackerPure() {
    baseline::RfTracker wifi;
    wifi.reset(false);
    // Warmup gate: hits 1..3 must NEVER trigger even on huge jumps.
    uint32_t t = 1000;
    for (int i = 0; i < 3; ++i) {
        const baseline::RfInput in[] = {{0x1111ULL, i == 2 ? int8_t(-35) : int8_t(-60), true}};
        const auto r = wifi.update(false, true, in, 1, t, 6.0f);
        assert(r.valid && !r.triggered && r.warmPeers == 0);
        t += 1000;
    }

    // Fresh steady baseline for 6 scans at -60 dBm -> jitter decays toward minAllow 4.5 dB.
    wifi.reset(false);
    t = 1000;
    for (int i = 0; i < 6; ++i) {
        const baseline::RfInput in[] = {{0x1111ULL, -60, true}};
        const auto r = wifi.update(false, true, in, 1, t, 6.0f);
        assert(r.valid && !r.triggered);
        if (i >= 3) assert(r.warmPeers == 1);
        t += 1000;
    }
    // Stale cache echo (fresh=false) must NOT trigger and must NOT advance freshCount.
    for (int i = 0; i < 4; ++i) {
        const baseline::RfInput stale[] = {{0x1111ULL, -30, false}};
        const auto r = wifi.update(false, true, stale, 1, t, 6.0f);
        assert(r.valid && r.freshCount == 0 && !r.triggered);
        t += 1000;
    }
    // 1 fresh shifted scan (-42 dBm, +18 dB jump -> excess > 6 dB) -> dwell=1, NOT triggered yet!
    {
        const baseline::RfInput s1[] = {{0x1111ULL, -42, true}};
        const auto r = wifi.update(false, true, s1, 1, t, 6.0f);
        assert(r.valid && r.freshCount == 1 && r.maxExcess >= 6.0f && !r.triggered);
        t += 1000;
    }
    // 2nd consecutive fresh shifted scan -> triggers ONCE and latches!
    {
        const baseline::RfInput s2[] = {{0x1111ULL, -42, true}};
        const auto r = wifi.update(false, true, s2, 1, t, 6.0f);
        assert(r.valid && r.triggered && r.maxExcess >= 6.0f);
        t += 1000;
    }
    // Permanent shift: scans 3..10 staying at -42 dBm must NOT re-trigger (latched hysteresis).
    for (int i = 0; i < 8; ++i) {
        const baseline::RfInput stay[] = {{0x1111ULL, -42, true}};
        const auto r = wifi.update(false, true, stay, 1, t, 6.0f);
        assert(r.valid && !r.triggered);
        t += 1000;
    }
    // Return to baseline (-60 dBm) clears latch (< 0.5 * limit), then another 2-scan shift triggers again!
    for (int i = 0; i < 3; ++i) {
        const baseline::RfInput calm[] = {{0x1111ULL, -60, true}};
        const auto r = wifi.update(false, true, calm, 1, t, 6.0f);
        assert(!r.triggered);
        t += 1000;
    }
    {
        const baseline::RfInput s1[] = {{0x1111ULL, -40, true}};
        assert(!wifi.update(false, true, s1, 1, t, 6.0f).triggered);
        t += 1000;
        assert(wifi.update(false, true, s1, 1, t, 6.0f).triggered);
        t += 1000;
    }

    // Weak-peer exclusion: -85 dBm Wi-Fi peer ignored when strong -55 dBm peer exists.
    wifi.reset(false);
    t = 1000;
    for (int i = 0; i < 5; ++i) {
        const baseline::RfInput in[] = {{0xAAA1ULL, -55, true}, {0xBBB2ULL, -85, true}};
        assert(!wifi.update(false, true, in, 2, t, 6.0f).triggered);
        t += 1000;
    }
    // Even if weak peer jumps by 15 dB (-85 -> -70? wait: keep weak peer at -80 -> -95 so both < -78 dBm!).
    for (int i = 0; i < 3; ++i) {
        const baseline::RfInput in[] = {{0xAAA1ULL, -55, true}, {0xBBB2ULL, -99, true}};
        const auto r = wifi.update(false, true, in, 2, t, 6.0f);
        assert(!r.triggered && r.maxExcess == 0.0f);
        t += 1000;
    }
    // Fallback when ONLY weak peers exist (e.g. rural location): weak peer IS tracked and CAN trigger!
    wifi.reset(false);
    t = 1000;
    for (int i = 0; i < 5; ++i) {
        const baseline::RfInput in[] = {{0xBBB2ULL, -84, true}};
        assert(!wifi.update(false, true, in, 1, t, 6.0f).triggered);
        t += 1000;
    }
    {
        const baseline::RfInput jump[] = {{0xBBB2ULL, -64, true}};
        assert(!wifi.update(false, true, jump, 1, t, 6.0f).triggered);
        t += 1000;
        assert(wifi.update(false, true, jump, 1, t, 6.0f).triggered);
    }

    // Per-peer jitter clamping [1, 12] dB on BLE.
    baseline::RfTracker ble;
    ble.reset(true);
    t = 1000;
    for (int i = 0; i < 40; ++i) {
        const baseline::RfInput in[] = {{0xB1E1ULL, (i & 1) ? int8_t(-52) : int8_t(-68), true}};
        ble.update(true, true, in, 1, t, 6.0f, true);
        t += 1000;
    }
    assert(ble.peers[0].jitter >= 1.0f && ble.peers[0].jitter <= 12.0f);
    assert(ble.lastAllowance >= 6.0f);
}

void checkSoundTrackerPure() {
    baseline::SoundTracker st;
    st.reset(1000, baseline::SoundTracker::kDefaultDiscardMs);
    // Loud chime during first 260 ms must be discarded cleanly.
    for (uint32_t ms = 1000; ms < 1260; ms += 16) {
        const auto r = st.update(82.0f, ms, 15.0f);
        assert(r.discarded && !r.triggered);
    }
    // Feed settle samples around 37.5 dB with 2 transient spikes -> finalizeSettle median ~ 37.5 dB.
    uint32_t ms = 1300;
    for (int i = 0; i < 60; ++i) {
        const float db = (i == 10 || i == 30) ? 70.0f : (37.5f + ((i & 1) ? 0.5f : -0.5f));
        st.update(db, ms, 15.0f);
        ms += 16;
    }
    st.finalizeSettle();
    assert(fabsf(st.ambient - 37.5f) <= 1.0f && st.soundMad <= 1.0f);

    // Two-tier impulse gate: single marginal block [limit, limit + 3) does NOT trigger; 2nd consecutive DOES!
    const float limit = 15.0f;
    const float marginalDb = st.ambient + st.madMargin() + limit + 1.0f;
    const auto m1 = st.update(marginalDb, ms, limit);
    ms += 16;
    assert(!m1.discarded && !m1.triggered && m1.excessDb >= limit && m1.excessDb < limit + 3.0f);
    // Return to calm resets dwell:
    assert(!st.update(st.ambient, ms, limit).triggered);
    ms += 16;
    // Two consecutive marginal blocks trigger on block 2:
    assert(!st.update(marginalDb, ms, limit).triggered);
    ms += 16;
    assert(st.update(marginalDb, ms, limit).triggered);
    ms += 16;
    assert(!st.update(st.ambient, ms, limit).triggered);
    ms += 16;

    // Single strong impulse >= limit + 3 dB triggers IMMEDIATELY on block 1!
    const float strongDb = st.ambient + st.madMargin() + limit + 4.0f;
    const auto s1 = st.update(strongDb, ms, limit);
    assert(s1.triggered);

    // Calm-gated MAD freeze above +4 dB and slow alpha_up_shift (0.0003).
    const float madBefore = st.soundMad;
    const float ambBefore = st.ambient;
    st.update(ambBefore + 10.0f, ms + 16, 25.0f);
    assert(fabsf(st.soundMad - madBefore) < 1e-6f);
    assert(st.ambient > ambBefore && (st.ambient - ambBefore) < 0.01f);
}

void checkVibrationTrackerPure() {
    baseline::VibrationTracker vt;
    vt.reset();
    vt.seed(20.0f);
    // Calm ambient tremor ~22 mg stays below floor + 10 mg, slowly tracking floor.
    for (int i = 0; i < 20; ++i) {
        const auto r = vt.update(22.0f, 45.0f);
        assert(!r.triggered && r.aboveFloorMg < 5.0f);
    }
    const float fl = vt.floorMg;
    // Marginal single sample (+50 mg above floor, < 45 + 15 = 60 mg) rejected!
    assert(!vt.update(fl + 50.0f, 45.0f).triggered);
    // Miss one, then hit one -> 2-of-3 triggers!
    assert(!vt.update(fl + 5.0f, 45.0f).triggered);
    assert(vt.update(fl + 50.0f, 45.0f).triggered);
    // Clear shift register with 3 calm samples:
    for (int i = 0; i < 3; ++i) assert(!vt.update(fl, 45.0f).triggered);
    // Sharp spike >= limit + 15 mg triggers immediately on 1 sample!
    assert(vt.update(fl + 65.0f, 45.0f).triggered);
}

void checkMotionTrackerPure() {
    baseline::MotionTracker mt;
    mt.reset();
    mt.onHardReset(1000);
    // With AE telemetry: AE changing until 3600 ms -> settling until 4600 ms (1 s stable after >= 3.5 s).
    mt.onExposure(100, 10, 1000);
    assert(mt.isSettling(2000, false));
    mt.onExposure(120, 12, 3600);
    assert(mt.isSettling(4500, false)); // only 900 ms stable -> still settling
    assert(!mt.isSettling(4600, false)); // >= 3.5 s since reset AND >= 1.0 s stable -> settled!
    // Hard 5 s cap even if AE keeps oscillating:
    mt.onHardReset(10000);
    mt.onExposure(100, 10, 10000);
    mt.onExposure(110, 10, 14800);
    assert(mt.isSettling(14900, false));
    assert(!mt.isSettling(15000, false));

    // Screen-dim 1.5 s blanking:
    mt.onScreenDim(20000);
    assert(mt.isDimBlanked(20000) && mt.isDimBlanked(21499) && !mt.isDimBlanked(21500));
    assert(!mt.update(80.0f, false, 10.0f, 20500).triggered);
    assert(!mt.update(80.0f, false, 10.0f, 21000).triggered);
    // After blanking ends, 2 consecutive frames required:
    assert(!mt.update(20.0f, false, 10.0f, 21600).triggered);
    assert(mt.update(20.0f, false, 10.0f, 21700).triggered);
}

void checkPortChannelsPure() {
    baseline::PortChannel ncir;
    baseline::PortNcirCold cold;
    // 3 s baseline at 22.0 C:
    for (int s = 0; s < 3; ++s) {
        assert(!ncir.check(22.0f, true, false, 3.0f));
        assert(!cold.check(22.0f, ncir.seconds >= 3, ncir.base, 3.0f));
    }
    // Single-second -5.1 C glitch rejected:
    assert(!ncir.check(16.9f, true, false, 3.0f));
    assert(!cold.check(16.9f, true, ncir.base, 3.0f));
    // Back to normal:
    assert(!ncir.check(22.0f, true, false, 3.0f));
    assert(!cold.check(22.0f, true, ncir.base, 3.0f));
    // Sustained 2-second drop triggers on 2nd second:
    assert(!cold.check(18.5f, true, ncir.base, 3.0f));
    assert(cold.check(18.5f, true, ncir.base, 3.0f));

    // Calm drift EMA (0.001/s when |val - base| < 1.5 C) tracks gentle room cooling without triggering:
    baseline::PortChannel drift;
    for (int s = 0; s < 3; ++s) drift.check(22.0f, true, false, 3.0f);
    for (int s = 0; s < 3600; ++s) {
        const float temp = 22.0f - (float(s) / 3600.0f) * 2.5f; // gentle 2.5 C overnight drift
        assert(!drift.check(temp, true, false, 3.0f));
    }
    assert(drift.base < 21.0f);
}

void checkFloodGuardAndHelpersPure() {
    baseline::FloodGuard fg;
    fg.reset();
    // Multi-sensor hits NEVER count toward solo Flood Guard:
    for (uint32_t i = 0; i < 20; ++i) {
        assert(!fg.recordFinding(Wifi | Sound, 10 + i * 10));
    }
    assert(fg.guardedMask == 0 && fg.ch[3].steps == 0 && fg.effectiveWait(3, 8) == 8);

    // 7 solo Wifi hits in 5 min -> not guarded yet; 8th triggers step 1!
    for (uint32_t i = 0; i < 7; ++i) {
        assert(!fg.recordFinding(Wifi, 300 + i * 10));
    }
    assert(fg.ch[3].steps == 0 && fg.effectiveWait(3, 8) == 8);
    assert(fg.recordFinding(Wifi, 370));
    assert(fg.ch[3].steps == 1 && (fg.guardedMask & Wifi));
    assert(fg.margin(3) == 3.0f && fg.effectiveWait(3, 8) == 16);

    // Next 8 solo hits -> step 2 (cooldown 32 s, margin +6 dB):
    for (uint32_t i = 0; i < 7; ++i) assert(!fg.recordFinding(Wifi, 400 + i * 20));
    assert(fg.recordFinding(Wifi, 540));
    assert(fg.ch[3].steps == 2 && fg.margin(3) == 6.0f && fg.effectiveWait(3, 8) == 32);

    // Step 3 -> cooldown caps at 60 s:
    for (uint32_t i = 0; i < 7; ++i) assert(!fg.recordFinding(Wifi, 600 + i * 35));
    assert(fg.recordFinding(Wifi, 845));
    assert(fg.ch[3].steps == 3 && fg.margin(3) == 9.0f && fg.effectiveWait(3, 8) == 60);

    // Session-sticky: quiet for 20 minutes does NOT decay steps!
    assert(!fg.recordFinding(Wifi, 2100));
    assert(fg.ch[3].steps == 3 && fg.effectiveWait(3, 8) == 60);

    // Zero double-cushioning check: residualPeak below currentLimit returns currentLimit unchanged!
    bool noisy = true;
    assert(baseline::residualSuggestedLimit(4.2f, 6, 2, 1, 1, 40, noisy) == 6 && !noisy);
    assert(baseline::residualSuggestedLimit(6.5f, 6, 2, 1, 1, 40, noisy) == 9 && noisy);

    // PeakWindow8s rolling max & decay:
    baseline::PeakWindow8s pk;
    pk.push(12.0f, 1000);
    pk.push(4.0f, 2000);
    assert(pk.peak(5000) == 12.0f);
    assert(pk.peak(9500) == 4.0f);
    assert(pk.peak(10500) == 0.0f);
}

void checkRoomConfigNvsAndPresets() {
    const auto q = presetThresholds(RoomPreset::Quiet);
    const auto n = presetThresholds(RoomPreset::Normal);
    const auto ny = presetThresholds(RoomPreset::Noisy);
    assert(q.sound == 12 && q.vibration == 30 && q.motion == 8 && q.radio == 5 && q.interval == 8);
    assert(n.sound == 15 && n.vibration == 45 && n.motion == 10 && n.radio == 6 && n.interval == 8);
    assert(ny.sound == 20 && ny.vibration == 75 && ny.motion == 15 && ny.radio == 10 && ny.interval == 15);

    // Persist limits1 and media1 first, then room1 -> verify zero clobbering across NVS keys!
    assert(setOptions({true, false, true, false, true}));
    assert(setThresholds(q));
    RoomConfig cfg{};
    cfg.preset = RoomPreset::Noisy;
    cfg.mutedMask = Sound | Vibration;
    cfg.autoQuiet = true;
    cfg.learnOnArm = false;
    assert(setRoomConfig(cfg));

    // Verify NVS blobs independently:
    Preferences p;
    assert(p.begin("ghosttrap", true));
    Thresholds savedLim{};
    assert(p.getBytes("limits1", &savedLim, sizeof(savedLim)) == sizeof(savedLim));
    assert(savedLim.sound == 12 && savedLim.radio == 5);
    PersistedRoom savedR{};
    assert(p.getBytes("room1", &savedR, sizeof(savedR)) == sizeof(savedR));
    assert(savedR.version == 1 && savedR.preset == uint8_t(RoomPreset::Noisy) &&
           savedR.mutedMask == (Sound | Vibration) && savedR.flags == 1u);
    p.end();

    // Verify muted channels suppress triggers during capture while STILL logging readings in LOG.CSV!
    simMode = SimMode::MutedLog;
    assert(start(8, false, false, false));
    assert(!setRoomConfig(RoomConfig{})); // refused while active!
    waitWorker();
    assert(findingCount() == 0);
    Finding r4{};
    assert(reading(4, r4) && (r4.available & Sound) && (r4.available & Vibration));
    assert(r4.db > 65.0f && r4.mg > 300.0f && r4.sources == 0);

    // Restore default Normal limits + unmuted config for subsequent tests.
    assert(setRoomConfig({RoomPreset::Normal, 0, true, true}));
    assert(setThresholds(n));
}

void checkCameraPreviewAndDimBlank() {
    nowUs = 10000000LL; // 10 s
    assert(!cameraPreviewActive() && !needsCameraActive());
    requestCameraPreview(true);
    assert(cameraPreviewActive() && needsCameraActive());
    nowUs += 14000000LL; // +14 s -> still active
    assert(cameraPreviewActive());
    nowUs += 2000000LL;  // +16 s -> auto-expired!
    assert(!cameraPreviewActive() && !needsCameraActive());

    // During capture, notifyScreenDim() blanks Motion for 1.5 s across a screen-dim brightness step
    // and re-seeds background so NO false Motion fires when blanking ends!
    simMode = SimMode::DimBlank;
    dimTriggered = false;
    assert(start(10, false, false, false));
    waitWorker();
    assert(dimTriggered && findingCount() == 0);
}

void checkSoundWavExtensionAndRiseLog() {
    // Ambient 38 dB fan: RF triggers at s=6 (not Sound!) -> WAV must NOT extend to 8 s!
    // Sound triggers at s=16 with continued loudness at s=17..18 -> WAV DOES extend!
    simMode = SimMode::FanWavCheck;
    assert(start(24, false, true, false));
    waitWorker();
    const uint32_t id = status().id;
    Finding f0{}, f1{};
    assert(findingCount() == 2);
    assert(finding(0, f0) && f0.at == 6 && f0.sources == Wifi && f0.audio);
    assert(f0.readings.data[SoundRise] != MissingValue && f0.readings.data[SoundRise] < 40);
    assert(finding(1, f1) && f1.at == 16 && f1.sources == Sound && f1.audio);
    assert(f1.readings.data[SoundRise] >= 150);

    char wavRf[48], wavSnd[48];
    mediaPath(id, 6, true, wavRf);
    mediaPath(id, 16, true, wavSnd);
    const auto szRf = fs::file_size(wavRf);
    const auto szSnd = fs::file_size(wavSnd);
    // RF clip should be <= 5.2 s (2 s pre + 3 s post, NO fan extension!), whereas extended Sound clip is longer!
    assert(szRf <= 44 + uintmax_t(5.3 * 16000) * 2);
    assert(szSnd > szRf + uintmax_t(1.0 * 16000) * 2);
}

void checkLearnRoomFlowAndStallGate() {
    simMode = SimMode::Idle;
    // Seed stationary Home RF peers:
    nowUs = 50000000LL;
    for (int i = 0; i < 5; ++i) {
        const RadioSample s[] = {{0xCAFE01ULL, -58, true}};
        radioSamples(false, true, 1, s, 1);
        nowUs += 1000000LL;
    }
    const auto snapHome = liveSnapshot();
    assert(snapHome.ch[ChRadio].available && !snapHome.radioWarmingUp && snapHome.wifiFreshScans >= 5);

    // 1. Stationary skipStepBack() preserves warm Home RF peers & EMF tare runs on startLearn().
    const unsigned taresBefore = g_emf_tare_calls;
    assert(startLearn(false, 0));
    assert(g_emf_tare_calls == taresBefore + 1);
    assert(learnStatus().phase == LearnPhase::StepBack);
    assert(needsCameraActive() && needsFastRadio() && !silenceAudio());
    nowUs += 4100000LL; // last second of StepBack silences audio!
    assert(silenceAudio());
    const unsigned taresBeforeSkip = g_emf_tare_calls;
    skipStepBack();
    assert(g_emf_tare_calls == taresBeforeSkip + 1);
    assert(learnStatus().phase == LearnPhase::Sampling && silenceAudio());
    assert(liveSnapshot().wifiFreshScans >= 5); // restored!
    cancelLearn();
    assert(learnStatus().phase == LearnPhase::Idle);

    // 2. Carry motion (> 250 mg on Home) prevents restoring stale Home RF peers on skipStepBack()!
    acceleration(0, 0, 1.0f);
    nowUs += 100000LL;
    acceleration(0, 0, 1.6f); // ~540 mg carry motion
    nowUs += 100000LL;
    assert(startLearn(false, 0));
    skipStepBack();
    assert(liveSnapshot().wifiFreshScans == 0); // NOT restored after carry!

    // 3. Dynamic RF stall gate: with wifi active & only 3 fresh scans at 10 s -> waits until 5th scan (or 20 s cap)!
    uint8_t darkLevels[24 * 14];
    memset(darkLevels, 5, sizeof(darkLevels)); // ~2% light -> tooDark!
    int16_t quietAudio[512]{};
    // Run 10 s of Sampling with only 3 Wi-Fi scans and dark camera frames:
    for (int step = 0; step < 10; ++step) {
        nowUs += 1000000LL;
        makeToneBlock(quietAudio, 256, 40);
        microphone(quietAudio, 256);
        acceleration(0, 0, 1.0f);
        camera(nullptr, darkLevels, 0);
        if (step < 3) {
            const RadioSample w[] = {{0xCAFE02ULL, -55, true}};
            radioSamples(false, true, 1, w, 1);
        }
        update();
    }
    auto ls = learnStatus();
    assert(ls.phase == LearnPhase::Sampling && ls.waitingForRadio && ls.phaseDurationMs == 20000u);
    // Feed 2 more fresh Wi-Fi scans -> exits Sampling IMMEDIATELY (before 20 s cap)!
    for (int k = 0; k < 2; ++k) {
        nowUs += 1000000LL;
        const RadioSample w[] = {{0xCAFE02ULL, -55, true}};
        radioSamples(false, true, 1, w, 1);
        update();
    }
    ls = learnStatus();
    assert(ls.phase == LearnPhase::Done && !ls.waitingForRadio);
    assert(ls.ch[ChMotion].sampled && ls.ch[ChMotion].tooDark);
    assert(ls.ch[ChSound].sampled && !ls.ch[ChSound].noisy);
    assert(ls.ch[ChRadio].sampled && !ls.ch[ChRadio].noisy);
    assert(ls.suggested.radio == thresholds().radio); // zero double-cushioning!
    cancelLearn();

    // 4. RF stall 20 s hard cap when active radio never delivers 5 scans:
    assert(startLearn(false, 0));
    skipStepBack();
    for (int s = 0; s < 20; ++s) {
        nowUs += 1000000LL;
        update();
    }
    assert(learnStatus().phase == LearnPhase::Done);
    cancelLearn();

    // 5. Learn + Arm (armAfter=true) with noisy Vibration -> Auto-Quiet raises session margin without editing NVS limits!
    const Thresholds limitsBefore = thresholds();
    assert(startLearn(true, 6));
    // StepBack 5 s -> Sampling (must re-tare EMF once resting on table!)
    const unsigned taresBeforeTable = g_emf_tare_calls;
    for (int s = 0; s < 5; ++s) {
        nowUs += 1000000LL;
        update();
    }
    assert(learnStatus().phase == LearnPhase::Sampling);
    assert(g_emf_tare_calls == taresBeforeTable + 1);
    // Feed 10 s with calm RF (5 scans), bright calm camera, quiet sound, and noisy vibration bursts!
    uint8_t brightLevels[24 * 14];
    memset(brightLevels, 128, sizeof(brightLevels));
    for (int s = 0; s < 10; ++s) {
        nowUs += 1000000LL;
        for (int k = 0; k < 10; ++k) {
            // 97% calm floor + 1 intermittent 3-sample ~95 mg thump burst (below p95 -> residual spike!).
            const float z = (s == 4 && k >= 2 && k <= 4) ? 1.14f : 1.0f;
            acceleration(0, 0, z);
            nowUs += 15000LL;
        }
        makeToneBlock(quietAudio, 256, 30);
        microphone(quietAudio, 256);
        camera(nullptr, brightLevels, 0);
        if (s < 6) {
            const RadioSample w[] = {{0xCAFE03ULL, -56, true}};
            radioSamples(false, true, 1, w, 1);
            const RadioSample b[] = {{0xB1E003ULL, -62, true}};
            radioSamples(true, true, 1, b, 1);
        }
        update();
    }
    ls = learnStatus();
    assert(ls.phase == LearnPhase::Verdict && ls.armAfter);
    assert(ls.ch[ChVibration].noisy && ls.autoAdjusted && ls.suggested.vibration > limitsBefore.vibration);
    assert(thresholds().vibration == limitsBefore.vibration); // persisted limits UNCHANGED!
    // Tap "Arm Now" -> immediately begins capture preserving learned baselines!
    skipVerdictArmNow();
    assert(active() && learnStatus().phase == LearnPhase::Idle);
    waitWorker();
    assert(status().phase == Phase::Done);
    SessionNote autoNote{};
    assert(sessionNote(status().id, autoNote) && (autoNote.autoAdjustedMask & Vibration));
}

void checkFloodGuardLiveSessionAndNotes() {
    // 1. Live hunt with repeated solo Wi-Fi spikes triggers Tier 3 Flood Guard & saves SessionNote to NVS!
    simMode = SimMode::FloodSoloWifi;
    assert(start(150, false, false, false));
    waitWorker();
    const uint32_t id = status().id;
    const auto diag = armedDiagnostics();
    assert((diag.floodGuardedMask & Wifi) != 0);
    assert(diag.perSourceCount[3] >= 8u);
    assert((diag.lastSources & Wifi) != 0);
    SessionNote note{};
    assert(sessionNote(id, note) && note.valid && (note.floodGuardedMask & Wifi));

    // 2. analyzeOpenSession() on a heavy log with 40 findings (36 Wifi, 4 Sound) -> detects dominant Wifi!
    fs::create_directories("GT/00009999");
    char hdr[160];
    int hn = snprintf(hdr, sizeof(hdr), "GT4,9999,400,2026-12-22 02:00:00,15,45,10,6,8");
    assert(appendChecksum(hdr, sizeof(hdr), hn));
    FILE *log = fopen("GT/00009999/LOG.CSV", "wb");
    assert(log);
    assert(writeBytes(log, hdr, strlen(hdr)));
    assert(writeBytes(log, Columns, sizeof(Columns) - 1));
    assert(writeBytes(log, MeasurementColumns, sizeof(MeasurementColumns) - 1));
    uint32_t fcount = 0;
    for (uint32_t s = 0; s < 400; ++s) {
        Finding row{};
        row.at = s;
        row.available = Sound | Wifi;
        row.db = 32.0f;
        row.wifiDelta = 2.0f;
        row.wifiCount = 3;
        row.readings.data[WifiRssi] = -55;
        row.readings.data[SoundRise] = 25;
        if (s >= 10 && s < 370 && (s - 10) % 10 == 0) {
            row.sources = Wifi;
            row.wifiDelta = 12.0f;
            ++fcount;
        } else if (s >= 372 && s <= 396 && (s - 372) % 8 == 0) {
            row.sources = Sound;
            row.db = 52.0f;
            ++fcount;
        }
        assert(writeRow(log, row, fcount));
    }
    assert(finish(log, writeBytes(log, "END\n", 4)));

    refresh();
    waitWorker();
    assert(capture::open(9999));
    waitWorker();
    SessionNote analyzed{};
    assert(analyzeOpenSession(analyzed) && analyzed.valid && analyzed.id == 9999);
    assert(analyzed.totalFindings == 40u && analyzed.dominantSource == Wifi && analyzed.dominantCount == 36u);
    assert(analyzed.recommendedLimit >= 12);

    // 3. Regression: simultaneous Wifi|Ble findings must NOT double-count into false >75% Radio dominance!
    // 34 total findings: 17 Wifi|Ble + 17 Sound (50% Radio, 50% Sound) -> dominantSource MUST be 0!
    auto fastLim = thresholds();
    fastLim.interval = 1;
    assert(setThresholds(fastLim));
    simMode = SimMode::NoDoubleCountNote;
    assert(start(115, false, false, false));
    waitWorker();
    const uint32_t idMix = status().id;
    SessionNote mixNote{};
    assert(sessionNote(idMix, mixNote) && mixNote.valid);
    assert(mixNote.totalFindings > 30u && mixNote.dominantSource == 0u);
    assert(setThresholds(presetThresholds(RoomPreset::Normal)));
}

} // namespace

void vTaskDelay(int ms) {
    if (ms <= 1) return;
    nowUs += ms * 1000;
    if (state.phase != Phase::Running) return;

    const uint32_t s = elapsedMs() / 1000;
    const uint32_t subMs = elapsedMs() % 1000;
    int16_t block[512]{};

    if (simMode == SimMode::MutedLog) {
        makeToneBlock(block, 256, s == 4 ? 25000 : 10);
        microphone(block, 256);
        acceleration(0, 0, s == 4 ? 1.8f : 1.0f);
        update();
        return;
    }

    if (simMode == SimMode::DimBlank) {
        uint8_t levels[24 * 14];
        if (s == 4 && subMs == 0 && !dimTriggered) {
            notifyScreenDim();
            dimTriggered = true;
        }
        // Step brightness dramatically right during screen dim (s >= 4): local bright patch changes!
        memset(levels, 110, sizeof(levels));
        if (s >= 4) memset(levels, 180, 120);
        camera(nullptr, levels, 0);
        update();
        return;
    }

    if (simMode == SimMode::FanWavCheck) {
        // Steady 38 dB fan at true 16 kHz (800 frames / 50 ms).
        int16_t amp = 370;
        if (s >= 16 && s <= 18) amp = 12000; // loud sound event + sustained speech at s=16..18!
        int16_t stereo800[800 * 2];
        makeToneBlock(stereo800, 800, amp);
        microphone(stereo800, 800);
        // Steady Wi-Fi peer at -55 dBm, then jumps to -35 dBm during s=6:
        if (subMs == 0 || subMs == 500) {
            const RadioSample w[] = {{0xAA01ULL, s == 6 ? int8_t(-35) : int8_t(-55), true}};
            radioSamples(false, true, 1, w, 1);
        }
        update();
        return;
    }

    if (simMode == SimMode::FloodSoloWifi) {
        if (subMs == 0 || subMs == 500) {
            // Alternate calm (-55) and huge solo spikes (-15 -> +40 dB excess, exceeds even +9 dB FG margin!)
            // 10 s cycles so every spike clears hysteresis and fires every cooldown window:
            const bool spike = (s >= 4) && ((s % 10) == 4 || (s % 10) == 5);
            const RadioSample w[] = {{0xF100DULL, spike ? int8_t(-15) : int8_t(-55), true}};
            radioSamples(false, true, 1, w, 1);
        }
        update();
        return;
    }

    if (simMode == SimMode::NoDoubleCountNote) {
        // Every 6 s (from s=6..113): s%6==0,1 simultaneous Wifi|Ble spike (multi-sensor, bypasses FG),
        // s%6==3 solo Sound clap -> ~18 Wifi|Ble findings + ~18 Sound findings (50% each, NOT 100% Radio!).
        if (subMs == 0 || subMs == 500) {
            const bool rfSpike = (s >= 6) && ((s % 6) == 0 || (s % 6) == 1);
            const RadioSample w[] = {{0xD00B1ULL, rfSpike ? int8_t(-15) : int8_t(-55), true}};
            const RadioSample b[] = {{0xD00B2ULL, rfSpike ? int8_t(-15) : int8_t(-60), true}};
            radioSamples(false, true, 1, w, 1);
            radioSamples(true, true, 1, b, 1);
        }
        const bool soundSpike = (s >= 6) && ((s % 6) == 3) && (subMs == 0);
        makeToneBlock(block, 256, soundSpike ? 25000 : 15);
        microphone(block, 256);
        update();
        return;
    }

    update();
}

int main() {
    checkRfTrackerPure();
    checkSoundTrackerPure();
    checkVibrationTrackerPure();
    checkMotionTrackerPure();
    checkPortChannelsPure();
    checkFloodGuardAndHelpersPure();

    init();
    waitWorker();
    checkRoomConfigNvsAndPresets();
    checkCameraPreviewAndDimBlank();
    checkSoundWavExtensionAndRiseLog();
    checkLearnRoomFlowAndStallGate();
    checkFloodGuardLiveSessionAndNotes();
    puts("All Tier 1/2/3 environmental baselining engine tests passed.");
    return 0;
}

#include "capture.cpp"
#include <filesystem>
#include <fstream>

using namespace capture;

/* Test schedule (40 seconds):
 *  0..2  : Arm Thermal (-1.5..27 C), Ncir (-2.5 C), Distance (1000 mm), Emf (4 mG)
 *  3     : Calm near-threshold readings (720 mm >= 720 mm, Emf 12 mG < 25 mG) -> no trigger
 *  4..13 : Sustained anomaly: Distance & Emf trigger at s=4; Thermal (-4.5 C) & Ncir (+0.5 C) trigger at s=5 (2 s glitch dwell)
 *  14    : Clear all hysteresis (Distance 1000 mm >= 900 mm, Emf 5 mG < 15 mG)
 *  15..16: Sustained 2-second pulse: Distance & Emf at s=15; Thermal (warm 30 C) & Ncir (-5.5 C) at s=16 (2 s dwell)
 *  17..18: 2-second ToF signal dropout (Distance unavailable for 2 s while armed at 1000 mm!)
 *  19..23: Close < 40 mm doorway reflection (35 mm) at s=23 (after 8s interval from s=15) -> Trigger fires against preserved 1000 mm baseline!
 *  24..26: 3-second ToF disconnect (Distance unavailable for 3 consecutive seconds -> resets baseline!)
 *  27..29: Short range (300 mm < 400 mm) cannot arm new baseline
 *  30..32: Valid new doorway range (400 mm for 3 s) arms new 400 mm baseline
 *  33    : Close pass 287 mm (< 288 mm) -> Trigger fires on new 400 mm baseline!
 */
static bool dropsOnly;
static bool singleGlitches;

void vTaskDelay(int ms) {
    if (ms == 1) return;
    nowUs += 500000;
    if (state.phase != Phase::Running) return;

    const int second = elapsedMs() / 1000;

    if (second == 4) {
        measure({{Ambient, -123}, {Humidity, 486}, {ImuTemp, NAN}, {Balance, -75}, {Charging, 0}});
        acceleration(.25f, 0, 1);
    }
    if (singleGlitches) {
        // 1-second -5.1 C NCIR glitches every 3 seconds (reproducing Night 1 U028 spikes) MUST produce 0 triggers!
        port(Ncir, (second >= 4 && second % 3 == 1) ? 17.0f : 22.1f);
        return;
    }
    if (dropsOnly) {
        if (second == 3) port(Emf, 42);
        // Sustained 2-second cold drops at s=4..5, 8..9, 12..13, 16..17, ... (4 s cycle) -> MUST obey 8 s cooldown!
        const bool drop = second >= 4 && ((second - 4) % 4 < 2);
        port(Ncir, drop ? 19.f : 22.f);
        return;
    }
    if (second == 17 || second == 18) {
        // 2-second ToF dropout (e.g. dark coat absorbing IR): must NOT erase armed 1000 mm baseline!
        port(Distance, 0);
        update();
        return;
    }
    if (second >= 19 && second <= 23) {
        port(Distance, second == 23 ? 35 : 1000);
        update();
        return;
    }
    if (second >= 24 && second <= 26) {
        // 3 consecutive missed seconds indicate a disconnected sensor and reset the baseline.
        port(Thermal, 28, 25);
        port(Ncir, NAN);
        port(Distance, 0);
        return;
    }
    if (second > 26) {
        // A new sensor must establish a new baseline. A short range cannot arm the detector.
        port(Distance, second < 30 ? 300 : second < 33 ? 400 : 287);
        update();
        return;
    }

    const bool blocked = second >= 4 && second < 14;
    const bool pulse = second == 15 || second == 16;
    port(Distance, second == 15 ? 610 : blocked ? 700 : second == 3 ? 720 : 1000);
    port(Thermal, blocked ? -4.5f : -1.5f, pulse ? 30 : 27);
    port(Ncir, pulse ? -5.5f : blocked ? .5f : -2.5f);
    port(Emf, second == 15 ? 140.0f : blocked ? 68.0f : second == 3 ? 12.0f : 4.0f);
    update();
}

static void waitWorker() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && !status().error[0]);
}

static void checkReadings() {
    Finding row;
    const unsigned all = Thermal | Ncir | Distance | Emf;
    assert(findingCount() == 6);
    assert(reading(3, row) && row.available == all && !row.sources && row.emfMg == 12.0f);
    assert(finding(0, row) && row.at == 4 && row.sources == (Distance | Emf));
    assert(row.readings.data[Ambient] == -123 && row.readings.data[Humidity] == 486);
    assert(row.readings.data[ImuTemp] == MissingValue && row.readings.data[Balance] == -75);
    assert(row.readings.data[Charging] == 0 && row.readings.data[AccelX] == 250);
    assert(row.coolC == -4.5f && row.warmC == 27 && row.spotC == .5f && row.distanceMm == 700 && row.emfMg == 68.0f);
    // Thermal & Ncir confirm on 2nd consecutive second (s=5).
    assert(finding(1, row) && row.at == 5 && row.sources == (Thermal | Ncir));
    assert(reading(13, row) && !row.sources);
    assert(finding(2, row) && row.at == 15 && row.sources == (Distance | Emf));
    assert(row.coolC == -1.5f && row.warmC == 30 && row.spotC == -5.5f && row.distanceMm == 610 && row.emfMg == 140.0f);
    assert(finding(3, row) && row.at == 16 && row.sources == (Thermal | Ncir));
    // 2-sec dropout at 17..18 preserved the 1000 mm baseline, so 35 mm at s=23 triggers Distance!
    assert(!reading(17, row) && !reading(18, row));
    assert(finding(4, row) && row.at == 23 && row.sources == Distance && row.distanceMm == 35);
    // 3-sec disconnect at 24..26 wiped the baseline; 300 mm could not arm; 400 mm armed; 287 mm triggered at s=33!
    assert(!reading(24, row) && !reading(25, row) && !reading(26, row));
    assert(reading(27, row) && row.available == Distance && !row.sources);
    assert(finding(5, row) && row.at == 33 && row.sources == Distance && row.distanceMm == 287);
}

static void checkLegacyLogs() {
    // 1. Legacy 17-column GT2 log
    std::filesystem::create_directories("GT/12345679");
    std::ofstream log2("GT/12345679/LOG.CSV");
    log2 << "GT2,12345679,4,-,15,45,10,6,8,76ed1985\n"
            "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
            "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,crc32\n"
            "0,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,0011e8c5\n"
            "1,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,f1cbed6f\n"
            "2,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,38d4e5d0\n"
            "3,4,4,0,0,25,52,0,0,0,0,12,1,0,0,1,0bb28ac3\nEND\n";
    log2.close();

    // 2. Legacy 21-column GT3 log (without emf_mG column)
    std::filesystem::create_directories("GT/12345680");
    char hdr[160];
    int hn = snprintf(hdr, sizeof(hdr), "GT3,12345680,2,-,15,45,10,6,8");
    assert(appendChecksum(hdr, sizeof(hdr), hn));
    char r0[160], r1[160];
    int n0 = snprintf(r0, sizeof(r0), "0,128,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1000");
    int n1 = snprintf(r1, sizeof(r1), "1,128,128,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,500");
    assert(appendChecksum(r0, sizeof(r0), n0) && appendChecksum(r1, sizeof(r1), n1));
    std::ofstream log3("GT/12345680/LOG.CSV");
    log3 << hdr << Columns << PortColumns << r0 << r1 << "END\n";
    log3.close();

    refresh();
    waitWorker();
    assert(capture::open(12345679));
    waitWorker();
    Finding row;
    assert(findingCount() == 1 && finding(0, row) && row.sources == Motion);
    assert(!row.readings.any());
    assert(row.available == Motion && !row.coolC && !row.warmC && !row.spotC && !row.distanceMm && !row.emfMg);

    assert(capture::open(12345680));
    waitWorker();
    assert(findingCount() == 1 && finding(0, row) && row.sources == Distance && row.distanceMm == 500 && !row.emfMg);
}

int main() {
    init();
    waitWorker();
    port(Thermal, 10, 20);
    port(Distance, 790);
    port(Ncir, -10);
    port(Emf, 42.5f);
    assert(live().available == (Thermal | Distance | Ncir | Emf) && live().emfMg == 42.5f);
    nowUs += 1100000;
    assert(!live().available && !live().distanceMm && !live().warmC && !live().spotC && !live().emfMg);
    assert(testSensors());
    waitWorker();
    checkReadings();
    assert(start(35));
    waitWorker();
    assert(status().phase == Phase::Done && status().selected == 1);
    checkReadings();
    refresh();
    waitWorker();
    assert(capture::open(1));
    waitWorker();
    checkReadings();
    // 1-second -5.1 C NCIR glitches must produce ZERO findings (Tier 1 2 s glitch dwell).
    singleGlitches = true;
    assert(testSensors());
    waitWorker();
    assert(findingCount() == 0);
    singleGlitches = false;

    // Sustained 2-second NCIR cold drops must obey limits.interval (8 s): s=5, 13, 21, 29, 37, 45, 53 (7 drops + 1 Emf = 8).
    dropsOnly = true;
    for (bool temporary : {true, false}) {
        assert(temporary ? testSensors() : start(60, false));
        waitWorker();
        Finding drop;
        assert(findingCount() == 8);
        assert(finding(0, drop) && drop.at == 3 && drop.sources == Emf);
        assert(finding(1, drop) && drop.at == 5 && drop.sources == Ncir && drop.spotC == 19);
        assert(reading(9, drop) && !drop.sources);
        assert(finding(2, drop) && drop.at == 13 && drop.sources == Ncir);
        assert(finding(7, drop) && drop.at == 53 && drop.sources == Ncir);
    }
    checkLegacyLogs();
    puts("Port A capture log (Emf + 2-sec ToF dropout + legacy GT2/GT3) checks passed");
}

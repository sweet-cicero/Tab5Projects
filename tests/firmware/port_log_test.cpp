#include "capture.cpp"
#include <filesystem>
#include <fstream>

using namespace capture;

void vTaskDelay(int ms) {
    if (ms == 1) return;
    nowUs += 500000;
    if (state.phase != Phase::Running) return;

    const int second = elapsedMs() / 1000;
    const bool first = elapsedMs() % 1000 == 0;
    if (second == 16) {
        port(Thermal, 28, 25);
        port(Ncir, NAN);
        port(Distance, 0);
        return;
    }
    if (second > 16) {
        // A new sensor must establish a new baseline. A short range cannot arm the detector.
        port(Distance, second < 20 ? 300 : second < 23 ? 400 : 287);
        return;
    }

    const bool blocked = second >= 4 && second < 14;
    const bool pulse = second == 15 && first;
    port(Distance, pulse ? 610 : blocked ? 700 : second == 3 ? 720 : 1000);
    port(Thermal, blocked ? -4.5f : -1.5f, pulse ? 30 : 27);
    port(Ncir, pulse ? -5.5f : blocked ? .5f : -2.5f);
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
    const unsigned all = Thermal | Ncir | Distance;
    assert(findingCount() == 3);
    assert(reading(3, row) && row.available == all && !row.sources);
    assert(finding(0, row) && row.at == 4 && row.sources == all);
    assert(row.coolC == -4.5f && row.warmC == 27 && row.spotC == .5f && row.distanceMm == 700);
    assert(reading(13, row) && !row.sources);
    assert(finding(1, row) && row.at == 15 && row.sources == all);
    assert(row.coolC == -1.5f && row.warmC == 30 && row.spotC == -5.5f && row.distanceMm == 610);
    assert(!reading(16, row));
    assert(reading(17, row) && row.available == Distance && !row.sources);
    assert(finding(2, row) && row.at == 23 && row.sources == Distance && row.distanceMm == 287);
}

static void checkGT2() {
    std::filesystem::create_directories("GT/12345679");
    std::ofstream log("GT/12345679/LOG.CSV");
    log << "GT2,12345679,4,-,15,45,10,6,8,76ed1985\n"
           "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
           "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,crc32\n"
           "0,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,0011e8c5\n"
           "1,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,f1cbed6f\n"
           "2,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,38d4e5d0\n"
           "3,4,4,0,0,25,52,0,0,0,0,12,1,0,0,1,0bb28ac3\nEND\n";
    log.close();
    refresh();
    waitWorker();
    assert(capture::open(12345679));
    waitWorker();
    Finding row;
    assert(findingCount() == 1 && finding(0, row) && row.sources == Motion);
    assert(row.available == Motion && !row.coolC && !row.warmC && !row.spotC && !row.distanceMm);
}

int main() {
    init();
    waitWorker();
    port(Thermal, 10, 20);
    port(Distance, 790);
    port(Ncir, -10);
    assert(live().available == (Thermal | Distance | Ncir));
    nowUs += 1100000;
    assert(!live().available && !live().distanceMm && !live().warmC && !live().spotC);
    assert(testSensors());
    waitWorker();
    checkReadings();
    assert(start(30));
    waitWorker();
    assert(status().saved == 30);
    checkReadings();
    checkGT2();
    puts("Port A capture and GT2 checks passed");
}

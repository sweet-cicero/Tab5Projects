#include "capture.cpp"
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace capture;
namespace fs = std::filesystem;

namespace {

int unplugAfterDeletes = -1;

void waitWorker(bool expectError = false) {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && (status().error[0] != '\0') == expectError);
}

void writeCompleteHunt(uint32_t id, bool withStars, bool legacyGt1 = false) {
    char dir[32];
    snprintf(dir, sizeof(dir), "GT/%08u", unsigned(id));
    fs::create_directories(dir);
    char logFile[48];
    snprintf(logFile, sizeof(logFile), "%s/LOG.CSV", dir);
    if (legacyGt1) {
        std::ofstream log(logFile, std::ios::binary);
        char hdr[128];
        int hn = snprintf(hdr, sizeof(hdr), "GT1,%u,4,-", unsigned(id));
        assert(appendChecksum(hdr, sizeof(hdr), hn));
        log << hdr
            << "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
               "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,crc32\n"
               "0,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,0011e8c5\n"
               "1,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,f1cbed6f\n"
               "2,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,38d4e5d0\n"
               "3,4,4,0,0,25,52,0,0,0,0,12,1,0,0,1,0bb28ac3\nEND\n";
        log.close();
        struct {
            Frame steps[15];
            uint16_t valid;
        } old{};
        old.steps[7].level = 25;
        old.steps[7].light = 52;
        old.valid = 1u << 7;
        const uint32_t sum = crc(&old, sizeof(old));
        char grd[48];
        snprintf(grd, sizeof(grd), "%s/00003.GRD", dir);
        std::ofstream grid(grd, std::ios::binary);
        grid.write(reinterpret_cast<const char *>(&old), sizeof(old));
        grid.write(reinterpret_cast<const char *>(&sum), sizeof(sum));
        grid.close();
        return;
    }

    char hdr[160];
    int hn = snprintf(hdr, sizeof(hdr), "GT4,%u,2,2026-12-22 01:00:00,15,45,10,6,8", unsigned(id));
    assert(appendChecksum(hdr, sizeof(hdr), hn));
    FILE *log = fopen(logFile, "wb");
    assert(log);
    assert(writeBytes(log, hdr, strlen(hdr)));
    assert(writeBytes(log, Columns, sizeof(Columns) - 1));
    assert(writeBytes(log, MeasurementColumns, sizeof(MeasurementColumns) - 1));
    Finding r0{}, r1{};
    r0.at = 0; r0.available = Sound; r0.db = 30.0f;
    r1.at = 1; r1.available = Sound; r1.sources = Sound; r1.db = 60.0f; r1.peak = 40;
    assert(writeRow(log, r0, 0));
    assert(writeRow(log, r1, 1));
    assert(finish(log, writeBytes(log, "END\n", 4)));

    if (withStars) {
        char stars[48];
        snprintf(stars, sizeof(stars), "%s/STARS.TXT", dir);
        std::ofstream sf(stars, std::ios::binary);
        sf << "1\n";
    }
}

void writeInterruptedHunt(uint32_t id) {
    char dir[32], mdir[40];
    snprintf(dir, sizeof(dir), "GT/%08u", unsigned(id));
    snprintf(mdir, sizeof(mdir), "%s/M00", dir);
    fs::create_directories(mdir);
    char hdr[160], r0[256];
    int hn = snprintf(hdr, sizeof(hdr), "GT3,%u,60,2026-12-22 01:05:00,15,45,10,6,8", unsigned(id));
    int n0 = snprintf(r0, sizeof(r0), "0,1,0,320,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0");
    assert(appendChecksum(hdr, sizeof(hdr), hn));
    assert(appendChecksum(r0, sizeof(r0), n0));
    char logFile[48], orphan[64];
    snprintf(logFile, sizeof(logFile), "%s/LOG.CSV", dir);
    snprintf(orphan, sizeof(orphan), "%s/00002.BMP", mdir);
    std::ofstream log(logFile, std::ios::binary);
    log << hdr << Columns << PortEmfColumns << r0 << "1,4,4,320";
    log.close();
    std::ofstream bmp(orphan, std::ios::binary);
    bmp << "BM_TRUNC";
}

} // namespace

void vTaskDelay(int ms) {
    if (ms == 1 && unplugAfterDeletes > 0) {
        if (--unplugAfterDeletes == 0) {
            SD_MMC.sd_mounted = false;
            SD_MMC.card_present = false;
        }
        return;
    }
    if (ms <= 1) return;
    nowUs += ms * 1000;
    if (state.phase != Phase::Running) return;
    update();
}

int main() {
    init();
    waitWorker();
    assert(sessionCount() == 0);
    // Refuses when 0 sessions exist:
    assert(!startDeleteAllSessions());

    // Populate 4 diverse hunts: complete+stars, complete, interrupted+orphan, legacy GT1.
    writeCompleteHunt(1, true, false);
    writeCompleteHunt(2, false, false);
    writeInterruptedHunt(3);
    writeCompleteHunt(4, false, true);

    refresh();
    waitWorker();
    assert(sessionCount() == 4);

    // Guard rails: refuse during USB transfer, unmounted SD, Learn Room, or active Capture!
    g_usb_transfer_active = true;
    assert(!startDeleteAllSessions());
    g_usb_transfer_active = false;

    SD_MMC.sd_mounted = false;
    assert(!startDeleteAllSessions());
    SD_MMC.sd_mounted = true;

    assert(startLearn(false, 0));
    assert(!startDeleteAllSessions());
    cancelLearn();

    assert(start(4, false, false, false));
    assert(!startDeleteAllSessions());
    waitWorker();
    assert(sessionCount() == 5); // hunts 1..5 exist now

    // Happy path: deletes all 5 hunts cleanly!
    const uint32_t epochBefore = hal_storage_get_epoch();
    assert(startDeleteAllSessions());
    assert(deleteAllStatus().running && !deleteAllStatus().done && deleteAllStatus().totalCount == 5);
    assert(!startDeleteAllSessions()); // refuses double-start while running
    waitWorker();
    auto ds = deleteAllStatus();
    assert(!ds.running && ds.done && ds.deletedCount == 5 && ds.failedCount == 0 &&
           ds.totalCount == 5 && ds.lastOutcome == DeleteOutcome::Ok);
    assert(hal_storage_get_epoch() > epochBefore);
    assert(sessionCount() == 0);
    for (int id = 1; id <= 5; ++id) {
        char p[32];
        snprintf(p, sizeof(p), "GT/%08d", id);
        assert(!fs::exists(p));
    }
    clearDeleteAllStatus();
    assert(!deleteAllStatus().done && deleteAllStatus().deletedCount == 0);

    // Foreign-file safety: hunt 11 has unexpected NOTES.TXT -> MUST be skipped while 10 & 12 delete!
    writeCompleteHunt(10, false, false);
    writeCompleteHunt(11, false, false);
    writeCompleteHunt(12, false, false);
    fs::create_directories("GT/00000011/M00");
    {
        std::ofstream f("GT/00000011/M00/KEEP_ME.TXT");
        f << "precious user note";
    }
    refresh();
    waitWorker();
    assert(sessionCount() == 3);

    assert(startDeleteAllSessions());
    waitWorker(false);
    assert(status().error[0] == '\0'); // Partial BadReq skip must NOT poison Home/Review SD status!
    ds = deleteAllStatus();
    assert(!ds.running && ds.done && ds.totalCount == 3 && ds.deletedCount == 2 &&
           ds.failedCount == 1 && ds.lastOutcome == DeleteOutcome::BadReq);
    assert(!fs::exists("GT/00000010") && !fs::exists("GT/00000012"));
    assert(fs::exists("GT/00000011/M00/KEEP_ME.TXT"));
    assert(sessionCount() == 1);
    fs::remove("GT/00000011/M00/KEEP_ME.TXT");
    fs::remove("GT/00000011/M00");
    clearDeleteAllStatus();

    // Mid-batch SD unplug check: 3 hunts, card disappears after deleting the 1st hunt!
    writeCompleteHunt(20, false, false);
    writeCompleteHunt(21, false, false);
    refresh();
    waitWorker();
    assert(sessionCount() == 3);
    unplugAfterDeletes = 1;
    assert(startDeleteAllSessions());
    waitWorker(true);
    unplugAfterDeletes = -1;
    ds = deleteAllStatus();
    assert(!ds.running && ds.done && ds.deletedCount == 1 && ds.failedCount == 2 &&
           ds.lastOutcome == DeleteOutcome::NoSd && sessionCount() == 0);

    // Remount and clean up remaining 2 hunts cleanly:
    SD_MMC.card_present = true;
    SD_MMC.sd_mounted = true;
    clearDeleteAllStatus();
    refresh();
    waitWorker();
    assert(sessionCount() == 2);
    assert(startDeleteAllSessions());
    waitWorker();
    ds = deleteAllStatus();
    assert(!ds.running && ds.done && ds.deletedCount == 2 && ds.failedCount == 0 &&
           ds.lastOutcome == DeleteOutcome::Ok && sessionCount() == 0);

    puts("All Delete All Hunts safety & batch-deletion tests passed.");
    return 0;
}

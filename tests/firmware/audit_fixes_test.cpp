#include "hal_internal.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

static int failWriteCountdown = -1;
static size_t hookedWrite(const void *p, size_t n, size_t len, FILE *f) {
    if (failWriteCountdown >= 0 && failWriteCountdown-- == 0) {
        return fwrite(p, n, len / 2, f);
    }
    return fwrite(p, n, len, f);
}
#define fwrite hookedWrite
#include "capture.cpp"
#undef fwrite

using namespace capture;
namespace fs = std::filesystem;

enum class Mode { Normal, RadioBle, DimShadow };
static Mode testMode = Mode::Normal;

void vTaskDelay(int ms) {
    if (ms <= 1) return;
    nowUs += 250000; // 4 Hz step
    if (state.phase != Phase::Running) return;

    const uint32_t s = elapsedMs() / 1000;
    const uint32_t sub = (elapsedMs() / 250) % 4;

    if (testMode == Mode::Normal) {
        uint8_t cells[24 * 14];
        memset(cells, 80, sizeof(cells));
        if (s == 4 || s == 13) memset(cells, 210, 90);
        static uint16_t img[Width * Height];
        camera(needsPhoto() ? img : nullptr, cells);
        port(Emf, (s == 4) ? 55.0f : 3.0f);
    } else if (testMode == Mode::RadioBle) {
        if (sub == 0) {
            if (s >= 1 && s <= 4) {
                // Scans #1..#4: warm up room sensor (-68 dBm) + transient passerby phone (-48 dBm)
                const RadioSample scan[] = {{0xAA1122334455ULL, -48, true}, {0xCCDDEE010203ULL, -68, true}};
                radioSamples(true, true, 2, scan, 2);
            } else if (s == 5 || s == 6) {
                // Passerby phone vanished; room sensor still steady at -68 dBm -> MUST NOT false-trigger!
                const RadioSample scan[] = {{0xCCDDEE010203ULL, -68, true}};
                radioSamples(true, true, 1, scan, 1);
            } else if (s == 8 || s == 9) {
                // 2 consecutive fresh shadowed scans (-68 -> -82 dBm, +14 dB drop) -> MUST trigger Ble at s=9!
                const RadioSample scan[] = {{0xCCDDEE010203ULL, -82, true}};
                radioSamples(true, true, 1, scan, 1);
            }
        }
    } else if (testMode == Mode::DimShadow) {
        // Dim room baseline: luma 26 (~10% light)
        uint8_t cells[24 * 14];
        memset(cells, 26, sizeof(cells));
        if (s == 4) {
            // Brief 1-second dark dip right across the lens (luma 8 -> ~3% light < 8%)
            memset(cells, 8, sizeof(cells));
        } else if (s == 5) {
            // Person steps back into the dim 10% room (60 cells bright at luma 95 -> 18% motion!)
            memset(cells, 95, 60);
        }
        camera(nullptr, cells);
    }
    update();
}

static void runWorker(bool expectError = false) {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && (status().error[0] != '\0') == expectError);
}

static void checkHotUnplugAndFailedNewFileCleanup() {
    // 1. Failed newFile() header write must NOT leave an orphan GT/00000001 folder AND must mark SD unmounted!
    failWriteCountdown = 0;
    assert(start(6, false, false, false));
    runWorker(true);
    failWriteCountdown = -1;
    assert(status().phase == Phase::Error);
    assert(!SD_MMC.sd_mounted);
    assert(!fs::exists("GT/00000001"));

    // 2. While card is physically out (card_present == false), Refresh fails cleanly and stays unmounted.
    SD_MMC.card_present = false;
    const unsigned remountsBefore = SD_MMC.remount_calls;
    refresh();
    runWorker(true);
    assert(!SD_MMC.sd_mounted && SD_MMC.remount_calls > remountsBefore);

    // 3. Reinsert card (card_present = true, WITHOUT manually touching sd_mounted!) -> start() auto-remounts!
    SD_MMC.card_present = true;
    assert(!SD_MMC.sd_mounted);
    const unsigned refreshesBefore = SD_MMC.refresh_calls;
    testMode = Mode::Normal;
    assert(start(16, true, false, false));
    runWorker(false);
    assert(SD_MMC.sd_mounted && status().phase == Phase::Done && status().selected == 1);
    assert(SD_MMC.refresh_calls > refreshesBefore);

    // 4. Pull card while mounted (sd_mounted is STILL true!), then Refresh -> probe detects pull & marks unmounted!
    SD_MMC.card_present = false;
    assert(SD_MMC.sd_mounted);
    refresh();
    runWorker(true);
    assert(!SD_MMC.sd_mounted && sessionCount() == 0);

    // 5. Reinsert card -> single Refresh auto-remounts and restores session list!
    SD_MMC.card_present = true;
    assert(!SD_MMC.sd_mounted);
    refresh();
    runWorker(false);
    assert(SD_MMC.sd_mounted && sessionCount() == 1);
}

static void checkStarsPersistence() {
    assert(capture::open(1));
    runWorker(false);
    Finding f0{}, f1{};
    assert(findingCount() == 2 && finding(0, f0) && finding(1, f1));
    assert(f0.at == 4 && (f0.sources & Emf) && f0.emfMg == 55.0f);
    assert(f1.at == 13);
    assert(!isStarred(4) && !isStarred(13) && !setStarred(3, true));

    // Star both findings -> RAM updates immediately, worker writes STARS.TXT.
    assert(setStarred(4, true) && isStarred(4));
    assert(setStarred(13, true) && isStarred(13));
    runWorker(false);
    assert(fs::exists("GT/00000001/STARS.TXT"));

    // Record a second hunt (#2), verify hunt #1's stars reload from STARS.TXT on reopen!
    assert(start(6, false, false, false));
    runWorker(false);
    assert(status().selected == 2 && !isStarred(4));

    assert(capture::open(1));
    runWorker(false);
    assert(isStarred(4) && isStarred(13));

    // Delete finding at s=4 -> star at 4 is removed from STARS.TXT while star at 13 survives!
    assert(previewDelete(1, 4));
    runWorker(false);
    assert(confirmDelete(1, 4));
    runWorker(false);
    assert(!isStarred(4) && isStarred(13) && fs::exists("GT/00000001/STARS.TXT"));

    // Unstarring the last finding removes STARS.TXT cleanly; re-starring recreates it for WholeSession delete test.
    assert(setStarred(13, false) && !isStarred(13));
    runWorker(false);
    assert(!fs::exists("GT/00000001/STARS.TXT"));
    assert(setStarred(13, true) && isStarred(13));
    runWorker(false);
    assert(fs::exists("GT/00000001/STARS.TXT"));

    // WholeSession delete removes STARS.TXT + M00 + LOG.CSV + directory cleanly!
    DeletePreview dp{};
    assert(previewDelete(1, WholeSession));
    runWorker(false);
    assert(deletePreview(dp) && confirmDelete(1, WholeSession));
    runWorker(false);
    assert(!fs::exists("GT/00000001"));
}

static void checkInterruptedAndZeroRowCrashDeletion() {
    // 1. Create a 0-row crash hunt (GT/00000010): valid GT3 header, 0 rows, no END\n
    fs::create_directories("GT/00000010");
    char hdr10[160];
    int n10 = snprintf(hdr10, sizeof(hdr10), "GT3,10,60,2026-12-14 19:00:00,15,45,10,6,8");
    assert(appendChecksum(hdr10, sizeof(hdr10), n10));
    {
        std::ofstream f("GT/00000010/LOG.CSV", std::ios::binary);
        f << hdr10 << Columns << PortEmfColumns;
    }

    // 2. Create an interrupted mid-hunt crash session (GT/00000011): 2 rows + truncated 3rd line + orphan M00/00002.BMP
    fs::create_directories("GT/00000011/M00");
    char hdr11[160], row0[192], row1[192];
    int n11 = snprintf(hdr11, sizeof(hdr11), "GT3,11,60,2026-12-14 19:05:00,15,45,10,6,8");
    int r0 = snprintf(row0, sizeof(row0), "0,1,0,350,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0");
    int r1 = snprintf(row1, sizeof(row1), "1,1,1,600,0,0,0,0,0,0,0,43,0,0,0,1,0,0,0,0,0");
    assert(appendChecksum(hdr11, sizeof(hdr11), n11));
    assert(appendChecksum(row0, sizeof(row0), r0));
    assert(appendChecksum(row1, sizeof(row1), r1));
    {
        std::ofstream f("GT/00000011/LOG.CSV", std::ios::binary);
        f << hdr11 << Columns << PortEmfColumns << row0 << row1 << "2,4,4,350,0,25"; // truncated mid-row!
    }
    {
        std::ofstream orphanBmp("GT/00000011/M00/00002.BMP", std::ios::binary);
        orphanBmp << "BM_TRUNCATED_POWER_LOSS";
    }

    refresh();
    runWorker(false);

    // Verify both are recognized as interrupted (NOT complete!)
    assert(capture::open(10));
    runWorker(false);
    Session s10{};
    assert(session(1, s10) && s10.id == 10 && s10.interrupted && s10.elapsed == 0);
    assert(previewDelete(10, WholeSession));
    runWorker(false);
    assert(confirmDelete(10, WholeSession));
    runWorker(false);
    assert(!fs::exists("GT/00000010"));

    // Verify interrupted session #11 refuses single-finding delete AND refuses foreign .TXT file, then deletes WholeSession!
    assert(capture::open(11));
    runWorker(false);
    assert(!cache->complete && findingCount() == 1);
    assert(previewDelete(11, 1));
    runWorker(true); // Single-finding rewrite on incomplete log is safely blocked

    std::ofstream("GT/00000011/M00/NOTES.TXT") << "Keep me safe";
    assert(previewDelete(11, WholeSession));
    runWorker(true); // Foreign non-GhostTrap file blocks deletion even on interrupted hunt!
    assert(fs::exists("GT/00000011/M00/NOTES.TXT"));
    fs::remove("GT/00000011/M00/NOTES.TXT");

    assert(capture::open(11));
    runWorker(false);
    DeletePreview dp{};
    assert(previewDelete(11, WholeSession));
    runWorker(false);
    assert(deletePreview(dp) && dp.files == 2 && confirmDelete(11, WholeSession));
    runWorker(false);
    assert(!fs::exists("GT/00000011"));
}

static void checkPerMacAdaptiveBleBaseline() {
    testMode = Mode::RadioBle;
    assert(start(12, false, false, false));
    runWorker(false);
    Finding f{};
    // Only s=9 (2nd consecutive shadowed scan -68 -> -82 dBm) triggers; s=5 passerby vanish & s=8 1-scan dwell do NOT!
    assert(findingCount() == 1 && finding(0, f) && f.at == 9 && (f.sources & Ble) && f.bleDelta >= 6);
    assert(reading(5, f) && (f.available & Ble) && !(f.sources & Ble) && f.bleDelta == 0);
}

static void checkDimRoomMotionBackgroundPreservation() {
    testMode = Mode::DimShadow;
    assert(start(8, false, false, false));
    runWorker(false);
    Finding f{};
    // s=4 dipped to 3% light (< 8%), s=5 returned to 10% room with moving silhouette -> Motion MUST fire at s=5!
    assert(findingCount() == 1 && finding(0, f) && f.at == 5 && (f.sources & Motion) && f.motion >= 15);
}

int main() {
    init();
    runWorker(false);
    checkHotUnplugAndFailedNewFileCleanup();
    checkStarsPersistence();
    checkInterruptedAndZeroRowCrashDeletion();
    checkPerMacAdaptiveBleBaseline();
    checkDimRoomMotionBackgroundPreservation();
    puts("All audited HAL & Capture regression checks passed");
}

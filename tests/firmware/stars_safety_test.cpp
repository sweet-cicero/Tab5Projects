#include "hal_internal.h"
#include "tab5_capture.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

static bool failWriteStarsTmp = false;
static bool failSyncStars = false;
static bool failRenameTxtToBak = false;
static bool failRenameTmpToTxt = false;
static bool failRenameBakToTxt = false;
static bool failUnlinkBak = false;
static bool failUnlinkTxt = false;
static bool recordUnlinks = false;
static std::vector<std::string> unlinkLog;
static int starReplaceCount = 0;
static std::function<void()> onTmpToTxtRename;

static size_t checkedWrite(const void *data, size_t size, size_t count, FILE *file) {
    if (failWriteStarsTmp) {
        failWriteStarsTmp = false;
        return fwrite(data, size, (count > 1 ? count / 2 : 0), file);
    }
    return fwrite(data, size, count, file);
}

static int checkedSync(int fd) {
    if (failSyncStars) {
        failSyncStars = false;
        errno = EIO;
        return -1;
    }
    return fsync(fd);
}

static int checkedRename(const char *from, const char *to) {
    // Enforce strict FAT/exFAT semantics: rename() MUST fail if destination already exists!
    std::error_code ec;
    if (fs::exists(to, ec)) {
        errno = EEXIST;
        return -1;
    }
    if (failRenameTxtToBak && strstr(from, "STARS.TXT") && strstr(to, "STARS.BAK")) {
        errno = EIO;
        return -1;
    }
    if (strstr(from, "STARS.TMP") && strstr(to, "STARS.TXT")) {
        if (onTmpToTxtRename) {
            auto cb = std::move(onTmpToTxtRename);
            onTmpToTxtRename = nullptr;
            cb();
        }
        if (failRenameTmpToTxt) {
            errno = EIO;
            return -1;
        }
        ++starReplaceCount;
    }
    if (failRenameBakToTxt && strstr(from, "STARS.BAK") && strstr(to, "STARS.TXT")) {
        errno = EIO;
        return -1;
    }
    return rename(from, to);
}

static int checkedUnlink(const char *path) {
    if (recordUnlinks && strstr(path, "STARS.")) {
        unlinkLog.emplace_back(path);
    }
    if (failUnlinkBak && strstr(path, "STARS.BAK")) {
        errno = EIO;
        return -1;
    }
    if (failUnlinkTxt && strstr(path, "STARS.TXT")) {
        errno = EIO;
        return -1;
    }
    return unlink(path);
}

#define fwrite checkedWrite
#define fsync checkedSync
#define rename checkedRename
#define unlink checkedUnlink
#include "capture.cpp"
#undef unlink
#undef rename
#undef fsync
#undef fwrite

using namespace capture;

void vTaskDelay(int ms) {
    if (ms <= 1) return;
    nowUs += 250000;
    if (state.phase != Phase::Running) return;
    const uint32_t s = elapsedMs() / 1000;
    uint8_t cells[24 * 14];
    memset(cells, 80, sizeof(cells));
    if (s == 4 || s == 13) memset(cells, 210, 90);
    camera(nullptr, cells);
    update();
}

static void runWorker(bool expectError = false) {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && (status().error[0] != '\0') == expectError);
}

static std::string readText(const char *path) {
    std::ifstream in(path, std::ios::binary);
    assert(in.is_open());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static void writeText(const char *path, const std::string &content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    assert(out.is_open());
    out.write(content.data(), std::streamsize(content.size()));
    out.close();
}

static void resetFaults() {
    failWriteStarsTmp = false;
    failSyncStars = false;
    failRenameTxtToBak = false;
    failRenameTmpToTxt = false;
    failRenameBakToTxt = false;
    failUnlinkBak = false;
    failUnlinkTxt = false;
    recordUnlinks = false;
    unlinkLog.clear();
    onTmpToTxtRename = nullptr;
    SD_MMC.sd_mounted = true;
    SD_MMC.card_present = true;
}

static void reopen(uint32_t id) {
    refresh();
    runWorker(false);
    assert(capture::open(id));
    runWorker(false);
    assert(status().selected == id);
}

static void checkFatSafeReplacementAndFailures() {
    static constexpr char Txt[] = "GT/00000001/STARS.TXT";
    static constexpr char Bak[] = "GT/00000001/STARS.BAK";
    static constexpr char Tmp[] = "GT/00000001/STARS.TMP";

    // 1. Initial star save creates STARS.TXT with no leftover TMP/BAK.
    assert(setStarred(4, true) && isStarred(4));
    runWorker(false);
    assert(fs::exists(Txt) && !fs::exists(Bak) && !fs::exists(Tmp));
    assert(readText(Txt) == "4\n");

    // 2. Updating existing STARS.TXT under strict FAT rename-fails-on-EEXIST succeeds cleanly.
    assert(setStarred(13, true) && isStarred(13));
    runWorker(false);
    assert(fs::exists(Txt) && !fs::exists(Bak) && !fs::exists(Tmp));
    assert(readText(Txt) == "4\n13\n");

    // 3. Updating when a stale STARS.BAK is already present removes stale BAK first and succeeds.
    writeText(Bak, "stale\n");
    assert(setStarred(13, false) && !isStarred(13));
    runWorker(false);
    assert(fs::exists(Txt) && !fs::exists(Bak) && !fs::exists(Tmp));
    assert(readText(Txt) == "4\n");

    // 4. Write failure on STARS.TMP leaves STARS.TXT untouched and unlinks STARS.TMP.
    failWriteStarsTmp = true;
    uint8_t snap[(Part + 7) / 8]{};
    snap[4 >> 3] |= uint8_t(1u << (4 & 7u));
    snap[13 >> 3] |= uint8_t(1u << (13 & 7u));
    assert(!writeStarsSnapshot(1, snap, cache->length));
    assert(!SD_MMC.sd_mounted);
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Tmp) && !fs::exists(Bak));
    resetFaults();

    // 5. fsync failure on STARS.TMP leaves STARS.TXT untouched and unlinks STARS.TMP.
    failSyncStars = true;
    assert(!writeStarsSnapshot(1, snap, cache->length));
    assert(!SD_MMC.sd_mounted);
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Tmp) && !fs::exists(Bak));
    resetFaults();

    // 6. Failure unlinking stale STARS.BAK leaves STARS.TXT untouched and unlinks STARS.TMP.
    writeText(Bak, "99\n");
    failUnlinkBak = true;
    assert(!writeStarsSnapshot(1, snap, cache->length));
    assert(!SD_MMC.sd_mounted);
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Tmp) && fs::exists(Bak));
    resetFaults();
    fs::remove(Bak);

    // 7. Failure renaming STARS.TXT -> STARS.BAK leaves STARS.TXT untouched and unlinks STARS.TMP.
    failRenameTxtToBak = true;
    assert(!writeStarsSnapshot(1, snap, cache->length));
    assert(!SD_MMC.sd_mounted);
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Tmp) && !fs::exists(Bak));
    resetFaults();

    // 8. Failure renaming STARS.TMP -> STARS.TXT rolls back STARS.BAK -> STARS.TXT cleanly!
    failRenameTmpToTxt = true;
    assert(!writeStarsSnapshot(1, snap, cache->length));
    assert(!SD_MMC.sd_mounted);
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Tmp) && !fs::exists(Bak));
    resetFaults();

    // 9. Failure renaming STARS.TMP -> STARS.TXT AND rollback rename(BAK -> TXT) fails:
    //    STARS.BAK MUST be preserved on disk so loadStars() recovers the old bookmarks!
    failRenameTmpToTxt = true;
    failRenameBakToTxt = true;
    assert(!writeStarsSnapshot(1, snap, cache->length));
    assert(!SD_MMC.sd_mounted);
    assert(!fs::exists(Txt) && !fs::exists(Tmp) && fs::exists(Bak));
    assert(readText(Bak) == "4\n");
    resetFaults();

    reopen(1);
    assert(isStarred(4) && !isStarred(13));
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Bak) && !fs::exists(Tmp));
}

static void checkPowerLossRecoveryStates() {
    static constexpr char Txt[] = "GT/00000001/STARS.TXT";
    static constexpr char Bak[] = "GT/00000001/STARS.BAK";
    static constexpr char Tmp[] = "GT/00000001/STARS.TMP";

    // 1. Power loss between rename(TXT -> BAK) and rename(TMP -> TXT): only STARS.BAK + STARS.TMP exist.
    //    Must recover OLD valid bookmarks from STARS.BAK, restore STARS.TXT, and remove STARS.TMP.
    fs::remove(Txt);
    writeText(Bak, "4\n");
    writeText(Tmp, "4\n13\n");
    reopen(1);
    assert(isStarred(4) && !isStarred(13));
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(!fs::exists(Bak) && !fs::exists(Tmp));

    // 2. Power loss left 0-byte corrupted STARS.TXT alongside valid STARS.BAK -> recover from STARS.BAK!
    writeText(Txt, "");
    writeText(Bak, "4\n13\n");
    reopen(1);
    assert(isStarred(4) && isStarred(13));
    assert(fs::exists(Txt) && readText(Txt) == "4\n13\n");
    assert(!fs::exists(Bak));

    // 3. Power loss after rename(TMP -> TXT) before unlink(BAK): both valid STARS.TXT (NEW) and STARS.BAK (OLD) exist.
    //    Must load NEW STARS.TXT and clean up STARS.BAK!
    writeText(Txt, "13\n");
    writeText(Bak, "4\n");
    reopen(1);
    assert(!isStarred(4) && isStarred(13));
    assert(fs::exists(Txt) && readText(Txt) == "13\n");
    assert(!fs::exists(Bak));

    // 4. Partial / corrupted STARS.TMP alone (no STARS.TXT, no STARS.BAK) MUST be ignored!
    fs::remove(Txt);
    writeText(Tmp, "4\n13");
    reopen(1);
    assert(!isStarred(4) && !isStarred(13));
    assert(!fs::exists(Txt) && !fs::exists(Bak) && !fs::exists(Tmp));

    // 5. Partial / corrupted STARS.TMP alongside valid STARS.TXT -> load STARS.TXT and remove STARS.TMP!
    writeText(Txt, "4\n");
    writeText(Tmp, "13\ngarbage\n");
    reopen(1);
    assert(isStarred(4) && !isStarred(13));
    assert(fs::exists(Txt) && !fs::exists(Tmp));
}

static void checkIntentionalClearNeverResurrected() {
    static constexpr char Txt[] = "GT/00000001/STARS.TXT";
    static constexpr char Bak[] = "GT/00000001/STARS.BAK";
    static constexpr char Tmp[] = "GT/00000001/STARS.TMP";

    // Seed STARS.TXT + stale STARS.BAK + stale STARS.TMP.
    assert(setStarred(4, true));
    runWorker(false);
    writeText(Bak, "4\n");
    writeText(Tmp, "4\n13\n");

    // If deleting STARS.BAK fails during clear, clear MUST fail before deleting STARS.TXT and keep starsDirty=true!
    failUnlinkBak = true;
    assert(setStarred(4, false) && !isStarred(4));
    runWorker(false);
    assert(!SD_MMC.sd_mounted);
    assert(starsDirty);
    assert(fs::exists(Bak) && fs::exists(Txt));
    resetFaults();

    // Retry clear once storage recovers: verify STARS.TMP and STARS.BAK are deleted BEFORE STARS.TXT!
    recordUnlinks = true;
    unlinkLog.clear();
    assert(flushPendingStars());
    recordUnlinks = false;
    assert(!starsDirty);
    assert(!fs::exists(Txt) && !fs::exists(Bak) && !fs::exists(Tmp));
    int idxBak = -1, idxTxt = -1;
    for (int i = 0; i < int(unlinkLog.size()); ++i) {
        if (unlinkLog[i].find("STARS.BAK") != std::string::npos) idxBak = i;
        if (unlinkLog[i].find("STARS.TXT") != std::string::npos) idxTxt = i;
    }
    assert(idxBak >= 0 && idxTxt >= 0 && idxBak < idxTxt);

    // Reopen session -> bookmarks remain cleared and are NEVER resurrected!
    reopen(1);
    assert(!isStarred(4) && !isStarred(13));
}

static void checkFlushDirtyTrackingAndConcurrency() {
    static constexpr char Txt[] = "GT/00000001/STARS.TXT";

    // 1. Failed write during flushPendingStars() preserves starsDirty=true and snapshot;
    //    auto-remount on reopen/refresh flushes pending stars BEFORE reading from disk!
    failRenameTmpToTxt = true;
    assert(setStarred(4, true) && isStarred(4));
    runWorker(false);
    assert(!SD_MMC.sd_mounted);
    assert(starsDirty);
    assert(!fs::exists(Txt));

    // Storage recovers (card_present stays true, sd_mounted is still false until worker remounts).
    failRenameTmpToTxt = false;
    reopen(1);
    assert(SD_MMC.sd_mounted);
    assert(!starsDirty);
    assert(fs::exists(Txt) && readText(Txt) == "4\n");
    assert(isStarred(4) && !isStarred(13));

    // 2. Concurrent mutation mid-write inside flushPendingStars() MUST NOT be dropped!
    assert(setStarred(4, false));
    runWorker(false);
    assert(!fs::exists(Txt));

    starReplaceCount = 0;
    bool observedDirtyMidWrite = false;
    onTmpToTxtRename = [&]() {
        // starsDirty MUST NOT have been cleared before writeStarsSnapshot() succeeded!
        observedDirtyMidWrite = starsDirty;
        // Simulate a concurrent UI bookmark toggle arriving while the first write is in flight.
        assert(setStarred(13, true));
    };
    assert(setStarred(4, true));
    runWorker(false);
    assert(observedDirtyMidWrite);
    assert(starReplaceCount == 2);
    assert(!starsDirty);
    assert(fs::exists(Txt) && readText(Txt) == "4\n13\n");

    reopen(1);
    assert(isStarred(4) && isStarred(13));
}

static void checkLegacyCompatibility() {
    static constexpr char Txt[] = "GT/00000001/STARS.TXT";
    static constexpr char Bak[] = "GT/00000001/STARS.BAK";

    // Legacy CRLF STARS.TXT with out-of-range, non-finding, and malformed lines.
    fs::remove(Bak);
    writeText(Txt, "4\r\n3\r\nbad\r\n99999\r\n13\r\n");
    reopen(1);
    assert(isStarred(4) && isStarred(13) && !isStarred(3));

    // Legacy 0-byte STARS.TXT without STARS.BAK loads cleanly as 0 stars.
    writeText(Txt, "");
    reopen(1);
    assert(!isStarred(4) && !isStarred(13));
}

static void checkSessionDeletionRemovesAllStarFiles() {
    // 1. Complete session (#1) with STARS.TXT + STARS.BAK + STARS.TMP left behind on disk.
    reopen(1);
    writeText("GT/00000001/STARS.TXT", "4\n");
    writeText("GT/00000001/STARS.BAK", "13\n");
    writeText("GT/00000001/STARS.TMP", "4\n13\n");

    DeletePreview dp{};
    assert(previewDelete(1, WholeSession));
    runWorker(false);
    assert(deletePreview(dp) && dp.id == 1 && dp.at == WholeSession);
    // LOG.CSV + 2 GRDs + STARS.TXT + STARS.BAK + STARS.TMP = 6 files!
    assert(dp.files == 6);
    assert(confirmDelete(1, WholeSession));
    runWorker(false);
    assert(!fs::exists("GT/00000001"));

    // 2. Legacy GT1 session with STARS.TXT + STARS.BAK + STARS.TMP in root folder (interrupted).
    fs::create_directories("GT/12345678");
    char row3[192];
    const int n3 = snprintf(row3, sizeof(row3), "3,4,4,0,0,25,52,0,0,0,0,12,0,0,0,1");
    assert(appendChecksum(row3, sizeof(row3), n3));
    writeText("GT/12345678/LOG.CSV",
              std::string(
                  "GT1,12345678,4,-,108fd026\n"
                  "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
                  "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,crc32\n"
                  "0,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,0011e8c5\n"
                  "1,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,f1cbed6f\n"
                  "2,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,38d4e5d0\n") + row3);
    reopen(12345678);
    assert(!cache->complete);
    writeText("GT/12345678/STARS.TXT", "3\n");
    writeText("GT/12345678/STARS.BAK", "3\n");
    writeText("GT/12345678/STARS.TMP", "3\n");

    assert(previewDelete(12345678, WholeSession));
    runWorker(false);
    assert(deletePreview(dp) && dp.files == 4);
    assert(confirmDelete(12345678, WholeSession));
    runWorker(false);
    assert(!fs::exists("GT/12345678"));
}

int main() {
    init();
    runWorker(false);
    assert(start(16, false, false, false));
    runWorker(false);
    assert(status().selected == 1 && findingCount() == 2);

    checkFatSafeReplacementAndFailures();
    checkPowerLossRecoveryStates();
    checkIntentionalClearNeverResurrected();
    checkFlushDirtyTrackingAndConcurrency();
    checkLegacyCompatibility();
    checkSessionDeletionRemovesAllStarFiles();

    puts("All STARS.TXT crash-safety & dirty-tracking tests passed");
}

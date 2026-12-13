#include "hal_internal.h"
#include "tab5_capture.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

static bool failSync, failRename, previewDuringRead;
static size_t checkedRead(void *data, size_t size, size_t count, FILE *file) {
    size_t n = fread(data, size, count, file);
    if (previewDuringRead && size * count > 1000) {
        previewDuringRead = false;
        assert(capture::previewDelete(1, 4));
    }
    return n;
}
static int checkedSync(int fd) {
    return failSync ? -1 : fsync(fd);
}
static int checkedRename(const char *from, const char *to) {
    if (failRename && strstr(from, "LOG.TMP")) return -1;
    return rename(from, to);
}
#define fsync checkedSync
#define rename checkedRename
#define fread checkedRead
#include "capture.cpp"
#undef fread
#undef rename
#undef fsync

using namespace capture;
namespace fs = std::filesystem;
static constexpr char Hunt[] = "GT/00000001";
static constexpr char Log[] = "GT/00000001/LOG.CSV";
static constexpr char PhotoPath[] = "GT/00000001/M00/00004.BMP";

void vTaskDelay(int ms) {
    if (ms <= 1) return;
    nowUs += ms * 1000;
    if (state.phase != Phase::Running) return;
    const uint32_t s = elapsedMs() / 1000;
    static uint16_t image[Width * Height];
    uint8_t cells[24 * 14];
    memset(cells, 80, sizeof(cells));
    if (s == 4 || s == 12) memset(cells, 200, 80);
    camera(needsPhoto() ? image : nullptr, cells);
    int16_t samples[512]{};
    microphone(samples, 256);
    port(Ncir, -12.5f);
}

static void run(bool error = false) {
    try {
        worker(nullptr);
    } catch (int) {
    }
    assert(!status().loading && bool(status().error[0]) == error);
}

static void reopen(uint32_t id = 1) {
    refresh();
    run();
    assert(capture::open(id));
    run();
    assert(status().selected == id);
}

static DeletePreview preview(uint32_t at) {
    DeletePreview result;
    const uint32_t id = status().selected;
    assert(!confirmDelete(id, at));
    assert(previewDelete(id, at));
    assert(status().loading && !deletePreview(result) && !confirmDelete(id, at));
    assert(!start(8) && !capture::open(id) && !requestMedia(4, true));
    run();
    assert(deletePreview(result) && result.id == id && result.at == at);
    return result;
}

static void checkSafety() {
    DeletePreview result;
    assert(!previewDelete(2, WholeSession) && !previewDelete(1, 3) && !previewDelete(1, 16));
    Media photo;
    previewDuringRead = true;
    assert(requestMedia(4, false));
    run();
    assert(!previewDuringRead && pollMedia(photo) == ReplayState::Missing && deletePreview(result));
    cancelDelete();
    assert(previewDelete(1, 4));
    cancelDelete();
    run();
    assert(!deletePreview(result) && !confirmDelete(1, 4));
    result = preview(4);
    assert(result.files == 4 && result.findings == 1);
    assert(!confirmDelete(1, 12) && !confirmDelete(2, 4));
    cancelDelete();
    assert(!confirmDelete(1, 4));

    const auto extra = fs::path(Hunt) / "M00" / "00004.TXT";
    std::ofstream(extra) << "Notes";
    assert(previewDelete(1, WholeSession));
    run(true);
    assert(!deletePreview(result) && fs::exists(extra) && fs::exists(PhotoPath));
    fs::remove(extra);

    result = preview(WholeSession);
    assert(result.files == 9 && result.findings == 2);
    std::ofstream(extra) << "More notes";
    assert(confirmDelete(1, WholeSession));
    run(true);
    assert(fs::exists(extra) && fs::exists(PhotoPath) && fs::exists(Log));
    fs::remove(extra);
    reopen();

    preview(4);
    SD_MMC.sd_mounted = false;
    assert(confirmDelete(1, 4));
    run(true);
    SD_MMC.sd_mounted = true;
    assert(fs::exists(PhotoPath));
    reopen();

    preview(4);
    const auto original = fs::file_size(Log);
    std::ofstream(Log, std::ios::app) << "changed";
    assert(confirmDelete(1, 4));
    run(true);
    assert(fs::exists(PhotoPath));
    fs::resize_file(Log, original);
    reopen();

    preview(4);
    fs::rename(PhotoPath, "outside.bmp");
    fs::create_symlink(fs::absolute("outside.bmp"), PhotoPath);
    assert(confirmDelete(1, 4));
    run(true);
    assert(fs::is_symlink(PhotoPath) && fs::exists("outside.bmp"));
    fs::remove(PhotoPath);
    fs::rename("outside.bmp", PhotoPath);
    reopen();

    preview(4);
    failSync = true;
    assert(confirmDelete(1, 4));
    run(true);
    failSync = false;
    assert(fs::file_size(Log) == original && fs::exists(PhotoPath));
    assert(!fs::exists("GT/00000001/LOG.TMP") && !fs::exists("GT/00000001/LOG.BAK"));
    reopen();

    preview(4);
    fs::rename(PhotoPath, "saved.bmp");
    assert(confirmDelete(1, 4));
    run(true);
    reopen();
    assert(preview(4).files == 3);
    cancelDelete();
    fs::rename("saved.bmp", PhotoPath);
    reopen();

    for (const char *ext : {"GRD", "RGB"}) {
        char path[48];
        filePath(1, 4, ext, path);
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekg(12);
        const int old = file.get();
        file.seekp(12);
        file.put(char(old ^ 1)).flush();
        assert(previewDelete(1, 4));
        run(true);
        assert(!deletePreview(result) && fs::exists(path));
        file.seekp(12);
        file.put(char(old));
    }
}

static void checkContinuation() {
    char path[48];
    filePath(1, 4, "RGB", path);
    ClipHeader header;
    std::ifstream input(path, std::ios::binary);
    assert(input.read(reinterpret_cast<char *>(&header), sizeof(header)));
    assert(validClipHeader(header, 1, 4, 0));
    input.close();
    // Use a sparse file to reach the hour boundary without writing an hour of camera images.
    fs::resize_file(path, sizeof(header) + ClipPartSteps * sizeof(ClipStep));
    MotionRecording recording{};
    recording.file = fopen(path, "ab");
    assert(recording.file);
    recording.id = 1;
    recording.at = 4;
    recording.gridCrc = header.gridCrc;
    recording.firstTick = 30;
    recording.triggerTick = recording.firstTick + header.trigger;
    recording.nextTick = recording.firstTick + ClipPartSteps;
    recording.quietEnd = recording.nextTick + 1;
    recording.drain(recording.quietEnd);
    assert(!recording.file);
    filePath(1, 4, "RG1", path);
    std::ifstream next(path, std::ios::binary);
    ClipHeader continuation;
    assert(next.read(reinterpret_cast<char *>(&continuation), sizeof(continuation)));
    assert(validClipHeader(continuation, 1, 4, ClipPartSteps));
    assert(continuation.trigger == header.trigger && continuation.gridCrc == header.gridCrc);
    static ClipStep sample;
    assert(next.read(reinterpret_cast<char *>(&sample), sizeof(sample)));
    assert(sample.step == ClipPartSteps && sample.checksum == crc(&sample, offsetof(ClipStep, checksum)));
    assert(!clipExtension(ClipParts) && !strcmp(clipExtension(ClipParts - 1), "RG8"));
}

static void checkSingle() {
    Finding original, row;
    assert(finding(0, original) && original.at == 4 && original.audio && original.photo && original.trail);
    assert(preview(4).files == 5 && confirmDelete(1, 4));
    assert(!confirmDelete(1, 4) && status().loading);
    run();
    assert(status().selected == 1 && findingCount() == 1);
    assert(reading(4, row) && !row.sources && !row.trail && !row.audio && !row.photo);
    assert(row.motion == original.motion && row.light == original.light && row.available == original.available);
    assert(row.spotC == -12.5f && row.db == original.db);
    assert(finding(0, row) && row.at == 12 && row.audio && row.photo && row.trail);
    assert(!fs::exists("GT/00000001/M00/00004.RG1"));
    for (const auto *ext : Extensions) {
        char path[48];
        filePath(1, 4, ext, path);
        assert(!fs::exists(path));
        filePath(1, 12, ext, path);
        assert(fs::exists(path));
    }
    assert(!previewDelete(1, 4));
    reopen();
    Session sessionInfo;
    assert(session(0, sessionInfo) && sessionInfo.elapsed == 16 && sessionInfo.findings == 1);
    assert(!sessionInfo.interrupted && findingCount() == 1 && reading(4, row) && !row.sources);
}

static void checkWhole() {
    assert(start(8, false, false, false));
    run();
    assert(status().selected == 2 && fs::exists("GT/00000002/LOG.CSV"));
    reopen();
    const auto result = preview(WholeSession);
    assert(result.files == 5 && result.findings == 1 && confirmDelete(1, WholeSession));
    run();
    Session other;
    assert(!status().selected && sessionCount() == 1 && session(0, other) && other.id == 2);
    assert(!fs::exists(Hunt) && fs::exists("GT/00000002/LOG.CSV"));
    assert(!confirmDelete(1, WholeSession));
}

static void checkRecovery() {
    reopen(2);
    assert(preview(4).files == 1);
    failRename = true;
    assert(confirmDelete(2, 4));
    run(true);
    failRename = false;
    reopen(2);
    assert(findingCount() == 1 && fs::exists("GT/00000002/M00/00004.GRD"));
    fs::rename("GT/00000002/LOG.CSV", "GT/00000002/LOG.BAK");
    reopen(2);
    Session info;
    assert(session(0, info) && info.interrupted && findingCount() == 1);
    assert(previewDelete(2, WholeSession));
    run(true);
    assert(!confirmDelete(2, WholeSession) && fs::exists("GT/00000002/LOG.BAK"));
}

static void checkLegacy() {
    for (unsigned id : {12345678u, 12345679u}) {
        const fs::path folder = fs::path("GT") / std::to_string(id);
        fs::create_directory(folder);
        const char *header = id == 12345678 ? "GT1,12345678,4,-,108fd026" :
                                             "GT2,12345679,4,-,15,45,10,6,8,76ed1985";
        std::ofstream log(folder / "LOG.CSV");
        log << header << "\n"
               "elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,"
               "light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,crc32\n"
               "0,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,0011e8c5\n"
               "1,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,f1cbed6f\n"
               "2,4,0,0,0,0,50,0,0,0,0,0,0,0,0,0,38d4e5d0\n"
               "3,4,4,0,0,25,52,0,0,0,0,12,1,0,0,1,0bb28ac3\nEND\n";
        log.close();
        reopen(id);
        assert(preview(3).files == 0 && confirmDelete(id, 3));
        run();
        Finding row;
        assert(!findingCount() && reading(3, row) && !row.sources && row.motion == 25);
        std::ifstream updated(folder / "LOG.CSV");
        std::string line;
        assert(std::getline(updated, line) && line == header);
        updated.close();
        auto summary = preview(WholeSession);
        assert(summary.files == 1 && !summary.findings);
        assert(confirmDelete(id, WholeSession));
        run();
        assert(!fs::exists(folder));
    }
}

int main() {
    init();
    run();
    assert(!previewDelete(1, WholeSession));
    assert(testSensors());
    run();
    assert(!previewDelete(status().selected, WholeSession));
    assert(start(16, true, true, true));
    run();
    checkSafety();
    checkContinuation();
    checkSingle();
    checkWhole();
    checkRecovery();
    checkLegacy();
    puts("Deletion checks passed");
}

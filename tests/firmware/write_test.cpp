#include "hal_internal.h"
#include <cstdio>
#include <unistd.h>
int writes, failWriteAt, flushes, failSyncAt;
size_t checkedWrite(const void *p, size_t n, size_t len, FILE *f) {
    if (++writes == failWriteAt)
        return fwrite(p, n, len / 2, f);
    return fwrite(p, n, len, f);
}
int checkedSync(int fd) {
    if (++flushes == failSyncAt)
        return -1;
    return fsync(fd);
}
#define fwrite checkedWrite
#define fsync checkedSync
#include "capture.cpp"
#undef fwrite
#undef fsync
using namespace capture;
void vTaskDelay(int ms) {
    if (ms == 1)
        return;
    nowUs += 1000000;
    acceleration(0, 0, 1);
    update();
}
void waitWorker() {
    try {
        worker(nullptr);
    } catch (int) {
    }
    printf("ID %u. Saved %u seconds. %s\n", state.id, state.saved, state.error);
}
int main() {
    init();
    waitWorker();
    failWriteAt = 1;
    assert(start(10));
    waitWorker();
    assert(state.phase == Phase::Error && state.saved == 0);
    writes = 0;
    failWriteAt = 9;
    assert(start(10));
    waitWorker();
    assert(state.phase == Phase::Error && state.saved == 5);
    refresh();
    waitWorker();
    Session s{};
    assert(session(0, s) && s.elapsed == 7 && s.interrupted);
    assert(capture::open(s.id));
    waitWorker();
    Finding f{};
    assert(reading(6, f) && !reading(7, f));
    failSyncAt = 3;
    flushes = 0;
    assert(start(20));
    waitWorker();
    assert(state.phase == Phase::Error && state.saved == 5);
    refresh();
    waitWorker();
    assert(session(0, s) && s.interrupted);
    assert(session(1, s) && s.elapsed == 7 && s.interrupted);
    assert(start(18));
    waitWorker();
    assert(state.phase == Phase::Done && state.saved == 18);
    uint32_t id = state.id;
    char path[48];
    logPath(id, path);
    FILE *file = fopen(path, "rb+");
    char line[192];
    for (int i = 0; i < 13; ++i)
        fgets(line, sizeof(line), file);
    fputc('X', file);
    fclose(file);
    assert(capture::open(id));
    waitWorker();
    assert(session(0, s) && s.elapsed == 11 && s.interrupted);
    assert(reading(10, f) && !reading(11, f));
    puts("Fault checks passed");
}

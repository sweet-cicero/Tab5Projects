#pragma once
#include <chrono>
#include <cassert>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>

struct Preferences {
    static inline uint8_t stored[32];
    static inline size_t length;
    static inline bool writable = true;
    static inline uint8_t media;
    static inline bool hasMedia, failMediaWrite;
    static inline unsigned mediaWrites;
    bool begin(const char *, bool readOnly) { return readOnly ? length != 0 || hasMedia : writable; }
    uint8_t getUChar(const char *key, uint8_t fallback) {
        assert(!strcmp(key, "media1"));
        return hasMedia ? media : fallback;
    }
    size_t putUChar(const char *key, uint8_t value) {
        assert(!strcmp(key, "media1"));
        if (!writable || failMediaWrite) return 0;
        ++mediaWrites;
        media = value;
        hasMedia = true;
        return sizeof(media);
    }
    size_t getBytes(const char *, void *dest, size_t n) {
        if (n < length) return 0;
        memcpy(dest, stored, length);
        return length;
    }
    size_t putBytes(const char *, const void *data, size_t n) {
        if (!writable || n > sizeof(stored)) return 0;
        memcpy(stored, data, n);
        return length = n;
    }
    void end() {}
};
struct Card {
    bool sd_mounted = true;
    bool card_present = true;
    unsigned remount_calls = 0;
    unsigned refresh_calls = 0;
    uint64_t free = 100 << 20;
    uint64_t card_sig = 0xC0FFEE01u;     // Identity of the physically inserted card.
    uint64_t mounted_sig = 0xC0FFEE01u;  // Identity of the card the file system was mounted on.
    uint32_t card_session = 1;           // Changes only when a different card is detected.
    uint64_t totalBytes() { return card_present ? free : 0; }
    uint64_t usedBytes() { return 0; }
} SD_MMC;
Card *tab5_storage_get_state() {
    return &SD_MMC;
}
void hal_storage_sync_init() {}
void hal_storage_io_lock() {}
void hal_storage_io_lock_usb() {}
void hal_storage_io_unlock() {}
uint32_t hal_storage_get_epoch() { return 1; }
void hal_storage_bump_epoch() {}
void hal_usb_release_sd_handle_locked() {}
void hal_usb_notify_capture_start() {}
void hal_storage_mark_unmounted() {
    SD_MMC.sd_mounted = false;
}
bool hal_storage_probe_sd() {
    if (!SD_MMC.sd_mounted) return false;
    if (!SD_MMC.card_present) {
        SD_MMC.sd_mounted = false;
        return false;
    }
    return true;
}
uint32_t hal_storage_card_session() {
    return SD_MMC.card_session;
}
bool hal_storage_probe_card(uint64_t *out_card_sig) {
    if (out_card_sig) *out_card_sig = 0;
    if (!SD_MMC.sd_mounted) return false;
    if (!SD_MMC.card_present) {
        SD_MMC.sd_mounted = false;
        return false;
    }
    if (SD_MMC.card_sig != SD_MMC.mounted_sig) {
        ++SD_MMC.card_session;
        SD_MMC.mounted_sig = SD_MMC.card_sig;
        SD_MMC.sd_mounted = false;
    }
    if (out_card_sig) *out_card_sig = SD_MMC.card_sig;
    return true;
}
void hal_storage_refresh_space() {
    if (!SD_MMC.sd_mounted) return;
    if (!SD_MMC.card_present) {
        SD_MMC.sd_mounted = false;
        return;
    }
    ++SD_MMC.refresh_calls;
}
bool tab5_storage_remount_sd() {
    ++SD_MMC.remount_calls;
    SD_MMC.sd_mounted = SD_MMC.card_present;
    if (SD_MMC.sd_mounted && SD_MMC.card_sig != SD_MMC.mounted_sig) {
        ++SD_MMC.card_session;
        SD_MMC.mounted_sig = SD_MMC.card_sig;
    }
    return SD_MMC.sd_mounted;
}
struct tab5_rtc_time_t {
    bool available = true;
    int year = 2026, month = 12, day = 12, hour = 23, minute = 59, second = 57;
} rtc;
tab5_rtc_time_t *tab5_rtc_get_time() {
    return &rtc;
}
void tab5_wireless_trigger_full_scan() {}
using QueueHandle_t = int *;
using SemaphoreHandle_t = int *;
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define TAB5_CAM_PREVIEW_W 640
#define TAB5_CAM_PREVIEW_H 360
#define pdPASS true
#define pdTRUE true
#define portMAX_DELAY 10000
#define pdMS_TO_TICKS(x) x
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len) {
    return crc32(crc, buf, len);
}
void *heap_caps_malloc(size_t size, int) {
    return malloc(size);
}
void hal_i2c_lock() {}
void hal_i2c_unlock() {}
void portENTER_CRITICAL(int *m) {
    assert(*m == 0);
    *m = 1;
}
void portEXIT_CRITICAL(int *m) {
    assert(*m == 1);
    *m = 0;
}
int64_t nowUs = 500000;
uint32_t millis() {
    return nowUs / 1000;
}
int64_t esp_timer_get_time() {
    return nowUs;
}
void vTaskDelay(int);
QueueHandle_t xQueueCreate(int, int) {
    static int n;
    return &n;
}
constexpr unsigned kMockQueueSlots = 4;
char requestRing[kMockQueueSlots][32];
unsigned queueHead = 0, queued = 0;
template <class T> bool xQueueSend(QueueHandle_t, const T *r, int) {
    static_assert(sizeof(T) <= 32);
    if (queued >= kMockQueueSlots) return false;
    const unsigned slot = (queueHead + queued) % kMockQueueSlots;
    memcpy(requestRing[slot], r, sizeof(T));
    ++queued;
    return true;
}
template <class T> bool xQueueReceive(QueueHandle_t, T *r, int) {
    static_assert(sizeof(T) <= 32);
    if (!queued)
        throw 1;
    memcpy(r, requestRing[queueHead], sizeof(T));
    queueHead = (queueHead + 1) % kMockQueueSlots;
    --queued;
    return true;
}
SemaphoreHandle_t xSemaphoreCreateMutex() {
    static int n;
    return &n;
}
bool xSemaphoreTake(int *m, int) {
    portENTER_CRITICAL(m);
    return true;
}
void xSemaphoreGive(int *m) {
    portEXIT_CRITICAL(m);
}
void vQueueDelete(QueueHandle_t) {}
bool xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int) {
    return true;
}

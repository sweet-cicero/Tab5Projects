// RF HAL logic: Bluetooth SIG Company ID decoding, BLE display names, and independent,
// truly-locked Wi-Fi + BLE baselines (signed delta dB + NEW counts with no 25 Hz drift).
#include "../../firmware/src/hal/hal_internal.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static void checkCompanyIds() {
    const uint8_t apple[] = {0x4C, 0x00, 0x02, 0x15};
    const uint8_t samsung[] = {0x75, 0x00, 0x42};
    const uint8_t google[] = {0xE0, 0x00};
    const uint8_t xiaomiA[] = {0x57, 0x01};
    const uint8_t xiaomiB[] = {0x8F, 0x03};
    const uint8_t tile[] = {0x7C, 0x06, 0x01};
    const uint8_t espressif[] = {0xE5, 0x02};
    const uint8_t bigEndianApple[] = {0x00, 0x4C};
    assert(tab5_ble_company_id(apple, sizeof(apple)) == 0x004C);
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(apple, sizeof(apple))), "Apple"));
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(samsung, sizeof(samsung))), "Samsung"));
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(google, sizeof(google))), "Google"));
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(xiaomiA, 2)), "Xiaomi"));
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(xiaomiB, 2)), "Xiaomi"));
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(tile, 3)), "Tile"));
    assert(!strcmp(tab5_ble_company_name(tab5_ble_company_id(espressif, 2)), "Espressif"));
    // Little-endian only: a byte-swapped Apple ID must not decode as Apple.
    assert(tab5_ble_company_id(bigEndianApple, 2) == 0x4C00);
    assert(!strcmp(tab5_ble_company_name(0x4C00), ""));
    // Too short / missing manufacturer data.
    assert(tab5_ble_company_id(apple, 1) == 0xFFFF);
    assert(tab5_ble_company_id(nullptr, 4) == 0xFFFF);
    const struct { uint16_t id; const char* name; } table[] = {
        {0x004C, "Apple"}, {0x0075, "Samsung"}, {0x00E0, "Google"}, {0x0006, "Microsoft"},
        {0x012D, "Sony"}, {0x0087, "Garmin"}, {0x0059, "Nordic"}, {0x02E5, "Espressif"},
        {0x067C, "Tile"}, {0x0171, "Amazon"}, {0x000F, "Broadcom"}, {0x0157, "Xiaomi"},
        {0x038F, "Xiaomi"}, {0x009E, "Bose"}, {0x0046, "MediaTek"}, {0x000D, "TI"},
    };
    for (const auto& row : table) {
        assert(!strcmp(tab5_ble_company_name(row.id), row.name));
        assert(strlen(row.name) < sizeof(((tab5_ble_dev_t*)nullptr)->vendor));
    }
    assert(!strcmp(tab5_ble_company_name(0x0310), ""));
    assert(!strcmp(tab5_ble_company_name(0x1234), ""));
}

static void checkDisplayNames() {
    char out[32];
    rfbase::ble_display_name(out, sizeof(out), "", "Apple", "C8:69:CD:9C:3F:1A");
    assert(!strcmp(out, "Apple 3F:1A"));
    rfbase::ble_display_name(out, sizeof(out), nullptr, "", "C8:69:CD:9C:3F:1A");
    assert(!strcmp(out, "BLE-3F:1A"));
    rfbase::ble_display_name(out, sizeof(out), "Galaxy Buds2", "Samsung", "C8:69:CD:9C:3F:1A");
    assert(!strcmp(out, "Galaxy Buds2"));
    rfbase::ble_display_name(out, sizeof(out), "", "", "");
    assert(!strcmp(out, "BLE-Node"));
    // Long advertised names stay bounded.
    rfbase::ble_display_name(out, sizeof(out), "A-really-long-advertised-device-name-123456", "", "AA:BB");
    assert(strlen(out) == sizeof(out) - 1);
}

static void checkKeys() {
    assert(rfbase::mac_key("C8:69:CD:9C:3F:1A") == 0xC869CD9C3F1AULL);
    assert(rfbase::mac_key("c8-69-cd-9c-3f-1a") == 0xC869CD9C3F1AULL);
    assert(rfbase::mac_key("C8:69:CD:9C:3F") == 0);
    assert(rfbase::mac_key("C8:69:CD:9C:3F:1A:00") == 0);
    assert(rfbase::mac_key("ZZ:69:CD:9C:3F:1A") == 0);
    assert(rfbase::ble_key("bad", "Beacon") != 0);
    assert(rfbase::ble_key("bad", "Beacon") == rfbase::ble_key("bad", "Beacon"));
}

static void checkIndependentLockedBaselines() {
    // Wi-Fi room: 3 APs at lock time.
    const rfbase::Sample wifiLock[] = {{0x1111, -45, "Home"}, {0x2222, -60, "Neighbor"}, {0x3333, -72, "Cafe"}};
    // BLE room: 2 devices at lock time.
    const rfbase::Sample bleLock[] = {{0xAAAA, -50, "Apple 3F:1A"}, {0xBBBB, -70, "Tile 01:02"}};
    rfbase::Baseline wifi, ble;
    rfbase::clear(wifi);
    rfbase::clear(ble);
    int8_t d = 99;
    bool fresh = true;
    assert(!rfbase::lookup(wifi, 0x1111, -45, &d, &fresh) && d == 0 && !fresh);

    rfbase::lock(wifi, wifiLock, 3);
    assert(wifi.locked && wifi.count == 3 && !ble.locked);
    rfbase::lock(ble, bleLock, 2);
    assert(ble.locked && ble.count == 2);

    rfbase::Baseline wifiCopy = wifi, bleCopy = ble;

    // 250 ticks at 25 Hz (10 s): a person shadows "Home" by -12 dB, a phone walks in (NEW),
    // and the Tile moves +9 dB closer. The baselines must never drift toward the live values.
    rfbase::Result w{}, b{};
    for (int tick = 0; tick < 250; ++tick) {
        const int8_t jitter = (int8_t)((tick % 5) - 2);
        const rfbase::Sample wifiNow[] = {{0x1111, (int8_t)(-57 + jitter), "Home"},
                                          {0x2222, (int8_t)(-60 + jitter), "Neighbor"},
                                          {0x3333, -72, "Cafe"},
                                          {0x4444, -66, "PhoneHotspot"}};
        const rfbase::Sample bleNow[] = {{0xAAAA, -50, "Apple 3F:1A"}, {0xBBBB, -61, "Tile 01:02"},
                                         {0xCCCC, -55, "Samsung 77:10"}, {0xDDDD, -80, "BLE-99:00"}};
        w = rfbase::evaluate(wifi, wifiNow, 4, 4.5f, -80);
        b = rfbase::evaluate(ble, bleNow, 4, 6.0f, -85);
        assert(!memcmp(&wifi, &wifiCopy, sizeof(wifi)));
        assert(!memcmp(&ble, &bleCopy, sizeof(ble)));
    }
    assert(w.new_count == 1 && w.matched == 3);
    assert(!strcmp(w.top_mover, "Home") && w.top_delta_db <= -10 && w.top_delta_db >= -14);
    assert(w.disturbance_db > 1.5f && w.disturbance_db < 6.0f);
    assert(b.new_count == 2 && b.matched == 2);
    assert(!strcmp(b.top_mover, "Tile 01:02") && b.top_delta_db == 9);
    assert(b.disturbance_db > 0.8f);

    // Per-row signed delta + NEW lookups.
    assert(rfbase::lookup(wifi, 0x1111, -57, &d, &fresh) && d == -12 && !fresh);
    assert(rfbase::lookup(wifi, 0x4444, -66, &d, &fresh) && d == 0 && fresh);
    assert(rfbase::lookup(ble, 0xBBBB, -61, &d, &fresh) && d == 9 && !fresh);
    assert(rfbase::lookup(ble, 0xCCCC, -55, &d, &fresh) && fresh);

    // A calm room scores near zero (normal jitter is mostly forgiven).
    const rfbase::Sample calm[] = {{0x1111, -46, "Home"}, {0x2222, -58, "Neighbor"}, {0x3333, -73, "Cafe"}};
    const rfbase::Result c = rfbase::evaluate(wifi, calm, 3, 4.5f, -80);
    assert(c.new_count == 0 && c.disturbance_db < 0.5f);

    // Shadowing a strong locked AP (-72 dBm -> -86 dBm, below the -80 dBm floor) MUST still register!
    const rfbase::Sample shadowed[] = {{0x1111, -45, "Home"}, {0x2222, -60, "Neighbor"}, {0x3333, -86, "Cafe"}};
    const rfbase::Result sh = rfbase::evaluate(wifi, shadowed, 3, 4.5f, -80);
    assert(sh.matched == 3 && !strcmp(sh.top_mover, "Cafe") && sh.top_delta_db == -14);
    assert(sh.disturbance_db > 2.0f);

    // Remote room where every AP was weaker than floor (-85 dBm) still averages matched APs.
    const rfbase::Sample weakLock[] = {{0x9999, -85, "FarAP"}};
    const rfbase::Sample weakNow[]  = {{0x9999, -95, "FarAP"}};
    rfbase::Baseline weakBase;
    rfbase::lock(weakBase, weakLock, 1);
    const rfbase::Result wr = rfbase::evaluate(weakBase, weakNow, 1, 4.5f, -80);
    assert(wr.matched == 1 && wr.top_delta_db == -10 && wr.disturbance_db > 4.0f);

    // Resetting one radio leaves the other locked (independent baselines).
    rfbase::clear(ble);
    assert(!ble.locked && wifi.locked);
    assert(!rfbase::lookup(ble, 0xAAAA, -50, &d, &fresh) && !fresh);
    const rfbase::Result none = rfbase::evaluate(ble, bleLock, 2, 6.0f, -85);
    assert(none.new_count == 0 && none.disturbance_db == 0.0f);

    // Locking keeps at most 16 entries and skips empty keys.
    rfbase::Sample many[20];
    for (int i = 0; i < 20; ++i) many[i] = {(uint64_t)(i == 3 ? 0 : 100 + i), (int8_t)(-40 - i), "x"};
    rfbase::lock(wifi, many, 20);
    assert(wifi.count == rfbase::kMaxEntries);
    for (int i = 0; i < wifi.count; ++i) assert(wifi.e[i].key != 0);
}

int main() {
    checkCompanyIds();
    checkDisplayNames();
    checkKeys();
    checkIndependentLockedBaselines();
    puts("RF company IDs, BLE names, and locked Wi-Fi + BLE baselines passed");
}

#include "tab5_serial.h"
#include <cassert>

int main() {
    Tab5Command command;
    for (char c : "ESP-ROM:esp32p4\r\nE\nS\nabc!GTE\n!GTSx\n!GT\n")
        if (c) assert(command.read(c) < 0);
    for (char c : "!GT6")
        if (c) assert(command.read(c) < 0);
    assert(command.read('\r') == '6');
    assert(command.read('\n') < 0);

    // High-bit command bytes must return unsigned 0..255 rather than negative signed char.
    assert(command.read('!') < 0);
    assert(command.read('G') < 0);
    assert(command.read('T') < 0);
    assert(command.read(0xFF) < 0);
    assert(command.read('\n') == 0xFF);

    assert(command.read('!') < 0);
    assert(command.read('G') < 0);
    assert(command.read('T') < 0);
    assert(command.read(0x80) < 0);
    assert(command.read('\r') == 0x80);

    // Clock setter command: !GTCYYYY-MM-DD HH:MM:SS
    for (char c : "!GTC2026-12-14 19:30:45")
        if (c) assert(command.read(c) < 0);
    assert(command.read('\n') == 'C');
    int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
    assert(command.parseClock(yr, mo, dy, hr, mn, sc));
    assert(yr == 2026 && mo == 12 && dy == 14 && hr == 19 && mn == 30 && sc == 45);

    // Invalid calendar dates (e.g. non-leap Feb 29, year < 2025) must fail parseClock.
    for (char c : "!GTC2026-02-29 12:00:00")
        if (c) assert(command.read(c) < 0);
    assert(command.read('\n') == 'C');
    assert(!command.parseClock(yr, mo, dy, hr, mn, sc));

    for (char c : "!GTC2028-02-29 23:59:59")
        if (c) assert(command.read(c) < 0);
    assert(command.read('\n') == 'C');
    assert(command.parseClock(yr, mo, dy, hr, mn, sc) && yr == 2028 && mo == 2 && dy == 29);
}

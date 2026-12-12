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
}

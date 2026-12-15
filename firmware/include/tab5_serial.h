#pragma once

#include <string.h>

// A host can echo the USB boot banner. Only a complete command line can operate a tool.
class Tab5Command {
    char bytes[24]{};
    char arg[20]{};
    unsigned length = 0;

    static int twoDigits(const char *p) {
        if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9') return -1;
        return (p[0] - '0') * 10 + (p[1] - '0');
    }

public:
    int read(int byte) {
        if (byte == '\n' || byte == '\r') {
            arg[0] = '\0';
            const bool prefix = length >= 4 && bytes[0] == '!' && bytes[1] == 'G' && bytes[2] == 'T';
            const int cmd = prefix ? static_cast<unsigned char>(bytes[3]) : -1;
            bool valid = prefix && length == 4;
            if (prefix && (cmd == 'C' || cmd == 'c')) {
                if (length == 23) {
                    memcpy(arg, bytes + 4, 19);
                    arg[19] = '\0';
                    valid = true;
                } else if (length == 24 && bytes[4] == ' ') {
                    memcpy(arg, bytes + 5, 19);
                    arg[19] = '\0';
                    valid = true;
                }
            }
            length = 0;
            return valid ? cmd : -1;
        }
        if (length < sizeof(bytes)) bytes[length++] = char(byte);
        else length = sizeof(bytes) + 1;
        return -1;
    }

    const char *argument() const { return arg; }

    bool parseClock(int &year, int &month, int &day, int &hour, int &minute, int &second) const {
        if (strlen(arg) != 19 || arg[4] != '-' || arg[7] != '-' || arg[10] != ' ' ||
            arg[13] != ':' || arg[16] != ':') return false;
        const int hi = twoDigits(arg), lo = twoDigits(arg + 2);
        if (hi < 0 || lo < 0) return false;
        year = hi * 100 + lo;
        month = twoDigits(arg + 5);
        day = twoDigits(arg + 8);
        hour = twoDigits(arg + 11);
        minute = twoDigits(arg + 14);
        second = twoDigits(arg + 17);
        if (year < 2025 || year > 2099 || month < 1 || month > 12 || day < 1 ||
            hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) return false;
        static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        const int leap = (month == 2 && (year % 4 == 0)) ? 1 : 0;
        return day <= kDays[month - 1] + leap;
    }
};

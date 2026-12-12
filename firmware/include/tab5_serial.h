#pragma once

// A host can echo the USB boot banner. Only a complete command line can operate a tool.
class Tab5Command {
    char bytes[4]{};
    unsigned length = 0;

public:
    int read(int byte) {
        if (byte == '\n' || byte == '\r') {
            const bool valid = length == 4 && bytes[0] == '!' && bytes[1] == 'G' && bytes[2] == 'T';
            length = 0;
            return valid ? bytes[3] : -1;
        }
        if (length < sizeof(bytes)) bytes[length++] = char(byte);
        else length = sizeof(bytes) + 1;
        return -1;
    }
};

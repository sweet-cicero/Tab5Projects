#pragma once

#include <stdint.h>

namespace accessories {
enum class Action { Power, Camera, Microphone, Export, TestCamera };
struct Status {
    bool powered = false, starting = false, camera = true, microphone = true;
    bool drive = false, copying = false, hasCamera = false, testing = false;
    uint32_t deviceId = 0;
    int devices = 0;
    char host[64] = "USB-A power is off.";
    char video[64] = "UVC cameras with MJPEG or YUY2";
    char audio[64] = "UAC 1.0 microphones with 16-bit PCM";
    char storage[64] = "FAT32 or exFAT flash drive";
    char result[64] = "";
};
#ifdef ESP_PLATFORM
Status status();
void request(Action action);
bool busy();
bool audioInput(int16_t *stereo, unsigned frames);
bool videoInput(uint16_t *pixels);
bool usingCamera();
bool usingMic();
#else
inline Status status() { return {}; }
inline void request(Action) {}
inline bool busy() { return false; }
inline bool audioInput(int16_t *, unsigned) { return false; }
inline bool videoInput(uint16_t *) { return false; }
inline bool usingCamera() { return false; }
inline bool usingMic() { return false; }
#endif
}

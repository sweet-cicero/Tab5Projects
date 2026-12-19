#include "usb_formats.h"
#include "usb_export.h"
#include <cassert>
#include <fstream>
#include <vector>

using namespace accessories;

int main() {
    for (unsigned rate : {16000u, 32000u, 44100u, 48000u}) {
        for (unsigned channels : {1u, 2u}) {
            AudioConverter converter;
            int16_t sample[] = {-32768, 32767};
            int frames = 0;
            for (unsigned i = 0; i < rate; ++i) {
                converter.append(sample, 1, channels, rate, [&](int16_t l, int16_t r) {
                    assert(l == -32768 && r == sample[channels - 1]);
                    ++frames;
                });
            }
            assert(frames == 16000 && !converter.phase);
        }
    }
    const uint8_t jpeg[] = {0xff, 0xd8, 7, 8, 0xff, 0xd9, 0, 0xff};
    assert(jpegLength(jpeg, sizeof jpeg) == 6 && jpegLength(jpeg, 6) == 6);
    assert(!jpegLength(jpeg, 5) && !jpegLength(jpeg, 0));
    assert(!jpegLength(jpeg + 1, 5));
    assert(videoScore(641, 480, false) < 0 && videoScore(1920, 1080, true) < 0);
    assert(videoScore(640, 360, true) > videoScore(640, 480, true));
    assert(videoScore(320, 240, false) > 0);
    std::vector<uint16_t> picture(640 * 360);
    uint8_t pair[] = {16, 128, 235, 128};
    renderFrame(picture.data(), pair, 2, 1, 2, true);
    assert(!picture.front() && !picture.back());
    assert(!picture[640 * 180 + 319] && picture[640 * 180 + 320] == 0xffff);
    uint16_t square[] = {1, 2, 0, 0, 3, 4, 0, 0};
    renderFrame(picture.data(), (uint8_t *)square, 2, 2, 4, false);
    assert(!picture[139] && picture[140] == 1 && picture[359 * 640 + 499] == 4);
    assert(!mkdir("session", 0755) && !mkdir("session/M00", 0755));
    std::ofstream("session/LOG.CSV") << "session";
    std::ofstream("session/M00/clip.wav") << "samples";
    char buf[3];
    assert(!exportSession("session", "GT", 1, buf, sizeof(buf)));
    std::ofstream("session/M00/clip.wav") << "changed";
    assert(exportSession("session", "GT", 1, buf, sizeof(buf)));
    std::string data;
    std::ifstream("GT/00000001/M00/clip.wav") >> data;
    assert(data == "samples");
    assert(exportSession("session/M00", "GT", 2, buf, sizeof(buf)));
    struct stat st{};
    assert(stat("GT/00000002", &st) && !stat("GT/00000002.TMP", &st));
}

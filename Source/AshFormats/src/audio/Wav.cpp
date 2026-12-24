#include "ash/audio/Wav.h"

#include <algorithm>
#include <cstring>

namespace ash::audio {
namespace {
uint32_t wavU32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t wavU16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
}  // namespace

bool parseWav(const uint8_t* data, size_t size, Pcm& out, std::string& err) {
    out = Pcm{};
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
        err = "not a RIFF WAVE file";
        return false;
    }
    int bits = 0;
    for (size_t at = 12; at + 8 <= size;) {
        const uint8_t* chunk = data + at;
        const size_t length = std::min<size_t>(wavU32(chunk + 4), size - at - 8);
        if (std::memcmp(chunk, "fmt ", 4) == 0 && length >= 16) {
            const uint16_t tag = wavU16(chunk + 8);
            out.channels = wavU16(chunk + 10);
            out.sampleRate = int(wavU32(chunk + 12));
            bits = wavU16(chunk + 22);
            if (tag != 1 || (bits != 8 && bits != 16) || out.channels < 1 || out.channels > 2 || out.sampleRate <= 0) {
                err = "unsupported WAV format " + std::to_string(tag) + ", " + std::to_string(bits) + " bit";
                return false;
            }
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            if (!bits) {
                err = "WAV data before its format";
                return false;
            }
            const uint8_t* p = chunk + 8;
            if (bits == 16) {
                out.samples.resize(length / 2);
                for (size_t i = 0; i < out.samples.size(); ++i) out.samples[i] = int16_t(wavU16(p + i * 2));
            } else {
                out.samples.resize(length);
                for (size_t i = 0; i < length; ++i) out.samples[i] = int16_t((int(p[i]) - 128) << 8);
            }
            out.samples.resize(out.samples.size() - out.samples.size() % size_t(out.channels));
            return true;
        }
        at += 8 + length + (length & 1);  // chunks are padded to even sizes
    }
    err = "WAV without data";
    return false;
}

}  // namespace ash::audio

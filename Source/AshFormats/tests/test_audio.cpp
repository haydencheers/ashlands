#include "test.h"

#include "ash/audio/Wav.h"

#include <cstring>

namespace {
std::vector<uint8_t> makeWav(uint16_t tag, uint16_t channels, uint16_t bits, const std::vector<uint8_t>& payload, uint32_t claimed) {
    std::vector<uint8_t> w;
    auto text = [&](const char* s) { w.insert(w.end(), s, s + 4); };
    auto u16 = [&](uint32_t v) { w.push_back(uint8_t(v)); w.push_back(uint8_t(v >> 8)); };
    auto u32 = [&](uint32_t v) { u16(v & 0xffff); u16(v >> 16); };
    text("RIFF"); u32(0); text("WAVE");
    text("fmt "); u32(16); u16(tag); u16(channels); u32(22050); u32(22050u * channels * bits / 8); u16(channels * bits / 8); u16(bits);
    text("data"); u32(claimed);
    w.insert(w.end(), payload.begin(), payload.end());
    return w;
}
}  // namespace

TEST(wav_reads_16_bit_pcm) {
    const auto w = makeWav(1, 1, 16, {0x01, 0x00, 0xff, 0xff}, 4);
    ash::audio::Pcm p;
    std::string err;
    CHECK(ash::audio::parseWav(w.data(), w.size(), p, err));
    CHECK(p.channels == 1 && p.sampleRate == 22050);
    CHECK(p.samples.size() == 2 && p.samples[0] == 1 && p.samples[1] == -1);
}

TEST(wav_widens_8_bit_and_stops_at_the_end_of_the_file) {
    const auto w = makeWav(1, 1, 8, {128, 255, 0}, 1000);
    ash::audio::Pcm p;
    std::string err;
    CHECK(ash::audio::parseWav(w.data(), w.size(), p, err));
    CHECK(p.samples.size() == 3 && p.samples[0] == 0 && p.samples[1] == 127 * 256 && p.samples[2] == -32768);
}

TEST(wav_refuses_compressed_and_junk) {
    const auto w = makeWav(2, 1, 4, {0, 0}, 2);
    ash::audio::Pcm p;
    std::string err;
    CHECK(!ash::audio::parseWav(w.data(), w.size(), p, err));
    const uint8_t junk[16] = {};
    CHECK(!ash::audio::parseWav(junk, sizeof junk, p, err));
}

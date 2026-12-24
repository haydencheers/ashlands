// RIFF WAVE reader for the original sound effects (every WAV in the masters is 16-bit PCM; 8-bit is accepted too).
#pragma once

#include "ash/Export.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ash::audio {

struct Pcm {
    int channels = 0;
    int sampleRate = 0;
    std::vector<int16_t> samples;  // interleaved
};

// False with err set for anything that is not uncompressed 8 or 16 bit PCM. A data chunk that claims more bytes than
// the file holds is read as far as the file goes.
ASH_API bool parseWav(const uint8_t* data, size_t size, Pcm& out, std::string& err);

}  // namespace ash::audio

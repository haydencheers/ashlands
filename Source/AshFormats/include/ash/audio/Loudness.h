// How loud a spoken line is from moment to moment, for the mouth of whoever speaks it.
#pragma once

#include "ash/Export.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ash::audio {

constexpr int kLoudnessPerSecond = 50;

// 0 (silence) to 1 (as loud as this line gets, but for a few peaks) for each fiftieth of a second. Measured against the
// line itself, so that a whisper moves the lips as a shout does. samples: interleaved, `count` of them in all.
ASH_API std::vector<float> loudness(const int16_t* samples, size_t count, int channels, int rate);

}  // namespace ash::audio

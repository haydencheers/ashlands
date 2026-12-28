#include "ash/audio/Loudness.h"

#include <algorithm>
#include <cmath>

namespace ash::audio {

std::vector<float> loudness(const int16_t* samples, size_t count, int channels, int rate) {
    std::vector<float> out;
    const size_t step = channels > 0 && rate > 0 ? std::max<size_t>(1, size_t(rate / kLoudnessPerSecond)) * size_t(channels) : 0;
    if (!samples || !step) return out;
    for (size_t at = 0; at < count; at += step) {
        const size_t end = std::min(count, at + step);
        double sum = 0;
        for (size_t i = at; i < end; ++i) sum += double(samples[i]) * samples[i];
        out.push_back(float(std::sqrt(sum / double(end - at)) / 32768.0));
    }
    std::vector<float> sorted = out;
    std::sort(sorted.begin(), sorted.end());
    const float most = sorted.empty() ? 0.f : sorted[size_t(double(sorted.size() - 1) * 0.95)];
    constexpr float kHush = 0.004f;  // a file of nothing but its own hiss
    for (float& v : out) v = most < kHush ? 0.f : std::clamp((v / most - 0.1f) / 0.9f, 0.f, 1.f);
    return out;
}

}  // namespace ash::audio

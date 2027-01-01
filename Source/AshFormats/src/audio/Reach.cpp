#include "ash/audio/Reach.h"

#include <algorithm>
#include <cmath>

namespace ash::audio {
namespace {
std::string plainPath(const std::string& file) {
    std::string out = esm::toLowerAscii(file);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}
}  // namespace

Reach reach(const esm::WorldDatabase& db, uint8_t minRange, uint8_t maxRange, bool voice) {
    float lo = minRange, hi = maxRange;
    if (minRange == 0 && maxRange == 0) {
        lo = db.gameFloat(voice ? "fAudioVoiceDefaultMinDistance" : "fAudioDefaultMinDistance", voice ? 10.f : 5.f);
        hi = db.gameFloat(voice ? "fAudioVoiceDefaultMaxDistance" : "fAudioDefaultMaxDistance", voice ? 60.f : 40.f);
    }
    Reach out;
    out.full = lo * db.gameFloat("fAudioMinDistanceMult", 20.f);
    out.silent = std::max(hi * db.gameFloat("fAudioMaxDistanceMult", 50.f), out.full + 100.f);  // two records have the greater first
    return out;
}

Reach reachOfFile(const esm::WorldDatabase& db, const std::string& file) {
    const std::string path = plainPath(file);
    if (path.rfind("vo/", 0) == 0) return reach(db, 0, 0, true);
    Reach best;
    for (const auto& [id, s] : db.sounds()) {
        if (s.file.size() != path.size() || plainPath(s.file) != path) continue;
        const Reach r = reach(db, s.minRange, s.maxRange);
        if (r.silent > best.silent) best = r;
    }
    return best.silent > 0 ? best : reach(db, 0, 0);
}

float nearWater(float x, float y, float height, float tolerance, const std::function<bool(float, float)>& isWater) {
    if (height >= tolerance) return 0;
    int wet = 0;
    for (int i = 0; i < kNearWaterPoints; ++i) {
        const float a = 6.2831853f * float(i) / float(kNearWaterPoints);
        wet += isWater(x + kNearWaterRadius * std::cos(a), y + kNearWaterRadius * std::sin(a)) ? 1 : 0;
    }
    return float(wet) / float(kNearWaterPoints) * (1.f - std::max(height, 0.f) / tolerance);
}

float shareOfMany(int rank) { return rank <= 0 ? 1.f : rank == 1 ? 0.7f : rank == 2 ? 0.35f : 0.f; }

}  // namespace ash::audio

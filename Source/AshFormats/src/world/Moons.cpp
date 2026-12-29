#include "ash/world/Moons.h"

#include <algorithm>
#include <cmath>

namespace ash::world {
namespace {
constexpr float kRad = 0.017453293f;
float ramp(float v, float from, float to) { return std::clamp((v - from) / (to - from), 0.f, 1.f); }
}  // namespace

const MoonData& masser() {
    static const MoonData m{"masser", 94, 35, 0.5f, 1.f, 50, 40, 14};
    return m;
}

const MoonData& secunda() {
    static const MoonData m{"secunda", 40, 50, 0.6f, 1.2f, 50, 30, 12};
    return m;
}

MoonNow moonAt(const MoonData& m, int day, float hour) {
    // It rises every 24 hours and the increment; before the first rising it is on the round before that.
    const double period = 24.0 + m.dailyIncrement, since = double(day) * 24.0 + hour - m.firstRise;
    const double rising = std::floor(since / period);
    const float up = float(since - rising * period);  // hours since it rose
    const float angle = up * m.speed * 15.f;          // along its path, 0 to 180
    MoonNow out;
    const float a = angle * kRad, lean = m.axisOffset * kRad;
    out.to = {std::cos(a), std::sin(a) * std::sin(lean), std::sin(a) * std::cos(lean)};
    const float high = std::min(angle, 180.f - angle);
    const float byHour = hour < 12 ? 1.f - ramp(hour, 7, 10) : ramp(hour, 14, 15);
    out.shown = byHour * ramp(high, m.fadeEnd, m.fadeStart);
    // What rises with the sun is new, at sunset full.
    double rose = std::fmod(m.firstRise + rising * m.dailyIncrement, 24.0);
    if (rose < 0) rose += 24.0;
    out.phase = int(std::floor((rose - 6.0) / 3.0 + 0.5) + 8) % 8;
    out.lit = 0.5f - 0.5f * std::cos(float(out.phase) * 45.f * kRad);
    return out;
}

const char* phaseName(int phase) {
    static const char* const names[8] = {"new", "one_wax", "half_wax", "three_wax", "full", "three_wan", "half_wan", "one_wan"};
    return names[((phase % 8) + 8) % 8];
}

float starsAt(float hour, float sunrise, float sunset) {
    if (hour >= 12) return ramp(hour, sunset + 1, sunset + 3);
    return 1.f - ramp(hour, sunrise - 2, sunrise);
}

}  // namespace ash::world

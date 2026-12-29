// Where the two moons stand and how much of them is lit (spec/world.md §4): Morrowind.ini's [Moons], read as below (I).
#pragma once

#include "ash/Export.h"

#include <array>

namespace ash::world {

struct MoonData {
    const char* name;      // as its pictures are called: tx_<name>_full ...
    float size;            // Size
    float axisOffset;      // degrees its path leans from overhead
    float speed;           // of 15 degrees an hour
    float dailyIncrement;  // hours it rises later each day
    float fadeStart, fadeEnd;  // degrees along its path: whole above the first, gone below the second
    float firstRise;       // hour of its first rising (I: the data does not say)
};
ASH_API const MoonData& masser();
ASH_API const MoonData& secunda();

struct MoonNow {
    std::array<float, 3> to{};  // unit vector towards it: east, south, up
    float shown = 0;            // 0 gone to 1 whole: by the hour (15 to 7) and by how high it stands
    int phase = 0;              // 0 new, 2 waxing half, 4 full, 6 waning half
    float lit = 0;              // share of its face that shines
};
ASH_API MoonNow moonAt(const MoonData& moon, int day, float hour);
// The end of the picture's name for a phase: "new", "one_wax" ... "full" ... "one_wan".
ASH_API const char* phaseName(int phase);
// 0 by day to 1 from three hours after sunset until two before sunrise (Stars Post-Sunset Start 1, Fading Duration 2,
// Pre-Sunrise Finish 2: gone at sunrise, I).
ASH_API float starsAt(float hour, float sunrise = 6, float sunset = 18);

}  // namespace ash::world

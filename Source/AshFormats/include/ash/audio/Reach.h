// How far a sound carries and how near water is heard (spec/world.md §2). Distances in the data's own units.
#pragma once

#include "ash/Export.h"
#include "ash/esm/WorldDatabase.h"

#include <functional>

namespace ash::audio {

struct Reach {
    float full = 0;    // as loud as recorded up to here
    float silent = 0;  // not heard from here on
};
// The record's two range bytes times fAudioMinDistanceMult and fAudioMaxDistanceMult; both 0: the settings' own defaults,
// which are others for voices.
ASH_API Reach reach(const esm::WorldDatabase& db, uint8_t minRange, uint8_t maxRange, bool voice = false);
// For a file, whichever record names it (the one that carries farthest); a voice when it lies under Vo\. Case and slashes do not matter.
ASH_API Reach reachOfFile(const esm::WorldDatabase& db, const std::string& file);

// Water near by, by Morrowind.ini's [Water]: the share of 8 points at 1000 units round the ear that are water, less the higher
// the ear is above it, up to the tolerance (512 indoors, 1024 outdoors). 0 to 1.
constexpr float kNearWaterRadius = 1000, kNearWaterIndoors = 512, kNearWaterOutdoors = 1024;
constexpr int kNearWaterPoints = 8;
ASH_API float nearWater(float x, float y, float height, float tolerance, const std::function<bool(float, float)>& isWater);

// The same sound from many places at once (a tower full of torches): the strongest where one stands is heard as it
// is, the next two fainter, the rest not. One recording of a crackling fire from nine places, each out of step, is no crackle any more but a roar, however
// quiet. `rank`: 0 the strongest. Ours: the original has them all play as they are, as far as its data says.
ASH_API float shareOfMany(int rank);

}  // namespace ash::audio

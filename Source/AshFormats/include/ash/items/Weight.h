// Things with weight (ours, docs/plan-new-play.md 5): what somebody can lift and throw, what floats, how far a fall is heard.
#pragma once

#include "ash/Export.h"
#include "ash/esm/WorldRecords.h"

namespace ash::items {

ASH_API float weightOf(const esm::BaseObject& item);
// litres: of the box about its shape. A blade and iron plate go down whatever their box; else by weight against size.
ASH_API bool floats(const esm::BaseObject& item, float litres);
ASH_API float liftsUpTo(int32_t strength);                     // weight
ASH_API float throwSpeed(int32_t strength, float weight);      // cm/s
ASH_API float fallReach(float weight, float speed);            // cm from which it is heard

}  // namespace ash::items

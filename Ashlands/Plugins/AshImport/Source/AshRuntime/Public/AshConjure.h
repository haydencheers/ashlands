// Summoned creatures and bound equipment: whatever a conjuration puts in the world exists exactly as long as its
// effect is on the player. Worked out afresh each frame from the effects, so saves and level changes need nothing extra.
#pragma once

#include "CoreMinimal.h"

#include "ash/magic/Magic.h"

class UGameInstance;
namespace ash::esm { class WorldDatabase; }

namespace AshConjure
{
	ASHRUNTIME_API void Update(UGameInstance* GI, const std::vector<ash::magic::Active>& OnPlayer);
	// Whether the effect is a summons or a bound item.
	ASHRUNTIME_API bool Is(int32 Effect);
	// The creature a summoning effect brings (lower-case id), empty for any other effect.
	std::string Creature(const ash::esm::WorldDatabase& Db, int32 Effect);
	// Bound weapons and armour of somebody other than the player: there while the spell is on them, gone with it. True if what they hold has changed.
	bool Bind(UGameInstance* GI, const class UAshReferenceComponent& Who, const std::vector<ash::magic::Active>& OnThem);
	bool IsBound(int32 Effect);
}

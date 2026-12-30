// What a skill brings at 25, 50, 75 and 100 (docs/plan-new-play.md, 6): by itself, for the player only, by their own skill and not by what
// magic adds. The table holds what is built; what is not is not promised.
#pragma once

#include "CoreMinimal.h"

class UGameInstance;

namespace AshPerks
{
// SKIL order.
enum ESkill : int32 { Block, Armorer, MediumArmor, HeavyArmor, Blunt, LongBlade, Axe, Spear, Athletics, Enchant, Destruction, Alteration, Illusion, Conjuration, Mysticism,
	Restoration, Alchemy, Unarmored, Security, Sneak, Acrobatics, LightArmor, ShortBlade, Marksman, Mercantile, Speechcraft, HandToHand };

bool Has(const UGameInstance* GI, int32 Skill, int32 At);
const TCHAR* Text(int32 Skill, int32 At);  // null: nothing (yet)
int32 Count();                                    // tests
void Rose(UGameInstance* GI, int32 Skill, int32 From, int32 To);  // says what is new
TArray<FString> Lines(const UGameInstance* GI, int32 Skill);       // for the sheet

float WornEase(UGameInstance* GI);                      // weight worn armour does not weigh
int32 Worn(UGameInstance* GI, int32 ArmourSkill);       // pieces of that kind worn
bool FullSuit(UGameInstance* GI, int32 ArmourSkill);    // five or more
bool Bare(UGameInstance* GI);                           // no armour at all
int32 Cost(const UGameInstance* GI, int32 School, int32 Magicka);
}

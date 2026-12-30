#include "AshPerks.h"

#include "AshCharacter.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshRules.h"
#include "AshScripts.h"
#include "Engine/GameInstance.h"
#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"

namespace
{
struct FPerk { int32 Skill, At; const TCHAR* Text; };
using namespace AshPerks;
const FPerk GPerks[] = {
	{Block, 25, TEXT("Blocking tires you half as much.")},
	{Block, 50, TEXT("A blow caught at the last moment staggers whoever dealt it.")},
	{Block, 100, TEXT("A raised shield also halves a spell from the front.")},
	{Block, 75, TEXT("Arrows are caught whole.")},
	{Armorer, 25, TEXT("A repair that fails does not use up the hammer.")},
	{Armorer, 50, TEXT("You can mend a thing past whole, to 110 %: it cuts or guards better until that wears off.")},
	{Armorer, 100, TEXT("You can mend it to 125 %.")},
	{Armorer, 75, TEXT("Hammers last twice as long.")},
	{MediumArmor, 25, TEXT("Medium armour sounds half as loud.")},
	{MediumArmor, 50, TEXT("Medium armour weighs a quarter less while worn.")},
	{MediumArmor, 100, TEXT("In a full suit of it a dodge costs half.")},
	{MediumArmor, 75, TEXT("In a full suit of it, the first blow of a fight does half.")},
	{HeavyArmor, 25, TEXT("Heavy armour weighs a quarter less while worn.")},
	{HeavyArmor, 50, TEXT("In a full suit of it, a single blow does not knock you down.")},
	{HeavyArmor, 75, TEXT("In a full suit of it, falls hurt half as much.")},
	{HeavyArmor, 100, TEXT("A full suit of it weighs nothing while worn.")},
	{Blunt, 25, TEXT("Your blows also tire whoever they hit.")},
	{Blunt, 50, TEXT("A full swing passes a quarter of the armour.")},
	{Blunt, 75, TEXT("A full swing staggers.")},
	{Blunt, 100, TEXT("Whoever lies on the ground takes double.")},
	{LongBlade, 25, TEXT("Swings tire you a quarter less.")},
	{LongBlade, 50, TEXT("Each blow landed without being hit adds a little, up to a fifth.")},
	{LongBlade, 75, TEXT("A slash reaches two at once.")},
	{LongBlade, 100, TEXT("Winding up is a third quicker.")},
	{Axe, 25, TEXT("A full swing leaves a wound that bleeds.")},
	{Axe, 50, TEXT("Their armour wears twice as fast under your blows.")},
	{Axe, 75, TEXT("A kill gives breath back.")},
	{Axe, 100, TEXT("A full swing does double to the badly hurt.")},
	{Spear, 25, TEXT("A little more reach.")},
	{Spear, 50, TEXT("Double to whoever runs at you.")},
	{Spear, 75, TEXT("Thrusting while stepping back tires you half as much.")},
	{Spear, 100, TEXT("A full thrust slows them for three seconds.")},
	{Athletics, 25, TEXT("You swim a fifth faster.")},
	{Athletics, 50, TEXT("A dodge costs a third less.")},
	{Athletics, 75, TEXT("Two dodges, one right after the other.")},
	{Athletics, 100, TEXT("A heavy load does not slow you, short of too much.")},
	{Enchant, 25, TEXT("Using a thing's magic draws a tenth less from it.")},
	{Enchant, 100, TEXT("Half the time a soul gem survives its use, empty.")},
	{Enchant, 50, TEXT("Things fill themselves half as fast again.")},
	{Enchant, 75, TEXT("A soul fills a thing with a quarter more.")},
	{Destruction, 25, TEXT("Its spells cost a tenth less.")},
	{Destruction, 50, TEXT("Fire burns on, frost slows, shock takes magicka.")},
	{Destruction, 100, TEXT("When a spell of yours kills, its force leaps to the next foe near by.")},
	{Destruction, 75, TEXT("Bursts reach a third wider.")},
	{Alteration, 25, TEXT("Shields last a quarter longer.")},
	{Alteration, 50, TEXT("Levitation ends in a soft fall.")},
	{Alteration, 100, TEXT("Your magic shields also weaken spells, by up to a half.")},
	{Alteration, 75, TEXT("A spell that opens a lock also springs its trap harmlessly.")},
	{Illusion, 25, TEXT("Night Eye shows you a third more.")},
	{Illusion, 50, TEXT("Calm holds until somebody strikes.")},
	{Illusion, 100, TEXT("Invisibility bears one thing taken, opened or said.")},
	{Illusion, 75, TEXT("Your spells of the mind work on those five levels stronger.")},
	{Conjuration, 25, TEXT("What you call comes along through doors.")},
	{Conjuration, 75, TEXT("Bound weapons tire you a quarter less.")},
	{Conjuration, 100, TEXT("Two of what you call come at once.")},
	{Conjuration, 50, TEXT("What you call stays a quarter longer.")},
	{Mysticism, 25, TEXT("Detection names the nearest thing it finds.")},
	{Mysticism, 50, TEXT("Soul trap lasts half as long again.")},
	{Mysticism, 75, TEXT("You can keep two places marked.")},
	{Mysticism, 100, TEXT("What you absorb fills your magicka as well.")},
	{Restoration, 25, TEXT("Its spells cost a tenth less.")},
	{Restoration, 75, TEXT("Curing also gives back what was drained or damaged.")},
	{Restoration, 50, TEXT("Healing spells are half as strong again out of a fight.")},
	{Restoration, 100, TEXT("Once a day, death stops at a quarter of your health.")},
	{Alchemy, 50, TEXT("Two potions from one mixing.")},
	{Alchemy, 75, TEXT("A potion that only harms goes on the blade in your hand, for three blows.")},
	{Alchemy, 25, TEXT("Twice the herbs from a plant.")},
	{Alchemy, 100, TEXT("Potions last half as long again.")},
	{Unarmored, 25, TEXT("Without armour, breath returns a quarter quicker.")},
	{Unarmored, 75, TEXT("Without armour, a dodge right after a spell is free.")},
	{Unarmored, 100, TEXT("Without armour, a robe guards you like light armour.")},
	{Unarmored, 50, TEXT("Without armour, magic harms you a tenth less.")},
	{Security, 25, TEXT("The pick trembles before it strains.")},
	{Security, 75, TEXT("A trap you disarm leaves you a tool for mending.")},
	{Security, 50, TEXT("After a pick has slipped you know on which side the place is.")},
	{Security, 100, TEXT("Locks up to 50 open at a touch.")},
	{Sneak, 25, TEXT("The eye also tells who is nearest to seeing you.")},
	{Sneak, 50, TEXT("Your steps are half as loud.")},
	{Sneak, 75, TEXT("Any shadow counts as a deeper one.")},
	{Sneak, 100, TEXT("In the dark they give up the search in half the time.")},
	{Acrobatics, 25, TEXT("Falls hurt a quarter less.")},
	{Acrobatics, 50, TEXT("A fall of up to ten metres is rolled off.")},
	{Acrobatics, 75, TEXT("A jump tires you half as much.")},
	{Acrobatics, 100, TEXT("A second jump in the air.")},
	{LightArmor, 25, TEXT("In a full suit of it your steps are a third quieter.")},
	{LightArmor, 50, TEXT("In a full suit of it a dodge goes farther.")},
	{LightArmor, 75, TEXT("In a full suit of it breath returns a quarter quicker.")},
	{LightArmor, 100, TEXT("In a full suit of it, what hits you in a dodge does half.")},
	{ShortBlade, 25, TEXT("Winding up is a sixth quicker.")},
	{ShortBlade, 50, TEXT("A stab from hiding does twice as much again.")},
	{ShortBlade, 75, TEXT("Double to the staggered.")},
	{ShortBlade, 100, TEXT("From hiding one stab is enough, but for those much stronger than you.")},
	{Marksman, 25, TEXT("Three arrows in four can be taken back.")},
	{Marksman, 50, TEXT("With the bow drawn, the block button steadies you and draws the eye nearer.")},
	{Marksman, 75, TEXT("A shot at full draw passes half the armour.")},
	{Marksman, 100, TEXT("Drawing is a third quicker.")},
	{Mercantile, 25, TEXT("Your haggling is refused less often.")},
	{Mercantile, 100, TEXT("What you sold somebody you can have back at that price.")},
	{Mercantile, 50, TEXT("Every merchant buys everything.")},
	{Mercantile, 75, TEXT("Merchants have half as much gold again.")},
	{Speechcraft, 25, TEXT("You see one thing more about people in a talk.")},
	{Speechcraft, 50, TEXT("The worst thing to say no longer comes to your lips.")},
	{Speechcraft, 75, TEXT("In a talk you can take back one wrong word.")},
	{Speechcraft, 100, TEXT("A good opinion you have won does not wear off.")},
	{HandToHand, 25, TEXT("Winding up is a sixth quicker.")},
	{HandToHand, 50, TEXT("A full blow may knock the weapon from their hand.")},
	{HandToHand, 75, TEXT("Your fists also hurt those who still stand.")},
	{HandToHand, 100, TEXT("A full blow throws them down.")},
};

const ash::esm::WorldDatabase* PerkDb(const UGameInstance* GI)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return Sc ? Sc->World() : nullptr;
}

template <class F> void EachPiece(UGameInstance* GI, F&& Do)
{
	const ash::esm::WorldDatabase* D = PerkDb(GI);
	const UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	if (!D || !Inv) return;
	for (const FString& Id : Inv->EquippedArmor())
		if (const ash::esm::BaseObject* B = D->findItem(TCHAR_TO_UTF8(*Id)); B && B->wearable && B->wearable->armor) Do(*B, ash::combat::armorSkill(*D, *B));
}
}

bool AshPerks::Has(const UGameInstance* GI, int32 Skill, int32 At)
{
	UAshCharacterSubsystem* Ch = GI && AshRules::IsNew(EAshRule::Perks) ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	return Ch && Text(Skill, At) && Ch->Pc().skills[Skill] >= At;
}

const TCHAR* AshPerks::Text(int32 Skill, int32 At)
{
	for (const FPerk& P : GPerks) if (P.Skill == Skill && P.At == At) return P.Text;
	return nullptr;
}

int32 AshPerks::Count() { return UE_ARRAY_COUNT(GPerks); }

void AshPerks::Rose(UGameInstance* GI, int32 Skill, int32 From, int32 To)
{
	UAshMessageSubsystem* M = GI && AshRules::IsNew(EAshRule::Perks) ? GI->GetSubsystem<UAshMessageSubsystem>() : nullptr;
	for (int32 At = 25; M && At <= 100; At += 25)
		if (const TCHAR* What = From < At && To >= At ? Text(Skill, At) : nullptr)
			M->Show(FString::Printf(TEXT("%s, %d: %s"), UTF8_TO_TCHAR(ash::character::skillName(Skill)), At, What));
}

TArray<FString> AshPerks::Lines(const UGameInstance* GI, int32 Skill)
{
	TArray<FString> Out;
	if (AshRules::IsNew(EAshRule::Perks))
		for (int32 At = 25; At <= 100; At += 25)
			if (const TCHAR* What = Text(Skill, At)) Out.Add(FString::Printf(TEXT("%s %d: %s"), Has(GI, Skill, At) ? TEXT("Yours at") : TEXT("To come at"), At, What));
	return Out;
}

int32 AshPerks::Worn(UGameInstance* GI, int32 ArmourSkill)
{
	int32 N = 0;
	EachPiece(GI, [&](const ash::esm::BaseObject&, int32 Kind) { N += Kind == ArmourSkill; });
	return N;
}

bool AshPerks::FullSuit(UGameInstance* GI, int32 ArmourSkill) { return Worn(GI, ArmourSkill) >= 5; }

bool AshPerks::Bare(UGameInstance* GI)
{
	bool bAny = false;
	EachPiece(GI, [&](const ash::esm::BaseObject&, int32) { bAny = true; });
	return !bAny;
}

float AshPerks::WornEase(UGameInstance* GI)
{
	if (!AshRules::IsNew(EAshRule::Perks)) return 0.f;
	const float Heavy = Has(GI, HeavyArmor, 100) && FullSuit(GI, HeavyArmor) ? 1.f : Has(GI, HeavyArmor, 25) ? 0.25f : 0.f, Medium = Has(GI, MediumArmor, 50) ? 0.25f : 0.f;
	float Sum = 0.f;
	if (Heavy > 0.f || Medium > 0.f)
		EachPiece(GI, [&](const ash::esm::BaseObject& B, int32 Kind) { if (B.item) Sum += B.item->weight * (Kind == HeavyArmor ? Heavy : Kind == MediumArmor ? Medium : 0.f); });
	return Sum;
}

int32 AshPerks::Cost(const UGameInstance* GI, int32 School, int32 Magicka)
{
	return (School == Destruction || School == Restoration) && Has(GI, School, 25) ? FMath::Max(1, FMath::RoundToInt32(Magicka * 0.9f)) : Magicka;
}

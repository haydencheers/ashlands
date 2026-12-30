#include "AshConjure.h"
#include "AshPerks.h"

#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshInventory.h"
#include "AshReference.h"
#include "AshRefill.h"
#include "AshScripts.h"
#include "AshSpellShow.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectIterator.h"

#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshConjure, Log, All);

namespace
{
// Effect index and the game setting that names what it brings (two settings for the pair of gauntlets).
struct FConjuration
{
	int32 Effect;
	const char* Setting;
};
constexpr FConjuration kSummons[] = {
	{102, "sMagicScampID"}, {103, "sMagicClannfearID"}, {104, "sMagicDaedrothID"}, {105, "sMagicDremoraID"},
	{106, "sMagicAncestralGhostID"}, {107, "sMagicSkeletalMinionID"}, {108, "sMagicLeastBonewalkerID"},
	{109, "sMagicGreaterBonewalkerID"}, {110, "sMagicBonelordID"}, {111, "sMagicWingedTwilightID"}, {112, "sMagicHungerID"},
	{113, "sMagicGoldenSaintID"}, {114, "sMagicFlameAtronachID"}, {115, "sMagicFrostAtronachID"},
	{116, "sMagicStormAtronachID"}, {134, "sMagicCenturionSphereID"}, {137, "sMagicFabricantID"}, {138, "sMagicCreature01ID"},
	{139, "sMagicCreature02ID"}, {140, "sMagicCreature03ID"}, {141, "sMagicCreature04ID"}, {142, "sMagicCreature05ID"}};
constexpr FConjuration kBound[] = {
	{120, "sMagicBoundDaggerID"}, {121, "sMagicBoundLongswordID"}, {122, "sMagicBoundMaceID"},
	{123, "sMagicBoundBattleAxeID"}, {124, "sMagicBoundSpearID"}, {125, "sMagicBoundLongbowID"},
	{127, "sMagicBoundCuirassID"}, {128, "sMagicBoundHelmID"}, {129, "sMagicBoundBootsID"}, {130, "sMagicBoundShieldID"},
	{131, "sMagicBoundLeftGauntletID"}, {131, "sMagicBoundRightGauntletID"}};

FString SummonKey(const FAshPlacement& P) { return FString::Printf(TEXT("%s#%d#%s"), *P.Origin, P.RefNum, *P.BaseId); }
}  // namespace

bool AshConjure::Is(int32 Effect)
{
	for (const FConjuration& C : kSummons)
		if (C.Effect == Effect) return true;
	for (const FConjuration& C : kBound)
		if (C.Effect == Effect) return true;
	return false;
}

bool AshConjure::IsBound(int32 Effect) { return Effect >= 120 && Effect <= 131 && Is(Effect); }

bool AshConjure::Bind(UGameInstance* GI, const UAshReferenceComponent& Who, const std::vector<ash::magic::Active>& OnThem)
{
	UAshScriptSubsystem* Scripts = GI->GetSubsystem<UAshScriptSubsystem>();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
	if (!Db || !Inv) return false;
	bool bChanged = false;
	for (const FConjuration& C : kBound)
	{
		const bool bOn = std::any_of(OnThem.begin(), OnThem.end(), [&C](const ash::magic::Active& A) { return A.effect == C.Effect; });
		const ash::items::Inventory* Have = Inv->InventoryIfBuilt(Who.Key());
		if (!bOn && !Have) continue;
		const std::string Id = ash::esm::toLowerAscii(Db->gameString(C.Setting, ""));
		if (Id.empty() || !Db->findBase(Id)) continue;
		ash::items::Inventory& Bag = Inv->InventoryOf(&Who);
		const int32 Count = Bag.count(Id);
		if (bOn && !Count) { Bag.add(Id, 1); bChanged = true; }
		else if (!bOn && Count) { Bag.remove(Id, Count); bChanged = true; }
	}
	return bChanged;
}

std::string AshConjure::Creature(const ash::esm::WorldDatabase& Db, int32 Effect)
{
	for (const FConjuration& C : kSummons)
		if (C.Effect == Effect) return ash::esm::toLowerAscii(Db.gameString(C.Setting, ""));
	return std::string();
}

void AshConjure::Update(UGameInstance* GI, const std::vector<ash::magic::Active>& OnPlayer)
{
	UWorld* W = GI ? GI->GetWorld() : nullptr;
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	UAshScriptSubsystem* Scripts = GI->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* Db = Scripts ? Scripts->World() : nullptr;
	if (!Player || !State || !Inv || !Db) return;
	const auto Active = [&OnPlayer](int32 Effect)
	{
		for (const ash::magic::Active& A : OnPlayer)
			if (A.effect == Effect) return true;
		return false;
	};
	const auto Named = [Db](const char* Setting) { return ash::esm::toLowerAscii(Db->gameString(Setting, "")); };

	for (const FConjuration& C : kBound)
	{
		const std::string Id = Named(C.Setting);
		if (Id.empty() || !Db->findBase(Id)) continue;
		const FString Item = UTF8_TO_TCHAR(Id.c_str());
		const int32 Have = Inv->PlayerInventory().count(Id);
		if (Active(C.Effect) && Have == 0)
		{
			Inv->PlayerInventory().add(Id, 1);
			Inv->Equip(Item);
		}
		else if (!Active(C.Effect) && Have > 0)
		{
			Inv->Unequip(Item);
			Inv->PlayerInventory().remove(Id, Have);
		}
	}

	for (const FConjuration& C : kSummons)
	{
		const std::string Id = Named(C.Setting);
		if (Id.empty()) continue;
		const FString Base = UTF8_TO_TCHAR(Id.c_str());
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
		// The second of a kind only for who can hold two.
		FString Existing;
		int32 Skip = Copy;
		for (const auto& [Key, P] : State->Moved)
			if (P.Origin == TEXT("summon") && P.BaseId == Base && Skip-- == 0) { Existing = Key; break; }
		if (Copy && Existing.IsEmpty() && !AshPerks::Has(GI, AshPerks::Conjuration, 100)) break;
		if (Active(C.Effect) && Existing.IsEmpty() && Db->findBase(Id))
		{
			const FVector Feet = Player->GetActorLocation() + Player->GetActorForwardVector() * 150.f - FVector(0, 0, 80);
			FAshPlacement P;
			P.BaseId = Base;
			P.Position = FVector(Feet.X, -Feet.Y, Feet.Z) / 1.32f;  // original units (docs/units.md)
			P.Cell = FAshCellBuilder::CellLabel(W, P.Position, false);  // where they stand, room or land
			P.Origin = TEXT("summon");
			P.RefNum = State->NextRefNum++;
			State->Moved.Add(SummonKey(P), P);
			State->Companions.Add(SummonKey(P), FAshCompanion());
			FAshCellBuilder::Spawn(W, SummonKey(P), P);
			if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(W)) Looks->Once(TEXT("VFX_Summon_Start"), Feet);
			UE_LOG(LogAshConjure, Display, TEXT("Summoned %s"), *Base);
		}
		else if (Active(C.Effect) && !Existing.IsEmpty() && AshPerks::Has(GI, AshPerks::Conjuration, 25) && !State->Dead.Contains(Existing))
		{
			// Left behind in another place: it comes along.
			bool bHere = false;
			for (TObjectIterator<UAshReferenceComponent> It; It && !bHere; ++It) bHere = It->GetWorld() == W && It->GetOwner() && It->Key() == Existing;
			if (!bHere)
			{
				FAshPlacement& P = State->Moved.FindChecked(Existing);
				const FVector Feet = Player->GetActorLocation() - Player->GetActorForwardVector() * 130.f - FVector(0, 0, 80);
				P.Position = FVector(Feet.X, -Feet.Y, Feet.Z) / 1.32f;
				P.Cell = FAshCellBuilder::CellLabel(W, P.Position, false);
				FAshCellBuilder::Spawn(W, Existing, P);
				UE_LOG(LogAshConjure, Display, TEXT("%s comes along"), *Base);
			}
		}
		else if (!Active(C.Effect) && !Existing.IsEmpty())
		{
			AshRefill::Forget(GI, Existing);
			for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
				if (It->GetWorld() == W && It->GetOwner() && It->Key() == Existing)
				{
					if (UAshSpellShowSubsystem* Looks = UAshSpellShowSubsystem::Get(W)) Looks->Once(TEXT("VFX_Summon_End"), It->GetOwner()->GetActorLocation());
					It->GetOwner()->Destroy();
				}
			UE_LOG(LogAshConjure, Display, TEXT("%s is sent back"), *Base);
			--Copy;  // the next of its kind, if there is one, has taken its place in the count
		}
		}
	}

	// A summoned creature takes on whoever is fighting its master.
	for (TObjectIterator<UAshCombatComponent> It; It; ++It)
	{
		if (It->GetWorld() != W || It->IsDead() || It->IsFighting()) continue;
		const UAshReferenceComponent* Ref = It->GetOwner()->FindComponentByClass<UAshReferenceComponent>();
		if (!Ref || Ref->Cell != TEXT("summon")) continue;
		for (TObjectIterator<UAshCombatComponent> Foe; Foe; ++Foe)
			if (Foe->GetWorld() == W && !Foe->IsDead() && Foe->IsFighting() && Foe->GetTarget() == Player) { It->StartCombat(Foe->GetOwner()); break; }
	}
}

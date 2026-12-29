#include "AshWerewolf.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "AshVoice.h"
#include "AshCells.h"
#include "Engine/GameInstance.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/combat/Crime.h"

namespace
{
const TCHAR* const kPlayer = TEXT("player");
constexpr float kNotice = 1500.f;  // cm within which someone who can see a werewolf goes for it (I)

struct FChange { TWeakObjectPtr<UAshReferenceComponent> Who; };
TArray<FChange> GReshape;
float GLookIn = 0.f;
TWeakObjectPtr<APostProcessVolume> GBeastEyes;
float GGrowlIn = 0.f;

// As a beast sees: little colour but the warm ones, the edges dark. (Seeing by night is an ability the game gives it: "werewolf vision".)
void BeastEyes(UWorld* W, bool bOn)
{
	if (!bOn)
	{
		if (GBeastEyes.IsValid()) GBeastEyes->Destroy();
		GBeastEyes = nullptr;
		return;
	}
	if (GBeastEyes.IsValid() && GBeastEyes->GetWorld() == W) return;
	APostProcessVolume* V = W->SpawnActor<APostProcessVolume>();
	if (!V) return;
	V->bUnbound = true;
	V->Priority = 5.f;
	FPostProcessSettings& P = V->Settings;
	P.bOverride_ColorSaturation = P.bOverride_ColorGain = P.bOverride_VignetteIntensity = P.bOverride_SceneFringeIntensity = true;
	P.ColorSaturation = FVector4(0.55, 0.30, 0.22, 1.0);
	P.ColorGain = FVector4(1.12, 0.96, 0.84, 1.0);
	P.VignetteIntensity = 0.95f;
	P.SceneFringeIntensity = 0.8f;
	GBeastEyes = V;
}

UAshReferenceState* State(const UGameInstance* GI) { return GI ? const_cast<UGameInstance*>(GI)->GetSubsystem<UAshReferenceState>() : nullptr; }
const ash::esm::WorldDatabase* Records(const UGameInstance* GI)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return Sc ? Sc->World() : nullptr;
}

// The body is chosen when an actor is built, so a change means building it again where it stands.
void Rebuild(UAshReferenceComponent* R)
{
	AActor* Old = R->GetOwner();
	UWorld* W = Old ? Old->GetWorld() : nullptr;
	UAshAssetSubsystem* Assets = W ? UAshAssetSubsystem::Get(W) : nullptr;
	const ash::esm::WorldDatabase* Db = Assets ? Assets->Records() : nullptr;
	if (!Db) return;
	const std::string Id = TCHAR_TO_UTF8(*R->BaseId.ToString());
	const ash::esm::BaseObject* Base = Db->findBase(Id);
	if (!Base) return;
	const FVector At = Old->GetActorLocation();
	const FString Inside = FAshCellBuilder::UrlCell(W);
	const UAshScriptSubsystem* Sc = W->GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc) return;
	const float Size = 8192.f * AshConvert::DefaultUnitScale;
	const ash::esm::MergedCell* Cell = Inside.IsEmpty()
		? Db->findExterior(FMath::FloorToInt(At.X / Size), FMath::FloorToInt(-At.Y / Size))
		: Db->findInterior(TCHAR_TO_UTF8(*Sc->CurrentCellName()));
	if (!Cell) return;
	ash::esm::CellRef Ref;
	Ref.baseId = Id;
	Ref.refNum = R->RefNum;
	Ref.persistent = R->bPersistent;
	Ref.scale = 1.f;
	Ref.pos = {float(At.X) / AshConvert::DefaultUnitScale, -float(At.Y) / AshConvert::DefaultUnitScale, float(At.Z) / AshConvert::DefaultUnitScale};
	const FString CellName = R->Cell;
	const FRotator Facing = Old->GetActorRotation();
	Old->Destroy();
	if (AActor* A = AshSpawnActor(W, Ref, *Base, Cell->header, CellName)) A->SetActorRotation(Facing);
}

// Somebody who sees the player change tells of it: known as a werewolf from then on, with a price on their head (iWereWolfBounty). The
// game's scripts take it back when the curse is lifted.
void SeenToChange(UGameInstance* GI)
{
	UWorld* W = GI->GetWorld();
	const APawn* Player = W ? UGameplayStatics::GetPlayerPawn(W, 0) : nullptr;
	UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	const ash::esm::WorldDatabase* Db = Records(GI);
	if (!Player || !Sc || !Cb || !Db) return;
	if (const auto It = Sc->GlobalValues().find("pcknownwerewolf"); It != Sc->GlobalValues().end() && It->second > 0.0) return;
	const float Far = Db->gameFloat("fAlarmRadius", 2000.f) * AshConvert::DefaultUnitScale;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		const AActor* A = C->GetOwner();
		const UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		if (!R || R->IsDisabled() || C->IsDead() || !Sc->IsNpc(R) || AshWerewolf::Is(GI, R)) continue;
		if (FVector::Dist(A->GetActorLocation(), Player->GetActorLocation()) > Far || !Cb->Notices(A) || !C->CanSee(Player) || !ash::combat::witnessReports(C->GetStats())) continue;
		Sc->SetGlobal("pcknownwerewolf", 1.0);
		Cb->Bounty += Db->gameInt("iWereWolfBounty", 1000);
		if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(UTF8_TO_TCHAR(Db->gameString("sWerewolfAlarmMessage", "You have been detected as a known werewolf.").c_str()));
		UE_LOG(LogTemp, Display, TEXT("%s saw the player change shape: bounty %d"), *R->BaseId.ToString(), Cb->Bounty);
		return;
	}
}
}  // namespace

bool AshWerewolf::IsKey(const UGameInstance* GI, const FString& Key)
{
	const UAshReferenceState* S = State(GI);
	return S && S->Werewolves.Contains(Key);
}

bool AshWerewolf::Is(const UGameInstance* GI, const UAshReferenceComponent* Who)
{
	return IsKey(GI, Who ? Who->Key() : FString(kPlayer));
}

void AshWerewolf::Set(UGameInstance* GI, UAshReferenceComponent* Who, bool bOn)
{
	UAshReferenceState* S = State(GI);
	const FString Key = Who ? Who->Key() : FString(kPlayer);
	if (!S || S->Werewolves.Contains(Key) == bOn) return;
	if (!Who) SeenToChange(GI);  // on either way: only this makes one known, not to be met as a beast
	if (bOn) S->Werewolves.Add(Key);
	else S->Werewolves.Remove(Key);
	if (Who)
	{
		GReshape.Add({Who});  // not now: the order may come from the actor's own script
		return;
	}
	if (bOn) S->WerewolfKills = 0;  // the hunger scripts ask whether the beast has fed tonight
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	if (Inv && bOn)
	{
		S->WerewolfWorn.Reset();
		for (const TPair<FString, FString>& Worn : Inv->Equipped) S->WerewolfWorn.Add(Worn.Value);
		for (const FString& Id : S->WerewolfWorn) Inv->Unequip(Id);
	}
	if (Cb)
	{
		Cb->OnCharacterChanged();
		if (bOn) { ash::combat::Stats& Me = Cb->PlayerStats(); Me.health = Me.maxHealth; Me.fatigue = Me.maxFatigue; }
	}
	if (Inv && !bOn)
	{
		for (const FString& Id : S->WerewolfWorn) Inv->UseItem(Id);
		S->WerewolfWorn.Reset();
	}
	if (UAshVoiceSubsystem* V = GI->GetSubsystem<UAshVoiceSubsystem>(); V && bOn) V->PlayEffect(nullptr, TEXT("werehowl"));
	GGrowlIn = 25.f;
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>())
		M->Show(bOn ? TEXT("You become a werewolf.") : TEXT("You return to your own shape."));
}

void AshWerewolf::Apply(const UGameInstance* GI, ash::combat::Stats& Player)
{
	if (!Is(GI)) return;
	const ash::esm::WorldDatabase* Db = Records(GI);
	if (!Db) return;
	// The beast's own figures, from the game's settings, in the order of attributes and skills.
	static const char* const Attributes[ash::character::AttributeCount] = {"Strength", "Intellegence", "WillPower", "Agility", "Speed", "Endurance", "Personality", "Luck"};
	static const char* const Skills[ash::character::kSkillCount] = {"Block", "Armorer", "MediumArmor", "HeavyArmor", "BluntWeapon", "LongBlade", "Axe", "Spear", "Athletics",
		"Enchant", "Destruction", "Alteration", "Illusion", "Conjuration", "Mysticism", "Restoration", "Alchemy", "Unarmored", "Security", "Sneak", "Acrobatics", "LightArmor",
		"ShortBlade", "Marksman", "Merchantile", "Speechcraft", "HandtoHand"};
	for (int32 I = 0; I < ash::character::AttributeCount; ++I) Player.attributes[I] = int32(Db->gameFloat(std::string("fWereWolf") + Attributes[I], float(Player.attributes[I])));
	for (int32 I = 0; I < ash::character::kSkillCount; ++I) Player.skills[I] = int32(Db->gameFloat(std::string("fWereWolf") + Skills[I], float(Player.skills[I])));
	// Health is a multiple (the setting is 2), the other two are totals (I).
	Player.health = Player.maxHealth = Player.maxHealth * Db->gameFloat("fWereWolfHealth", 2.f);
	Player.fatigue = Player.maxFatigue = Db->gameFloat("fWereWolfFatigue", 400.f);
	Player.magicka = Player.maxMagicka = Db->gameFloat("fWereWolfMagicka", 100.f);
}

float AshWerewolf::RunFactor(const UGameInstance* GI)
{
	const ash::esm::WorldDatabase* Db = Is(GI) ? Records(GI) : nullptr;
	return Db ? Db->gameFloat("fWereWolfRunMult", 1.3f) : 1.f;
}

float AshWerewolf::ClawDamage(const UGameInstance* GI)
{
	if (const UAshScriptSubsystem* Sc = GI ? const_cast<UGameInstance*>(GI)->GetSubsystem<UAshScriptSubsystem>() : nullptr)
		if (const auto It = Sc->GlobalValues().find("werewolfclawmult"); It != Sc->GlobalValues().end() && It->second > 0.0) return float(It->second);
	return 25.f;
}

bool AshWerewolf::Refuses(UGameInstance* GI, const char* Setting, const char* Words)
{
	if (!Is(GI)) return false;
	const ash::esm::WorldDatabase* Db = Records(GI);
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(UTF8_TO_TCHAR(Db ? Db->gameString(Setting, Words).c_str() : Words));
	return true;
}

void AshWerewolf::Killed(UGameInstance* GI, const UAshReferenceComponent* Dead)
{
	UAshReferenceState* S = State(GI);
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	if (S && Sc && Dead && Is(GI) && Sc->IsNpc(Dead)) ++S->WerewolfKills;
}

int32 AshWerewolf::Kills(const UGameInstance* GI)
{
	const UAshReferenceState* S = State(GI);
	return S ? S->WerewolfKills : 0;
}

bool AshWerewolf::Sees(const UGameInstance* GI) { return GI && GBeastEyes.IsValid() && GBeastEyes->GetWorld() == GI->GetWorld(); }

void AshWerewolf::Tick(UGameInstance* GI, float DeltaTime)
{
	for (const FChange& C : TArray<FChange>(MoveTemp(GReshape)))
		if (UAshReferenceComponent* R = C.Who.Get()) Rebuild(R);
	GReshape.Reset();
	if ((GLookIn -= DeltaTime) > 0.f) return;
	GLookIn = 1.f;
	UWorld* W = GI->GetWorld();
	APawn* Player = W ? UGameplayStatics::GetPlayerPawn(W, 0) : nullptr;
	UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	if (!Player || !Sc) return;
	const ash::esm::WorldDatabase* Db = Records(GI);
	const UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	const int32 Brave = Db ? Db->gameInt("iWereWolfLevelToAttack", 20) : 20;
	const bool bPlayerBeast = Is(GI);
	BeastEyes(W, bPlayerBeast);
	// The beast is heard by whoever plays it: a growl now and then, or its nose at work.
	if (bPlayerBeast && (GGrowlIn -= 1.f) <= 0.f)
	{
		GGrowlIn = FMath::FRandRange(25.f, 70.f);
		if (UAshVoiceSubsystem* V = GI->GetSubsystem<UAshVoiceSubsystem>()) V->PlayEffect(nullptr, FMath::RandBool() ? TEXT("weregrowl") : TEXT("weresniff"));
	}
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		AActor* A = C->GetOwner();
		UAshReferenceComponent* R = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		if (!R || C->IsDead() || C->IsFighting() || !Sc->IsNpc(R)) continue;
		if (FVector::Dist(A->GetActorLocation(), Player->GetActorLocation()) > kNotice) continue;
		// A werewolf goes for people; people go for a werewolf.
		if (Is(GI, R) == bPlayerBeast) continue;
		FHitResult Hit;
		FCollisionQueryParams Query(NAME_None, false, A);
		Query.AddIgnoredActor(Player);
		if (W->LineTraceSingleByChannel(Hit, A->GetActorLocation(), Player->GetActorLocation(), ECC_Visibility, Query)) continue;
		// Before the beast only the strong stand, those who guard others, and who would be at the player's throat in any case.
		if (bPlayerBeast && C->GetStats().level < Brave && C->GetStats().ai.fight < 80 && !(Cb && Cb->IsGuard(*R))) C->Demoralize(Player);
		else C->StartCombat(Player);
	}
}

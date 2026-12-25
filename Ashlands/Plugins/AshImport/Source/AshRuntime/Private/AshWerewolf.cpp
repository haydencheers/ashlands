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
#include "AshCells.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#include "ash/character/Character.h"
#include "ash/esm/WorldDatabase.h"

namespace
{
const TCHAR* const kPlayer = TEXT("player");
constexpr float kNotice = 1500.f;  // cm within which someone who can see a werewolf goes for it (I)

struct FChange { TWeakObjectPtr<UAshReferenceComponent> Who; };
TArray<FChange> GReshape;
float GLookIn = 0.f;

UAshReferenceState* State(const UGameInstance* GI) { return GI ? const_cast<UGameInstance*>(GI)->GetSubsystem<UAshReferenceState>() : nullptr; }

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
	if (bOn) S->Werewolves.Add(Key);
	else S->Werewolves.Remove(Key);
	if (Who)
	{
		GReshape.Add({Who});  // not now: the order may come from the actor's own script
		return;
	}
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
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>())
		M->Show(bOn ? TEXT("You become a werewolf.") : TEXT("You return to your own shape."));
}

void AshWerewolf::Apply(const UGameInstance* GI, ash::combat::Stats& Player)
{
	if (!Is(GI)) return;
	namespace ch = ash::character;
	// The beast's own figures (I): far stronger, quicker and hardier than any man.
	Player.attributes[ch::Strength] = 150;
	Player.attributes[ch::Agility] = 150;
	Player.attributes[ch::Endurance] = 150;
	Player.attributes[ch::Speed] = 120;
	Player.skills[8] = 90;    // athletics
	Player.skills[20] = 100;  // acrobatics
	Player.skills[26] = 100;  // hand to hand
	Player.maxHealth *= 2.f;
	Player.maxFatigue *= 2.f;
}

float AshWerewolf::ClawDamage(const UGameInstance* GI)
{
	if (const UAshScriptSubsystem* Sc = GI ? const_cast<UGameInstance*>(GI)->GetSubsystem<UAshScriptSubsystem>() : nullptr)
		if (const auto It = Sc->GlobalValues().find("werewolfclawmult"); It != Sc->GlobalValues().end() && It->second > 0.0) return float(It->second);
	return 25.f;
}

bool AshWerewolf::Refuses(UGameInstance* GI)
{
	if (!Is(GI)) return false;
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Show(TEXT("You cannot do that as a werewolf."));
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
	const bool bPlayerBeast = Is(GI);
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
		C->StartCombat(Player);
		if (bPlayerBeast) Sc->SetGlobal("pcknownwerewolf", 1.0);
	}
}

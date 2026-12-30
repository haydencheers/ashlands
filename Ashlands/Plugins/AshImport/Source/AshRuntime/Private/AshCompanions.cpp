#include "AshCompanions.h"

#include "AshCells.h"
#include "AshScripts.h"
#include "ash/esm/WorldDatabase.h"
#include "AshCombatComponent.h"
#include "AshReference.h"
#include "AshStray.h"
#include "AshUnits.h"
#include "AshWanderComponent.h"
#include "AshWorld.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCompanions, Log, All);

namespace
{
// How near the player a companion must be to come through a door (I: the original takes them from well off).
constexpr float kBringRadius = 2000.f;

UAshReferenceState* CompanionState(const UWorld* W)
{
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
}

// Where a script-made placement wants it: original units, y north.
FVector CompanionOriginal(const FVector& V) { return FVector(V.X, -V.Y, V.Z) / 1.32f; }  // cm per original unit (docs/units.md)

// Records where a companion now is, so that the cell builder puts it there and not where it was first placed.
void Record(UAshReferenceState& State, const UAshReferenceComponent& Ref, const FString& Cell, const FVector& Feet, float Yaw)
{
	const FString Key = Ref.Key();
	FAshPlacement P;
	if (const FAshPlacement* Before = State.Moved.Find(Key)) P = *Before;
	else
	{
		P.BaseId = Ref.BaseId.ToString();
		P.Origin = Ref.Cell;
		P.RefNum = Ref.RefNum;
	}
	P.Cell = Cell;
	P.Position = CompanionOriginal(Feet);
	P.Yaw = Yaw;
	State.Moved.Add(Key, P);
	AshStray::Forget(State, Key);
}

TSet<FString> GChasers;  // enemies on their way through a door after the player

template <typename TFn>
void ForCompanions(UWorld* W, UAshReferenceState& State, TFn Fn)
{
	for (TObjectIterator<UAshWanderComponent> It; It; ++It)
	{
		AActor* A = It->GetWorld() == W ? It->GetOwner() : nullptr;
		const UAshReferenceComponent* Ref = A ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr;
		if (!Ref || !It->HasBegunPlay() || A->IsActorBeingDestroyed()) continue;
		if (const FAshCompanion* C = State.Companions.Find(Ref->Key())) Fn(**It, *A, *Ref, *C);
	}
}
}  // namespace

void AshCompanions::Ordered(const UAshReferenceComponent* Who, const AActor* Target, bool bEscort, const FVector& Dest)
{
	const APawn* Pawn = Cast<APawn>(Target);
	if (!Who) return;
	if (!Pawn || !Pawn->IsPlayerControlled()) { Dismissed(Who); return; }
	if (UAshReferenceState* State = CompanionState(Target->GetWorld()))
		State->Companions.Add(Who->Key(), {bEscort, Dest});
}

void AshCompanions::Dismissed(const UAshReferenceComponent* Who)
{
	if (UAshReferenceState* State = Who ? CompanionState(Who->GetWorld()) : nullptr) State->Companions.Remove(Who->Key());
}

namespace
{
// Told to stay outside: the variable StayOutside of their own script, or the same said by hand (Ash.StayOutside).
bool StaysOutside(const UWorld* W, const UAshReferenceState& State, const UAshReferenceComponent& Ref)
{
	if (State.Flags.Contains(TEXT("stayoutside|") + Ref.Key())) return true;
	UAshScriptSubsystem* S = W->GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	ash::script::LocalSlot Slot;
	const ash::script::Locals* L = S ? S->LocalsFor(const_cast<UAshReferenceComponent*>(&Ref)) : nullptr;
	return L && L->find("stayoutside", Slot) && L->get(Slot) != 0.0;
}

// A place with a roof: not the open air, nor Mournhold's squares, which are rooms by name only (cell flag 0x80).
bool HasRoof(const UWorld* W, const FString& Cell)
{
	const UAshScriptSubsystem* S = W->GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::MergedCell* Room = S && S->World() && !Cell.IsEmpty() ? S->World()->findInterior(TCHAR_TO_UTF8(*Cell)) : nullptr;
	return Room && !(Room->header.flags & 0x80);
}
}  // namespace

bool AshCompanions::Follows(const UAshReferenceComponent* Who)
{
	const UAshReferenceState* State = Who ? CompanionState(Who->GetWorld()) : nullptr;
	return State && State->Companions.Contains(Who->Key());
}

void AshCompanions::Quit(UAshReferenceComponent* Who)
{
	UAshReferenceState* State = Who ? CompanionState(Who->GetWorld()) : nullptr;
	UAshScriptSubsystem* S = Who ? UAshScriptSubsystem::Get(Who) : nullptr;
	if (!State || !S) return;
	ash::script::LocalSlot Slot;
	if (ash::script::Locals* L = S->LocalsFor(Who); L && L->find("companion", Slot)) L->set(Slot, 0);
	Dismissed(Who);
	State->Orders.Remove(Who->Key());
	if (UAshWanderComponent* Walk = Who->GetOwner() ? Who->GetOwner()->FindComponentByClass<UAshWanderComponent>() : nullptr) Walk->AiWander(170.f, 0.f);
	UE_LOG(LogAshCompanions, Display, TEXT("%s has had enough and serves no longer"), *Who->BaseId.ToString());
}

static FAutoConsoleCommandWithWorldAndArgs GAshStayOutsideCmd(TEXT("Ash.StayOutside"), TEXT("Ash.StayOutside <id>: a companion waits at the door of every house, or comes in again (as their script's StayOutside does)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		const UAshReferenceSubsystem* Reg = UAshReferenceSubsystem::Get(W);
		UAshReferenceState* State = CompanionState(W);
		if (!Reg || !State || !A.Num()) return;
		for (const UAshReferenceComponent* R : Reg->Find(FName(*FString::Join(A, TEXT(" ")).ToLower())))
		{
			const FString Flag = TEXT("stayoutside|") + R->Key();
			if (!State->Flags.Remove(Flag)) State->Flags.Add(Flag);
			return;
		}
	}));

void AshCompanions::Hunt(const FString& RefKey) { GChasers.Add(RefKey); }
TSet<FString>& AshCompanions::Hunters() { return GChasers; }

void AshCompanions::Update(UWorld* W)
{
	UAshReferenceState* State = CompanionState(W);
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (State && Player && !GChasers.IsEmpty())
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
			if (const UAshReferenceComponent* Ref = C->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); Ref && GChasers.Contains(Ref->Key())
				&& FVector::Dist(C->GetOwner()->GetActorLocation(), Player->GetActorLocation()) < 800.f)
			{
				GChasers.Remove(Ref->Key());
				C->StartCombat(Player, true);
			}
	if (!State || State->Companions.IsEmpty() || !Player) return;
	AAshWorldStreamer* Streamer = nullptr;
	for (TActorIterator<AAshWorldStreamer> It(W); It; ++It) Streamer = *It;
	TArray<FString> Arrived;
	ForCompanions(W, *State, [&](UAshWanderComponent& Ai, AActor& A, const UAshReferenceComponent& Ref, const FAshCompanion& C)
	{
		const int32 Want = int32(C.bEscort ? UAshWanderComponent::EPackage::Escort : UAshWanderComponent::EPackage::Follow);
		if (Ai.PackageCode() != Want)
		{
			if (C.bEscort) Ai.AiEscort(Player, C.Dest);
			else Ai.AiFollow(Player, 0.f);
		}
		else if (C.bEscort && Ai.IsPackageDone()) Arrived.Add(Ref.Key());
		// Come through a door, they are there before the player is: their order names no one yet (D105).
		if (!Ai.HasLeader()) Ai.SetLeader(Player);
		if (!Streamer) return;
		// Walked into another cell: that cell now owns the actor.
		const FString Cell = FAshCellBuilder::CellLabel(W, CompanionOriginal(A.GetActorLocation()), true);
		const FAshPlacement* At = State->Moved.Find(Ref.Key());
		if (Cell == (At ? At->Cell : Ref.Cell)) return;
		FString X, Y;
		if (!Cell.Split(TEXT(","), &X, &Y)) return;
		const FIntPoint Grid(FCString::Atoi(*X), FCString::Atoi(*Y));
		if (!Streamer->Adopt(Grid, {})) return;  // not built: stays with the old cell for now
		Streamer->Release(&A);
		Streamer->Adopt(Grid, {&A});
		Record(*State, Ref, Cell, A.GetActorLocation(), 0.f);
	});
	for (const FString& Key : Arrived) State->Companions.Remove(Key);
}

void AshCompanions::Travel(UWorld* W, const FString& Cell, const FVector& Arrival, bool bPursuit)
{
	UAshReferenceState* State = CompanionState(W);
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!State || !Player) return;
	if (bPursuit)
		for (UAshCombatComponent* C : UAshCombatComponent::All(W))
		{
			AActor* A = C->GetOwner();
			const UAshReferenceComponent* Ref = A->FindComponentByClass<UAshReferenceComponent>();
			if (!Ref || Ref->IsAdded() || Ref->IsDisabled() || C->IsDead() || !C->IsFighting() || C->GetTarget() != Player || State->Companions.Contains(Ref->Key())
				|| FVector::Dist(A->GetActorLocation(), Player->GetActorLocation()) > 1500.f) continue;
			const FVector Feet = Arrival + FVector(-120.f, 0.f, -90.f);
			const FString Where = Cell.IsEmpty() ? FAshCellBuilder::CellLabel(W, CompanionOriginal(Feet), true) : Cell;
			Record(*State, *Ref, Where, Feet, 0.f);
			GChasers.Add(Ref->Key());
			UE_LOG(LogAshCompanions, Display, TEXT("%s gives chase to %s"), *Ref->BaseId.ToString(), *Where);
		}
	if (State->Companions.IsEmpty()) return;
	int32 Count = 0;
	ForCompanions(W, *State, [&](UAshWanderComponent&, AActor& A, const UAshReferenceComponent& Ref, const FAshCompanion& Way)
	{
		// Who leads the player somewhere has that place before them, and it lies where they are: the guard of the prison ship came up through the hatch
		// as well and walked off the deck, to a spot below deck (the owner, 30 December).
		if (Way.bEscort) return;
		const UAshCombatComponent* CC = A.FindComponentByClass<UAshCombatComponent>();
		if (Ref.IsDisabled() || (CC && CC->IsDead()) || FVector::Dist(A.GetActorLocation(), Player->GetActorLocation()) > kBringRadius) return;
		if (HasRoof(W, Cell) && StaysOutside(W, *State, Ref)) { UE_LOG(LogAshCompanions, Display, TEXT("%s stays outside"), *Ref.BaseId.ToString()); return; }
		// Beside the player, a step apart from one another; feet on the floor the player's middle stands over.
		++Count;
		const FVector Feet = Arrival + FVector(70.f * ((Count & 1) ? Count : -Count), 70.f, -90.f);
		const FString Where = Cell.IsEmpty() ? FAshCellBuilder::CellLabel(W, CompanionOriginal(Feet), true) : Cell;
		Record(*State, Ref, Where, Feet, 0.f);
		UE_LOG(LogAshCompanions, Display, TEXT("%s comes along to %s"), *Ref.BaseId.ToString(), *Where);
	});
}

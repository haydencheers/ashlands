#include "AshReference.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshRef, Log, All);

UAshReferenceComponent::UAshReferenceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

// The prison ship stays at the dock (a choice of ours: the original has it gone once you are ashore).
static bool IsDockedShip(FName Id)
{
	static const FName Ship[] = { TEXT("chargen boat"), TEXT("chargen_plank"), TEXT("chargen oar left"), TEXT("chargen oar right") };
	for (const FName& Part : Ship)
		if (Id == Part) return true;
	return false;
}

void UAshReferenceComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(this)) R->Register(this);
	if (UAshReferenceState* S = UAshReferenceState::Get(this))
		if (const bool* D = S->Disabled.Find(Key()))
		{
			bDisabled = *D && !IsDockedShip(BaseId);  // saves from before it stayed
			ApplyDisabled();
		}
}

void UAshReferenceComponent::EndPlay(EEndPlayReason::Type Reason)
{
	if (UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(this)) R->Unregister(this);
	Super::EndPlay(Reason);
}

void UAshReferenceComponent::SetDisabled(bool bInDisabled)
{
	if (IsDockedShip(BaseId)) bInDisabled = false;
	bDisabled = bInDisabled;
	UAshReferenceState* S = UAshReferenceState::Get(this);
	if (!S)  // an off-stage stand-in is in no world
		if (const UGameInstance* GI = GetTypedOuter<UGameInstance>()) S = GI->GetSubsystem<UAshReferenceState>();
	if (S) S->Disabled.Add(Key(), bDisabled);
	ApplyDisabled();
}

void UAshReferenceComponent::Recall(const UAshReferenceState& State)
{
	const bool* D = State.Disabled.Find(Key());
	bDisabled = D && *D && !IsDockedShip(BaseId);
}

void UAshReferenceComponent::ApplyDisabled()
{
	AActor* A = GetOwner();
	if (!A) return;
	A->SetActorHiddenInGame(bDisabled);
	A->SetActorEnableCollision(!bDisabled);
	// Behaviour (wandering, door swing, sounds) stops with the reference.
	for (UActorComponent* C : A->GetComponents())
		if (C != this && !C->IsA<UPrimitiveComponent>() && C->PrimaryComponentTick.bCanEverTick) C->SetComponentTickEnabled(!bDisabled);
	A->SetActorTickEnabled(!bDisabled);
}

UAshReferenceSubsystem* UAshReferenceSubsystem::Get(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UAshReferenceSubsystem>() : nullptr;
}

void UAshReferenceSubsystem::Register(UAshReferenceComponent* C)
{
	ById.Add(C->BaseId, C);
	++Count;
}

void UAshReferenceSubsystem::Unregister(UAshReferenceComponent* C)
{
	if (ById.RemoveSingle(C->BaseId, C) > 0) --Count;
}

TArray<UAshReferenceComponent*> UAshReferenceSubsystem::Find(FName BaseId) const
{
	TArray<UAshReferenceComponent*> Out;
	for (auto It = ById.CreateConstKeyIterator(BaseId); It; ++It)
		if (UAshReferenceComponent* C = It.Value().Get()) Out.Add(C);
	return Out;
}

UAshReferenceState* UAshReferenceState::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
}

// Ash.Refs <id>, Ash.Enable <id>, Ash.Disable <id>: look up and switch references by base id (tests).
static void ForRefs(const TArray<FString>& Args, UWorld* World, TFunctionRef<void(UAshReferenceComponent*)> Fn)
{
	UAshReferenceSubsystem* R = UAshReferenceSubsystem::Get(World);
	if (!R || Args.Num() == 0) return;
	const TArray<UAshReferenceComponent*> Found = R->Find(FName(*FString::Join(Args, TEXT(" ")).ToLower()));  // ids may contain spaces
	UE_LOG(LogAshRef, Display, TEXT("%s: %d loaded (of %d references)"), *Args[0], Found.Num(), R->Num());
	int32 Objects = 0, Begun = 0, Registered = 0, ActorsBegun = 0;
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		if (It->GetWorld() == World) { ++Objects; Begun += It->HasBegunPlay(); Registered += It->IsRegistered(); ActorsBegun += It->GetOwner()->HasActorBegunPlay(); }
	UE_LOG(LogAshRef, Display, TEXT("  components in world: %d, begun play %d, registered %d, actors begun %d"), Objects, Begun, Registered, ActorsBegun);
	for (UAshReferenceComponent* C : Found) Fn(C);
}
static FAutoConsoleCommandWithWorldAndArgs GAshRefsCmd(TEXT("Ash.Refs"), TEXT("Ash.Refs <baseId>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		ForRefs(Args, World, [](UAshReferenceComponent* C)
		{
			UE_LOG(LogAshRef, Display, TEXT("  %s script=%s cell=%s disabled=%d at %s"), *C->Key(), *C->Script.ToString(), *C->Cell,
				C->IsDisabled() ? 1 : 0, *C->GetOwner()->GetActorLocation().ToCompactString());
		});
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshEnableCmd(TEXT("Ash.Enable"), TEXT("Ash.Enable <baseId>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{ ForRefs(Args, World, [](UAshReferenceComponent* C) { C->SetDisabled(false); }); }));
static FAutoConsoleCommandWithWorldAndArgs GAshDisableCmd(TEXT("Ash.Disable"), TEXT("Ash.Disable <baseId>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{ ForRefs(Args, World, [](UAshReferenceComponent* C) { C->SetDisabled(true); }); }));

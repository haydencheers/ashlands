#include "AshTurning.h"

#include "AshAssets.h"
#include "AshCells.h"
#include "AshInventory.h"
#include "AshReference.h"
#include "AshSky.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

UAshTurningComponent::UAshTurningComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 1.f;
}

void UAshTurningComponent::Dress(AActor* Actor, const std::string& Model, bool bNight, bool bPicked)
{
	UStaticMeshComponent* Mesh = Actor ? Actor->FindComponentByClass<UStaticMeshComponent>() : nullptr;
	if (!Mesh || (!bNight && !bPicked)) return;
	UAshTurningComponent* C = NewObject<UAshTurningComponent>(Actor, TEXT("Turning"));
	C->Model = Model;
	C->bWindow = bNight;
	Actor->AddInstanceComponent(C);
	C->RegisterComponent();
	C->TickComponent(0.f, LEVELTICK_All, nullptr);
}

int32 UAshTurningComponent::Wanted() const
{
	const UGameInstance* GI = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (!GI) return 0;
	if (bWindow)
	{
		const UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>();
		const float Hour = Clock ? Clock->GetHour() : 12.f;
		const bool bDay = Hour >= 6.f && Hour < 19.f;
		// Outdoors the lamps behind them are lit at night; from inside one sees the day through them.
		return FAshCellBuilder::IsUnderSky(GetWorld()) ? (bDay ? 0 : 1) : bDay ? 2 : 0;
	}
	UAshInventorySubsystem* Bag = GI->GetSubsystem<UAshInventorySubsystem>();
	const UAshReferenceComponent* R = GetOwner()->FindComponentByClass<UAshReferenceComponent>();
	// Only one somebody has been at: what the others hold is not rolled for a look.
	return Bag && R && Bag->InventoryIfBuilt(R->Key()) && !Bag->HoldsSomething(R) ? 1 : 0;
}

void UAshTurningComponent::TickComponent(float DeltaTime, ELevelTick Tick, FActorComponentTickFunction* Function)
{
	if (Function) Super::TickComponent(DeltaTime, Tick, Function);
	const int32 To = Wanted();
	if (To == Now) return;
	Now = To;
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	UStaticMeshComponent* Mesh = GetOwner()->FindComponentByClass<UStaticMeshComponent>();
	if (!Assets || !Mesh) return;
	const FAshRuntimeMesh& M = Assets->StaticMesh(To ? Model + (bWindow ? "?night" : "?picked") + std::to_string(To) : Model);
	// A still one may not change its mesh, and one that may move has its shadow drawn anew each frame: so only for the moment.
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetStaticMesh(M.Mesh);  // nothing is left of some plants
	Mesh->SetMobility(EComponentMobility::Static);
}

// A thing that is no person and no creature, but has the bones and the movements of one: the image of Azura at the end of the main quest. A script
// tells it what to do (PlayGroup), and how much of it is to be seen goes by the same time line.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ash/nif/NifFile.h"
#include "AshFigure.generated.h"

class AStaticMeshActor;
class UAshClip;
class UAshPoseComponent;
class UMaterialInstanceDynamic;

UCLASS()
class ASHRUNTIME_API UAshFigureComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshFigureComponent();
	static bool Is(const UObject* Context, const std::string& Model);  // a model of the creatures', with movements beside it
	// Puts the figure in the place of the still shape, which stays as what is bumped into. False when the model has no movements.
	static bool Dress(AStaticMeshActor* A, const std::string& Model);
	void PlayGroup(const FString& Group, int32 When);  // When 0: after what it does now; else at once
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	float Seen() const { return Shown; }        // 0 not there, 1 whole (tests)
	const FString& Doing() const { return Now; }

private:
	void Start(const FString& Group);
	void Show();
	UPROPERTY() TObjectPtr<UAshPoseComponent> Body;
	UPROPERTY() TObjectPtr<UAshClip> Whole;     // the group from its beginning to its end
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Skins;
	std::string Skeleton;
	ash::nif::KeyGroup<float> Fades;
	float Time = 0.f, LoopFrom = 0.f, LoopTo = 0.f, Shown = 1.f;
	FString Now, Next;
};

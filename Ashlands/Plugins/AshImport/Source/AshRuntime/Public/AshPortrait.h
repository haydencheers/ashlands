// The player's own figure for the inventory window (remaster presentation, I): their race, sex and what they wear and
// hold, standing far above the world where only its own camera sees it.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AshPortrait.generated.h"

class UAshPoseComponent;
class USceneCaptureComponent2D;
class UStaticMeshComponent;
class UTextureRenderTarget2D;

UCLASS()
class ASHRUNTIME_API AAshPortrait : public AActor
{
	GENERATED_BODY()
public:
	AAshPortrait();
	// Null where nothing can be drawn (tests without graphics) or the player has no race yet.
	static AAshPortrait* Make(UWorld* World, UTextureRenderTarget2D* Into);
	virtual void Tick(float DeltaTime) override;
	// 90: straight at us.
	void Turn(float Degrees) { Yaw += Degrees; }
	static constexpr int32 Width = 640;
	static constexpr int32 Height = 1080;

private:
	void Dress();
	UPROPERTY() TObjectPtr<USceneCaptureComponent2D> Camera;
	UPROPERTY() TObjectPtr<UAshPoseComponent> Body;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Held;
	UPROPERTY() TObjectPtr<UObject> Idle;
	FString Look, HeldModel;
	float Yaw = 70.f, Time = 0.f;
};

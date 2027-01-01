// Weather one can feel (docs/tasks.md E-10): rain, ash and snow that the graphics card moves, splashes where drops land, dust and
// mist in the air, wet or covered ground, lightning. AAshSky says what the weather is; this shows it.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"

#include "AshStorm.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UTexture2D;

// The weather as it is at this moment, already blended.
struct FAshAir
{
	float Rain = 0.f, Ash = 0.f, Blight = 0.f, Snow = 0.f, Storm = 0.f;  // 0 to 1; Storm: how much of the snow is a blizzard
	float Mist = 0.f;      // over the water of a swamp
	float Light = 1.f;     // of the sky, 0 at night
	bool bAtOnce = false;  // the weather was put there, it did not come: the ground is already wet
};

// Squares for the graphics card to scatter, each corner with four random numbers (AshStorm.cpp; also water thrown up, AshRipples.cpp).
// UAshAssetSubsystem::Squares makes and keeps them.

UCLASS()
class UAshStormComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	void Show(const FAshAir& Air, float DeltaTime);
	// Makes what the first rain needs while the loading screen is up: later it stopped the game for a third of a second.
	static void MakeReady(const UWorld* World);
	// A stroke of lightning somewhere about; returns how far, in metres.
	float Strike(float Hold = 0.f);  // Hold: seconds it stands, for a picture
	FVector BoltFrom() const { return BoltAt; }  // relative to the eye
	// Which way the storm blows, and how hard (0 to 1): walkers feel it.
	static FVector2D Wind(const UWorld* World, const FVector& At, float& OutForce);

	float Wet = 0.f, White = 0.f, Dusty = 0.f;   // of the ground (tests)
	float Full = 0.f;                            // how far the puddles have grown, 0 to 1: slower than the ground gets wet
	bool IsUnderRoof(const FVector& At) const;   // something is above it, as far as the height map knows
	// How deep a puddle of rain is here: 0 none, 1 as deep as they get. Reckoned as the graphics card does (AshMaterials.cpp, BuildCover), so that
	// one hears where one sees. Level: how upright the ground is (the Z of its normal).
	float PuddleAt(const FVector& At, float Level) const;
	static const UAshStormComponent* Of(const UWorld* World);
	int32 Unknown() const;                       // places of the map not looked at yet (tests)

private:
	static constexpr int32 kSide = 128;
	static constexpr float kCell = 75.f;
	struct FLayer { TObjectPtr<UStaticMeshComponent> Mesh; TObjectPtr<UMaterialInstanceDynamic> Look; FVector Slid = FVector::ZeroVector; };
	bool Build();
	void LookDown(const FVector& Eye);
	UStaticMeshComponent* Quads(int32 Layer, const TCHAR* Name);
	void Fall(int32 Layer, const FVector& Eye, const FVector& Speed, const FVector& Box, float Amount, float DeltaTime);

	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Meshes;          // near rain, far rain, splashes, ash, snow, bolt
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Looks;
	TArray<FVector> Slid;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Clouds;          // dust, mist
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> CloudLooks;
	UPROPERTY() TArray<TObjectPtr<UDecalComponent>> Layers;               // colour, shine
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> LayerLooks;
	UPROPERTY() TObjectPtr<UTexture2D> Map;
	UPROPERTY() TObjectPtr<UTexture2D> Hollows;  // where water would gather, smooth: above 0 low and level, below 0 steep or high
	void FindHollows(float DeltaTime);
	TFuture<TArray<float>> Finding;
	TArray<float> HollowsNow;  // what the picture of them holds
	float HollowsIn = 0.f;
	bool bHollowsOld = false;
	TArray<float> Shelter;  // the same without what is too narrow to keep the rain off
	float DryIn = 0.f;
	bool bCame = false;     // one has been here a moment
	float Spread() const;   // what is added to the height of the water everywhere
	TArray<float> Heights;
	TArray<FIntPoint> Known;
	TArray<FIntPoint> Order;  // from the middle outwards
	FIntPoint Middle = FIntPoint(MAX_int32, 0);
	int32 Cursor = 0, Again = 0;
	FVector Blown = FVector::ZeroVector, Crept = FVector::ZeroVector;
	FVector BoltAt = FVector::ZeroVector;
	float BoltFor = 0.f;
	bool bFailed = false;
};

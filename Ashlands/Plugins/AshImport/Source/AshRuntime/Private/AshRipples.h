// Rings on the water: about who wades and swims, where something falls in, and under the rain. The material draws them
// (M_AshWater); this says where they are and how old.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "AshRipples.generated.h"

UCLASS()
class UAshRippleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshRippleSubsystem, STATGROUP_Tickables); }
	virtual void Tick(float DeltaTime) override;

	static constexpr int32 kRings = 12;  // the material has room for as many
	// A ring from here. Strength 1: a stroke; 2: a body falling in.
	void Add(const FVector2D& At, float Strength);
	int32 Made = 0;  // so far (tests)
	float Cut = 0.f;  // the highest ring that had to go at once for another (tests)
	// Water thrown up here. Power: how fast the highest drops go up, cm a second.
	void Splash(const FVector& At, float Power);
	int32 Splashes = 0;    // so far (tests)
	float LastPower = 0.f;

private:
	struct FBurst { TWeakObjectPtr<class UStaticMeshComponent> Mesh; TWeakObjectPtr<class UMaterialInstanceDynamic> Look; float Age = 100.f, Power = 0.f; };
	static constexpr int32 kBursts = 6;
	FBurst Bursts[kBursts];
	void ShowSplashes(float DeltaTime);
	struct FRing { FVector2D At = FVector2D::ZeroVector; float Age = 100.f, Strength = 0.f, Left = 1.f; bool bGoing = false; float Height() const; };  // Left: what is left of one that makes room
	struct FWader { FVector2D At = FVector2D::ZeroVector; float Gone = 0.f, Still = 0.f, Feet = 0.f, Sprayed = 0.f; bool bIn = false; double Seen = 0.0, Rung = 0.0; };
	void Wade(const AActor* Who, float Feet, float Head, float Level, float DeltaTime, bool bAlways = false);
	FRing Rings[kRings];
	TMap<TWeakObjectPtr<const AActor>, FWader> Waders;
	bool bShown = false;
	float Rain = 0.f;
};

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

private:
	struct FRing { FVector2D At = FVector2D::ZeroVector; float Age = 100.f, Strength = 0.f; };
	struct FWader { FVector2D At = FVector2D::ZeroVector; float Gone = 0.f, Still = 0.f; bool bIn = false; double Seen = 0.0; };
	void Wade(const AActor* Who, float Feet, float Head, float Level, float DeltaTime);
	FRing Rings[kRings];
	TMap<TWeakObjectPtr<const AActor>, FWader> Waders;
	bool bShown = false;
	float Rain = 0.f;
};

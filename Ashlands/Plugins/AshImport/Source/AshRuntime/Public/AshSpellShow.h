// How magic looks. The models and pictures the magic effects name in the data (MGEF: cast, bolt, hit and area looks, and a particle
// picture) are read at run time and played as shows (ash/nif/Show.h): one mesh each, whose motes the graphics card moves from the time alone.
// Besides: light that wanders over enchanted things and over people under a spell, and people seen through by degrees.
// Everything here is only to be looked at: no rule asks it anything. What it costs: Ash.MagicLook.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "UObject/StrongObjectPtr.h"

#include <vector>

#include "ash/magic/Magic.h"

#include "AshSpellShow.generated.h"

class UAshCombatComponent;
class UAshReferenceComponent;
class UMaterialInstanceDynamic;
class UMeshComponent;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
struct FAshShowModel;

struct FAshShowAsk
{
	FString Look;                          // the id of the thing that shows it (VFX_...)
	FString Picture;                       // for its particles; empty: their own
	FVector At = FVector::ZeroVector;      // in the world, or from On
	FQuat Turn = FQuat::Identity;
	USceneComponent* On = nullptr;         // goes along with this
	FName Bone;
	bool bLoop = false;                    // until Stop; else once through
	float Reach = 0.f;                     // cm: made so large; 0: as the model is
	FVector Drift = FVector::ZeroVector;   // how fast it flies, so that its motes stay behind
	FLinearColor Colour = FLinearColor::White;  // of its light
	float Light = 0.f;                     // how strong; 0: none
	float Strength = 1.f;
};

UCLASS()
class ASHRUNTIME_API UAshSpellShowSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UAshSpellShowSubsystem* Get(const UObject* WorldContext);
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshSpellShowSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	// 0 when it cannot be shown, or is too far to be worth it.
	int32 Play(const FAshShowAsk& Ask);
	// No more motes are born; those in the air live on.
	void Stop(int32 Show);

	// Somebody casts these: the look of casting about them and a glow in their hands for so many seconds.
	void Casting(AActor* Who, const std::vector<ash::esm::MagicEffect>& Effects, float HandSeconds);
	// Effects of this range have come upon somebody.
	void Landed(AActor* Who, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range);
	// A spell bursts here, over this many cm (0: a spark on a wall).
	void Bursts(const FVector& At, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, float Radius);
	// Hung on a bolt; ends when the bolt does.
	void Fly(AActor* Bolt, const std::vector<ash::esm::MagicEffect>& Effects, const FVector& Velocity);
	void Land(AActor* Bolt);
	// One of the game's other looks by its id, once: VFX_Summon_Start, VFX_Reflect.
	void Once(const TCHAR* Look, const FVector& At, USceneComponent* On = nullptr);
	// A thing placed in the world: an enchanted one shimmers.
	static void Lying(AActor* Thing, const ash::esm::BaseObject& Base);

	// How much brighter (stops, below 0 darker) the player sees by what is on them, and what the place itself asks of the eye.
	float Sight() const;
	static float PlaceExposure(const UWorld* World);

	// For tests: "shows <text>", "lights", "glows <who or thing>", "seen <who>", "sight". False: no such question.
	bool Ask(const FString& What, const FString& Rest, AActor* Who, double& Out) const;
	void Report();

	static constexpr int32 kMostShows = 48;
	static constexpr int32 kMostLights = 8;
	static constexpr int32 kMostLasting = 8;

private:
	struct FShow
	{
		int32 Id = 0;
		const FAshShowModel* Model = nullptr;
		TWeakObjectPtr<USceneComponent> Root;
		TArray<TWeakObjectPtr<UStaticMeshComponent>> Shells;
		TWeakObjectPtr<USceneComponent> On;
		bool bOn = false, bLoop = false, bEnds = false;
		double Start = 0.0, Over = 0.0;  // world seconds
		FLinearColor Colour;
		float Light = 0.f, Strength = 1.f;
		FString Name;
	};
	struct FVeiled
	{
		TWeakObjectPtr<UMeshComponent> Mesh;
		TWeakObjectPtr<UObject> Shape;
		TArray<TStrongObjectPtr<UMaterialInterface>> Was;
		float Share = 1.f;
		bool bShadow = true, bSeen = true;
	};
	struct FPerson
	{
		TWeakObjectPtr<AActor> Who;
		int32 Lasting = 0, Effect = -1;   // the show that goes on about them, and of which effect
		TMap<TWeakObjectPtr<UMeshComponent>, TWeakObjectPtr<UObject>> Worn;  // the bodies whose enchanted pieces have been looked for
		bool bSeen = true;
	};
	struct FHands { TWeakObjectPtr<AActor> Who; double Until = 0.0; FString Picture; FLinearColor Colour; int32 Show[2] = {0, 0}; };

	const ash::esm::WorldDatabase* Db() const;
	const ash::esm::MagicEffectData* Info(int32 Effect) const;
	const FAshShowModel* ModelOf(const FString& Look, const FString& Picture);
	AActor* Stage();
	void Finish(int32 Index);
	void Hands(double Now);
	void People(double Now);
	void Dress(FPerson& P, float Share, bool bPlayer);
	void Veil(AActor* Who, float Share);
	void Unveil(FVeiled& V);
	void WornGlow(FPerson& P, UMeshComponent* Body, const UAshReferenceComponent* Ref);
	UMaterialInterface* Glow(int32 Effect, float Strength);
	UMaterialInterface* Thin(UMaterialInterface* Of);
	void Light(double Now);
	FLinearColor ColourOf(const ash::esm::MagicEffectData& Info) const;
	std::vector<const ash::esm::MagicEffectData*> Kinds(const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, int32 Most) const;
	static float HeldBack(const AActor* Who);  // how strongly something about the player is drawn: less when seen from within
	const TArray<class UTexture2D*>& PicturesOf(const std::string& Model);

	TWeakObjectPtr<AActor> Holder;
	TArray<TWeakObjectPtr<UPointLightComponent>> Lamps;
	TArray<FShow> Shows;
	TArray<FVeiled> Veils;
	TArray<FPerson> Persons;
	TArray<FHands> Casters;
	TMap<TWeakObjectPtr<AActor>, TArray<int32>> Flying;
	TMap<FString, TSharedPtr<FAshShowModel>> Models;
	TMap<FString, TArray<class UTexture2D*>> Pictures;                     // of a worn piece's model
	UPROPERTY() TArray<TObjectPtr<UObject>> Kept;                          // meshes and materials of Models, and the pictures above
	UPROPERTY() TMap<int32, TObjectPtr<UMaterialInstanceDynamic>> Glows;   // by effect and strength
	UPROPERTY() TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInstanceDynamic>> Thins;
	int32 NextId = 1;
	float LookIn = 0.f;
	double Spent = 0.0, Built = 0.0;
	int32 Frames = 0, MostAtOnce = 0, Refused = 0;
};

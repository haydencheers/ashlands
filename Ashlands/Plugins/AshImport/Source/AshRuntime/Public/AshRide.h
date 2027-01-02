// Somebody on the back of a beast (docs/plan-mounts.md). The first step: how it looks. Who rides is kept on a bone of the beast's back, and sits as
// FAshSeat says; the beast's own movement moves them.
#pragma once

#include "CoreMinimal.h"
#include "AshPoseLayers.h"
#include "AshSaddle.h"
#include "Components/ActorComponent.h"
#include "AshRide.generated.h"

class UAshPoseComponent;
class UAshReferenceComponent;
namespace ash::esm { class WorldDatabase; struct BaseObject; }
namespace ash::dialogue { class DialogueDatabase; }

namespace AshRide
{
	bool IsMine(const UAshReferenceComponent* R);  // a mount of the player's
	void SetMine(const UAshReferenceComponent* R);
	bool GetOn(UAshReferenceComponent* R);         // by the key that uses things
	bool GetOff(const UObject* Context);           // false: they do not ride
	bool Riding(const UObject* Context);
	bool Ridden(const AActor* Beast);              // by anybody
	// Getting one: bought of a herder, or a wild one that is kept still and saddled.
	extern ASHRUNTIME_API const TCHAR* const kSaddle;  // the id of the thing
	void AddThings(ash::esm::WorldDatabase& Db);
	bool Sells(const ash::esm::BaseObject* Who);
	extern ASHRUNTIME_API const TCHAR* const kTopic;   // what one asks about
	void AddTalk(ash::dialogue::DialogueDatabase& To);
	struct FSpot { FString Name; FVector At; FString Key; };  // At: in the data's units, north up
	TArray<FSpot> Spots(const UObject* Context);               // where each of them is that is not ridden; the first comes when called
	int32 Answers();           // how often one has answered a call so far (tests)
	FString HowToCall();   // with the keys as they are set, for who holds a controller or not
	void Give(const UObject* Context, const FString& Beast);
	bool CanSaddle(const UAshReferenceComponent* R, bool* bStill = nullptr);  // of a kind that can be ridden, nobody's, and one has a saddle
	bool Saddle(UAshReferenceComponent* R);
	bool Call(const UObject* Context);             // the one ridden last comes running
	// The use button held at one's mount, or while riding: its bags. Press: true if that is for us; Release: true if it was ours (a tap rides or gets off).
	bool Press(const UObject* Context, float Reach);
	bool Release(const UObject* Context);
	float Room(const UAshReferenceComponent* R);   // how much it carries
	float Carries(const UAshReferenceComponent* R);
	void OpenBags(const UObject* Context, UAshReferenceComponent* R);
	// For a save: the keys of the mounts, the one that comes when called first.
	TArray<FString> Keep(const UObject* Context);
	void Begin(const TArray<FString>& Kept);
	void Tick(AActor* Beast, float DeltaTime);     // of every mount (AshSaddle.cpp)
}

UCLASS()
class ASHRUNTIME_API UAshRideComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshRideComponent();
	// Puts the one this belongs to on that beast.
	void Mount(AActor* Beast);
	// The player. They stay the one who moves, with the hills, the cells and the eye that go with them; the beast is carried along under them.
	bool GetOn(AActor* Beast);
	void GetOff();
	bool Riding() const { return bRiding; }
	// Each frame instead of walking. OwnRun: how fast they would run themselves.
	void Steer(float DeltaTime, const FVector2D& In, bool bRun, float OwnRun);
	float Heading() const { return Yaw; }
	float Goes() const { return Speed; }
	FAshSeat Seat;
	TWeakObjectPtr<AActor> On;
	static FAshSeat SeatOf(const FString& Beast);  // by the id of its record
	// Up and the legs by the beast's own shape, so that nothing of the rider is in it: how high its back is there, and how wide it is beside the knees and feet.
	static void Fit(const UAshPoseComponent* Beast, FAshSeat& Seat, TArray<FAshHideSpot>* Under = nullptr, FAshHide* Kept = nullptr);
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void Carry(float DeltaTime);
	friend TArray<FString> AshRide::Keep(const UObject*);
	friend void AshRide::Tick(AActor*, float);
	void TakeMeasure();
	FAshHide Hide;
	TArray<FAshHideSpot> Under;  // the spots of the hide that carry them
	FVector HipsAt = FVector::ZeroVector;  // as the beast stands in its file
	void Keep(AActor* Beast) const;  // where it stands now is where it is found again
	bool bRiding = false, bWasBehind = false;
	float Yaw = 0.f, Speed = 0.f, Foot = 0.f, Pitch = 0.f, CellIn = 0.f, Said = 0.f;
	float WasRadius = 34.f, WasHalf = 90.f;
	TWeakObjectPtr<UAshPoseComponent> Back, Rider;
	FVector Where = FVector::ZeroVector;  // of the seat in the beast, smoothed
	FQuat Leans = FQuat::Identity;
};

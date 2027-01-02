// Combat for NPCs and creatures (PLAN.md M5; docs/importer.md §10.12). The importer puts one on every placed actor
// with its combat clips; the numbers come from ash::combat (spec/rules.md) on first use.
//
// While the actor is at peace the wander component drives it. Once it fights, this component takes over: it chases the
// target in a straight line (no pathfinding yet), attacks when in reach, staggers when hit hard, and dies at 0 health.
// A dead actor lies in its last death pose and opens as a container (its inventory) when activated.
#pragma once

#include "CoreMinimal.h"
#include "AshBow.h"
#include "AshNav.h"
#include "Components/ActorComponent.h"

#include "AshCombatComponent.generated.h"

class USkinnedMeshComponent;
class UStaticMeshComponent;
class UAshReferenceComponent;
namespace ash::combat { struct Stats; }

UCLASS(ClassGroup = Ash, meta = (BlueprintSpawnableComponent))
class ASHRUNTIME_API UAshCombatComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UAshCombatComponent();

	// Clips, set by the importer (empty where the skeleton has none).
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> Run;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float RunSpeed = 0.f;  // cm/s at scale 1 (root motion of the clip)
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> Hit;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> Death;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> Knockdown;
	UPROPERTY() TObjectPtr<UObject> KnockOut;  // lying there without their wits
	// Every hit and death clip the skeleton has; one is taken at random.
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<TObjectPtr<UObject>> Hits;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<TObjectPtr<UObject>> Deaths;
	// Bow, crossbow, thrown: the clip for each, and when in it the missile leaves.
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<TObjectPtr<UObject>> ShootClips;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<float> ShootTimes;
	// Attacks: creatures Attack1..3; NPCs one-handed Chop, Slash, Thrust. HitTimes: seconds into the clip where the
	// blow lands ("Hit" text key), -1 unknown (then 45% of the clip, I).
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<TObjectPtr<UObject>> Attacks;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<float> AttackHitTimes;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<TObjectPtr<UObject>> HandToHand;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<float> HandToHandHitTimes;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<TObjectPtr<UObject>> TwoHand;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TArray<float> TwoHandHitTimes;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> CastClip;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> IdleOneHand;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> IdleHandToHand;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") TObjectPtr<UObject> IdleTwoHand;
	// People by what they hold: bare hands, one hand, two hands close, two hands wide.
	UPROPERTY() TArray<TObjectPtr<UObject>> ArmedRuns;
	UPROPERTY() TArray<TObjectPtr<UObject>> ArmedIdles;
	int32 Grip();
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") bool bCreature = false;
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float ForwardYawOffset = 90.f;  // as the wander component
	// Creatures that fly, or swim and cannot walk, move freely instead of following the ground.
	bool bFlies = false, bSwims = false;
	UPROPERTY() TObjectPtr<UObject> Peaceful;  // the idle of one without a wander component
	float WaterLevel = 0.f;
	// The point of its body nearest to here: of a beast that is measured, along it up to its nose; else where its capsule is.
	FVector Nearest(const FVector& From) const;
	float Lunge = 0.f, Beak = 0.f;  // of a beast: how far its hide comes as it strikes, and as it stands
	float Snout = 0.f, Girth = 0.f;  // of a beast: how far it reaches ahead of its origin, and half its width. Nought: as slim as a person
	float BodyMid = 0.f, BodyTop = 0.f;  // above the actor's origin, at its scale
	// Those of the land in the water (B-046): people and some creatures swim where it is deep, the others stay out of it.
	bool bHasWater = false, bCanSwim = false;
	bool bAfloat = false;       // swimming just now
	float Air = 20.f;           // s of breath left
	bool GaspsForAir() const { return Air < 19.f; }
	UPROPERTY() TObjectPtr<UObject> SwimMove;
	UPROPERTY() TObjectPtr<UObject> SwimIdle;
	bool Deep(float GroundZ) const { return bHasWater && GroundZ < WaterLevel - BodyTop * 0.72f; }
	// A stroke towards the goal, at the surface, or down to who is under it while there is breath. Ends where one can stand.
	bool Swim(const FVector& Goal, float Speed, float DeltaTime);
	// Of a fish or a flyer at peace (AshDrift.h).
	bool Drift(const FVector& Goal, float Speed, float DeltaTime);
	void Show(UObject* Clip) { Play(Clip, true); }

	// Tuning (remaster rules, I).
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float SightRange = 1500.f;     // cm: hostile creatures notice the player
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float GiveUpRange = 4000.f;    // cm: the chase ends beyond this
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float ReachBase = 170.f;       // cm at weapon reach 1 (creatures: 1)
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float AttackPause = 0.6f;      // s between attacks, plus up to as much again
	UPROPERTY(EditAnywhere, Category = "Ash|Combat") float StaggerDamage = 0.2f;    // a hit of this share of max health staggers

	// The record's numbers in play; built on first use.
	ash::combat::Stats& GetStats();
	float Health();
	float MaxHealth();
	bool IsDead() const { return bDead; }
	bool IsFighting() const { return State != EState::Peace && !bDead; }
	AActor* GetTarget() const { return Target.Get(); }
	AActor* FoughtLast() const { return Fought.Get(); }  // of someone dead
	int32 FriendHits = 0;  // blows from the player while not yet fighting them

	// A blow from Attacker (the player, or another actor) of Damage health and FatigueDamage fatigue, already reduced
	// by armour. Starts a fight back (or flight). Returns true if it killed.
	bool TakeHit(AActor* Attacker, float Damage, float FatigueDamage, bool bKnockdown);
	// Scripts: StartCombat / StopCombat; also used when the player commits a crime against a guard's watch.
	// bOrdered: a script told them to; they neither lose track nor give up.
	void StartCombat(AActor* Who, bool bOrdered = false);
	void StopCombat();
	bool LetItBe() const;  // gave up a moment ago, as there was no way to the foe
	// Whether they began this fight themselves, and were not struck, called or told to.
	bool IsAggressor() const { return bAggressor; }
	bool IsToldTo() const { return bToldTo; }
	void Defends() { bAggressor = false; }
	bool IsSearching() const { return SearchFor > 0.f; }
	bool IsFleeing() const { return State == EState::Flee; }
	bool CanSee(const AActor* Who) const;
	// Creatures whose record says that they bear weapons and shields.
	bool bArms = false;
	bool UsesWeapons() const { return !bCreature || bArms; }
	// Backwards, left and right, by what is held (four grips of three).
	UPROPERTY() TArray<TObjectPtr<UObject>> Sidles;
	UPROPERTY() TObjectPtr<class UAshClip> TorchClip;
	// Drawing and putting away, by the four grips; jumping: at peace, then by the grips.
	UPROPERTY() TArray<TObjectPtr<UObject>> Draws;
	UPROPERTY() TArray<TObjectPtr<UObject>> Sheathes;
	UPROPERTY() TArray<TObjectPtr<UObject>> Jumps;
	// AshLeap.cpp. Ground: the height of the floor they stand on. TryLeap begins one, Leap goes on with it (false: none).
	bool LedgeAhead(const FVector& Dir, float Ground) const;
	bool TryLeap(const FVector& Dir, float Ground, const FVector& Goal);  // up only to who stands higher, down only to who stands lower
	bool Leap(float DeltaTime);
	int32 Leaps = 0, Drawn = 0, PutAway = 0;  // (tests)
	const UObject* Moving() const { return Playing; }
	// The player is the one attacking them (call before they react).
	void MarkStruckByPlayer() { if (!IsFighting()) bStruckFirst = true; }
	bool AttackedPlayerFirst() const { return bBegan; }
	bool StruckByPlayerFirst() const { return bStruckFirst && !bBegan; }
	int32 FriendlyHits() const;  // 0 once they fight the player: then it was no mistake, and they no longer ask for care
	bool bStruckFirst = false, bBegan = false;
	bool bWasHit = false;       // GetAttacked, for good
	bool IsStaggered() const { return State == EState::Stagger; }
	bool LiesDown() const { return State == EState::Stagger && Knockdown && Playing == Knockdown; }
	bool IsRunning() { return State == EState::Chase && Playing && Playing == MoveClip(); }
	void Stun();                 // out of step for as long as a hard blow has them
	void Slow(float Seconds);    // at half the pace
	bool IsOut() const { return bOut; }  // unconscious: down until a tenth of their fatigue is back
	bool bKnockedOut = false;   // OnKnockout: not yet seen by a script
	// A badly hurt NPC drinks a healing potion it carries, once a fight.
	void DrinkWhenHurt();
	double NextDrink = 0.0;
	bool bRestoring = false;  // putting saved stat changes back
	// Magic: lose or regain the nerve to fight.
	void Demoralize(AActor* From);
	void Rally();
	void CalmDown();              // fear or courage given by magic is over
	void Rearm();                 // what they carry has changed: choose anew
	void SetLaden(bool b) { if (bLaden != b) { bLaden = b; SetPace(); } }  // carries more than they can run with (Burden)
	bool IsLaden() const { return bLaden; }
	void WearWeapon(float Amount);  // the weapon in their hand; broken, they take another
	void Kill(AActor* By = nullptr);
	// Scripts: Resurrect (and tests).
	void Resurrect();
	// Script access by name: health, magicka, fatigue (current), and the attributes and skills by name (GetHealth,
	// ModHealth, SetHealth, GetStrength ...). False when the name is not a stat.
	bool GetStatValue(const FString& Name, float& Out);
	bool SetStatValue(const FString& Name, float Value);

	// The weapon the actor fights with (the best one in its inventory), lower-case id; empty: hand-to-hand / creature.
	const FString& WeaponId();
	// A bow, crossbow or thrown weapon it carries, with something to shoot; empty otherwise.
	bool RangedChoice(FString& Launcher, FString& Ammo);

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Every live combat component in the world (the player's attack search, hostile scans).
	static TArray<UAshCombatComponent*> All(const UWorld* World);

private:
	bool bOut = false;
	bool bLaden = false;
	enum class EState : uint8 { Peace, Draw, Chase, Windup, Recover, Stagger, Flee, Dead };
	void BuildStats();
	bool RespawnDue() const;
	void ForgetDeath(class UAshReferenceState& RS);
	FString FellFlag(int32 How) const;
	void TryReturn();
	FTransform Placed;  // where the cell put them, for those who come back
	void Play(UObject* Anim, bool bLoop);
	void Die();
	TOptional<float> GroundBelow(const FVector& At) const;
	mutable float GroundUpright = 1.f;  // how level the last ground found was (1: flat)
	void Face(const FVector& Where, float DeltaTime, float Rate = 360.f);
	void BeginAttack();
	void LandAttack();
	float Reach() const;
	void SetWanderActive(bool bActive);
	void ShowWeapon();
public:
	void DropLostWeapon();  // it has been taken from them
private:

	USkinnedMeshComponent* Mesh = nullptr;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> WeaponMesh;
	UAshReferenceComponent* Ref = nullptr;
	TSharedPtr<ash::combat::Stats> Stats;
	FString Weapon;
	bool bWeaponChosen = false;
	EState State = EState::Peace;
	TWeakObjectPtr<AActor> Target, Fought;
	float Timer = 0.f;
	float HitAt = 0.f;
	int32 AttackIndex = 0;
	bool bShooting = false;
	bool TryCast(float Distance);
	void Retreat(float DeltaTime, const AActor* From);
	bool Meets(const FVector& Dir, float Far, struct FHitResult& Hit) const;  // what the whole body would run into that way
	void MeasureBody();
	FVector OffWalls(const FVector& Next, const FVector& Dir, float Ground) const;
	// One step towards the target; false if held where it is.
	bool Approach(const AActor* T, float DeltaTime, const FVector* Spot = nullptr);
	void Search(const AActor* T, float DeltaTime);     // where they last saw the one they fight
	float EvadeFor = 0.f;
	void Listen(float DeltaTime);
	void EndListening();
	float ListenFor = 0.f;
	double SlowUntil = 0.0;
	FVector ListenAt = FVector::ZeroVector;
	bool Sidle(const FVector& Way, float DeltaTime);   // a step aside or back, still facing them; false where there is no room
	void ChooseFooting();                              // between two blows
	bool KeepsDistance(float Distance);                // an archer or a caster with something to send
	bool bToldTo = false, bAggressor = false;
	int32 Forgiven = 0;  // blows of the player's that a companion has let pass in this fight
	double KnownTime = 0.0, CalmUntil = 0.0, StoodSince = 0.0, NextBack = 0.0, VainSince = 0.0;
	float VainNear = 0.f;  // how near they have come since then
	FVector VainAt = FVector::ZeroVector;
	FVector KnownAt = FVector::ZeroVector, SearchAt = FVector::ZeroVector, StoodAt = FVector::ZeroVector;
	FVector LeapFrom = FVector::ZeroVector, LeapTo = FVector::ZeroVector;
	float LeapAt = 0.f, LeapFor = 0.f, SheatheFor = 0.f;
	double NextLeap = 0.0;
	void EndSheathe();
	float LookTick = 0.f, SearchFor = -1.f, LookRound = 0.f, SidleFor = 0.f;
	bool bHitStanding = false;                         // struck while they could not get at anyone
	FVector SidleWay = FVector::ZeroVector;            // forward, right: of the one who sidles
	bool MoveFree(const FVector& Goal, float Speed, float DeltaTime);
	UObject* MoveClip();
	UObject* IdleClip();
	FVector Heading = FVector::ZeroVector;  // of a flyer or swimmer
	FVector Course = FVector::ZeroVector;   // of a walker: turns, but not from one frame to the next
	FVector FleeWay = FVector::ZeroVector;  // the way out, kept for a while
	float FleeKeep = 0.f;
	bool bSliding = false;       // along a wall
	double TurnedAt = 0.0, HaltUntil = 0.0, WentSince = 0.0;
	float HaltFor = 0.35f;
	bool ApproachNow(const AActor* T, float DeltaTime, const FVector* Spot);
	void SetPace();
	void Breathe(float DeltaTime);
	void Legs(bool bGoes);   // run or stand; not one frame of each
	bool bRan = false;
	double RanSince = 0.0;
	bool bHadAir = false;   // the head was above water once: who was put under it by the data does not drown
	float DrownIn = 1.f;
	float Turning = 0.f;      // degrees a second just now
	float Going = 0.f;        // share of the full pace just now
	double WentAt = 0.0;
	float Pace = 0.f, PaceRate = 1.f;  // cm/s when fighting, and how fast the run clip plays to match
	FString Casting;        // the spell being cast (id)
	float CastIn = 1.f;     // s until another spell may be tried
	float LurkFor = -1.f;  // how long they have kept away, hurt; below 0: they do not
	void Lurk(float DeltaTime, const AActor* From);
	bool Returns(const AActor* From) const;
	float FledFor = 0.f;
	FString Launcher, Missile;
	FString InHand;     // what WeaponMesh is
	FAshNocked Nocked;
	void Nock();
public:
	const FAshNocked& GetArrow() const { return Nocked; }  // (tests)
	const FString& GetInHand() const { return InHand; }
	bool Hear(const FVector& At);  // a sound from there: whoever means harm and is at peace comes to look; whether they do
	static int32 NewEars();        // how many have begun to listen since this was last asked
	bool IsListening() const { return ListenFor > 0.f; }
	void Evade();  // the player winds up against them: a quick step back or aside, now and then
	int32 Evaded = 0;  // (tests)
private:
	bool bLanded = false;
	float FootOffset = 0.f;
	bool bFootMeasured = false;
	bool bDead = false;
	UObject* Playing = nullptr;
	float ScanTimer = 0.f;
	FAshPath Path;
};

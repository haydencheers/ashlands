// The player's side of combat and crime (PLAN.md M5; docs/importer.md §10.12). The rules are ash::combat (spec/rules.md).
//
// - The player's health, magicka and fatigue, from the character (ash::character) and kept as play goes on.
// - The weapon: F readies or sheathes the equipped weapon (or fists); the left mouse button winds up while held and
//   swings on release (a longer hold hits harder). The direction of movement picks the attack, as in the original:
//   forward thrust, sideways slash, otherwise chop. The blow lands on the actor in front within the weapon's reach.
// - Hits between anyone: armour, damage, the target's reaction; the HUD (health, magicka, fatigue; the enemy's health).
// - Death: the player's ("You have died") and actors' (OnDeath, GetDeadCount, the crime of murder).
// - Crime: assault, murder, theft and trespass add a bounty when witnessed; guards who see a wanted player come to
//   arrest them, and the guards' own dialogue does the rest (PayFine, GoToJail, resisting).
#pragma once

#include "CoreMinimal.h"
#include <string>
#include <vector>
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include "AshCombat.generated.h"

class UAshCombatComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UStaticMeshComponent;
class SAshHud;
namespace ash::combat { struct Stats; }
namespace ash::esm { struct BaseObject; }

// An arrow, bolt or thrown weapon in the air.
USTRUCT()
struct FAshShot
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<AActor> Actor;
	TWeakObjectPtr<AActor> Shooter;
	FVector Velocity = FVector::ZeroVector;
	float Damage = 0.f, FatigueDamage = 0.f, Age = 0.f;
	FString Launcher, Ammo;  // item ids
};

namespace ash::esm { class WorldDatabase; struct BaseObject; }
// ash::combat::spellsOf, worked out once for each record.
const std::vector<std::string>& AshSpellsOf(const ash::esm::WorldDatabase& Db, const ash::esm::BaseObject& Who);

UCLASS()
class ASHRUNTIME_API UAshCombatSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	static UAshCombatSubsystem* Get(const UObject* WorldContext);
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshCombatSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	// The item mesh imported for a model path (-Items; Meshes/...), or null.
	static UStaticMesh* ItemMesh(const UObject* Context, const FString& ModelPath);

	// ---- The player ----
	ash::combat::Stats& PlayerStats();
	// The character changed (menus, level): new maxima, keeping the current share of each.
	void OnCharacterChanged();
	void ShowDeath();  // the box after it: again from the checkpoint, or another save
	bool IsPlayerDead() const { return bPlayerDead; }
	bool IsWeaponReady() const { return bWeaponReady; }
	void ToggleWeapon();               // F
	void ShowTool(const ash::esm::BaseObject* Tool) { ToolInHand = Tool; ToolTime = Tool ? 0.f : -1.f; }  // a pick or probe at work, seen for a moment
	const ash::esm::BaseObject* ToolInHand = nullptr;
	float ToolTime = -1.f;
	void AttackPressed();              // left mouse down
	void AttackReleased();             // left mouse up
	void SetBlocking(bool bOn);        // right mouse
	bool IsBlocking() const { return bBlocking; }
	// Knocked down, or out: no moving, fighting, casting or jumping until they are up again (spec/rules.md 2).
	bool IsDown() const { return bDown; }
	bool IsKnockedOut() const { return bDown && bOut; }
	bool IsStaggered() const { return StaggerFor > 0.f; }
	bool SeeKnockout() { const bool b = bOutNews; bOutNews = false; return b; }  // OnKnockout
	void GetUp();  // at once (a new place, a load)
	// Send a missile on its way: an arrow or bolt (Ammo) from a Launcher, or a thrown weapon (Ammo empty).
	void Shoot(AActor* From, const FVector& At, const FVector& Direction, float Draw, const FString& Launcher, const FString& Ammo);
	// Heal fully (rest later; tests and the new game).
	void RestorePlayer();

	// ---- Hits between anyone ----
	// A blow from From to To (the player or an actor with a combat component). Armour applies here.
	void DeliverHit(AActor* From, AActor* To, float Damage, float FatigueDamage, bool bKnockdown, const ash::esm::BaseObject* Weapon, const ash::esm::BaseObject* Missile = nullptr, bool bFists = false);
	void OnActorDied(UAshCombatComponent* Who, AActor* By);
	// Whether an actor at peace goes for the player on sight (AIDT Fight, distance and bounty, I).
	bool WouldAttackPlayer(const ash::combat::Stats& S, float Distance) const;

	// Someone is fighting the player (no resting then).
	bool AnyoneFighting() const;
	// Someone close by who would attack on sight, fighting yet or not.
	bool EnemyNear() const;
	// Where those are who fight the player or would (the compass).
	TArray<FVector> Enemies(float Range) const;
	FString HudFps() const;  // as shown, empty when it is not (tests)
	// Magic's harm: to the player, to an actor (already resisted), and the hostile act itself.
	void HurtPlayer(float Damage);
	float GetLit() const { return Lit; }        // how light it is where the player is, 0 to 1
	float GetBetrayed() const { return Betrayed; }  // how near one is to being noticed while sneaking, 0 to 1
	void MakeNoise(float Reach);                 // by the player; those who mean harm come to look
	void Disarm(UAshCombatComponent& Who);       // their weapon falls to the ground
	bool DrawsBow() const;
	bool ShieldFaces(const AActor* From) const;  // a shield raised towards them
	int32 InARow = 0;                            // blows landed without being hit
	double LastStruck = -100.0, BlockSince = -100.0;
	int32 HeardTimes = 0;                        // how often somebody did (tests)
	bool RingShown() const { return HeardFor > 0.f && bSneaking; }
	float Air = 20.f;  // s of breath the player has left: a new place is a new body, and the breath goes with them
	FString ShotsLeft() const;  // what the bow in hand would shoot and how many there are, as it stands on the screen; empty: no bow
	void DeliverSpellDamage(AActor* From, AActor* To, float Damage);
	void HostileSpell(AActor* Victim);
	// Whoever follows the player takes up their fight.
	void Rally(AActor* Foe);
	// The player has goaded an actor into attacking: their fight, not a crime.
	void Provoke(AActor* Who);

	// ---- Deaths, for scripts ----
	int32 DeadCount(const FString& BaseId) const;
	void CountDead(const FString& BaseId) { Deaths.FindOrAdd(BaseId.ToLower())++; }  // one that died out of sight
	TArray<FString> ActorArmor(UAshCombatComponent* C) const;  // the pieces an actor wears
	// OnDeath / OnMurder: stays true until a script has seen it (one busy with a menu must not miss it).
	bool SeeDeath(const FString& RefKey, bool bMurder)
	{
		if (!(bMurder ? Murders : JustDied).Contains(RefKey)) return false;
		(bMurder ? SeenMurders : SeenDeaths).Add(RefKey);
		return true;
	}
	bool IsUnheard(const FString& RefKey) const { return JustDied.Contains(RefKey); }  // (tests)
	// This reference was struck with this weapon since the last frame (HitOnMe).
	bool HitThisFrame(const FString& RefKey, const FString& Weapon) const 
	{
		const FString Blow = (RefKey + TEXT("|") + Weapon).ToLower();
		return JustHit.Contains(Blow) || JustHitNext.Contains(Blow);  // also what struck this very frame: the health shows it already
	}
	// What the player stole goes into the chest marked as evidence in the nearest prison (B-016).
	void ImpoundStolen();
	bool IsGuard(const class UAshReferenceComponent& Who) const;
	const class UAshBehindComponent* GetOwnBody() const { return OwnBody; }
	// The guard who came to arrest the player: dialogue's Alarmed condition is true for him.
	bool IsArresting(const AActor* A) const { return A && Arresting.Get() == A; }

	// ---- Sneaking ----
	bool bSneaking = false;
	float HudTextIn = 0.f;
	// Whether this actor notices the player: always unless sneaking; then by distance, facing and skill.
	bool Notices(const AActor* Who) const;
	// The victim has not noticed and the player's skill is up to it.
	bool CanPickPocket(const AActor* Victim, int32 Value, float Weight) const;
	void PracticeSneak(int32 Use);  // 0 going unnoticed, 1 lifting something

	// ---- Crime ----
	int32 Bounty = 0;
	// Commit a crime against a victim (null: none). Witnessed crimes add to the bounty; a victim and witnessing
	// guards may attack. StolenValue: theft only.
	void CommitCrime(uint8 Crime, AActor* Victim, int32 StolenValue = 0, const FString& Whose = FString());  // Whose: the owner's id
	void PayFine(bool bKeepStolen);    // PayFine (stolen goods taken) and PayFineThief
	void GoToJail();                   // days pass, skills may drop (I), released outside with the bounty cleared

	// Tests.
	FString Describe();

private:
	TSharedPtr<ash::combat::Stats> Player;
	bool bPlayerDead = false;
	bool bCharGenChecked = false;
	bool bWeaponReady = false;
	FString WhoNearly;  // who is nearest to seeing the player
	float Lit = 1.f, LitIn = 0.f, Betrayed = 0.f, HeardFor = 0.f;
	float NoticeReach(const AActor* Who) const;  // from how far they would notice the sneaking player, cm
	bool bWindingUp = false;
	bool bBlocking = false;
	bool bDown = false, bOut = false, bOutNews = false;
	float DownTime = 0.f, SteadyFor = 0.f, StaggerFor = 0.f;  // seconds down; seconds in which nothing knocks them over again
	void Topple(bool bKnockout);
	void LoseGrip();                  // whatever they were about to do comes to nothing
	bool MayAct() const;
	void Bleed(AActor* From, AActor* To);
	UPROPERTY() TArray<FAshShot> Shots;
	float WindUp = 0.f;               // seconds held
	float SwingTime = -1.f;           // >= 0 while the swing plays
	float PendingSwing = 0.f;         // 0..1 strength of the swing in progress
	uint8 PendingType = 0;
	bool bSwingLanded = false;
	TMap<FString, int32> Deaths;      // base id (lower case) -> count
	TSet<FString> JustDied;           // reference keys of deaths no script has seen yet (OnDeath)
	TSet<FString> Murders;            // those of them the player killed (OnMurder)
	TSet<FString> SeenDeaths, SeenMurders;
	TSet<FString> JustHit, JustHitNext;  // "reference key|weapon"
	float SneakTime = 0.f;
	float EnemyBarTime = 0.f;
	TWeakObjectPtr<UAshCombatComponent> LastEnemy;
	TWeakObjectPtr<AActor> Arresting; // the guard coming to arrest the player
	FVector ArrestFrom = FVector::ZeroVector;  // where he set out from
	void ReleaseArrest();             // he stops following and goes back
	float ArrestScan = 0.f;
	bool bArrestSpoken = false;       // the arresting guard has opened the conversation
	bool bResisting = false;          // the player chose to resist: no more talk while guards fight them
	float LetGoFor = 0.f;             // s since the last guard let go
	float HitFlash = 0.f;

	UPROPERTY() TObjectPtr<class UAshFirstPersonComponent> ViewArms;
	UPROPERTY() TObjectPtr<class UAshBehindComponent> OwnBody;
	TSharedPtr<SAshHud> Hud;
	TSharedPtr<class SWidget> HudWidget;
	TWeakObjectPtr<UWorld> HudWorld;

	float ComfortTime = 0.f;
	void Comfort(float Seconds);      // slow healing and the basic spells, where the options ask for them
	double FpsSince = 0.0;
	int32 FpsFrames = 0;
	float Fps = 0.f;
	void EnsureHud();
public:
	bool ShowsLevel() const;  // that a level is to be had stands on the screen (tests)
private:
	void UpdateViewWeapon(float DeltaTime);
	uint8 AttackFromMovement() const;
	void LandPlayerSwing();
	void UpdateShots(float DeltaTime);
	void LeaveShot(const FString& Item, const FVector& At, float Yaw);
	// The arrows or bolts the player would shoot (worn, else the best carried); empty when there are none.
	FString PlayerAmmo(const ash::esm::BaseObject& Launcher) const;
	// What is left of a blow after a block, if From is in front of To and To blocks.
	float Blocked(AActor* From, AActor* To, float Damage, bool& bKnockdown);
	void PlayerTakeHit(AActor* From, float Damage, float FatigueDamage, bool bKnockdown);
	void PlayerDies();
	void ScanForArrest(float DeltaTime);
	const ash::esm::BaseObject* EquippedWeapon() const;
	TArray<FString> PlayerArmor() const;
};

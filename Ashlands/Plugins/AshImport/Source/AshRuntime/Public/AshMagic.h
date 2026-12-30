// Magic in play: what the player and others are under, casting, potions and ingredients, and what the effects do to
// the world. The rules are in ash::magic (spec/rules.md §8).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"

#include <map>

#include "ash/magic/Magic.h"

#include "AshMagic.generated.h"

class UAshCombatComponent;
namespace ash::esm { struct MagicEffectData; }
// The SOUN id an effect makes: its own (MGEF CSND, BSND, HSND, ASND), else its school's cast, bolt, hit or area sound.
FString AshSpellSound(const ash::esm::MagicEffectData& Info, const std::string& Own, const TCHAR* Kind);
class UAshReferenceComponent;

// What the effects on the player change about moving and seeing (read by the player character).
struct FAshMagicMovement
{
	float Speed = 1.f, Swim = 1.f, Jump = 1.f;
	bool bLevitate = false, bWaterWalk = false, bSlowFall = false, bParalyzed = false, bWaterBreath = false;
	float NightEye = 0.f, Light = 0.f;
};

// One effect on the player, for the menus.
struct FAshWorking
{
	FString What, From;  // "Resist Fire 75"; the spell, item or ability it comes from
	float Left = -1.f;   // seconds; below zero: for good
	bool bHarm = false;
};

USTRUCT()
struct FAshBolt
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<AActor> Actor;
	FVector Velocity = FVector::ZeroVector;
	float Age = 0.f;
	TWeakObjectPtr<AActor> Caster;  // an actor's; unset: the player's
	std::vector<ash::esm::MagicEffect> Effects;
	FString Source;
};

UCLASS()
class ASHRUNTIME_API UAshMagicSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	static UAshMagicSubsystem* Get(const UObject* WorldContext);
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAshMagicSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }

	// The player's spells and powers (ids, lower case): race and birthsign, what scripts and sellers added, less removed.
	TArray<FString> KnownSpells() const;
	bool Knows(const FString& Id) const;
	void Learn(const FString& Id);
	void Select(const FString& Id) { Selected = Id.ToLower(); }
	const FString& GetSelected() const { return Selected; }
	// The selected spell or power (Q). False, with a message, when it cannot be cast.
	bool Cast();
	// The Cast button: the hands move first, the spell leaves them at kCastRelease, and no other can begin before kCastEnd.
	void BeginCast();
	static constexpr float kCastRelease = 0.45f;
	static constexpr float kCastEnd = 1.1f;
	float CastTime = -1.f;     // seconds since the button; below 0: not casting
	const TCHAR* CastWay() const;  // Self, Touch or Target: which movement
	// Magicka that comes back in a second (remaster rule: the later game's), 0 for who was born to regain none.
	float MagickaReturn() const;
	// Drink a potion or eat an ingredient from the player's inventory. False if the item is neither.
	bool Consume(const FString& ItemId);

	const FAshMagicMovement& Movement() const { return Move; }
	// Enchanted things: scrolls are used up, "cast when used" items spend charge, "on strike" weapons spend it on a hit.
	void StrikeAtOnce(const FString& SpellId);  // on the player, its first second now: the window of the chest it sprang from would hold it back
	bool UseScroll(const FString& ItemId);
	// Carried items that can be cast from: scrolls and "when used" items.
	TArray<FString> CastableItems() const;
	bool IsScroll(const FString& ItemId) const;
	float ChargeLeft(const FString& ItemId) const;
	void Strike(AActor* Victim, const FString& WeaponId);
	// Another's enchanted weapon or arrow landing on the player.
	void StrikeOther(AActor* From, AActor* To, const FString& WeaponId);
	void StrikePlayer(AActor* From, const FString& WeaponId);
	// A blow from a diseased creature or person may pass it on.
	void CatchDisease(const AActor* From);
	// Whether the player suffers from a disease of this kind (ash::magic::kDisease, kBlight), or from corprus.
	bool HasDisease(int32 Kind) const;
	bool HasCorprus() const;
	void ActorDrinks(UAshReferenceComponent* Who, const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source);
	// Charge carried items have spent, and a soul gem putting some back.
	TArray<FString> SpentItems() const;
	void Recharge(const FString& ItemId, float Amount);
	// An actor's own casting. ChooseSpell: a spell it can afford, to heal itself or to harm Target at this distance.
	const ash::esm::SpellData* ChooseSpell(UAshCombatComponent* Caster, float Distance) const;
	// A scroll or a thing with magic to use that they carry: its ID, or empty.
	FString ChooseItem(UAshCombatComponent* Caster, float Distance) const;
	void ActorUse(UAshCombatComponent* Caster, const FString& ItemId, AActor* Target);
	// What it would do for them now, of these effects: 0 nothing, 1 harm the foe, 2 heal, 3 prepare (summon, arm, shield, hide).
	int32 UseOf(const std::vector<ash::esm::MagicEffect>& Effects, const std::string& Source, UAshCombatComponent* Caster, float Distance) const;
	// Takes the player to the nearest marker of a kind outdoors ("templemarker", "prisonmarker"...); false if there is none.
	bool GoToNearest(const char* Marker, const FString& Title);
	void ActorCast(UAshCombatComponent* Caster, const ash::esm::SpellData& Spell, AActor* Target, bool bFree = false);
	// What enemy conjurers have called up, and when it goes back (game seconds left).
	TMap<FString, float> FoeSummons;
	void SummonFor(AActor* Caster, AActor* Foe, const std::vector<ash::esm::MagicEffect>& Effects);
	void UpdateFoeSummons(float DeltaTime);
	// Script Cast and GetSpellEffects; Target null is the player.
	// Scripts: add to (or set) a lasting effect, and take effects away by index (-1: any) or by their spell.
	void ScriptEffect(UAshReferenceComponent* Ref, int32 Effect, float Magnitude, bool bSet);
	void ScriptRemove(UAshReferenceComponent* Ref, int32 Effect, const FString& Source);
	// The player has done something that gives them away: invisibility ends (what is worn keeps its own).
	void Wound(AActor* Of);                 // it bleeds for a while
	bool OnceADay(const FString& What);     // true and noted, or false: it has been used within the day
	void Reveal(bool bAttack = false);
	double LastCast = -100.0;               // when the player last cast, seconds of the world
	// Calmed or commanded: they do not begin a fight. A blow ends the calm.
	bool HoldsPeace(const UAshReferenceComponent* Who) const;
	void BreakCalm(const UAshReferenceComponent* Who);
	void ItemRenamed(const FString& From, const FString& To);  // a thing in use goes by another ID now
	bool IsPartlyUsed(const FString& ItemId) const { return ChargeUsed.Contains(ItemId); }
	void ScriptCast(AActor* Target, const FString& SpellId, AActor* By = nullptr);  // By: who casts it, if not the player
	void ScriptBurst(AActor* From, const FString& SpellId);  // ExplodeSpell: from where a thing is, on whoever is near
	bool Affected(const UAshReferenceComponent* Ref, const FString& SpellId) const;
	// Something has died: under Soul Trap, its soul goes into the smallest empty gem that will hold it.
	void SoulTrapped(const UAshReferenceComponent* Dead);
	// Whether any of the effects does something in the game yet (the rest are listed as not working).
	static bool Works(const std::vector<ash::esm::MagicEffect>& Effects);
	// The total magnitude of an effect on the player (Ref null) or an actor.
	float Total(int32 Effect, const UAshReferenceComponent* Ref = nullptr) const;
	// All that is at work on the player (null) or an actor; null: nothing has touched them.
	const std::vector<ash::magic::Active>* OnThem(const UAshReferenceComponent* Ref) const;
	// The share of a plain weapon's harm an actor shrugs off (0-1): Resist less Weakness to Normal Weapons.
	float NormalWeaponResist(UAshReferenceComponent* Ref);
	// The combat numbers were rebuilt from the character: put the standing modifiers back on them.
	void StatsRebuilt() { States.FindOrAdd(TEXT("player")).Applied = {}; }
	// "Fire Damage 12 (3 s)" for each effect on the player (menus, tests).
	TArray<FString> Describe() const;
	TArray<FAshWorking> Working() const;
	float PowerWait(const FString& Id) const;  // game hours until a power can be used again; 0: now
	bool CanForget(const FString& Id) const;   // a spell that was learnt, not one born with
	void Forget(const FString& Id);
	void Clear();
	// Hours pass at once (rest, travel, training, jail): what is on people runs on and runs out, and what harms goes on harming. It takes nobody
	// who plays below 1 health: whoever could be woken in time is (HoursOfRest).
	void HoursPass(float Hours);
	// How many of these hours the player can let pass before what is on them would bring them to death's door.
	float HoursOfRest(float Hours, float HealthPerHour) const;

private:
	bool bPassing = false;
	struct FState
	{
		ash::magic::Effects Effects;
		ash::magic::Modifiers Applied;
		float PendingDamage = 0.f;      // small ticks of damage to an actor, dealt together
		TWeakObjectPtr<AActor> HurtBy;  // the actor whose spell is on them; none: the player's
		bool bTheirs = false;           // it is not the player's, whoever cast it (they may be gone)
		float PendingFor = 0.f;
		float PendingSun = 0.f;         // and what the sun does to them by their own nature
		bool bBack = false;             // from a save, or its body was built anew: what is at work is already in the health it has
		uint32 Bound = 0;               // the bound things they have
		uint8 Mind = 0;                 // which spells of the mind held them a moment ago
		bool bInnate = false;           // an actor's abilities have been added
		TWeakObjectPtr<UAshReferenceComponent> Ref;
	};

	const ash::esm::WorldDatabase* Db() const;
	const ash::esm::EnchantmentData* EnchantmentOf(const FString& ItemId) const;
	bool SpendCharge(const FString& ItemId, const ash::esm::EnchantmentData& Ench);
	// Effects of every range, on their way from the player.
	void Deliver(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source);
	void Cure(int32 Effect);
	float Random() const { return FMath::FRand(); }
	FState& StateOf(UAshReferenceComponent* Ref);
	void UpdateActorInnate(UAshReferenceComponent* Ref);  // their abilities, afflictions and worn enchantments
	void UpdateInnate();
	int32 CorprusDays();
	float CorprusSeen = -1.f;  // how many times its first strength it last had
	void Apply(const FString& Key, FState& State, float DeltaTime);
	// Effects of one range arriving on someone: the player (null) or an actor. The player is the caster.
	void Gain(const ash::esm::MagicEffect& Taken, const std::string& Source, AActor* By);
	void Wreck(UAshCombatComponent& Actor, const UAshReferenceComponent& Ref, const ash::esm::MagicEffect& E);  // Disintegrate
	void Affect(AActor* Target, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, const FString& Source, AActor* By = nullptr);
	void AffectSelf(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source);
	void Touch(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source);
	void Launch(const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source, AActor* Caster = nullptr, const AActor* At = nullptr);
	void Burst(const FVector& At, AActor* Hit, const std::vector<ash::esm::MagicEffect>& Effects, const FString& Source);
	// The school's sound for the first effect of this range (Where unset: at the player), and what a hit looks like (AshSpellShow.h).
	void Flash(const FVector& At, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, bool bHit, class UAshReferenceComponent* Where = nullptr);
	void Teleport(int32 Effect);
	// Spell Absorption and Reflect: true when the spell does not land on the one protected. Caster unset: the player.
	// What cannot be sent back is left in Effects, and lands.
	bool Turned(std::vector<ash::esm::MagicEffect>& Effects, int32 Range, const FString& Source, UAshReferenceComponent* Protected, AActor* Caster);
	// A spell cast at the player lands: turned aside, or taken, with what it does to worn gear.
	void LandOnPlayer(const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, const FString& Source, AActor* Caster);
	float Magnitude(const std::vector<ash::esm::MagicEffect>& Effects, int32 Range) const;
	void UpdateMovement();
	bool SunShines() const;
	// Whether magic makes somebody's load more than they can run with.
	bool TooHeavy(const UAshReferenceComponent& Who, UAshCombatComponent& Actor, const ash::magic::Effects& On) const;
	void Say(const FString& Text) const;

	// What holds for as long as the spell does: calm, frenzy, fear, courage, command (B-034).
	void UpdateMind(FState& State, UAshCombatComponent& Actor);
	// Whether this effect of the mind works on them: the kind it names, and no higher level than its strength.
	bool Sways(const UAshReferenceComponent& Who, int32 Effect, float Strength) const;
	TMap<FString, TWeakObjectPtr<AActor>> FoeMasters;  // who called an enemy's summons: they go when that one dies

	TMap<FString, FState> States;       // "player" or a reference key
	UPROPERTY() TArray<FAshBolt> Bolts;
	FAshMagicMovement Move;
	FString Selected;
	TMap<FString, float> PowerUsedAt;   // game hours
	bool bBorne = false;                // invisibility has borne its one thing
	FString MarkMap2;                   // a second place marked (AshPerks), with the first one the older
	FVector MarkLocation2 = FVector::ZeroVector;
	FString BladePoison;                // what is on the blade, a potion's id, and for how many blows
	int32 BladeStrokes = 0;
	double SoftUntil = 0.0;             // a levitation that ends lets one down gently
	TMap<FString, float> ChargeUsed;    // item id to charge spent; it comes back with time
	float ChargedAt = -1.f;             // game hours
	// Mark and Recall.
	FString MarkMap;
	FVector MarkLocation = FVector::ZeroVector;
	float InnateIn = 0.f;
};

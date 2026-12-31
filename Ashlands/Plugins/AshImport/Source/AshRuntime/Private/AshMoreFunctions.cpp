// The script functions the three masters barely or never use, so that add-ons which call them behave.
// Names and meanings are the Construction Set's.

#include "AshWorldFunctions.h"
#include "AshPlayer.h"

#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshUnits.h"
#include "AshWanderComponent.h"
#include "AshCharacter.h"

#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/world/Moons.h"
#include "ash/items/Items.h"

// The records are shared by every game played this run, so an edit can also be taken back.
void AshListEdit(const ash::esm::WorldDatabase& Db, const FString& Edit, bool bUndo)
{
	TArray<FString> P;
	Edit.ParseIntoArray(P, TEXT("|"), false);
	if (P.Num() < 4) return;
	ash::esm::BaseObject* List = const_cast<ash::esm::BaseObject*>(Db.findBase(TCHAR_TO_UTF8(*P[1])));
	if (!List || !List->leveled) return;
	const std::string Id = TCHAR_TO_UTF8(*P[2]);
	const int32 Level = FCString::Atoi(*P[3]);
	auto& Entries = List->leveled->entries;
	if ((P[0] == TEXT("+")) != bUndo)
	{
		ash::esm::LeveledEntry E;
		E.id = Id;
		E.level = decltype(E.level)(Level);
		Entries.push_back(E);
		return;
	}
	for (auto It = Entries.begin(); It != Entries.end(); ++It)
		if (FString(UTF8_TO_TCHAR(It->id.c_str())).Equals(P[2], ESearchCase::IgnoreCase) && (Level < 0 || int32(It->level) == Level))
		{
			Entries.erase(It);
			return;
		}
}

bool AshMoreFunction(UAshScriptSubsystem& Scripts, const FString& Name, UAshReferenceComponent* Self, bool bPlayer,
	std::span<const ash::script::Value> Args, double& Out)
{
	UGameInstance* GI = Scripts.GetGameInstance();
	UWorld* W = GI ? GI->GetWorld() : nullptr;
	const ash::esm::WorldDatabase* Db = Scripts.World();
	UAshReferenceState* State = GI ? GI->GetSubsystem<UAshReferenceState>() : nullptr;
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!W || !Db || !State) return false;
	Out = 0;

	const auto Is = [&Name](const TCHAR* N) { return Name.Equals(N, ESearchCase::IgnoreCase); };
	const auto Text = [&Args](size_t I) { return I < Args.size() && Args[I].isString ? FString(UTF8_TO_TCHAR(std::string(Args[I].text).c_str())) : FString(); };
	const auto Num = [&Args](size_t I) { return I < Args.size() && !Args[I].isString ? double(Args[I].number) : 0.0; };
	AActor* Me = bPlayer ? static_cast<AActor*>(Player) : Self ? Self->GetOwner() : nullptr;
	UAshWanderComponent* Walker = Me ? Me->FindComponentByClass<UAshWanderComponent>() : nullptr;
	UAshMagicSubsystem* Magic = GI->GetSubsystem<UAshMagicSubsystem>();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>();
	const bool bSomeone = bPlayer || Self;
	const FString Key = bPlayer ? FString(TEXT("player")) : Self ? Self->Key() : FString();
	const auto Find = [&](const FString& Id) -> AActor*
	{
		if (Id.Equals(TEXT("player"), ESearchCase::IgnoreCase)) return Player;
		if (const UAshReferenceSubsystem* Reg = UAshReferenceSubsystem::Get(W))
			for (UAshReferenceComponent* C : Reg->Find(FName(*Id.ToLower()))) return C->GetOwner();
		return nullptr;
	};

	// ---- Soul gems and levelled lists ----
	if (Is(TEXT("AddSoulGem")) || Is(TEXT("DropSoulGem")))
	{
		if (!Inv || !bSomeone) return true;
		ash::items::Inventory& Items = Inv->InventoryOf(bPlayer ? nullptr : Self);
		// AddSoulGem creature gem: the gem arrives holding that creature's soul.
		const std::string Gem = TCHAR_TO_UTF8(*Text(Is(TEXT("AddSoulGem")) ? 1 : 0).ToLower());
		if (Is(TEXT("DropSoulGem"))) { Items.remove(Gem, 1); return true; }
		ash::items::StackState Holding;
		Holding.soul = TCHAR_TO_UTF8(*Text(0).ToLower());
		Items.add(Gem, 1, Holding);
		return true;
	}

	if (Name.Contains(TEXT("Lev")) && (Name.StartsWith(TEXT("AddTo")) || Name.StartsWith(TEXT("RemoveFrom"))))
	{
		// "+|list|entry|level", kept with the save.
		const FString Edit = FString::Printf(TEXT("%s|%s|%s|%d"), Name.StartsWith(TEXT("AddTo")) ? TEXT("+") : TEXT("-"),
			*Text(0).ToLower(), *Text(1).ToLower(), int32(Num(2)));
		AshListEdit(*Db, Edit, false);
		State->ListEdits.Add(Edit);
		return true;
	}

	// ---- Movement wishes. Nobody has a jump of their own to force, so these are remembered and reported. ----
	for (const TCHAR* Wish : {TEXT("ForceJump"), TEXT("ForceMoveJump")})
	{
		const FString Flag = FString(Wish).ToLower() + TEXT("|") + Key;
		if (Is(Wish)) { State->Flags.Add(Flag); return true; }
		if (Is(*(FString(TEXT("Clear")) + Wish))) { State->Flags.Remove(Flag); return true; }
		if (Is(*(FString(TEXT("Get")) + Wish))) { Out = State->Flags.Contains(Flag) ? 1 : 0; return true; }
	}
	if (Is(TEXT("GetForceRun"))) { Out = Walker && Walker->bForceRun ? 1 : 0; return true; }
	if (Is(TEXT("GetForceSneak"))) { Out = Walker && Walker->bForceSneak ? 1 : 0; return true; }
	if (Is(TEXT("AIActivate")))
	{
		if (AActor* Goal = Find(Text(0)); Goal && Walker) Walker->AiTravel(Goal->GetActorLocation());
		return true;
	}
	if (Is(TEXT("ResetActors")))
	{
		for (TObjectIterator<UAshWanderComponent> It; It; ++It)
			if (It->GetWorld() == W) It->GoHome();
		return true;
	}
	if (Is(TEXT("SkipAnim"))) return true;  // one frame of animation held back: nothing to see

	// ---- The player's switches and view ----
	if (Is(TEXT("EnablePlayerLooking"))) { if (PC) PC->ResetIgnoreLookInput(); return true; }
	if (Is(TEXT("DisablePlayerLooking"))) { if (PC) { PC->ResetIgnoreLookInput(); PC->SetIgnoreLookInput(true); } return true; }
	if (Is(TEXT("GetPlayerLookingDisabled"))) { Out = PC && PC->IsLookInputIgnored() ? 1 : 0; return true; }
	if (Ch)
	{
		if (Is(TEXT("GetPlayerControlsDisabled"))) { Out = Ch->Controls.bControls ? 0 : 1; return true; }
		if (Is(TEXT("GetPlayerFightingDisabled"))) { Out = Ch->Controls.bFighting ? 0 : 1; return true; }
		if (Is(TEXT("GetPlayerJumpingDisabled"))) { Out = Ch->Controls.bJumping ? 0 : 1; return true; }
		if (Is(TEXT("GetPlayerMagicDisabled"))) { Out = Ch->Controls.bMagic ? 0 : 1; return true; }
		if (Is(TEXT("GetPlayerViewSwitchDisabled"))) { Out = Ch->Controls.bViewSwitch ? 0 : 1; return true; }
	}
	// There is no idle camera: its switches are kept.
	if (Is(TEXT("EnableVanityMode"))) { State->Flags.Remove(TEXT("vanityoff")); return true; }
	if (Is(TEXT("DisableVanityMode"))) { State->Flags.Add(TEXT("vanityoff")); return true; }
	if (Is(TEXT("GetVanityModeDisabled"))) { Out = State->Flags.Contains(TEXT("vanityoff")) ? 1 : 0; return true; }
	if (AAshPlayerCharacter* Seen = Cast<AAshPlayerCharacter>(Player))
	{
		if (Is(TEXT("PCForce1stPerson"))) { Seen->SetBehind(false); return true; }
		if (Is(TEXT("PCForce3rdPerson"))) { Seen->SetBehind(true); return true; }
		if (Is(TEXT("PCGet3rdPerson"))) { Out = Seen->IsBehind() ? 1 : 0; return true; }
	}
	if (Is(TEXT("EnableLevelUpMenu"))) return true;  // a level is taken on resting, where the menu shows
	if (const ACharacter* Body = Cast<ACharacter>(Player))
	{
		const UCharacterMovementComponent* M = Body->GetCharacterMovement();
		if (Is(TEXT("GetPCJumping"))) { Out = M->IsFalling() && M->Velocity.Z > 0.f ? 1 : 0; return true; }
		if (Is(TEXT("GetPCRunning"))) { Out = M->IsMovingOnGround() && M->Velocity.Size2D() > 300.f ? 1 : 0; return true; }
	}
	// Vision bonus, 0..1: the same brightening as Night Eye.
	constexpr int32 kNightEye = 43;
	if (Is(TEXT("GetPCVisionBonus"))) { Out = Magic ? Magic->Total(kNightEye) / 100.f : 0.f; return true; }
	if (Is(TEXT("SetPCVisionBonus")) || Is(TEXT("ModPCVisionBonus")))
	{
		if (Magic) Magic->ScriptEffect(nullptr, kNightEye, float(Num(0)) * 100.f, Is(TEXT("SetPCVisionBonus")));
		return true;
	}
	// Travel and jail pass at once here, so no script can run while either is under way.
	if (Is(TEXT("GetPCInJail")) || Is(TEXT("GetPCTraveling"))) return true;

	// ---- Magic ----
	static const TPair<const TCHAR*, int32> Resists[] = {
		{TEXT("ModResistFire"), 90}, {TEXT("ModResistFrost"), 91}, {TEXT("ModResistMagicka"), 93},
		{TEXT("ModResistPoison"), 97}, {TEXT("ModResistParalysis"), 99}};
	for (const auto& [Fn, Effect] : Resists)
		if (Is(Fn))
		{
			if (Magic && bSomeone) Magic->ScriptEffect(Self, Effect, float(Num(0)), false);
			return true;
		}
	static const TPair<const TCHAR*, int32> Kept[] = {{TEXT("SetParalysis"), 45}, {TEXT("SetChameleon"), 40}, {TEXT("ModChameleon"), 40}, {TEXT("SetWaterBreathing"), 0}, {TEXT("SetArmorBonus"), 3}};
	for (const auto& [Fn, Effect] : Kept)
		if (Is(Fn))
		{
			if (Magic && bSomeone) Magic->ScriptEffect(Self, Effect, float(Num(0)), Name.StartsWith(TEXT("Set"), ESearchCase::IgnoreCase));
			return true;
		}
	if (Is(TEXT("RemoveEffects"))) { if (Magic && bSomeone) Magic->ScriptRemove(Self, int32(Num(0)), FString()); return true; }
	if (Is(TEXT("RemoveSpellEffects"))) { if (Magic && bSomeone) Magic->ScriptRemove(Self, -1, Text(0)); return true; }
	if (Is(TEXT("GetSpellReadied"))) return true;  // spells are cast with a key; none is held ready

	// ---- Sky and time ----
	TActorIterator<AAshSky> Sky(W);
	const UAshClockSubsystem* Clock = GI->GetSubsystem<UAshClockSubsystem>();
	if (Is(TEXT("GetCurrentTime"))) { Out = Clock ? Clock->GetHour() : 0.f; return true; }
	// Eight phases, a little over three days each, as they are drawn (AshSky).
	if (Is(TEXT("GetMasserPhase")) || Is(TEXT("GetSecundaPhase")))
	{
		Out = Clock ? ash::world::moonAt(Is(TEXT("GetMasserPhase")) ? ash::world::masser() : ash::world::secunda(), Clock->GetDay(), Clock->GetHour()).phase : 0;
		return true;
	}
	if (Is(TEXT("GetWindSpeed")))
	{
		static const float Wind[] = {0.1f, 0.2f, 0.f, 0.2f, 0.3f, 0.5f, 0.8f, 0.9f, 0.f, 0.9f};  // by weather (I)
		Out = Sky ? Wind[FMath::Clamp(int32(Sky->GetWeather()), 0, 9)] : 0.f;
		return true;
	}
	if (Is(TEXT("TurnMoonRed")) || Is(TEXT("TurnMoonWhite")))
	{
		if (Sky) Sky->SetMoonRed(Is(TEXT("TurnMoonRed")));
		return true;
	}

	// ---- Things and people ----
	if (Is(TEXT("GetScale"))) { Out = Me ? Me->GetActorScale3D().Z : 1.0; return true; }
	if (Is(TEXT("ModScale")))
	{
		if (Self && Me)
		{
			const double Size = FMath::Max(0.1, Me->GetActorScale3D().Z + Num(0));
			State->Scale.Add(Self->Key(), float(Size));
			Me->SetActorScale3D(FVector(Size));
		}
		return true;
	}
	if (Is(TEXT("GetStartingPos")))
	{
		if (Me)
		{
			const FTransform* Placed = Scripts.PlacedAt(Me);
			const FVector At = Placed ? Placed->GetLocation() : Me->GetActorLocation();
			const FString Axis = Text(0).ToLower();
			Out = (Axis == TEXT("x") ? At.X : Axis == TEXT("y") ? -At.Y : At.Z) / AshConvert::DefaultUnitScale;
		}
		return true;
	}
	if (Is(TEXT("GetArmorType")))  // slot (as ARMO types) -> 0 light, 1 medium, 2 heavy, -1 nothing worn
	{
		Out = -1;
		UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(W);
		UAshCombatComponent* Body = Me && !bPlayer ? Me->FindComponentByClass<UAshCombatComponent>() : nullptr;
		if (Inv && Cb && (bPlayer || Body))
			for (const FString& Id : bPlayer ? Inv->EquippedArmor() : Cb->ActorArmor(Body))
				if (const ash::esm::BaseObject* B = Db->findItem(TCHAR_TO_UTF8(*Id)); B && B->wearable && B->wearable->armor && int32(B->wearable->type) == int32(Num(0)))
				{
					const FString Skill = UTF8_TO_TCHAR(ash::character::skillName(ash::combat::armorSkill(*Db, *B)));
					Out = Skill.StartsWith(TEXT("Light")) ? 0 : Skill.StartsWith(TEXT("Medium")) ? 1 : 2;
				}
		return true;
	}
	if (Is(TEXT("HitAttemptOnMe")))
	{
		const UAshCombatSubsystem* Cb = UAshCombatSubsystem::Get(W);
		Out = Cb && Self && Cb->HitThisFrame(Self->Key(), Text(0)) ? 1 : 0;
		return true;
	}
	if (Is(TEXT("RepairedOnMe"))) return true;  // no placed object can be mended with a hammer
	if (Is(TEXT("DontSaveObject"))) { if (Self) State->Unsaved.Add(Self->Key()); return true; }
	return false;
}

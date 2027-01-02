#include "AshScripts.h"
#include "AshRide.h"
#include "AshLua.h"
#include "AshMods.h"
#include "AshFilm.h"
#include "AshWheel.h"
#include "AshActors.h"
#include "AshBehind.h"
#include "AshScatter.h"
#include "AshWerewolf.h"
#include "AshCompanions.h"
#include "AshSave.h"
#include "AshMap.h"
#include "AshWorldFunctions.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "GameFramework/Character.h"
#include "AshMagic.h"
#include "UObject/UObjectIterator.h"
#include "AshData.h"

#include "AshDoors.h"
#include "AshDialogue.h"
#include "AshVoice.h"
#include "AshWanderComponent.h"
#include "AshInventory.h"
#include "AshServices.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "AshMessages.h"
#include "AshMusic.h"
#include "AshReference.h"
#include "AshStray.h"
#include "AshSky.h"
#include "AshWorld.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UObject/UObjectIterator.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/script/Host.h"
#include "ash/script/Vm.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogAshScript, Log, All);

using ash::script::CallInfo;
using ash::script::RefHandle;
using ash::script::Value;
using ash::script::functionId;

namespace
{
constexpr uint64 PlayerHandle = 1;
constexpr float UnitScale = 1.32f;  // cm per original unit (docs/units.md)

std::string Lower(std::string_view S)
{
	std::string Out(S);
	for (char& C : Out) C = char(std::tolower(static_cast<unsigned char>(C)));
	return Out;
}
FString ToF(std::string_view S) { return FString(int32(S.size()), UTF8_TO_TCHAR(std::string(S).c_str())); }
FString ArgString(std::span<const Value> Args, size_t I) { return I < Args.size() && Args[I].isString ? ToF(Args[I].text) : FString(); }
double ArgNumber(std::span<const Value> Args, size_t I) { return I < Args.size() && !Args[I].isString ? Args[I].number : 0.0; }

// Stat names as the script functions spell them (spec/script-runtime.md): Health, Magicka, Fatigue, the attributes,
// and the skills without spaces or hyphens (GetLongBlade, ModHandToHand).
FString StatKey(const FString& In) { return In.ToLower().Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT("")); }
int32 AttributeIndex(const FString& Key)
{
	for (int32 I = 0; I < ash::character::AttributeCount; ++I)
		if (Key == StatKey(UTF8_TO_TCHAR(ash::character::attributeName(I)))) return I;
	return -1;
}
int32 SkillIndex(const FString& Key)
{
	for (int32 I = 0; I < ash::character::kSkillCount; ++I)
		if (Key == StatKey(UTF8_TO_TCHAR(ash::character::skillName(I)))) return I;
	return -1;
}
bool IsStatName(const FString& Stat)
{
	const FString K = StatKey(Stat);
	if (K == TEXT("level") || K == TEXT("fight") || K == TEXT("flee") || K == TEXT("alarm") || K == TEXT("hello")) return true;
	return K == TEXT("health") || K == TEXT("magicka") || K == TEXT("fatigue") || AttributeIndex(K) >= 0 || SkillIndex(K) >= 0;
}

// The same for an actor whose cell is not loaded: its record, with what the game remembers of it over the top.
// A living one never reads as having no health.
double AwayStat(UAshScriptSubsystem& S, const UAshReferenceComponent* R, const FString& Verb, const FString& Stat, double Arg)
{
	UAshReferenceState* State = S.GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const ash::esm::WorldDatabase* D = S.World();
	const ash::esm::BaseObject* B = R && D ? D->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
	if (!State || !B || !B->actor) return 0;
	const FString Key = R->Key(), K = StatKey(Stat).ToLower();
	const ash::combat::Stats Base = ash::combat::statsFor(*D, *B);
	float Value = 0.f;
	if (K == TEXT("health")) Value = State->Dead.Contains(Key) ? 0.f : State->Health.Contains(Key) ? State->Health[Key] : Base.health;
	else if (K == TEXT("magicka")) Value = Base.magicka;
	else if (K == TEXT("fatigue")) Value = Base.fatigue;
	else if (K == TEXT("level")) Value = float(Base.level);
	else if (K == TEXT("fight")) Value = float(Base.ai.fight);
	else if (K == TEXT("flee")) Value = float(Base.ai.flee);
	else if (K == TEXT("alarm")) Value = float(Base.ai.alarm);
	else if (K == TEXT("hello")) Value = float(Base.ai.hello);
	else if (AttributeIndex(K) >= 0) Value = float(Base.attributes[AttributeIndex(K)]);
	else if (SkillIndex(K) >= 0) Value = float(Base.skills[SkillIndex(K)]);
	const TMap<FString, float>* Changed = State->StatChanges.Find(Key);
	if (Changed && Changed->Contains(K)) Value = (*Changed)[K];
	if (Verb == TEXT("Get")) return Value;
	if (Verb == TEXT("Ratio")) return Base.maxHealth > 0.f ? Value / Base.maxHealth : 0.0;
	const float Now = Verb == TEXT("Set") ? float(Arg) : Value + float(Arg);
	if (K == TEXT("health"))
	{
		State->Health.Add(Key, Now);
		if (Now <= 0.f && !State->Dead.Contains(Key))
		{
			State->Dead.Add(Key);
			// Killed from afar counts among the dead too (GetDeadCount): a corpse a script has laid out asks for that.
			if (UAshCombatSubsystem* CS = S.GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) CS->CountDead(R->BaseId.ToString());
		}
	}
	else State->StatChanges.FindOrAdd(Key).Add(K, Now);
	return 0;
}

// Get / Set / Mod / ModCurrent / Ratio of a stat, for the player (A null) or an actor with a combat component.
// Mod changes the base (and the current value with it), ModCurrent only the current value (I).
double StatFunction(UAshScriptSubsystem& S, AActor* A, const FString& Verb, const FString& Stat, double Arg)
{
	const FString K = StatKey(Stat);
	const bool bPool = K == TEXT("health") || K == TEXT("magicka") || K == TEXT("fatigue");
	UGameInstance* GI = S.GetGameInstance();
	if (!A)
	{
		UAshCombatSubsystem* CS = GI->GetSubsystem<UAshCombatSubsystem>();
		UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>();
		if (bPool && CS)
		{
			ash::combat::Stats& P = CS->PlayerStats();
			float& Cur = K == TEXT("health") ? P.health : K == TEXT("magicka") ? P.magicka : P.fatigue;
			float& Max = K == TEXT("health") ? P.maxHealth : K == TEXT("magicka") ? P.maxMagicka : P.maxFatigue;
			if (Verb == TEXT("Get")) return Cur;
			if (Verb == TEXT("Ratio")) return Max > 0.f ? Cur / Max : 0.0;
			const float MaxWas = Max;
			if (Verb == TEXT("Set")) { Cur = float(Arg); Max = FMath::Max(Max, Cur); }
			else if (Verb == TEXT("Mod")) { Max += float(Arg); Cur += float(Arg); }
			else Cur = FMath::Min(Max, Cur + float(Arg));
			if (Max != MaxWas)  // remembered, so that rebuilding the sheet keeps it
				if (UAshReferenceState* Kept = GI->GetSubsystem<UAshReferenceState>()) Kept->StatChanges.FindOrAdd(TEXT("player")).FindOrAdd(K) += Max - MaxWas;
			if (K == TEXT("health") && Cur <= 0.f) CS->DeliverHit(nullptr, S.GetGameInstance()->GetFirstLocalPlayerController()->GetPawn(), 0.001f, 0.f, false, nullptr);
			return 0;
		}
		if (!Ch) return 0;
		if (K == TEXT("level"))
		{
			if (Verb == TEXT("Get")) return Ch->Pc().level;
			Ch->LevelsGained = FMath::Max(0, int32(Arg) - 1 + (Verb == TEXT("Set") ? 0 : Ch->Pc().level));
			Ch->LevelHealth = -1.f;
			Ch->Rebuild();
			return 0;
		}
		if (K == TEXT("fight") || K == TEXT("flee") || K == TEXT("alarm") || K == TEXT("hello")) return 0;
		const int32 Ai = AttributeIndex(K), Si = SkillIndex(K);
		const ash::character::Character& Pc = Ch->Pc();
		const int32 Value = Ai >= 0 ? Pc.attributes[Ai] : Si >= 0 ? Pc.skills[Si] : 0;
		if (Verb == TEXT("Get")) return Value;
		if (Si >= 0)
		{
			Ch->SkillGains.SetNumZeroed(ash::character::kSkillCount);
			Ch->SkillGains[Si] += Verb == TEXT("Set") ? int32(Arg) - Value : int32(Arg);
			Ch->Rebuild();
		}
		else if (Ai >= 0)
		{
			Ch->AttributeChange.SetNumZeroed(ash::character::AttributeCount);
			Ch->AttributeChange[Ai] += Verb == TEXT("Set") ? int32(Arg) - Value : int32(Arg);
			Ch->Rebuild();
		}
		return 0;
	}
	UAshCombatComponent* CC = A->FindComponentByClass<UAshCombatComponent>();
	if (!CC) return Verb == TEXT("Get") && bPool ? 1 : 0;  // never 0 health for an actor without combat: scripts read 0 as dead
	float V = 0.f;
	if (!CC->GetStatValue(K, V)) return 0;
	if (Verb == TEXT("Get")) return V;
	if (Verb == TEXT("Ratio")) return CC->MaxHealth() > 0.f ? CC->Health() / CC->MaxHealth() : 0.0;
	if (Verb == TEXT("Set")) CC->SetStatValue(K, float(Arg));
	else
	{
		if (Verb == TEXT("Mod") && K == TEXT("health")) CC->GetStats().maxHealth += float(Arg);
		CC->SetStatValue(K, V + float(Arg));
	}
	return 0;
}

// The level from which the Tribunal assassins attack sleepers.
constexpr int32 kAssassinLevel = 15;

// Scenery is placed fixed, and the engine will not move what is fixed: it is let loose when a script first moves it.
void LetMove(AActor* A)
{
	if (USceneComponent* Root = A->GetRootComponent(); Root && Root->Mobility != EComponentMobility::Movable) Root->SetMobility(EComponentMobility::Movable);
}

// Where a reference stands: actors have their origin at the feet, the player's pawn at its middle.
FVector ScriptPoint(const AActor* A)
{
	const ACharacter* C = Cast<ACharacter>(A);
	return C && C->IsPlayerControlled() ? A->GetActorLocation() - FVector(0, 0, C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) : A->GetActorLocation();
}

// Functions handled here, by table index (looked up once).
struct FIds
{
	ash::script::FunctionId MessageBox, GetButtonPressed, MenuMode, Enable, Disable, GetDisabled, OnActivate, Activate,
		Lock, Unlock, GetLocked, Journal, SetJournalIndex, GetJournalIndex, GetPCCell, CellChanged, GetDistance, GetPos,
		SetPos, GetSecondsPassed;
	FIds()
	{
		using ash::script::functionId;
		MessageBox = functionId("MessageBox"); GetButtonPressed = functionId("GetButtonPressed"); MenuMode = functionId("MenuMode");
		Enable = functionId("Enable"); Disable = functionId("Disable"); GetDisabled = functionId("GetDisabled");
		OnActivate = functionId("OnActivate"); Activate = functionId("Activate");
		Lock = functionId("Lock"); Unlock = functionId("Unlock"); GetLocked = functionId("GetLocked");
		Journal = functionId("Journal"); SetJournalIndex = functionId("SetJournalIndex"); GetJournalIndex = functionId("GetJournalIndex");
		GetPCCell = functionId("GetPCCell"); CellChanged = functionId("CellChanged"); GetDistance = functionId("GetDistance");
		GetPos = functionId("GetPos"); SetPos = functionId("SetPos"); GetSecondsPassed = functionId("GetSecondsPassed");
	}
};
const FIds& Ids()
{
	static const FIds I;
	return I;
}
}  // namespace

// ---------------------------------------------------------------------------------------------
// Host

class FAshUnrealHost : public ash::script::Host
{
public:
	explicit FAshUnrealHost(UAshScriptSubsystem& InS) : S(InS) {}

	UWorld* World() const
	{
		UGameInstance* GI = S.GetGameInstance();
		return GI ? GI->GetWorld() : nullptr;
	}
	APawn* Player() const
	{
		UWorld* W = World();
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		return PC ? PC->GetPawn() : nullptr;
	}
	AActor* ActorOf(RefHandle H) const
	{
		if (H.id == PlayerHandle) return Player();
		UAshReferenceComponent* R = S.RefOf(H.id);
		return R ? R->GetOwner() : nullptr;
	}
	// Every component of the same reference (a light's mesh and its point light).
	TArray<UAshReferenceComponent*> Parts(RefHandle H) const
	{
		TArray<UAshReferenceComponent*> Out;
		UAshReferenceComponent* R = S.RefOf(H.id);
		if (!R) return Out;
		if (UAshReferenceSubsystem* Reg = UAshReferenceSubsystem::Get(R))
			for (UAshReferenceComponent* C : Reg->Find(R->BaseId))
				if (C->Key() == R->Key()) Out.Add(C);
		if (Out.IsEmpty()) Out.Add(R);
		return Out;
	}

	bool getGlobal(std::string_view Name, double& Out) override
	{
		const std::string L = Lower(Name);
		UAshClockSubsystem* Clock = S.GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
		if (Clock && L == "gamehour") { Out = Clock->GetHour(); return true; }
		if (Clock && L == "dayspassed") { Out = Clock->GetDay(); return true; }
		if (Clock && L == "timescale") { Out = Clock->TimeScale; return true; }
		auto It = S.Globals.find(L);
		if (It == S.Globals.end()) return false;
		Out = It->second;
		return true;
	}
	bool setGlobal(std::string_view Name, double V) override
	{
		const std::string L = Lower(Name);
		UAshClockSubsystem* Clock = S.GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
		if (Clock && L == "gamehour") { Clock->SetHour(float(V)); return true; }
		if (Clock && L == "timescale") { Clock->TimeScale = float(V); return true; }
		auto It = S.Globals.find(L);
		if (It == S.Globals.end()) return false;
		It->second = S.Db->wholeGlobal(L) ? std::trunc(V) : V;
		return true;
	}
	RefHandle findRef(std::string_view Id) override
	{
		const std::string L = Lower(Id);
		if (L == "player") return RefHandle{PlayerHandle};
		UWorld* W = World();
		UAshReferenceSubsystem* Reg = W ? UAshReferenceSubsystem::Get(W) : nullptr;
		if (!Reg) return {};
		const TArray<UAshReferenceComponent*> Found = Reg->Find(FName(*ToF(L)));
		if (Found.Num()) return RefHandle{S.HandleOf(Found[0])};
		UAshReferenceComponent* Away = S.Offstage(ToF(L));
		return Away ? RefHandle{S.HandleOf(Away)} : RefHandle{};
	}
	ash::script::Locals* localsOf(RefHandle H) override
	{
		UAshReferenceComponent* R = S.RefOf(H.id);
		return R ? S.LocalsOf(R) : nullptr;
	}
	void diagnostic(const ash::script::Diagnostic& D) override
	{
		if (D.severity == ash::script::Severity::Error)
			UE_LOG(LogAshScript, Warning, TEXT("%s:%d: %s"), *ToF(D.script), D.line, *ToF(D.message))
		else
			UE_LOG(LogAshScript, Verbose, TEXT("%s:%d: %s"), *ToF(D.script), D.line, *ToF(D.message));
	}

	// With Ash.Scripts time: what each function costs, until it is asked for again.
	struct FSpent { double Seconds = 0.0; int32 Calls = 0; };
	TMap<int32, FSpent> Spent;
	double LoopSeconds = 0.0;
	int32 LoopFrames = 0, LoopHidden = 0, LoopRuns = 0;
	bool bTimed = false;

	double call(const CallInfo& C, std::span<const Value> Args) override
	{
		if (!bTimed) return Carry(C, Args);
		const double T0 = FPlatformTime::Seconds();
		const double Out = Carry(C, Args);
		FSpent& One = Spent.FindOrAdd(int32(C.fn));
		One.Seconds += FPlatformTime::Seconds() - T0;
		++One.Calls;
		return Out;
	}

	double Carry(const CallInfo& C, std::span<const Value> Args)
	{
		// Asked for by dozens of scripts every frame. First, as the search through everything below for these two took 4.5 ms a frame
		// in Balmora.
		static const ash::script::FunctionId NoSave = ash::script::functionId("DontSaveObject"), WeatherNow = ash::script::functionId("GetCurrentWeather");
		if (C.fn == NoSave)
		{
			UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>();
			if (const UAshReferenceComponent* R = C.self.id != PlayerHandle && Kept ? S.RefOf(C.self.id) : nullptr) Kept->Unsaved.Add(R->Key());
			return 0;
		}
		if (C.fn == WeatherNow)
		{
			TActorIterator<AAshSky> Sky(World());
			return Sky ? Sky->GetWeather() : 0;
		}
		const FIds& I = Ids();
		const auto Fn = C.fn;
		UAshMessageSubsystem* Messages = S.GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
		const auto Asker = [&C]() { return FString::Printf(TEXT("%s#%llu"), *ToF(C.script), uint64(C.caller.id)); };
		if (Fn == I.MessageBox)
		{
			TArray<FString> Buttons;
			for (size_t K = 1; K < Args.size(); ++K) Buttons.Add(ArgString(Args, K));
			if (Messages) Messages->Show(ArgString(Args, 0), Buttons, Asker());
			return 0;
		}
		if (Fn == I.GetButtonPressed) return Messages ? Messages->TakeButtonPressed(Asker()) : -1;
		if (Fn == I.MenuMode) return S.IsMenuMode() ? 1 : 0;
		// Sound effects by SOUN id: PlaySound[VP] (2D), PlaySound3D[VP] and PlayLoopSound3D[VP] (at the reference), StopSound,
		// GetSoundPlaying. VP variants take volume and pitch after the id.
		{
			static const ash::script::FunctionId PS = functionId("PlaySound"), PSVP = functionId("PlaySoundVP"), PS3 = functionId("PlaySound3D"),
				PS3VP = functionId("PlaySound3DVP"), PL3 = functionId("PlayLoopSound3D"), PL3VP = functionId("PlayLoopSound3DVP"),
				Stop = functionId("StopSound"), Playing = functionId("GetSoundPlaying");
			if (Fn == PS || Fn == PSVP || Fn == PS3 || Fn == PS3VP || Fn == PL3 || Fn == PL3VP || Fn == Stop || Fn == Playing)
			{
				UAshVoiceSubsystem* V = S.GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>();
				UAshReferenceComponent* R = C.self.id == PlayerHandle ? nullptr : S.RefOf(C.self.id);
				const FString Id = ArgString(Args, 0);
				if (!V) return 0;
				if (Fn == Playing) return V->IsEffectPlaying(R, Id) ? 1 : 0;
				if (Fn == Stop) { V->StopEffect(R, Id); return 0; }
				const bool bVP = Fn == PSVP || Fn == PS3VP || Fn == PL3VP;
				const bool b3D = !(Fn == PS || Fn == PSVP);
				V->PlayEffect(b3D ? R : nullptr, Id, bVP ? float(ArgNumber(Args, 1)) : 1.f, bVP ? float(ArgNumber(Args, 2)) : 1.f, Fn == PL3 || Fn == PL3VP);
				return 0;
			}
		}
		// Player switches (M4): Enable/DisablePlayerControls, ...Jumping, ...Fighting, ...Magic, ...ViewSwitch and the
		// Enable*Menu / EnableRest calls that unlock the interface during the opening.
		if (UAshCharacterSubsystem* Ch = S.GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>())
		{
			struct FSwitch { const char* Name; bool UAshCharacterSubsystem::FControls::* Flag; bool bOn; };
			static const FSwitch Switches[] = {
				{"EnablePlayerControls", &UAshCharacterSubsystem::FControls::bControls, true}, {"DisablePlayerControls", &UAshCharacterSubsystem::FControls::bControls, false},
				{"EnablePlayerJumping", &UAshCharacterSubsystem::FControls::bJumping, true}, {"DisablePlayerJumping", &UAshCharacterSubsystem::FControls::bJumping, false},
				{"EnablePlayerFighting", &UAshCharacterSubsystem::FControls::bFighting, true}, {"DisablePlayerFighting", &UAshCharacterSubsystem::FControls::bFighting, false},
				{"EnablePlayerMagic", &UAshCharacterSubsystem::FControls::bMagic, true}, {"DisablePlayerMagic", &UAshCharacterSubsystem::FControls::bMagic, false},
				{"EnablePlayerViewSwitch", &UAshCharacterSubsystem::FControls::bViewSwitch, true}, {"DisablePlayerViewSwitch", &UAshCharacterSubsystem::FControls::bViewSwitch, false},
				{"EnableInventoryMenu", &UAshCharacterSubsystem::FControls::bInventoryMenu, true}, {"EnableMagicMenu", &UAshCharacterSubsystem::FControls::bMagicMenu, true},
				{"EnableMapMenu", &UAshCharacterSubsystem::FControls::bMapMenu, true}, {"EnableStatsMenu", &UAshCharacterSubsystem::FControls::bStatsMenu, true},
				{"EnableRest", &UAshCharacterSubsystem::FControls::bRest, true},
			};
			for (const FSwitch& Sw : Switches)
				if (Fn == functionId(Sw.Name)) { Ch->Controls.*Sw.Flag = Sw.bOn; UE_LOG(LogAshScript, Display, TEXT("%hs"), Sw.Name); return 0; }
		}
		// GetRace <race id>: 1 if the reference (the player: the chosen race) is of that race.
		if (Fn == functionId("GetRace"))
		{
			FString Race;
			if (C.self.id == PlayerHandle)
			{
				if (UAshCharacterSubsystem* Ch = S.GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>()) Race = ToF(Ch->Pc().race);
			}
			else if (UAshReferenceComponent* R = S.RefOf(C.self.id); R && S.World())
				if (const ash::esm::BaseObject* B = S.World()->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())); B && B->actor)
					Race = ToF(B->actor->race);
			return Race.Equals(ArgString(Args, 0), ESearchCase::IgnoreCase) ? 1 : 0;
		}
		// Remastered (spec/rules.md): the Dark Brotherhood does not come for a new character in their sleep.
		if (Fn == functionId("GetPCSleep") && FString(ToF(C.script)).Equals(TEXT("dbattackScript"), ESearchCase::IgnoreCase))
			if (const UAshCharacterSubsystem* Ch = S.GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
				Ch && const_cast<UAshCharacterSubsystem*>(Ch)->Pc().level < kAssassinLevel) return 0;
		{
			static const ash::script::FunctionId Become = functionId("BecomeWerewolf"), Undo = functionId("UndoWerewolf"), IsWolf = functionId("IsWerewolf"),
				Kills = functionId("GetWerewolfKills"), Leap = functionId("SetWerewolfAcrobatics");
			if (Fn == Become || Fn == Undo || Fn == IsWolf || Fn == Kills || Fn == Leap)
			{
				UGameInstance* GI = S.GetGameInstance();
				if (Fn == Kills) return AshWerewolf::Kills(GI);
				if (Fn == Leap) return 0;  // the beast's leap comes with its shape
				const bool bPlayer = C.self.id == 1;
				UAshReferenceComponent* Who = bPlayer ? nullptr : const_cast<UAshReferenceComponent*>(S.RefOf(C.self.id));
				if (!bPlayer && !Who) return 0;
				if (Fn == IsWolf) return AshWerewolf::Is(GI, Who) ? 1 : 0;
				AshWerewolf::Set(GI, Who, Fn == Become);
				return 0;
			}
		}
		// AI packages (spec/script-runtime.md): AIWander range ..., AITravel x y z, AIEscort target hours x y z, AIFollow
		// target hours x y z, GetAIPackageDone, GetCurrentAIPackage. Hours of game time at timescale 30 = 120 s each (I).
		{
			static const ash::script::FunctionId Wander = functionId("AIWander"), Travel = functionId("AITravel"), Escort = functionId("AIEscort"),
				Follow = functionId("AIFollow"), FollowCell = functionId("AIFollowCell"),
				EscortCell = functionId("AIEscortCell"), Done = functionId("GetAIPackageDone"), Current = functionId("GetCurrentAIPackage");
			if (Fn == Wander || Fn == Travel || Fn == Escort || Fn == Follow || Fn == FollowCell || Fn == EscortCell || Fn == Done || Fn == Current)
			{
				AActor* A = ActorOf(C.self);
				UAshWanderComponent* Ai = A ? A->FindComponentByClass<UAshWanderComponent>() : nullptr;
				// Orders to someone elsewhere are still kept; only questions about them need them here.
				if (!Ai && (Fn == Done || Fn == Current)) return Fn == Current ? -1 : 0;
				if (Fn == Done) return Ai->IsPackageDone() ? 1 : 0;
				if (Fn == Current) return Ai->PackageCode();
				auto Point = [&](size_t I) { return FVector(ArgNumber(Args, I), -ArgNumber(Args, I + 1), ArgNumber(Args, I + 2)) * UnitScale; };
				const UAshReferenceComponent* Ordered = S.RefOf(C.self.id);
				if (Fn == Wander || Fn == Travel) AshCompanions::Dismissed(Ordered);
				UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>();
				auto Keep = [&](const FString& Order) { if (Kept && Ordered) Kept->Orders.Add(Ordered->Key(), Order); };
				auto Spot = [](const FVector& V) { return FString::Printf(TEXT("%f %f %f"), V.X, V.Y, V.Z); };
				if (Fn == Wander)
				{
					const float Range = float(ArgNumber(Args, 0)) * UnitScale, Time = float(ArgNumber(Args, 1)) * 120.f;
					if (Ai) Ai->AiWander(Range, Time);
					Keep(FString::Printf(TEXT("W %f %f"), Range, Time));
				}
				else if (Fn == Travel) { if (Ai) Ai->AiTravel(Point(0)); Keep(TEXT("T ") + Spot(Point(0))); }
				else
				{
					AActor* Who = ActorOf(findRef(Args.size() && Args[0].isString ? Args[0].text : std::string_view("player")));
					// The ...Cell forms name a cell before the hours.
					const size_t Hours = Fn == FollowCell || Fn == EscortCell ? 2 : 1;
					const bool bEscort = Fn == Escort || Fn == EscortCell;
					const FVector End = Point(Hours + 1);
					if (Ai && bEscort) Ai->AiEscort(Who, End);
					const FString EndCell = Hours == 2 && Args.size() > 1 && Args[1].isString ? FString(UTF8_TO_TCHAR(std::string(Args[1].text).c_str())) : FString();
					if (Ai && !bEscort) Ai->AiFollow(Who, float(ArgNumber(Args, Hours)) * 120.f, End, EndCell);
					const FString Whom = Args.size() && Args[0].isString ? FString(UTF8_TO_TCHAR(std::string(Args[0].text).c_str())) : FString(TEXT("player"));
					Keep(bEscort ? TEXT("E ") + Spot(End) + TEXT(" ") + Whom : FString::Printf(TEXT("F %f %s %s"), ArgNumber(Args, Hours), *Spot(End), *Whom) + (EndCell.IsEmpty() ? FString() : TEXT("@") + EndCell));
					AshCompanions::Ordered(Ordered, Who, bEscort, bEscort ? End : FVector::ZeroVector);
				}
				return 0;
			}
		}
		// Rotate / Move (local axes) / MoveWorld axis units-per-second, each frame; SetAtStart: back to the placed transform.
		{
			static const ash::script::FunctionId Rot = functionId("Rotate"), Mv = functionId("Move"), MvW = functionId("MoveWorld"), AtStart = functionId("SetAtStart"),
				RotW = functionId("RotateWorld");
			if (Fn == Rot || Fn == RotW || Fn == Mv || Fn == MvW || Fn == AtStart)
			{
				AActor* A = ActorOf(C.self);
				UWorld* W = World();
				if (!A || !W) return 0;
				if (Fn == AtStart)
				{
					if (const FTransform* T = S.StartTransforms.Find(A)) A->SetActorTransform(*T);
					if (UAshReferenceComponent* Own = A->FindComponentByClass<UAshReferenceComponent>())
						if (UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>())
						{
							Own->Angles = Own->StartAngles;
							Own->PutAt = A->GetActorTransform();
							AshStray::Forget(*Kept, Own->Key());
							Kept->Posed.Remove(Own->Key());
							Kept->PosedAngles.Remove(Own->Key());
						}
					return 0;
				}
				S.StartTransforms.FindOrAdd(A, A->GetActorTransform());
				LetMove(A);
				const FString Axis = ArgString(Args, 0).ToLower();
				const double Amount = ArgNumber(Args, 1) * W->GetDeltaSeconds();
				const int32 Ax = Axis == TEXT("x") ? 0 : Axis == TEXT("y") ? 1 : 2;
				if (Fn == Rot || Fn == RotW)
				{
					// Degrees about the original x, y or z axis, the same way round as a placement's angles (AshUnits::Rotation
					// of refRotationMatrix): with y mirrored, only y comes out reversed.
					const FVector AxisVec = Ax == 0 ? FVector::XAxisVector : Ax == 1 ? FVector::YAxisVector : FVector::ZAxisVector;
					const double Deg = Ax == 1 ? -Amount : Amount;
					if (Fn == RotW) A->AddActorWorldRotation(FQuat(AxisVec, FMath::DegreesToRadians(Deg)));
					else A->AddActorLocalRotation(FQuat(AxisVec, FMath::DegreesToRadians(Deg)));
					if (UAshReferenceComponent* Own = A->FindComponentByClass<UAshReferenceComponent>())
						Own->Angles[Ax] = FRotator::ClampAxis(Own->Angles[Ax] + Amount);
				}
				else
				{
					FVector D = FVector::ZeroVector;
					D[Ax] = (Ax == 1 ? -Amount : Amount) * UnitScale;
					if (Fn == Mv) A->AddActorLocalOffset(D); else A->AddActorWorldOffset(D);
				}
				if (const UAshReferenceComponent* Own = A->FindComponentByClass<UAshReferenceComponent>())
					if (UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>())
					{
						Kept->Posed.Add(Own->Key(), A->GetActorTransform());
						Kept->PosedAngles.Add(Own->Key(), Own->Angles);
						AAshWorldStreamer::Crossed(A);
					}
				return 0;
			}
		}
		{
			static const ash::script::FunctionId Run = functionId("ForceRun"), NoRun = functionId("ClearForceRun"), Sneak = functionId("ForceSneak"),
				NoSneak = functionId("ClearForceSneak");
			if (Fn == Run || Fn == NoRun || Fn == Sneak || Fn == NoSneak)
			{
				AActor* A = ActorOf(C.self);
				if (UAshWanderComponent* Walker = A ? A->FindComponentByClass<UAshWanderComponent>() : nullptr)
				{
					if (Fn == Run || Fn == NoRun) Walker->bForceRun = Fn == Run;
					else Walker->bForceSneak = Fn == Sneak;
				}
				return 0;
			}
		}
		if (Fn == functionId("RaiseRank") || Fn == functionId("LowerRank"))
		{
			const UAshReferenceComponent* Who = S.RefOf(C.self.id);
			UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>();
			const ash::esm::BaseObject* B = Who ? S.Db->findBase(TCHAR_TO_UTF8(*Who->BaseId.ToString())) : nullptr;
			if (Kept && B && B->actor)
			{
				TMap<FString, float>& Changed = Kept->StatChanges.FindOrAdd(Who->Key());
				const float Now = Changed.Contains(TEXT("rank")) ? Changed[TEXT("rank")] : float(B->actor->stats.rank);
				Changed.Add(TEXT("rank"), FMath::Max(0.f, Now + (Fn == functionId("RaiseRank") ? 1.f : -1.f)));
			}
			return 0;
		}
		if (Fn == functionId("GetParalysis") || Fn == functionId("GetChameleon"))
		{
			const UAshMagicSubsystem* Mg = S.GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
			const UAshReferenceComponent* Who = C.self.id == PlayerHandle ? nullptr : S.RefOf(C.self.id);
			return Mg ? Mg->Total(Fn == functionId("GetParalysis") ? ash::magic::fx::Paralyze : ash::magic::fx::Chameleon, Who) : 0;
		}
		// GetStandingPC: 1 if the player stands on this reference (a trace below the player hits one of its actors).
		if (Fn == functionId("GetStandingPC"))
		{
			UWorld* W = World();
			APawn* P = W && W->GetFirstPlayerController() ? W->GetFirstPlayerController()->GetPawn() : nullptr;
			if (!P) return 0;
			FHitResult Hit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(AshStandingPC), false, P);
			const FVector From = P->GetActorLocation();
			if (!W->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 150), ECC_Visibility, Q) || !Hit.GetActor()) return 0;
			for (UAshReferenceComponent* Part : Parts(C.self))
				if (Part->GetOwner() == Hit.GetActor()) return 1;
			return 0;
		}
		if (Fn == functionId("Fall"))
		{
			if (AActor* A = ActorOf(C.self))
				if (UAshWanderComponent* Wc = A->FindComponentByClass<UAshWanderComponent>()) Wc->StartFall();
			return 0;
		}
		// Character creation (M4): the opening scripts open each menu and wait for MenuMode to drop.
		if (Fn == functionId("EnableNameMenu") || Fn == functionId("EnableRaceMenu") || Fn == functionId("EnableClassMenu")
			|| Fn == functionId("EnableBirthMenu") || Fn == functionId("EnableStatReviewMenu"))
		{
			if (UAshCharacterSubsystem* Ch = S.GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>())
				Ch->OpenMenu(Fn == functionId("EnableNameMenu") ? EAshChargenMenu::Name : Fn == functionId("EnableRaceMenu") ? EAshChargenMenu::Race
					: Fn == functionId("EnableClassMenu") ? EAshChargenMenu::Class : Fn == functionId("EnableBirthMenu") ? EAshChargenMenu::Birthsign
					: EAshChargenMenu::Review);
			return 0;
		}
		if (Fn == I.Enable || Fn == I.Disable)
		{
			UE_LOG(LogAshScript, Verbose, TEXT("%s %s (from %s:%d)"), Fn == I.Disable ? TEXT("Disable") : TEXT("Enable"), *GetNameSafe(ActorOf(C.self)), *ToF(C.script), C.line);
			const UAshInventorySubsystem* Inv = S.GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
			for (UAshReferenceComponent* P : Parts(C.self))
				if (!(Inv && Inv->IsCarried(P))) P->SetDisabled(Fn == I.Disable);  // a picked-up item stays out of the world
			return 0;
		}
		if (Fn == I.GetDisabled)
		{
			UAshReferenceComponent* R = S.RefOf(C.self.id);
			return R && R->IsDisabled() ? 1 : 0;
		}
		if (Fn == I.OnActivate)
		{
			S.ActivationAsked.Add(C.self.id);
			return S.ActivationThisFrame.Contains(C.self.id) ? 1 : 0;
		}
		if (Fn == I.Activate)
		{
			if (UAshReferenceComponent* R = S.RefOf(C.self.id)) S.DefaultActivate(R);
			return 0;
		}
		if (Fn == I.Lock || Fn == I.Unlock || Fn == I.GetLocked)
		{
			AActor* A = ActorOf(C.self);
			UAshDoorComponent* D = A ? A->FindComponentByClass<UAshDoorComponent>() : nullptr;
			if (!D)
			{
				// A container: the lock as placed, or what has changed it since.
				UAshReferenceComponent* R = S.RefOf(C.self.id);
				UAshReferenceState* State = S.GetGameInstance()->GetSubsystem<UAshReferenceState>();
				if (!R || !State) return 0;
				const int32* Now = State->Locks.Find(R->Key());
				const int32 Level = Now ? *Now : R->LockLevel;
				if (Fn == I.GetLocked) return Level > 0 ? 1 : 0;
				State->Locks.Add(R->Key(), Fn == I.Unlock ? 0 : FMath::Max(1, int32(Args.size() ? ArgNumber(Args, 0) : FMath::Max(R->LockLevel, 1))));
				return 0;
			}
			if (Fn == I.GetLocked) return D->IsLocked() ? 1 : 0;
			D->SetLock(Fn == I.Unlock ? 0 : FMath::Max(1, int32(Args.size() ? ArgNumber(Args, 0) : FMath::Max(D->LockLevel, 1))));
			return 0;
		}
		if (Fn == I.Journal || Fn == I.SetJournalIndex)
		{
			const FString Quest = ArgString(Args, 0).ToLower();
			const int32 Index = int32(ArgNumber(Args, 1));
			int32& Cur = S.Journal.FindOrAdd(Quest);
			if (Fn == I.SetJournalIndex) Cur = Index;
			else
			{
				// A number below what the quest has reached is written down all the same, but the quest does not go back. Nothing is written twice.
				const bool bFurther = Index > Cur || Cur == 0;
				if (bFurther) Cur = Index;
				if (UAshDialogueSubsystem* Dl = S.GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>()) Dl->AddJournalEntry(Quest, Index);
				else if (Messages && bFurther) Messages->Show(TEXT("Your journal has been updated."));
			}
			UE_LOG(LogAshScript, Display, TEXT("Journal %s = %d"), *Quest, Cur);
			AshLua::Quest(Quest, Cur);
			return 0;
		}
		if (Fn == I.GetJournalIndex)
		{
			const int32* V = S.Journal.Find(ArgString(Args, 0).ToLower());
			return V ? *V : 0;
		}
		if (Fn == I.GetPCCell)
			return S.PlayerCellName().StartsWith(ArgString(Args, 0), ESearchCase::IgnoreCase) ? 1 : 0;
		if (Fn == I.CellChanged) return S.bCellChanged ? 1 : 0;
		if (Fn == I.GetDistance)
		{
			AActor* A = ActorOf(C.self);
			AActor* B = ActorOf(findRef(Args.size() && Args[0].isString ? Args[0].text : std::string_view("player")));
			return A && B ? FVector::Dist(ScriptPoint(A), ScriptPoint(B)) / UnitScale : 1e9;
		}
		if (Fn == I.GetPos || Fn == I.SetPos)
		{
			AActor* A = ActorOf(C.self);
			if (!A) return 0;
			const FString Axis = ArgString(Args, 0).ToLower();
			FVector L = A->GetActorLocation();
			double* Comp = Axis == TEXT("x") ? &L.X : Axis == TEXT("y") ? &L.Y : &L.Z;
			const double Sign = Axis == TEXT("y") ? -1.0 : 1.0;  // original y is Unreal -y (docs/units.md)
			// Height is from the feet.
			const double Lift = Axis == TEXT("z") ? A->GetActorLocation().Z - ScriptPoint(A).Z : 0.0;
			if (Fn == I.GetPos) return (*Comp - Lift) * Sign / UnitScale;
			*Comp = ArgNumber(Args, 1) * Sign * UnitScale + Lift;
			S.StartTransforms.FindOrAdd(A, A->GetActorTransform());  // for SetAtStart
			UE_LOG(LogAshScript, Verbose, TEXT("SetPos %s %s %.0f (from %s:%d)"), *GetNameSafe(A), *Axis, ArgNumber(Args, 1), *ToF(C.script), C.line);
			LetMove(A);
			A->SetActorLocation(L, false, nullptr, ETeleportType::TeleportPhysics);
			// It stays there when its place is left and entered again, and in a save.
			if (UAshReferenceComponent* Own = A->FindComponentByClass<UAshReferenceComponent>())
				if (UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>())
				{
					AshStray::Forget(*Kept, Own->Key());
					Own->PutAt = A->GetActorTransform();
					Kept->Posed.Add(Own->Key(), A->GetActorTransform());
					Kept->PosedAngles.Add(Own->Key(), Own->Angles);
					if (Axis != TEXT("z")) AAshWorldStreamer::Crossed(A);
				}
			return 0;
		}
		// Items (M3): the player's inventory, or a container's or actor's (built from its record on first use).
		if (Fn == functionId("AddItem") || Fn == functionId("RemoveItem") || Fn == functionId("GetItemCount"))
		{
			UAshInventorySubsystem* Inv = S.GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
			if (!Inv) return 0;
			UAshReferenceComponent* R = C.self.id == PlayerHandle ? nullptr : S.RefOf(C.self.id);
			if (C.self.id != PlayerHandle && !R) return 0;
			ash::items::Inventory& Items = Inv->InventoryOf(R);
			const std::string Item = TCHAR_TO_UTF8(*ArgString(Args, 0).ToLower());
			if (Fn == functionId("GetItemCount")) return double(Items.count(Item));
			const int32 Count = FMath::Max(0, int32(ArgNumber(Args, 1)));
			if (Fn == functionId("AddItem")) Items.add(Item, Count);
			else Items.remove(Item, Count);
			if (R && R->GetOwner() && !(Fn == functionId("GetItemCount"))) AshDress(R->GetOwner());  // they change if it is better, or gone
			UE_LOG(LogAshScript, Display, TEXT("%s %d %hs %s %s"), Fn == functionId("AddItem") ? TEXT("AddItem") : TEXT("RemoveItem"), Count, Item.c_str(),
				Fn == functionId("AddItem") ? TEXT("to") : TEXT("from"), R ? *R->BaseId.ToString() : TEXT("player"));
			return 0;
		}
		// Stats (M5): Get<Stat>, Set<Stat>, Mod<Stat>, ModCurrent<Stat> and GetHealthGetRatio, where the stat is health,
		// magicka, fatigue, an attribute or a skill (spec/script-runtime.md). The player's numbers live in the combat
		// subsystem (health, magicka, fatigue) and the character (attributes, skills); an actor's in its combat component.
		{
			const FString Name = FString(UTF8_TO_TCHAR(ash::script::functionName(Fn)));
			FString Verb, Stat;
			for (const TCHAR* V : {TEXT("ModCurrent"), TEXT("Get"), TEXT("Set"), TEXT("Mod")})
				if (Name.StartsWith(V, ESearchCase::IgnoreCase)) { Verb = V; Stat = Name.RightChop(FCString::Strlen(V)); break; }
			if (Name.Equals(TEXT("GetHealthGetRatio"), ESearchCase::IgnoreCase)) { Verb = TEXT("Ratio"); Stat = TEXT("Health"); }
			if (Name.Equals(TEXT("GetStat"), ESearchCase::IgnoreCase)) { Verb = TEXT("Get"); Stat = ArgString(Args, 0); }
			if (!Verb.IsEmpty() && IsStatName(Stat) && C.self.id != PlayerHandle && !ActorOf(C.self))
				return AwayStat(S, S.RefOf(C.self.id), Verb, Stat, Args.size() ? ArgNumber(Args, 0) : 0.0);
			if (!Verb.IsEmpty() && IsStatName(Stat))
				return StatFunction(S, C.self.id == PlayerHandle ? nullptr : ActorOf(C.self), Verb, Stat, Args.size() ? ArgNumber(Args, 0) : 0.0);
		}
		// Combat (M5): StartCombat target, StopCombat, GetDeadCount id, OnDeath, OnMurder, OnKnockout, GetAttacked, Resurrect,
		// GetWeaponDrawn, HasItemEquipped id, Equip id, GetTarget id.
		if (Fn == functionId("StartCombat") || Fn == functionId("StopCombat") || Fn == functionId("Resurrect") || Fn == functionId("GetAttacked")
			|| Fn == functionId("OnDeath") || Fn == functionId("OnMurder") || Fn == functionId("OnKnockout") || Fn == functionId("GetTarget"))
		{
			AActor* A = ActorOf(C.self);
			UAshCombatComponent* CC = A ? A->FindComponentByClass<UAshCombatComponent>() : nullptr;
			UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(S.GetGameInstance()->GetWorld());
			if (Fn == functionId("OnDeath") || Fn == functionId("OnMurder"))
			{
				UAshReferenceComponent* R = S.RefOf(C.self.id);
				return CS && R && CS->SeeDeath(R->Key(), Fn == functionId("OnMurder")) ? 1 : 0;
			}
			if (Fn == functionId("OnKnockout"))
			{
				if (C.self.id == PlayerHandle) return CS && CS->SeeKnockout() ? 1 : 0;
				if (!CC || !CC->bKnockedOut) return 0;
				CC->bKnockedOut = false;
				return 1;
			}
			if (!CC)
			{
				// Told to fight while elsewhere: they will when the player finds them.
				const UAshReferenceComponent* Gone = S.RefOf(C.self.id);
				UAshReferenceState* Kept = S.GetGameInstance()->GetSubsystem<UAshReferenceState>();
				if (!Gone || !Kept) return 0;
				if (Fn == functionId("StartCombat")) AshCompanions::Hunt(Gone->Key());
				else if (Fn == functionId("StopCombat")) AshCompanions::Hunters().Remove(Gone->Key());
				else if (Fn == functionId("Resurrect") && Kept->Dead.Contains(Gone->Key()))
				{
					// Alive again, in their place, when the player comes there next.
					Kept->Dead.Remove(Gone->Key());
					Kept->Health.Remove(Gone->Key());
					Kept->DiedAt.Remove(Gone->Key());
					Kept->Posed.Remove(Gone->Key());
					Kept->Slack.Remove(Gone->Key());
				}
				return 0;
			}
			AActor* Other = ActorOf(findRef(Args.size() && Args[0].isString ? Args[0].text : std::string_view("player")));
			if (Fn == functionId("GetAttacked")) return CC->bWasHit || CC->IsFighting() ? 1 : 0;
			if (Fn == functionId("GetTarget")) return Other && (CC->IsDead() ? CC->FoughtLast() : CC->IsFighting() ? CC->GetTarget() : nullptr) == Other ? 1 : 0;
			if (Fn == functionId("StartCombat")) { UE_LOG(LogAshScript, Display, TEXT("StartCombat %s -> %s"), *GetNameSafe(A), *GetNameSafe(Other)); CC->StartCombat(Other, true); }
			else if (Fn == functionId("StopCombat"))
			{
				if (const UAshReferenceComponent* Own = S.RefOf(C.self.id)) AshCompanions::Hunters().Remove(Own->Key());
				CC->StopCombat();
			}
			else CC->Resurrect();
			return 0;
		}
		if (Fn == functionId("GetDeadCount"))
		{
			const UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(S.GetGameInstance()->GetWorld());
			return CS ? CS->DeadCount(ArgString(Args, 0)) : 0;
		}
		if (Fn == functionId("GetWeaponDrawn"))
		{
			const UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(S.GetGameInstance()->GetWorld());
			if (C.self.id == PlayerHandle) return CS && CS->IsWeaponReady() ? 1 : 0;
			AActor* A = ActorOf(C.self);
			const UAshCombatComponent* CC = A ? A->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return CC && CC->IsFighting() ? 1 : 0;
		}
		if (Fn == functionId("HasItemEquipped") || Fn == functionId("Equip"))
		{
			UAshInventorySubsystem* Inv = S.GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
			if (!Inv) return 0;
			if (C.self.id != PlayerHandle)
			{
				// Others wear the best of what they carry: having it is wearing it (I).
				UAshReferenceComponent* Npc = S.RefOf(C.self.id);
				if (!Npc) return 0;
				const std::string Asked = TCHAR_TO_UTF8(*ArgString(Args, 0).ToLower());
				if (Inv->InventoryOf(Npc).count(Asked) <= 0) return 0;
				// Of weapons they hold one.
				UAshCombatComponent* Arms = Npc->GetOwner() ? Npc->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
				const ash::esm::BaseObject* Thing = S.Db->findItem(Asked);
				if (Fn == functionId("Equip"))
				{
					// Worn from now on, better or not, until it is gone or another is ordered in its place.
					UAshReferenceState* State = UAshReferenceState::Get(&S);
					if (!State || !Thing || !Thing->wearable) return 0;
					const FString Mine = TEXT("told|") + Npc->Key() + TEXT("|");
					for (auto It = State->Flags.CreateIterator(); It; ++It)
						if (It->StartsWith(Mine))
							if (const ash::esm::BaseObject* Old = S.Db->findItem(TCHAR_TO_UTF8(*It->Mid(Mine.Len()))); !Old || !Old->wearable || (Old->wearable->armor == Thing->wearable->armor && Old->wearable->type == Thing->wearable->type)) It.RemoveCurrent();
					State->Flags.Add(Mine + UTF8_TO_TCHAR(Asked.c_str()));
					AshDress(Npc->GetOwner());
					return 0;
				}
				if (Thing && Thing->wearable && Arms && !Arms->bCreature)
				{
					if (!Thing->wearable->armor && (Thing->wearable->type == 8 || Thing->wearable->type == 9)) return 1;  // rings and amulets are not chosen among
					for (const FString& Id : AshOutfit(*Npc)) if (ash::items::kindOf(TCHAR_TO_UTF8(*Id.ToLower())) == Asked) return 1;
					return 0;
				}
				if (Arms && Thing && Thing->weapon) return ash::items::kindOf(TCHAR_TO_UTF8(*Arms->WeaponId().ToLower())) == Asked ? 1 : 0;
				return 1;
			}
			if (Fn == functionId("Equip")) { Inv->Equip(ArgString(Args, 0)); return 0; }
			return Inv->IsKindEquipped(ArgString(Args, 0)) ? 1 : 0;
		}
		// Crime (M5): the bounty is the crime level (GetPCCrimeLevel, SetPCCrimeLevel, ModPCCrimeLevel); the guards'
		// dialogue results call PayFine, PayFineThief and GoToJail.
		if (Fn == functionId("GetPCCrimeLevel") || Fn == functionId("SetPCCrimeLevel") || Fn == functionId("ModPCCrimeLevel")
			|| Fn == functionId("PayFine") || Fn == functionId("PayFineThief") || Fn == functionId("GoToJail"))
		{
			UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(S.GetGameInstance()->GetWorld());
			if (!CS) return 0;
			if (Fn == functionId("GetPCCrimeLevel")) return CS->Bounty;
			if (Fn == functionId("SetPCCrimeLevel")) CS->Bounty = FMath::Max(0, int32(ArgNumber(Args, 0)));
			else if (Fn == functionId("ModPCCrimeLevel")) CS->Bounty = FMath::Max(0, CS->Bounty + int32(ArgNumber(Args, 0)));
			else if (Fn == functionId("PayFine")) CS->PayFine(false);
			else if (Fn == functionId("PayFineThief")) CS->PayFine(true);
			else CS->GoToJail();
			UE_LOG(LogAshScript, Display, TEXT("%s: bounty %d"), UTF8_TO_TCHAR(ash::script::functionName(Fn)), CS->Bounty);
			return 0;
		}
		if (Fn == functionId("Say") || Fn == functionId("SayDone"))
		{
			UAshVoiceSubsystem* V = S.GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>();
			UAshReferenceComponent* R = C.self.id == PlayerHandle ? nullptr : S.RefOf(C.self.id);
			if (!V) return Fn == functionId("SayDone") ? 1 : 0;
			if (Fn == functionId("SayDone")) return V->SayDone(R) ? 1 : 0;
			V->Say(R, ArgString(Args, 0), ArgString(Args, 1));
			return 0;
		}
		if (Fn == functionId("PlayBink"))  // the script runs on; the world waits for the film
		{
			AshFilm::Play(S.GetGameInstance(), ArgString(Args, 0));
			return 0;
		}
		if (Fn == functionId("StreamMusic"))
		{
			if (UAshMusicSubsystem* Music = S.GetGameInstance()->GetSubsystem<UAshMusicSubsystem>()) Music->Stream(ArgString(Args, 0));
			return 0;
		}
		if (Fn == functionId("GetSpell") || Fn == functionId("AddSpell") || Fn == functionId("RemoveSpell"))
		{
			const FString Spell = ArgString(Args, 0).ToLower();
			UAshReferenceComponent* R = S.RefOf(C.self.id);
			const FString Key = C.self.id == PlayerHandle ? FString(TEXT("player")) : R ? R->Key() : FString();
			if (Key.IsEmpty()) return 0;
			if (Fn == functionId("AddSpell")) { S.SpellsAdded.FindOrAdd(Key).Add(Spell); S.SpellsRemoved.FindOrAdd(Key).Remove(Spell); return 0; }
			if (Fn == functionId("RemoveSpell")) { S.SpellsRemoved.FindOrAdd(Key).Add(Spell); S.SpellsAdded.FindOrAdd(Key).Remove(Spell); return 0; }
			if (const TSet<FString>* Rm = S.SpellsRemoved.Find(Key); Rm && Rm->Contains(Spell)) return 0;
			if (const TSet<FString>* Ad = S.SpellsAdded.Find(Key); Ad && Ad->Contains(Spell)) return 1;
			if (C.self.id == PlayerHandle)  // what race, birthsign and class gave
				if (const UAshMagicSubsystem* Known = S.GetGameInstance()->GetSubsystem<UAshMagicSubsystem>())
					for (const FString& Id : Known->KnownSpells())
						if (Id.Equals(Spell, ESearchCase::IgnoreCase)) return 1;
			const ash::esm::BaseObject* B = R ? S.Db->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
			if (B && B->actor)
				for (const std::string& Sp : AshSpellsOf(*S.Db, *B))
					if (FString(UTF8_TO_TCHAR(Sp.c_str())).Equals(Spell, ESearchCase::IgnoreCase)) return 1;
			return 0;
		}
		if (Fn == functionId("Cast") || Fn == functionId("GetSpellEffects") || Fn == functionId("GetEffect"))
		{
			UAshMagicSubsystem* Mg = S.GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
			UAshReferenceComponent* R = S.RefOf(C.self.id);
			const bool bPlayer = C.self.id == PlayerHandle;
			if (!Mg || (!R && !bPlayer)) return 0;
			const FString What = ArgString(Args, 0);
			if (Fn == functionId("GetSpellEffects")) return Mg->Affected(bPlayer ? nullptr : R, What) ? 1 : 0;
			if (Fn == functionId("GetEffect"))
			{
				const FString Name = What.StartsWith(TEXT("sEffect")) ? What.RightChop(7) : What;
				for (int32 E = 0; E < 143; ++E)
					if (FString(UTF8_TO_TCHAR(ash::magic::effectName(E))).Replace(TEXT(" "), TEXT("")).Equals(Name, ESearchCase::IgnoreCase))
						return Mg->Total(E, bPlayer ? nullptr : R) > 0.f ? 1 : 0;
				return 0;
			}
			const FString Target = ArgString(Args, 1);
			if (Target.Equals(TEXT("player"), ESearchCase::IgnoreCase)) Mg->ScriptCast(nullptr, What);
			else
				for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
					if (It->GetWorld() == S.GetGameInstance()->GetWorld() && !It->IsAdded() && It->BaseId.ToString().Equals(Target, ESearchCase::IgnoreCase))
					{
						Mg->ScriptCast(It->GetOwner(), What, R ? R->GetOwner() : nullptr);
						break;
					}
			return 0;
		}
		if (Fn == functionId("ShowRestMenu"))  // beds
		{
			const UAshInventorySubsystem* Inv = S.GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
			// Somebody else's may be slept in at one's own risk (B-073).
			const bool bOthers = Inv && C.self.id != PlayerHandle && !Inv->TheftOwner(S.RefOf(C.self.id)).IsEmpty();
			if (UAshServicesSubsystem* Sv = S.GetGameInstance()->GetSubsystem<UAshServicesSubsystem>())
			{
				Sv->Close();
				Sv->bInBed = true;
				Sv->bOthersBed = bOthers;
				if (!Sv->Open(TEXT("Rest"))) Sv->bInBed = Sv->bOthersBed = false;
			}
			return 0;
		}
		{
			double Result = 0;
			if (AshWorldFunction(S, FString(UTF8_TO_TCHAR(ash::script::functionName(Fn))), S.RefOf(C.self.id), C.self.id == PlayerHandle, Args, Result)) return Result;
			if (AshMoreFunction(S, FString(UTF8_TO_TCHAR(ash::script::functionName(Fn))), S.RefOf(C.self.id), C.self.id == PlayerHandle, Args, Result)) return Result;
		}
		// Dialogue functions (Choice, Goodbye, AddTopic, dispositions, ForceGreeting, factions).
		if (UAshDialogueSubsystem* Dl = S.GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>())
		{
			double Result = 0;
			if (Dl->HandleCall(UTF8_TO_TCHAR(ash::script::functionName(Fn)), S.RefOf(C.self.id), Args, Result)) return Result;
		}
		// Not yet: counted, logged on the first call (Ash.Scripts lists them).
		const FString Name = UTF8_TO_TCHAR(ash::script::functionName(Fn));
		int32& N = S.Unimplemented.FindOrAdd(Name);
		if (N++ == 0) UE_LOG(LogAshScript, Display, TEXT("Not implemented yet: %s (first from %s)"), *Name, *ToF(C.script));
		return 0;
	}

private:
	UAshScriptSubsystem& S;
};

// ---------------------------------------------------------------------------------------------
// Subsystem

UAshScriptSubsystem::UAshScriptSubsystem() = default;
UAshScriptSubsystem::~UAshScriptSubsystem()
{
	Vm.reset();
	delete Host;
}

UAshScriptSubsystem* UAshScriptSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
}

void UAshScriptSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// The masters are read at start for script sources and globals. A shipped build would bake these into an asset.
	// The ownership check runs first: nothing reads the originals before it passes (docs/architecture.md §3.3).
	UAshDataSubsystem* Data = Collection.InitializeDependency<UAshDataSubsystem>();
	if (Data && !Data->IsOwned() && !GIsEditor) return;  // the game has quit already; the editor keeps its tools working
	const FString DataDir = UAshDataSubsystem::DataDir();
	const double T0 = FPlatformTime::Seconds();
	Db = std::make_unique<ash::esm::WorldDatabase>();
	for (const FString& Master : UAshDataSubsystem::Masters())
	{
		std::string Err;
		const FString Path = FPaths::Combine(DataDir, Master);
		if (!Db->addFile(TCHAR_TO_UTF8(*Path), Err))
			UE_LOG(LogAshScript, Warning, TEXT("Scripts: cannot read %s: %s"), *Path, UTF8_TO_TCHAR(Err.c_str()));
	}
	AshMods::Load(*Db);
	AshRide::AddThings(*Db);
	Library = std::make_unique<ash::script::ScriptLibrary>();
	Library->addDatabase(*Db);
	Library->onError = [](const std::string& What) { UE_LOG(LogAshScript, Warning, TEXT("A script cannot be read: %s"), UTF8_TO_TCHAR(What.c_str())); };
	for (const auto& [Name, V] : Db->globals()) Globals[Name] = std::isnan(V) ? 0.0 : double(V);
	for (const auto& [Id, Rec] : Db->scripts())
		if (MentionsOnActivate(Lower(Rec.source))) ActivatingScripts.Add(FName(*ToF(Lower(Id))));
	delete Host;
	// Dialogue: every master's DIAL/INFO merged in load order (spec/dialogue.md §5).
	Dialogue = std::make_unique<ash::dialogue::DialogueDatabase>();
	{
		uint16_t Index = 0;
		for (const auto& File : Db->files())
		{
			std::string Err;
			if (Dialogue->addFile(*File, Index++, Err)) continue;
			UE_LOG(LogAshScript, Warning, TEXT("Dialogue: %s"), UTF8_TO_TCHAR(Err.c_str()));
			AshMods::Note(FPaths::GetCleanFilename(UTF8_TO_TCHAR(File->fileName().c_str())), UTF8_TO_TCHAR(Err.c_str()));
		}
	}
	AshRide::AddTalk(*Dialogue);
	Session = std::make_unique<ash::dialogue::Session>(*Dialogue, *Db);
	Host = new FAshUnrealHost(*this);
	Vm = std::make_unique<ash::script::Vm>(*Host, *Library);
	bReady = !Db->scripts().empty();
	StartStartScripts();
	UE_LOG(LogAshScript, Display, TEXT("Scripts: %d start scripts"), int32(Db->startScripts().size()));
	UE_LOG(LogAshScript, Display, TEXT("Scripts: %d scripts, %d globals, %d handle OnActivate, %d dialogue topics (%.2f s)"),
		int32(Db->scripts().size()), int32(Globals.size()), ActivatingScripts.Num(), int32(Dialogue->topics().size()), FPlatformTime::Seconds() - T0);
}

void UAshScriptSubsystem::ResetVm() { Vm = std::make_unique<ash::script::Vm>(*Host, *Library); }

void UAshScriptSubsystem::StartStartScripts()
{
	if (!Vm || !Db) return;
	// Morrowind.esm has no start-script records: its "Main" is the one the engine always runs (its own comment says so).
	if (!Vm->globalScript("main")) Vm->startScript("main");
	for (const std::string& Id : Db->startScripts())
		if (!Vm->scriptRunning(Id) && !Vm->globalScript(Id)) Vm->startScript(Id);
}

void UAshScriptSubsystem::StartAfterOpening()
{
	if (!Vm) return;
	SetGlobal("chargenstate", -1.0);
	Vm->startScript("startup");
	Vm->startScript("vampirecheck");
}

void UAshScriptSubsystem::RunOnce(const char* Id)
{
	const ash::script::Program* P = Library ? Library->find(Id) : nullptr;
	if (!P || !Vm) return;
	ash::script::Locals L(*P);
	Vm->runObject(RefHandle{}, L);
}

void UAshScriptSubsystem::Deinitialize()
{
	if (UAshScatterSubsystem* S = GetGameInstance()->GetSubsystem<UAshScatterSubsystem>()) S->Finish();  // a worker may still be reading the records
	bReady = false;
	Vm.reset();
	delete Host;
	Host = nullptr;
	RefLocals.clear();
	Session.reset();
	Dialogue.reset();
	Library.reset();
	Db.reset();
	Super::Deinitialize();
}

uint64 UAshScriptSubsystem::HandleOf(UAshReferenceComponent* R)
{
	const FString K = R->Key();
	uint64& H = HandleByKey.FindOrAdd(K, 0);
	if (H == 0) H = NextHandle++;
	RefByHandle.Add(H, R);
	return H;
}

UAshReferenceComponent* UAshScriptSubsystem::RefOf(uint64 Handle) const
{
	const TWeakObjectPtr<UAshReferenceComponent>* R = RefByHandle.Find(Handle);
	if (R && R->IsValid()) return R->Get();
	// A script that goes on for someone after their place was left (TeleportTanusea): as they stand there now, or a stand-in.
	const FString* Key = Handle ? HandleByKey.FindKey(Handle) : nullptr;
	FString Rest, Base, Cell, Num;
	if (!Key || !Key->Split(TEXT("#"), &Rest, &Base, ESearchCase::CaseSensitive, ESearchDir::FromEnd)
		|| !Rest.Split(TEXT("#"), &Cell, &Num, ESearchCase::CaseSensitive, ESearchDir::FromEnd)) return nullptr;
	UWorld* W = GetGameInstance()->GetWorld();
	if (UAshReferenceSubsystem* Reg = W ? UAshReferenceSubsystem::Get(W) : nullptr)
		for (UAshReferenceComponent* Here : Reg->Find(FName(*Base)))
			if (Here->Key() == *Key) return Here;
	return const_cast<UAshScriptSubsystem*>(this)->StandIn(Cell, FCString::Atoi(*Num), Base, 0);
}

UAshReferenceComponent* UAshScriptSubsystem::Offstage(const FString& BaseId)
{
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const ash::esm::BaseObject* Base = Db ? Db->findBase(TCHAR_TO_UTF8(*BaseId)) : nullptr;
	if (!Base || !State) return nullptr;
	if (Placed.IsEmpty())
	{
		// Of several with one id, the first in the files' own order: the opening's ship plank and one of its crates are
		// each placed twice, and only this order names the ones at the dock (I).
		TMap<FString, uint32> First;
		const auto Index = [this, &First](const ash::esm::MergedCell& Cell, const FString& Name)
		{
			for (const ash::esm::PlacedRef& P : Cell.refs)
			{
				const FString Id = ToF(ash::esm::toLowerAscii(P.ref.baseId));
				if (const uint32* Had = First.Find(Id); Had && *Had < P.order) continue;
				First.Add(Id, P.order);
				Placed.Add(Id, MakeTuple(Name, int32(P.ref.refNum), int32(P.ref.lockLevel.value_or(0))));
			}
		};
		for (const auto& [Name, Cell] : Db->interiors()) Index(Cell, ToF(Cell.header.name));
		for (const auto& [At, Cell] : Db->exteriors()) Index(Cell, FString::Printf(TEXT("%d,%d"), At.first, At.second));
	}
	FString Cell;
	int32 RefNum = 0, Lock = 0;
	// One a script has moved or made comes before where it was placed.
	for (const auto& [Key, P] : State->Moved)
		if (P.BaseId.Equals(BaseId, ESearchCase::IgnoreCase)) { Cell = P.Origin; RefNum = P.RefNum; break; }
	if (Cell.IsEmpty())
	{
		const TTuple<FString, int32, int32>* At = Placed.Find(BaseId.ToLower());
		if (!At) return nullptr;
		Cell = At->Get<0>();
		RefNum = At->Get<1>();
		Lock = At->Get<2>();
	}
	return StandIn(Cell, RefNum, BaseId, Lock);
}

UAshReferenceComponent* UAshScriptSubsystem::StandIn(const FString& Cell, int32 RefNum, const FString& BaseId, int32 Lock)
{
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const ash::esm::BaseObject* Base = Db ? Db->findBase(TCHAR_TO_UTF8(*BaseId)) : nullptr;
	if (!Base || !State) return nullptr;
	const FString Key = FString::Printf(TEXT("%s#%d#%s"), *Cell, RefNum, *BaseId.ToLower());
	TObjectPtr<UAshReferenceComponent>& C = OffstageRefs.FindOrAdd(Key);
	if (!C)
	{
		C = NewObject<UAshReferenceComponent>(this);
		C->BaseId = FName(*BaseId.ToLower());
		if (!Base->script.empty()) C->Script = FName(*ToF(ash::esm::toLowerAscii(Base->script)));
		C->Cell = Cell;
		C->RefNum = RefNum;
		C->LockLevel = FMath::Clamp(Lock, 0, 100);
	}
	C->Recall(*State);
	return C;
}

void FAshSavedLocals::GiveTo(ash::script::Locals& L) const
{
	ash::script::carryOver(L, {Shorts.GetData(), size_t(Shorts.Num())}, {Longs.GetData(), size_t(Longs.Num())}, {Floats.GetData(), size_t(Floats.Num())}, TCHAR_TO_UTF8(*Layout));
}

ash::script::Locals* UAshScriptSubsystem::LocalsOf(UAshReferenceComponent* R)
{
	if (R->Script.IsNone()) return nullptr;
	const std::string K = TCHAR_TO_UTF8(*R->Key());
	auto It = RefLocals.find(K);
	if (It != RefLocals.end()) return &It->second;
	const ash::script::Program* P = Library->find(TCHAR_TO_UTF8(*R->Script.ToString()));
	if (!P) return nullptr;
	ash::script::Locals& New = RefLocals.emplace(K, ash::script::Locals(*P)).first->second;
	if (const FAshSavedLocals* Saved = PendingLocals.Find(R->Key()))
	{
		Saved->GiveTo(New);
		PendingLocals.Remove(R->Key());
	}
	return &New;
}

FString UAshScriptSubsystem::PlayerCellName() const
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (!W) return FString();
	// Exteriors: the streamer knows the cell; its name, else its region's name (spec/dialogue.md cell names).
	for (TActorIterator<AAshWorldStreamer> It(W); It; ++It)
	{
		APlayerController* PC = W->GetFirstPlayerController();
		APawn* P = PC ? PC->GetPawn() : nullptr;
		if (!P) return FString();
		const FIntPoint C = It->CellAt(P->GetActorLocation());
		const ash::esm::MergedCell* Cell = Db->findExterior(C.X, C.Y);
		if (!Cell) return FString();
		if (!Cell->header.name.empty()) return ToF(Cell->header.name);
		const ash::esm::Region* R = Db->findRegion(Cell->header.region);
		return R ? ToF(R->name) : FString(TEXT("Wilderness"));
	}
	// Interiors: every reference of the level carries the cell name.
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		if (It->GetWorld() == W) return It->Cell;
	return FString();
}

UAshReferenceComponent* UAshScriptSubsystem::FindActivationTarget(APlayerController* PC, float Reach, bool bSignsOnly) const
{
	if (!PC) return nullptr;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) return nullptr;
	FVector Eye;
	FRotator Rot;
	AshView::Aim(PC, Eye, Rot);
	const FVector Fwd = Rot.Vector();
	const FVector End = Eye + Fwd * Reach;
	// Items first, then containers and bodies that hold something, then empty ones, then people and the rest.
	enum { ItemRank, LoadedRank, EmptyRank, OtherRank };
	struct FCandidate { UAshReferenceComponent* R; int32 Rank; bool bDirect, bPerson; float Along, Off; };
	TArray<FCandidate> Found;
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
	{
		UAshReferenceComponent* R = *It;
		if (R->GetWorld() != PC->GetWorld() || R->IsDisabled() || R->Cell.StartsWith(TEXT("carried:"))) continue;
		if (bSignsOnly && (FVector::DistSquared(R->GetOwner()->GetActorLocation(), Eye) > FMath::Square(Reach + 100.f) || !IsSign(R) || HandlesActivation(R))) continue;
		const bool bDead = IsDeadActor(R), bItem = Inv->IsItem(R), bBox = Inv->IsContainer(R), bTalk = !bDead && CanTalk(R);
		if (!(bDead || bItem || bBox || bTalk || HandlesActivation(R) || IsSign(R))) continue;
		FBox Body(ForceInit);
		// A body lies flat while its capsule still stands: go by where its bones are.
		if (const USkinnedMeshComponent* Mesh = bDead ? R->GetOwner()->FindComponentByClass<USkinnedMeshComponent>() : nullptr)
		{
			for (int32 B = 1; B < Mesh->GetNumBones(); ++B) Body += Mesh->GetSocketLocation(Mesh->GetBoneName(B));
			if (Body.IsValid) Body = Body.ExpandBy(10.f);
		}
		if (!Body.IsValid)
		{
			FVector Origin, Extent;
			R->GetOwner()->GetActorBounds(true, Origin, Extent);
			if (Extent.IsNearlyZero()) R->GetOwner()->GetActorBounds(false, Origin, Extent);
			Body = FBox(Origin - Extent, Origin + Extent);
		}
		// The crosshair has to be on it or all but: more leeway for small things.
		const FBox Near = Body.ExpandBy(bItem ? 10.f : bDead ? 15.f : 6.f);
		FVector Hit = Eye, Normal;
		float Time = 0.f;
		if (!Near.IsInside(Eye) && !FMath::LineExtentBoxIntersection(Near, Eye, End, FVector::ZeroVector, Hit, Normal, Time)) continue;
		const float Along = float(FVector::Dist(Eye, Hit));
		FVector Exact, Unused;
		const bool bDirect = Body.IsInside(Eye) || FMath::LineExtentBoxIntersection(Body, Eye, End, FVector::ZeroVector, Exact, Unused, Time);
		// Seen, not through walls: either where the crosshair meets it or its middle.
		FCollisionQueryParams Query(NAME_None, true, PC->GetPawn());
		Query.AddIgnoredActor(R->GetOwner());
		auto Sees = [&](const FVector& To)
		{
			FHitResult Wall;
			return !PC->GetWorld()->LineTraceSingleByChannel(Wall, Eye, To, ECC_Visibility, Query) || Wall.Distance >= float(FVector::Dist(Eye, To)) - 20.f;
		};
		if (!Sees(Hit) && !Sees(Body.GetCenter())) continue;
		// An emptied plant offers nothing until it has grown again.
		const bool bPlant = bBox && Inv->IsPlant(R);
		const bool bHolds = (bDead || bBox) && Inv->HoldsSomething(R);
		if (bPlant && !bHolds && !HandlesActivation(R)) continue;
		const int32 Rank = bItem ? ItemRank : bDead || bBox ? (bHolds ? LoadedRank : EmptyRank) : OtherRank;
		const float Off = float(FMath::PointDistToLine(Body.GetCenter(), Fwd, Eye));
		Found.Add({R, Rank, bDirect, bTalk, Along, Off});
	}
	// Nothing behind a person looked straight at; and a near miss never takes over from a person or the like
	// hit straight on (no stealing from the counter while meaning to talk), only from bodies and containers.
	float Person = MAX_flt;
	bool bDirect = false, bDirectOther = false;
	for (const FCandidate& C : Found)
	{
		if (C.bDirect && C.bPerson) Person = FMath::Min(Person, C.Along);
		bDirect |= C.bDirect;
		bDirectOther |= C.bDirect && C.Rank == OtherRank;
	}
	const FCandidate* Best = nullptr;
	for (const FCandidate& C : Found)
	{
		if (C.Along > Person + 5.f) continue;
		if (!C.bDirect && (bDirectOther || (bDirect && C.Rank >= EmptyRank))) continue;
		if (!Best || C.Rank < Best->Rank || (C.Rank == Best->Rank && (C.bDirect > Best->bDirect || (C.bDirect == Best->bDirect && C.Off < Best->Off)))) Best = &C;
	}
	return Best ? Best->R : nullptr;
}

bool UAshScriptSubsystem::IsSign(const UAshReferenceComponent* R) const
{
	const ash::esm::BaseObject* B = R && Db ? Db->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
	return B && B->type == ash::esm::BaseType::Activator && !B->name.empty();
}

bool UAshScriptSubsystem::FightsPlayer(const UAshReferenceComponent* R)
{
	const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	const APlayerController* PC = CC ? CC->GetWorld()->GetFirstPlayerController() : nullptr;
	return PC && CC->IsFighting() && CC->GetTarget() == PC->GetPawn();
}

// Whether a script uses the OnActivate function: the whole word, so message text such as "^ActionActivate" does not count.
// (Comments and strings that name it still count; none in the masters do, O.)
bool UAshScriptSubsystem::MentionsOnActivate(const std::string& LowerSource)
{
	for (size_t P = LowerSource.find("onactivate"); P != std::string::npos; P = LowerSource.find("onactivate", P + 1))
	{
		const auto Ident = [](char C) { return std::isalnum(static_cast<unsigned char>(C)) || C == '_'; };
		const bool Before = P > 0 && Ident(LowerSource[P - 1]);
		const bool After = P + 10 < LowerSource.size() && Ident(LowerSource[P + 10]);
		if (!Before && !After) return true;
	}
	return false;
}

bool UAshScriptSubsystem::HandlesActivation(const UAshReferenceComponent* R) const
{
	if (AshRide::IsMine(R) || AshRide::CanSaddle(R)) return true;
	return bReady && bRunScripts && R && !R->Script.IsNone() && ActivatingScripts.Contains(R->Script);
}

bool UAshScriptSubsystem::IsNpc(const UAshReferenceComponent* R) const
{
	const ash::esm::BaseObject* B = R && Db ? Db->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
	return B && B->type == ash::esm::BaseType::Npc;
}

bool UAshScriptSubsystem::CanTalk(const UAshReferenceComponent* R) const
{
	if (IsNpc(R)) return true;
	const ash::esm::BaseObject* B = R && Db ? Db->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString())) : nullptr;
	if (!B || B->type != ash::esm::BaseType::Creature || !Dialogue) return false;
	if (Speakers.IsEmpty())
		for (const ash::dialogue::Topic& Topic : Dialogue->topics())
			for (const ash::dialogue::Response& Line : Topic.responses)
				if (!Line.actor.empty()) Speakers.Add(FString(UTF8_TO_TCHAR(Line.actor.c_str())).ToLower());
	return Speakers.Contains(R->BaseId.ToString().ToLower());
}

bool UAshScriptSubsystem::HandleActivation(UAshReferenceComponent* R)
{
	if (AshRide::IsMine(R) && !IsDeadActor(R)) return AshRide::GetOn(R);
	if (!IsDeadActor(R) && AshRide::Saddle(R)) return true;
	if (!HandlesActivation(R))
	{
		// The dead open as containers (M5).
		if (const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr; CC && CC->IsDead())
			if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) { Inv->OpenContainer(R); return true; }
		// The default activation of an NPC: talk (spec/dialogue.md §9). Items are picked up, containers opened.
		if (CanTalk(R))
		{
			if (FightsPlayer(R)) return false;  // no talking to someone who is attacking
			if (PickPockets(R)) return true;
			if (UAshDialogueSubsystem* D = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>()) return D->Start(R);
		}
		if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>())
		{
			if (Inv->IsItem(R)) return Inv->ActivateItem(R);
			if (Inv->IsContainer(R))
			{
				if (Inv->IsPlant(R)) Inv->Harvest(R);
				else Inv->OpenContainer(R);
				return true;
			}
		}
		return false;
	}
	PendingActivation.Add(HandleOf(R));
	UE_LOG(LogAshScript, Display, TEXT("Activate %s: handed to script %s"), *R->BaseId.ToString(), *R->Script.ToString());
	return true;
}

// The usual thing for an activated reference (spec §3): the dead and containers open, people talk, items are picked
// up, doors open, swing or travel. Other kinds come with their milestones.
// Activating a person while sneaking goes for their pockets.
bool UAshScriptSubsystem::PickPockets(UAshReferenceComponent* R)
{
	const UAshCombatSubsystem* CS = UAshCombatSubsystem::Get(GetGameInstance()->GetWorld());
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	if (!CS || !CS->bSneaking || !Inv || !CC || CC->IsDead()) return false;
	Inv->OpenPockets(R);
	return true;
}

void UAshScriptSubsystem::DefaultActivate(UAshReferenceComponent* R)
{
	AActor* A = R ? R->GetOwner() : nullptr;
	if (!A) return;
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (const UAshCombatComponent* CC = A->FindComponentByClass<UAshCombatComponent>(); CC && CC->IsDead())
	{
		if (Inv) Inv->OpenContainer(R);
		return;
	}
	if (CanTalk(R))
	{
		if (IsNpc(R) && PickPockets(R)) return;
		if (UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>()) Dl->Start(R);
		return;
	}
	if (Inv && R->Cell.StartsWith(TEXT("carried:"))) { Inv->OpenBookById(R->BaseId.ToString()); return; }  // already in the bag: a book is read, nothing is picked up
	if (Inv && Inv->IsItem(R)) { Inv->ActivateItem(R); return; }
	if (Inv && Inv->IsContainer(R)) { Inv->OpenContainer(R); return; }
	UAshDoorComponent* D = A->FindComponentByClass<UAshDoorComponent>();
	const UWorld* W = GetGameInstance()->GetWorld();
	if (D && W)
		if (UAshTravelSubsystem* T = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>())
			T->ActivateDoor(D, W->GetFirstPlayerController());
}

void UAshScriptSubsystem::Tick(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (!W || !W->HasBegunPlay() || !bRunScripts) return;
	// A new game or a save has been chosen and its place is not here yet: the game being left has ended. One more round of its scripts
	// took the silenced voice for a finished line and asked the new game's player for a name at once (D110).
	if (const UAshSaveSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>(); Sv && Sv->IsAwaited()) return;
	const FString Cell = PlayerCellName();
	bCellChanged = Cell != LastPlayerCell;
	LastPlayerCell = Cell;
	ActivationThisFrame = MoveTemp(PendingActivation);
	PendingActivation.Reset();
	ActivationAsked.Reset();

	AdvanceCalendar();
	const double LoopFrom = FPlatformTime::Seconds();
	Vm->beginFrame(DeltaTime);
	AshCompanions::Update(W);
	Vm->runGlobalScripts();
	SyncCarried(W);
	// Object scripts of every reference of the loaded levels (spec §3). Collected first: scripts can
	// enable, disable and move references while they run.
	TArray<UAshReferenceComponent*> Scripted;
	for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		if (It->GetWorld() == W && !It->Script.IsNone() && It->HasBegunPlay()) Scripted.Add(*It);
	const UAshInventorySubsystem* Carrying = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const UAshReferenceState* Kept = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	for (UAshReferenceComponent* R : Scripted)
	{
		// Hidden things run on: 147 of the originals' scripts wait for the moment to show themselves (strongholds, Raven Rock, Azura at
		// the end; D107). Not what was picked up, which runs as its stand-in (SyncCarried), nor what was taken away for good.
		if (!IsValid(R) || (R->IsDisabled() && ((Kept && Kept->Deleted.Contains(R->Key())) || (Carrying && Carrying->IsCarried(R))))) continue;
		if (ash::script::Locals* L = LocalsOf(R))
		{
			const uint64 Handle = HandleOf(R);
			Vm->runObject(RefHandle{Handle}, *L);
			if (Host->bTimed) { ++Host->LoopRuns; Host->LoopHidden += IsValid(R) && R->IsDisabled(); }
			++ObjectRuns;
			// A script that did not ask this time (it returned early) does not take the activation: the usual thing
			// happens, as in the original. The opening's doors rely on this once they have been passed.
			if (IsValid(R) && ActivationThisFrame.Contains(Handle) && !ActivationAsked.Contains(Handle)) DefaultActivate(R);
		}
	}
	++Frames;
	if (Host->bTimed) { Host->LoopSeconds += FPlatformTime::Seconds() - LoopFrom; ++Host->LoopFrames; }
}

void UAshScriptSubsystem::LogStats() const
{
	{
		UGameInstance* GI = GetGameInstance();
		const UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>();
		const UAshDialogueSubsystem* D = GI->GetSubsystem<UAshDialogueSubsystem>();
		const UAshInventorySubsystem* I = GI->GetSubsystem<UAshInventorySubsystem>();
		const UAshCharacterSubsystem* C = GI->GetSubsystem<UAshCharacterSubsystem>();
		UE_LOG(LogAshScript, Display, TEXT("MenuMode %d: message %d, dialogue %d, journal %d, inventory %d, chargen %d"), IsMenuMode() ? 1 : 0,
			M && M->IsMenuMode(), D && D->IsOpen(), D && D->IsJournalOpen(), I && I->IsWindowOpen(), C && C->IsMenuOpen());
	}
	UE_LOG(LogAshScript, Display, TEXT("Scripts: %d frames, %d object runs, %llu host calls, %llu while caps, %d global scripts, cell '%s'"),
		Frames, ObjectRuns, Vm ? Vm->hostCalls() : 0ull, Vm ? Vm->capHits() : 0ull, Vm ? int32(Vm->globalScripts().size()) : 0, *LastPlayerCell);
	TArray<TPair<FString, int32>> Sorted;
	for (const auto& P : Unimplemented) Sorted.Add(P);
	Sorted.Sort([](const auto& A, const auto& B) { return A.Value > B.Value; });
	FString Line;
	for (int32 I = 0; I < FMath::Min(Sorted.Num(), 25); ++I) Line += FString::Printf(TEXT("%s %d, "), *Sorted[I].Key, Sorted[I].Value);
	UE_LOG(LogAshScript, Display, TEXT("Not implemented (%d functions): %s"), Sorted.Num(), *Line);
	for (const auto& [Q, I] : Journal) UE_LOG(LogAshScript, Display, TEXT("  journal %s = %d"), *Q, I);
}

// Ash.Scripts [on|off]: statistics, or switch every script on or off.
// Ash.StartScript <id>, Ash.Global <name> [value]: drive the VM from the console (tests).
struct FAshScriptCommands
{
	static void Scripts(const TArray<FString>& A, UWorld* W)
	{
		UAshScriptSubsystem* S = UAshScriptSubsystem::Get(W);
		if (!S) return;
		if (A.Num() && A[0] == TEXT("time"))
		{
			FAshUnrealHost& H = *S->Host;
			if (H.bTimed && H.LoopFrames)
			{
				const double N = H.LoopFrames;
				UE_LOG(LogAshScript, Display, TEXT("Script time: %.2f ms a frame, %.0f runs (%.0f of hidden things)"), H.LoopSeconds * 1000.0 / N, H.LoopRuns / N, H.LoopHidden / N);
				H.Spent.ValueSort([](const auto& X, const auto& Y) { return X.Seconds > Y.Seconds; });
				int32 Shown = 0;
				for (const auto& [Fn, One] : H.Spent)
					if (Shown++ < 8) UE_LOG(LogAshScript, Display, TEXT("  %hs: %.3f ms a frame, %.1f calls"), ash::script::functionName(ash::script::FunctionId(Fn)), One.Seconds * 1000.0 / N, One.Calls / N);
			}
			H.bTimed = !H.bTimed;
			H.Spent.Reset();
			H.LoopSeconds = 0.0;
			H.LoopFrames = H.LoopHidden = H.LoopRuns = 0;
			return;
		}
		if (A.Num()) S->bRunScripts = A[0] != TEXT("off");
		S->LogStats();
	}
	static void StartScript(const TArray<FString>& A, UWorld* W)
	{
		UAshScriptSubsystem* S = UAshScriptSubsystem::Get(W);
		if (S && S->Vm && A.Num())
			UE_LOG(LogAshScript, Display, TEXT("StartScript %s: %s"), *A[0], S->Vm->startScript(TCHAR_TO_UTF8(*A[0])) ? TEXT("running") : TEXT("unknown"));
	}
	static void Global(const TArray<FString>& A, UWorld* W)
	{
		UAshScriptSubsystem* S = UAshScriptSubsystem::Get(W);
		if (!S || !S->Host || !A.Num()) return;
		if (A.Num() > 1) S->Host->setGlobal(TCHAR_TO_UTF8(*A[0]), FCString::Atod(*A[1]));
		double V = 0;
		const bool bKnown = S->Host->getGlobal(TCHAR_TO_UTF8(*A[0]), V);
		UE_LOG(LogAshScript, Display, TEXT("Global %s = %g%s"), *A[0], V, bKnown ? TEXT("") : TEXT(" (unknown)"));
	}
};
static FAutoConsoleCommandWithWorldAndArgs GAshScriptsCmd(TEXT("Ash.Scripts"), TEXT("Ash.Scripts [on|off|time]: log what the scripts do, switch them all, or time them (say it twice: start, then the answer)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FAshScriptCommands::Scripts));
static FAutoConsoleCommandWithWorldAndArgs GAshStartScriptCmd(TEXT("Ash.StartScript"), TEXT("Ash.StartScript <script id>: start a script of the game's data that runs on its own"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FAshScriptCommands::StartScript));
static FAutoConsoleCommandWithWorldAndArgs GAshGlobalCmd(TEXT("Ash.Global"), TEXT("Ash.Global <name> [value]: log or set a global variable of the scripts"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FAshScriptCommands::Global));

bool UAshScriptSubsystem::IsTakeable(const UAshReferenceComponent* R) const
{
	const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	return Inv && (Inv->IsItem(R) || Inv->IsContainer(R));
}

// As in the original's console: COC "Old Ebonheart", with or without the quotes.
static FAutoConsoleCommandWithWorldAndArgs GAshCocCmd(TEXT("COC"), TEXT("COC <place>: to a room or a place on the land, by its whole name"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshScriptSubsystem* S = UAshScriptSubsystem::Get(W);
		const FString To = FString::Join(A, TEXT(" ")).Replace(TEXT("\""), TEXT("")).TrimStartAndEnd();
		if (S && S->GetVm() && !To.IsEmpty()) S->GetVm()->runFragment(TCHAR_TO_UTF8(*FString::Printf(TEXT("COC \"%s\""), *To)), ash::script::RefHandle{1});
	}));

// Ash.Run [@id] <line>: run one line of script on a loaded reference or the player (tests). ' or ~ also stands for " and _ in the
// id for a space.
static FAutoConsoleCommandWithWorldAndArgs GAshRunCmd(TEXT("Ash.Run"), TEXT("Ash.Run [@id, _ for spaces] <script line>: run a line of the original's script language, as the player or as someone here; ids with spaces in \" or '"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* W)
	{
		UAshScriptSubsystem* S = UAshScriptSubsystem::Get(W);
		UAshReferenceSubsystem* Refs = UAshReferenceSubsystem::Get(W);
		if (!S || !S->GetVm() || !Refs || !InArgs.Num()) return;
		TArray<FString> A = InArgs;
		ash::script::RefHandle Self{1};  // the player
		if (A[0].StartsWith(TEXT("@")))
		{
			const FString Id = A[0].RightChop(1).Replace(TEXT("_"), TEXT(" ")).ToLower();
			TArray<UAshReferenceComponent*> Found = Refs->Find(FName(*Id));
			if (!Found.Num()) Found = Refs->Find(FName(*A[0].RightChop(1).ToLower()));
			if (!Found.Num()) { UE_LOG(LogAshScript, Display, TEXT("Run: no %s here"), *Id); return; }
			Self = {S->HandleFor(Found[0])};
			A.RemoveAt(0);
		}
		// The console takes the quotes off a word it was given in quotes, and "iron dagger" would be read as two names.
		for (FString& Word : A)
			if (Word.Contains(TEXT(" "))) Word = TEXT("\"") + Word + TEXT("\"");
		const FString Line = FString::Join(A, TEXT(" ")).Replace(TEXT("'"), TEXT("\"")).Replace(TEXT("~"), TEXT("\""));
		const ash::script::RunStatus Status = S->GetVm()->runFragment(TCHAR_TO_UTF8(*Line), Self);
		UE_LOG(LogAshScript, Display, TEXT("Run: %s%s"), *Line, Status == ash::script::RunStatus::Ok ? TEXT("") : TEXT(" (failed)"));
	}));

// Ash.Local <id with spaces> <variable> [value]: read or set a local variable of a loaded reference's script (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshLocalCmd(TEXT("Ash.Local"), TEXT("Ash.Local <id> <variable> [value]: log or set a variable of the script on a thing or person here"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& InArgs, UWorld* W)
	{
		UAshScriptSubsystem* S = UAshScriptSubsystem::Get(W);
		UAshReferenceSubsystem* Refs = UAshReferenceSubsystem::Get(W);
		if (!S || !Refs || InArgs.Num() < 2) return;
		TArray<FString> A = InArgs;
		TOptional<double> Value;
		if (A.Num() >= 3 && (A.Last().IsNumeric() || A.Last().StartsWith(TEXT("-")))) Value = FCString::Atod(*A.Pop());
		const FString Var = A.Pop();
		const FString Id = FString::Join(A, TEXT(" ")).ToLower();
		for (UAshReferenceComponent* R : Refs->Find(FName(*Id)))
			if (ash::script::Locals* L = S->LocalsFor(R))
			{
				ash::script::LocalSlot Slot;
				if (!L->find(TCHAR_TO_UTF8(*Var), Slot)) { UE_LOG(LogAshScript, Display, TEXT("%s has no local %s"), *Id, *Var); return; }
				if (Value) L->set(Slot, *Value);
				UE_LOG(LogAshScript, Display, TEXT("%s.%s = %g"), *Id, *Var, L->get(Slot));
				return;
			}
		UE_LOG(LogAshScript, Display, TEXT("Ash.Local: no scripted %s loaded"), *Id);
	}));

bool UAshScriptSubsystem::IsMenuMode() const
{
	// Any menu is up (spec/script-runtime.md: MenuMode): a message box, dialogue, the journal, the inventory or a
	// character-creation menu. Scripts that test it pause while the player is in one.
	if (AshFilm::Playing() || AshWheel::InGame()) return true;
	UGameInstance* GI = GetGameInstance();
	if (const UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>(); M && M->IsMenuMode()) return true;
	if (const UAshDialogueSubsystem* D = GI->GetSubsystem<UAshDialogueSubsystem>(); D && (D->IsOpen() || D->IsJournalOpen())) return true;
	if (const UAshInventorySubsystem* I = GI->GetSubsystem<UAshInventorySubsystem>(); I && I->IsWindowOpen()) return true;
	if (const UAshServicesSubsystem* Sv = GI->GetSubsystem<UAshServicesSubsystem>(); Sv && Sv->IsOpen()) return true;
	if (const UAshCharacterSubsystem* C = GI->GetSubsystem<UAshCharacterSubsystem>(); C && (C->IsMenuOpen() || C->IsSheetOpen())) return true;
	if (const UAshMapSubsystem* Mp = GI->GetSubsystem<UAshMapSubsystem>(); Mp && Mp->IsOpen()) return true;
	if (const UAshSaveSubsystem* Sa = GI->GetSubsystem<UAshSaveSubsystem>(); Sa && Sa->IsTitleOpen()) return true;
	return false;
}

bool UAshScriptSubsystem::IsDeadActor(const UAshReferenceComponent* R)
{
	const UAshCombatComponent* CC = R && R->GetOwner() ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
	return CC && CC->IsDead();
}

// Day, Month (0-based) and Year follow the days the clock has counted. The last day seen is saved with the globals.
void UAshScriptSubsystem::AdvanceCalendar()
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	const auto Day = Globals.find("day"), Month = Globals.find("month"), Year = Globals.find("year");
	if (!Clock || Day == Globals.end() || Month == Globals.end() || Year == Globals.end()) return;
	double& Seen = Globals.try_emplace("ash_dayscounted", 0.0).first->second;
	static const int32 Length[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	for (; Seen < Clock->GetDay(); ++Seen)
	{
		if (++Day->second <= Length[int32(Month->second) % 12]) continue;
		Day->second = 1;
		if (++Month->second >= 12) { Month->second = 0; ++Year->second; }
	}
}

// ---- Items in the inventory ---------------------------------------------------------------------------------

ash::script::Locals* UAshScriptSubsystem::CarriedLocals(const FString& ItemId, UAshReferenceComponent* From)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const FString Id = ItemId.ToLower();
	const ash::esm::BaseObject* Base = Db && Library ? Db->findBase(TCHAR_TO_UTF8(*Id)) : nullptr;
	if (!W || !Base || Base->script.empty()) return nullptr;
	UAshReferenceComponent* C = CarriedRefs.FindRef(Id);
	if (!IsValid(C) || C->GetWorld() != W)
	{
		AActor* A = W->SpawnActor<AActor>();
		if (!A) return nullptr;
		USceneComponent* Root = NewObject<USceneComponent>(A, TEXT("Root"));
		A->SetRootComponent(Root);
		Root->RegisterComponent();
		C = NewObject<UAshReferenceComponent>(A, TEXT("Ref"));
		C->BaseId = FName(*Id);
		C->Script = FName(*ToF(ash::esm::toLowerAscii(Base->script)));
		C->Cell = TEXT("carried:") + Id;
		A->AddInstanceComponent(C);
		C->RegisterComponent();
		CarriedRefs.Add(Id, C);
	}
	if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) Inv->MarkCarried(C->Key());
	const bool bNew = RefLocals.find(TCHAR_TO_UTF8(*C->Key())) == RefLocals.end() && !PendingLocals.Contains(C->Key());
	ash::script::Locals* L = LocalsOf(C);
	if (!L) return nullptr;
	// Picked up from the world: the script's state comes with it.
	if (From)
		if (ash::script::Locals* Was = LocalsOf(From)) *L = *Was;
	// Newly arrived: the engine says so through OnPCAdd (scripts reset it themselves).
	if (bNew || From)
		if (ash::script::LocalSlot Slot; L->find("onpcadd", Slot)) L->set(Slot, 1);
	return L;
}

bool UAshScriptSubsystem::TellCarried(const FString& ItemId, const char* Variable, bool bAtOnce)
{
	ash::script::LocalSlot Slot;
	ash::script::Locals* L = CarriedLocals(ItemId);
	if (!L || !L->find(Variable, Slot)) return false;
	L->set(Slot, 1);
	UE_LOG(LogAshScript, Display, TEXT("%s hears of it: %hs"), *ItemId, Variable);
	UAshReferenceComponent* C = CarriedRefs.FindRef(ItemId.ToLower());
	if (!bAtOnce || !Vm || !C) return true;
	Vm->runObject(RefHandle{HandleOf(C)}, *L);
	if (ash::script::Locals* After = CarriedLocals(ItemId); After && After->find(Variable, Slot)) After->set(Slot, 0);
	return true;
}

bool UAshScriptSubsystem::IsBed(const UAshReferenceComponent* R) const
{
	if (!R || R->Script.IsNone() || !Db) return false;
	static TMap<FName, bool> Known;  // the records are the same for every game played
	if (const bool* Is = Known.Find(R->Script)) return *Is;
	bool bBed = false;
	for (const auto& [Id, Rec] : Db->scripts())
		if (FName(*ToF(Lower(Id))) == R->Script) { bBed = Lower(Rec.source).find("showrestmenu") != std::string::npos; break; }
	return Known.Add(R->Script, bBed);
}

void UAshScriptSubsystem::CarriedBecomes(const FString& From, const FString& To)
{
	UAshReferenceComponent* Was = CarriedRefs.FindRef(From);
	if (!IsValid(Was)) return;
	const ash::script::Locals* Old = LocalsOf(Was);
	const ash::script::Locals Copy = Old ? *Old : ash::script::Locals();
	if (ash::script::Locals* L = CarriedLocals(To); L && Old) *L = Copy;  // the same thing under another name: nothing has arrived
}

void UAshScriptSubsystem::SyncCarried(UWorld* World)
{
	const UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	if (!Inv) return;
	TSet<FString> Held;
	for (const ash::items::ItemStack& Stack : Inv->PlayerStacks())
		if (Stack.count > 0) Held.Add(ToF(ash::esm::toLowerAscii(Stack.id)));
	const APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	for (auto It = CarriedRefs.CreateIterator(); It; ++It)
		if (!Held.Contains(It->Key) || !IsValid(It->Value) || It->Value->GetWorld() != World)
		{
			if (IsValid(It->Value) && It->Value->GetOwner()) It->Value->GetOwner()->Destroy();
			It.RemoveCurrent();
		}
	for (const FString& Id : Held)
	{
		if (!CarriedRefs.Contains(Id)) CarriedLocals(Id);
		// Where the player is, so distances and sounds from a carried item are right.
		if (UAshReferenceComponent* C = CarriedRefs.FindRef(Id); C && Player) C->GetOwner()->SetActorLocation(Player->GetActorLocation());
	}
}

TArray<FString> UAshScriptSubsystem::ActorSpells(const UAshReferenceComponent* Who) const
{
	TArray<FString> Out;
	const ash::esm::BaseObject* B = Who && Db ? Db->findBase(TCHAR_TO_UTF8(*Who->BaseId.ToString())) : nullptr;
	if (!B || !B->actor) return Out;
	for (const std::string& Sp : AshSpellsOf(*Db, *B)) Out.AddUnique(ToF(ash::esm::toLowerAscii(Sp)));
	if (const TSet<FString>* Added = SpellsAdded.Find(Who->Key()))
		for (const FString& Sp : *Added) Out.AddUnique(Sp);
	if (const TSet<FString>* Removed = SpellsRemoved.Find(Who->Key()))
		for (const FString& Sp : *Removed) Out.Remove(Sp);
	return Out;
}

void UAshScriptSubsystem::DropActorSpells(const UAshReferenceComponent* Who, int32 Type)
{
	for (const FString& Id : ActorSpells(Who))
		if (const ash::esm::SpellData* Sp = Db->findSpell(TCHAR_TO_UTF8(*Id)); Sp && Sp->type == Type)
		{
			SpellsRemoved.FindOrAdd(Who->Key()).Add(Id);
			if (TSet<FString>* Added = SpellsAdded.Find(Who->Key())) Added->Remove(Id);
		}
}

// For mods in Lua (AshLua.cpp): the same numbers of people as scripts have. A: somebody who is here, or null for the player.
double AshStatFunction(UAshScriptSubsystem& S, AActor* A, const FString& Verb, const FString& Stat, double Arg) { return StatFunction(S, A, Verb, Stat, Arg); }

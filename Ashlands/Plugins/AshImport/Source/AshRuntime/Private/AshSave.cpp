#include "AshSave.h"
#include "AshRide.h"
#include "AshFilm.h"
#include "AshLook.h"
#include "AshWorldFunctions.h"
#include "AshChatter.h"
#include "AshPlayer.h"
#include "AshGamepad.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "AshListWindow.h"
#include "AshTitleWindow.h"
#include "AshKeyPage.h"
#include "AshRules.h"
#include "AshLua.h"
#include "AshMods.h"
#include "AshEnhance.h"
#include "AshScreenPage.h"
#include "AshOptions.h"
#include "AshCompanions.h"
#include "AshStray.h"
#include "AshLively.h"
#include "AshScatter.h"
#include "AshMap.h"
#include "Kismet/GameplayStatics.h"

#include "AshCells.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshData.h"
#include "AshDialogue.h"
#include "AshDoors.h"
#include "AshInventory.h"
#include "AshServices.h"
#include "AshMagic.h"
#include "AshMessages.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshVoice.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

#include "ash/combat/Combat.h"
#include "ash/items/Items.h"
#include "ash/script/Vm.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSave, Log, All);

static TAutoConsoleVariable<float> CVarAshAutosaveMinutes(TEXT("Ash.AutosaveMinutes"), -1.f,
	TEXT("Minutes of play between timed autosaves (0: off; below 0: as set in the options)"));

namespace
{
constexpr uint32 kSaveMagic = 0x56534841;  // "AHSV"
constexpr int32 kSaveVersion = 37;  // 3 factions, level-ups, merchants; 4 magic; 5 moved references; 6 traps, tools, skill books; 7 followed quest; 8 quick keys; 9 item wear; 10 attribute changes; 11 companions; 12 death times; 13 weighted levels; 14 actors' changed stats; 15 levelled rolls; 16 werewolves; 17 AI orders; 18 posed objects and water; 19 list edits and flags; 20 open doors, the light in hand; 21 whose game it is; 22 the strength of standing effects; 23 magic on others, deaths not yet noticed, hunters, weather to come; 24 where the living went; 25 health by level, whose magic it is; 26 things with a history of their own; 27 rooms seen and notes on the map; 28 what was heard of each topic; 31 opinions that wear off; 32 the breath one has left; 33 perks; 34 how the dragged dead lie; 35 the names of scripts' variables; 36 what mods in Lua keep; 37 mounts. 2 and on are read
constexpr int32 kSaveAutosaveSlots = 3;
constexpr float kSaveDoorGapSeconds = 60.f;  // no door autosave sooner than this after the last one

FString SaveFromUtf8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string SaveUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
}

struct FAshSavedStack
{
	FString Id, Owner, Soul;
	int32 Count = 0, Condition = 0;
	float Charge = 0.f;
	bool bCondition = false, bCharge = false, bRestocks = false;
	friend FArchive& operator<<(FArchive& A, FAshSavedStack& S)
	{
		return A << S.Id << S.Owner << S.Soul << S.Count << S.Condition << S.Charge << S.bCondition << S.bCharge << S.bRestocks;
	}
};

struct FAshSavedScript
{
	FString Id, Target;  // target: reference key
	bool bActive = true;
	FAshSavedLocals Locals;
};

FArchive& operator<<(FArchive& A, FAshSavedLocals& L) { return A << L.Shorts << L.Longs << L.Floats; }
FArchive& operator<<(FArchive& A, FAshSavedScript& S) { return A << S.Id << S.Target << S.bActive << S.Locals; }
FArchive& operator<<(FArchive& A, FAshJournalEntry& E) { return A << E.Quest << E.Index << E.Text << E.Day; }
FArchive& operator<<(FArchive& A, FAshHeard& H) { return A << H.Topic << H.Who << H.Text << H.Day; }

struct FAshSavedEffect
{
	int32 Effect = 0, Arg = -1;
	float Magnitude = 0.f, Remaining = 0.f;
	FString Source;
	friend FArchive& operator<<(FArchive& A, FAshSavedEffect& E) { return A << E.Effect << E.Arg << E.Magnitude << E.Remaining << E.Source; }
};

// Magic on somebody other than the player: what runs out, and what scripts gave.
struct FAshSavedUnder
{
	TArray<FAshSavedEffect> Passing, Given;
	TArray<float> DamagedAttributes, DamagedSkills;
	friend FArchive& operator<<(FArchive& A, FAshSavedUnder& U) { return A << U.Passing << U.Given << U.DamagedAttributes << U.DamagedSkills; }
};

struct FAshSaveData
{
	// Place.
	FString Map;
	FVector Location = FVector::ZeroVector;
	float Yaw = 0.f, Pitch = 0.f;
	// Clock and weather.
	float Hour = 9.f, ElapsedHours = 0.f, TimeScale = 30.f;
	int32 Day = 0;
	FString WeatherRegion;
	int32 WeatherCurrent = -1, WeatherNext = -1;
	float WeatherBlend = 1.f, WeatherHours = 0.f, WeatherAt = 0.f;
	// Scripts.
	TMap<FString, double> Globals;
	TMap<FString, int32> Journal;
	TMap<FString, FAshSavedLocals> Locals;  // by reference key
	TArray<FAshSavedScript> Scripts;        // global scripts, in start order
	FString LuaMods;                        // AshLua::Save
	TArray<FString> Mounts;                 // AshRide::Keep
	TMap<FString, TSet<FString>> SpellsAdded, SpellsRemoved;
	// Dialogue.
	TArray<FAshJournalEntry> Entries;
	TSet<FString> KnownTopics, TalkedTo;
	TMap<FString, FString> TopicNames;
	TMap<FString, int32> Disposition;
	// References.
	TMap<FString, bool> Disabled;
	TSet<FString> Dead, Carried;
	TMap<FString, float> Health;
	TMap<FString, int32> Locks;
	// Items.
	TArray<FAshSavedStack> Items;
	TMap<FString, TArray<FAshSavedStack>> Holders;
	TMap<FString, FString> Equipped;
	// Character.
	FString Name, Race, Class, Sign;
	bool bFemale = false, bNewGame = false;
	TArray<int32> SkillGains;
	TArray<float> SkillProgress;
	int32 LevelProgress = 0;
	TArray<bool> Controls;
	// Condition and crime.
	float PlayerHealth = 0.f, PlayerMagicka = 0.f, PlayerFatigue = 0.f;
	bool bWeaponReady = false;
	float Air = 20.f;  // version 32
	FString MarkMap2, BladePoison;  // version 33
	FVector MarkLocation2 = FVector::ZeroVector;
	int32 BladeStrokes = 0;
	int32 Bounty = 0;
	TMap<FString, int32> Deaths;
	// Factions, level-ups and merchants (version 3).
	TMap<FString, int32> FactionRank, FactionReputation, FightChange, MerchantGold;
	TSet<FString> Expelled;
	TMap<FString, float> MerchantGoldAt;
	int32 Reputation = 0, LevelsGained = 0;
	TArray<int32> AttributeIncreases;

	// Magic (version 4): the player's effects and damage, powers used, the ready spell, Mark.
	TArray<FAshSavedEffect> Effects;
	TArray<FAshSavedEffect> Standing;  // version 22: abilities, diseases, worn enchantments and what scripts gave: how strong each was rolled
	TArray<float> DamagedAttributes, DamagedSkills;
	TMap<FString, float> PowerUsedAt, ChargeUsed;
	FString Selected, MarkMap;
	FVector MarkLocation = FVector::ZeroVector;

	// Version 5: what scripts moved, made, deleted and rescaled.
	TMap<FString, FAshPlacement> Moved;
	TArray<FString> Deleted, Forbidden, MapMarks;
	TArray<FIntPoint> Explored;  // version 21
	TMap<FString, int32> Reactions;
	TMap<FString, TArray<uint8>> RegionChances;
	TMap<FString, TMap<FString, float>> StatChanges;
	TMap<FString, FString> Rolls;
	TArray<FString> ListEdits, Flags;
	TSet<FString> Werewolves;
	TArray<FString> WerewolfWorn;
	int32 WerewolfKills = 0;
	TMap<FString, FString> Orders;
	TMap<FString, FTransform> Posed, Strayed;
	TMap<FString, FVector> PosedAngles;
	TMap<FString, FAshSlack> Slack;
	TMap<FString, float> Water;
	TMap<FString, float> Scale;
	int32 NextRefNum = 0x7000000;

	// Version 6: sprung traps, lockpick and probe wear, skill books read.
	TArray<FString> Disarmed, ReadBooks;
	TMap<FString, int32> ToolWear;
	FString FollowedQuest;  // version 7
	TMap<int32, FString> QuickKeys;  // version 8
	TArray<int32> AttributeChange;   // version 10
	TMap<FString, FAshCompanion> Companions;  // version 11
	TMap<FString, float> DiedAt;     // version 12
	int32 NextItem = 0;              // version 26; 0: wear and charge are by kind yet
	TMap<FString, FString> ItemSoul;
	TMap<FString, float> ItemWear;   // version 9
	TMap<FString, float> OpenDoors, Burnt;  // version 20
	FString Lit;
	FString Who;               // version 21: whose game it is
	TMap<FString, FAshSavedUnder> Others;     // version 23, by reference key
	TSet<FString> JustDied, Murders, Hunters;
	TSet<FString> TheirMagic;  // version 25: who is under magic that is not the player's
	float LevelHealth = -1.f;
	TMap<FString, int32> WeatherToCome;
	TMap<FString, FAshPlan> Plans;  // version 27: rooms seen and notes on the map
	TArray<FAshMapNote> Notes;
	TArray<FAshHeard> Heard;   // version 28: what people said of each topic
	FString Face, Hair, OwnClass;  // version 30
	TArray<FString> StartSpells;
	TMap<FString, TArray<FAshPassing>> Passing;  // version 31: opinions of the player that wear off, by reference key
	int64 Written = 0;         // version 21: when (UTC ticks); a file's own time has whole seconds
	bool bStartupDue = false;  // from before version 20: the game's Startup script has never run

	// For the log: enough to see at a glance that a save and its load hold the same game.
	FString Summary() const
	{
		int32 Carried_ = 0;
		for (const FAshSavedStack& S : Items) Carried_ += S.Count;
		return FString::Printf(TEXT("day %d %.2f h, %d items, %d equipped, bounty %d, health %.1f, %d disabled, %d dead, %d scripts, %d journal"),
			Day, Hour, Carried_, Equipped.Num(), Bounty, PlayerHealth, Disabled.Num(), Dead.Num(), Scripts.Num(), Journal.Num());
	}

	// Leaves out what belongs to a plugin that is switched off or gone (AshLively.h): every map kept by reference key.
	void DropStale(const UGameInstance* GI)
	{
		const auto All = [GI](auto&... Of) { (AshLively::DropStale(GI, Of), ...); };
		All(Rolls, Dead, DiedAt, Health, Disabled, Posed, PosedAngles, Slack, Holders, Locals, Carried, Locks, OpenDoors, StatChanges, Orders, Companions, Moved, Deleted,
			Scale, SpellsAdded, SpellsRemoved, TalkedTo, Disposition, FightChange, MerchantGold, MerchantGoldAt, Werewolves, Others, JustDied, Murders, Hunters, Strayed, TheirMagic, Passing);
	}

	// The master files (name and size) the game was saved with.
	TArray<FString> Content;
	FString Without;  // not saved: the plugins it was made with that are not loaded now
	bool bFresh = false;  // not from a file: a new game

	// Most scripts' names are the same many times over: each list of them once, and which one each has.
	void SerializeLayouts(FArchive& A)
	{
		TArray<FString> Lists;
		TMap<FString, int32> Seen, OfRef;
		TArray<int32> OfScript;
		if (A.IsSaving())
		{
			const auto Number = [&](const FString& L)
			{
				if (L.IsEmpty()) return -1;
				if (const int32* Had = Seen.Find(L)) return *Had;
				return Seen.Add(L, Lists.Add(L));
			};
			for (const auto& [Key, L] : Locals) if (const int32 N = Number(L.Layout); N >= 0) OfRef.Add(Key, N);
			for (const FAshSavedScript& S : Scripts) OfScript.Add(Number(S.Locals.Layout));
		}
		A << Lists << OfRef << OfScript;
		if (!A.IsLoading()) return;
		for (const auto& [Key, N] : OfRef) if (FAshSavedLocals* L = Locals.Find(Key); L && Lists.IsValidIndex(N)) L->Layout = Lists[N];
		for (int32 I = 0; I < FMath::Min(OfScript.Num(), Scripts.Num()); ++I) if (Lists.IsValidIndex(OfScript[I])) Scripts[I].Locals.Layout = Lists[OfScript[I]];
	}

	void Serialize(FArchive& A, int32 Version)
	{
		A << Content;
		A << Map << Location << Yaw << Pitch;
		A << Hour << ElapsedHours << TimeScale << Day << WeatherRegion << WeatherCurrent << WeatherNext << WeatherBlend << WeatherHours << WeatherAt;
		A << Globals << Journal << Locals << Scripts << SpellsAdded << SpellsRemoved;
		A << Entries << KnownTopics << TalkedTo << TopicNames << Disposition;
		A << Disabled << Dead << Carried << Health << Locks;
		A << Items << Holders << Equipped;
		A << Name << Race << Class << Sign << bFemale << bNewGame << SkillGains << SkillProgress << LevelProgress << Controls;
		A << PlayerHealth << PlayerMagicka << PlayerFatigue << bWeaponReady << Bounty << Deaths;
		if (Version >= 3)
		{
			A << FactionRank << FactionReputation << Expelled << Reputation << FightChange;
			A << MerchantGold << MerchantGoldAt << LevelsGained << AttributeIncreases;
		}
		if (Version >= 4) A << Effects << DamagedAttributes << DamagedSkills << PowerUsedAt << Selected << MarkMap << MarkLocation << ChargeUsed;
		if (Version >= 5) A << Moved << Deleted << Scale << NextRefNum << Forbidden << MapMarks << Reactions << RegionChances;
		if (Version >= 6) A << Disarmed << ReadBooks << ToolWear;
		if (Version >= 7) A << FollowedQuest;
		if (Version >= 8) A << QuickKeys;
		if (Version >= 10) A << AttributeChange;
		if (Version >= 14) A << StatChanges;
		if (Version >= 15) A << Rolls;
		if (Version >= 16) A << Werewolves << WerewolfWorn << WerewolfKills;
		if (Version >= 17) A << Orders;
		if (Version >= 18) A << Posed << PosedAngles << Water;
		if (Version >= 19) A << ListEdits << Flags;
		if (Version >= 11) A << Companions;
		if (Version >= 12) A << DiedAt;
		if (Version < 13 && A.IsLoading())
		{
			// Level progress was in whole points; attributes grew by themselves, one per two skill points, and Luck by
			// one a level. Those gains are kept, and counting starts afresh for the level-up screen.
			LevelProgress *= 4;
			AttributeChange.SetNumZeroed(8);
			for (int32 I = 0; I < 8 && I < AttributeIncreases.Num(); ++I) AttributeChange[I] += AttributeIncreases[I] / 2;
			AttributeChange[7] += LevelsGained;
			AttributeIncreases.Init(0, 8);
		}
		if (Version >= 9) A << ItemWear;
		if (Version >= 20) A << OpenDoors << Lit << Burnt;
		if (Version < 20) bStartupDue = true;
		if (Version >= 22) A << Standing;
		if (Version >= 23) A << Others << JustDied << Murders << Hunters << WeatherToCome;
		if (Version >= 24) A << Strayed;
		if (Version >= 25) A << LevelHealth << TheirMagic;
		if (Version >= 26) A << NextItem << ItemSoul;
		if (Version >= 27) A << Plans << Notes;
		if (Version >= 28) A << Heard;
		if (Version >= 21) A << Who << Written << Explored;
		// Before that no save said whose it was: by who they are. The same person started twice counts as one.
		else if (A.IsLoading()) Who = TEXT("old ") + FMD5::HashAnsiString(*FString::Printf(TEXT("%s|%s|%d"), *Name, *Race, bFemale ? 1 : 0).ToLower());  // not class or sign: an autosave can come before they are chosen
		if (Version >= 30) A << Face << Hair << OwnClass << StartSpells;
		if (Version >= 31) A << Passing;
		if (Version >= 32) A << Air;
		if (Version >= 33) A << MarkMap2 << MarkLocation2 << BladePoison << BladeStrokes;
		if (Version >= 34) A << Slack;
		if (Version >= 35) SerializeLayouts(A);
		if (Version >= 36) A << LuaMods;
		if (Version >= 37) A << Mounts;
	}
};

namespace
{
TArray<FAshSavedStack> SaveStacks(const ash::items::Inventory& Inv)
{
	TArray<FAshSavedStack> Out;
	for (const ash::items::ItemStack& I : Inv.stacks())
	{
		FAshSavedStack& S = Out.AddDefaulted_GetRef();
		S.Id = SaveFromUtf8(I.id);
		S.Owner = SaveFromUtf8(I.state.owner);
		S.Soul = SaveFromUtf8(I.state.soul);
		S.Count = I.count;
		S.bRestocks = I.restocks;
		if (I.state.condition) { S.bCondition = true; S.Condition = *I.state.condition; }
		if (I.state.charge) { S.bCharge = true; S.Charge = *I.state.charge; }
	}
	return Out;
}

void LoadStacks(ash::items::Inventory& Inv, const TArray<FAshSavedStack>& Stacks)
{
	Inv.clear();
	for (const FAshSavedStack& S : Stacks)
	{
		ash::items::StackState State;
		State.owner = SaveUtf8(S.Owner);
		State.soul = SaveUtf8(S.Soul);
		if (S.bCondition) State.condition = S.Condition;
		if (S.bCharge) State.charge = S.Charge;
		Inv.add(SaveUtf8(S.Id), S.Count, State, S.bRestocks);
	}
}

// The master files in use, as a save records them.
TArray<FString> SaveContent()
{
	TArray<FString> Out;
	for (const FString& Master : UAshDataSubsystem::Masters())
		Out.Add(FString::Printf(TEXT("%s:%lld"), *Master, IFileManager::Get().FileSize(*FPaths::Combine(UAshDataSubsystem::DataDir(), Master))));
	for (const AshMods::FActive& A : AshMods::Active()) if (A.Slot) Out.Add(FString::Printf(TEXT("%s:%lld:%d"), *A.Name, A.Size, A.Slot));
	return Out;
}

// Running scripts of plugins that are not there now: kept as they came, so that they go on when the plugin is back.
TArray<FAshSavedScript> ScriptsOfOthers;

FAshSavedLocals SaveLocals(const ash::script::Locals& L)
{
	FAshSavedLocals Out;
	Out.Shorts.Append(L.shorts.data(), int32(L.shorts.size()));
	Out.Longs.Append(L.longs.data(), int32(L.longs.size()));
	Out.Floats.Append(L.floats.data(), int32(L.floats.size()));
	if (L.program()) Out.Layout = UTF8_TO_TCHAR(ash::script::layoutOf(*L.program()).c_str());
	return Out;
}
}  // namespace

UAshSaveSubsystem* UAshSaveSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshSaveSubsystem>() : nullptr;
}

void UAshSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UAshTravelSubsystem* T = Collection.InitializeDependency<UAshTravelSubsystem>())
		ArrivedHandle = T->OnArrived.AddWeakLambda(this, [this]() { DoorSaveIn = 1.f; bArrived = true; });
}

void UAshSaveSubsystem::Deinitialize()
{
	if (UAshTravelSubsystem* T = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>()) T->OnArrived.Remove(ArrivedHandle);
	Super::Deinitialize();
}

FString UAshSaveSubsystem::SaveDir()
{
	// -AshSaves=<name> keeps a test run's saves apart from the player's.
	FString Sub;
	const FString Base = FPaths::ProjectSavedDir() / TEXT("SaveGames");
	return FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), Sub) ? Base / FPaths::MakeValidFileName(Sub) : Base;
}

FString UAshSaveSubsystem::Path(const FString& Name)
{
	FString In, File;
	if (!Name.Split(TEXT("/"), &In, &File)) return SaveDir() / (FPaths::MakeValidFileName(Name) + TEXT(".ashsave"));
	return SaveDir() / FPaths::MakeValidFileName(In) / (FPaths::MakeValidFileName(File) + TEXT(".ashsave"));
}

void UAshSaveSubsystem::Say(const FString& Text) const
{
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(Text);
}

bool UAshSaveSubsystem::CanSave(FString* Why) const
{
	auto No = [Why](const TCHAR* R) { if (Why) *Why = R; return false; };
	UGameInstance* GI = GetGameInstance();
	UWorld* W = GI->GetWorld();
	const APlayerController* PC = W && W->HasBegunPlay() ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->GetPawn() || IsLoading()) return No(TEXT("nothing to save yet"));
	const UAshTravelSubsystem* T = GI->GetSubsystem<UAshTravelSubsystem>();
	if (T && T->IsTravelling()) return No(TEXT("between places"));
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc || !Sc->World()) return No(TEXT("nothing to save yet"));
	if (Sc->IsMenuMode()) return No(TEXT("not while a menu or conversation is open"));
	const UAshCombatSubsystem* C = GI->GetSubsystem<UAshCombatSubsystem>();
	if (C && C->IsPlayerDead()) return No(TEXT("you are dead"));
	return true;
}

bool UAshSaveSubsystem::InCombat() const
{
	UWorld* W = GetGameInstance()->GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	for (const UAshCombatComponent* C : UAshCombatComponent::All(W))
		if (C->IsFighting() && C->GetTarget() == Pawn) return true;
	return false;
}

bool UAshSaveSubsystem::Capture(FAshSaveData& D, FString* Why)
{
	if (!CanSave(Why)) return false;
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W->GetFirstPlayerController();

	D.Map = FAshCellBuilder::CurrentMap(W);
	D.Location = PC->GetPawn()->GetActorLocation();
	D.Yaw = float(PC->GetControlRotation().Yaw);
	D.Pitch = float(FRotator::NormalizeAxis(PC->GetControlRotation().Pitch));
	for (TActorIterator<AAshSky> It(W); It; ++It) It->StoreWeather();
	CaptureState(D);
	D.DropStale(GetGameInstance());
	return true;
}

// Everything but the place: needs no world.
void UAshSaveSubsystem::CaptureState(FAshSaveData& D)
{
	UGameInstance* GI = GetGameInstance();
	D.Content = SaveContent();
	const UAshClockSubsystem& Clock = *GI->GetSubsystem<UAshClockSubsystem>();
	D.Hour = Clock.Hour; D.Day = Clock.Day; D.ElapsedHours = Clock.ElapsedHours; D.TimeScale = Clock.TimeScale;
	D.WeatherRegion = Clock.WeatherRegion; D.WeatherCurrent = Clock.SavedCurrent; D.WeatherNext = Clock.SavedNext;
	D.WeatherBlend = Clock.SavedBlend; D.WeatherHours = Clock.SavedHoursToChange; D.WeatherAt = Clock.SavedAtHours;

	const UAshScriptSubsystem& S = *GI->GetSubsystem<UAshScriptSubsystem>();
	for (const auto& [Name, V] : S.Globals) D.Globals.Add(SaveFromUtf8(Name), V);
	D.Journal = S.Journal;
	D.Locals = S.PendingLocals;  // loaded ones whose references have not been met again yet
	for (const auto& [Key, L] : S.RefLocals) D.Locals.Add(SaveFromUtf8(Key), SaveLocals(L));
	TArray<TPair<uint64, FAshSavedScript>> Ordered;
	for (const auto& [Id, G] : S.Vm->globalScripts())
	{
		FAshSavedScript Sv;
		Sv.Id = SaveFromUtf8(Id);
		Sv.bActive = G.active;
		Sv.Locals = SaveLocals(G.locals);
		if (G.target)
			if (const FString* Key = S.HandleByKey.FindKey(G.target.id)) Sv.Target = *Key;
		Ordered.Emplace(G.startOrder, MoveTemp(Sv));
	}
	Ordered.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	for (auto& P : Ordered) D.Scripts.Add(MoveTemp(P.Value));
	D.Scripts.Append(ScriptsOfOthers);
	D.SpellsAdded = S.SpellsAdded;
	D.SpellsRemoved = S.SpellsRemoved;

	const UAshDialogueSubsystem& Dl = *GI->GetSubsystem<UAshDialogueSubsystem>();
	D.Entries = Dl.JournalEntries;
	D.Heard = Dl.Heard;
	D.KnownTopics = Dl.KnownTopics;
	D.TalkedTo = Dl.TalkedTo;
	D.TopicNames = Dl.TopicNames;
	D.Disposition = Dl.DispositionChange;
	D.Passing = Dl.Passing;
	for (const auto& [Id, M] : Dl.Factions.book)
	{
		const FString Key = SaveFromUtf8(Id);
		D.FactionRank.Add(Key, M.rank);
		D.FactionReputation.Add(Key, M.reputation);
		if (M.expelled) D.Expelled.Add(Key);
	}
	D.Reputation = Dl.Reputation;
	if (const UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>())
	{
		if (const auto* Me = Mg->States.Find(TEXT("player")))
		{
			for (const ash::magic::Active& E : Me->Effects.list)
				(E.constant ? D.Standing : D.Effects).Add({E.effect, E.arg, E.magnitude, E.remaining, SaveFromUtf8(E.source)});
			D.DamagedAttributes.Append(Me->Effects.damagedAttribute, ash::character::AttributeCount);
			D.DamagedSkills.Append(Me->Effects.damagedSkill, ash::character::kSkillCount);
		}
		for (const auto& [Key, State] : Mg->States)
		{
			if (Key == TEXT("player")) continue;
			FAshSavedUnder U;
			for (const ash::magic::Active& E : State.Effects.list)
				if (!E.constant || E.source.rfind("script:", 0) == 0)  // their abilities come with them again
					(E.constant ? U.Given : U.Passing).Add({E.effect, E.arg, E.magnitude, E.remaining, SaveFromUtf8(E.source)});
			bool bHurt = false;
			for (const float V : State.Effects.damagedAttribute) bHurt |= V != 0.f;
			for (const float V : State.Effects.damagedSkill) bHurt |= V != 0.f;
			if (bHurt)
			{
				U.DamagedAttributes.Append(State.Effects.damagedAttribute, ash::character::AttributeCount);
				U.DamagedSkills.Append(State.Effects.damagedSkill, ash::character::kSkillCount);
			}
			if (State.bTheirs && U.Passing.Num()) D.TheirMagic.Add(Key);
			if (bHurt || U.Passing.Num() || U.Given.Num()) D.Others.Add(Key, MoveTemp(U));
		}
		D.PowerUsedAt = Mg->PowerUsedAt;
		D.Selected = Mg->Selected;
		D.ChargeUsed = Mg->ChargeUsed;
		D.MarkMap = Mg->MarkMap;
		D.MarkLocation = Mg->MarkLocation;
		D.MarkMap2 = Mg->MarkMap2;
		D.MarkLocation2 = Mg->MarkLocation2;
		D.BladePoison = Mg->BladePoison;
		D.BladeStrokes = Mg->BladeStrokes;
	}
	D.FightChange = Dl.FightChange;
	const UAshServicesSubsystem& Sv = *GI->GetSubsystem<UAshServicesSubsystem>();
	D.MerchantGold = Sv.Gold;
	D.MerchantGoldAt = Sv.GoldAt;
	const UAshCharacterSubsystem& Sheet = *GI->GetSubsystem<UAshCharacterSubsystem>();
	D.LevelsGained = Sheet.LevelsGained;
	D.LevelHealth = Sheet.LevelHealth;
	D.AttributeIncreases = Sheet.AttributeIncreases;

	const UAshReferenceState& R = *GI->GetSubsystem<UAshReferenceState>();
	D.Disabled = R.Disabled;
	D.Dead = R.Dead;
	D.DiedAt = R.DiedAt;
	D.Health = R.Health;
	D.Locks = R.Locks;
	D.OpenDoors = R.OpenDoors;
	D.Moved = R.Moved;
	D.Deleted = R.Deleted.Array();
	D.Scale = R.Scale;
	D.NextRefNum = R.NextRefNum;
	D.Forbidden = R.Forbidden.Array();
	D.MapMarks = R.MapMarks.Array();
	D.Explored = R.Explored.Array();
	D.Plans = R.Plans;
	D.Notes = R.Notes;
	D.Disarmed = R.Disarmed.Array();
	D.ReadBooks = R.ReadBooks.Array();
	D.ToolWear = R.ToolWear;
	D.FollowedQuest = R.FollowedQuest;
	D.QuickKeys = R.QuickKeys;
	D.Companions = R.Companions;
	D.ItemWear = R.ItemWear;
	D.NextItem = R.NextItem;
	D.ItemSoul = R.ItemSoul;
	D.Reactions = R.Reactions;
	D.RegionChances = R.RegionChances;
	D.WeatherToCome = R.WeatherToCome;
	D.Hunters = AshCompanions::Hunters();
	if (const UAshCombatSubsystem* Fights = GI->GetSubsystem<UAshCombatSubsystem>()) { D.JustDied = Fights->JustDied; D.Murders = Fights->Murders; }
	D.StatChanges = R.StatChanges;
	D.Rolls = R.Rolls;
	D.Werewolves = R.Werewolves;
	D.WerewolfWorn = R.WerewolfWorn;
	D.WerewolfKills = R.WerewolfKills;
	D.Orders = R.Orders;
	AshStray::KeepAll(GI->GetWorld());
	D.Posed = R.Posed;
	D.Strayed = R.Strayed;
	D.PosedAngles = R.PosedAngles;
	D.Slack = R.Slack;
	D.LuaMods = AshLua::Save();
	D.Mounts = AshRide::Keep(GI);
	D.Moved = R.Moved;  // (where it stands just now)
	D.ListEdits = R.ListEdits;
	D.Flags = R.Flags.Array();
	// DontSaveObject: these come back as placed.
	for (const FString& Key : R.Unsaved) { D.Posed.Remove(Key); D.Strayed.Remove(Key); D.PosedAngles.Remove(Key); D.Moved.Remove(Key); D.Locals.Remove(Key); }
	D.Water = R.Water;

	UAshInventorySubsystem& Inv = *GI->GetSubsystem<UAshInventorySubsystem>();
	D.Items = SaveStacks(Inv.Player);
	for (const auto& [Key, H] : Inv.Holders) D.Holders.Add(Key, SaveStacks(H));
	D.Equipped = Inv.Equipped;
	D.Lit = Inv.Lit;
	D.Burnt = Inv.Burnt;
	D.Carried = Inv.Carried;

	const UAshCharacterSubsystem& Ch = *GI->GetSubsystem<UAshCharacterSubsystem>();
	if (Who.IsEmpty()) Who = FGuid::NewGuid().ToString();
	D.Who = Who;
	D.Written = FDateTime::UtcNow().GetTicks();
	D.Face = Ch.FaceId; D.Hair = Ch.HairId; D.OwnClass = Ch.OwnClass; D.StartSpells = Ch.StartSpells;
	D.Name = Ch.Name; D.Race = Ch.RaceId; D.Class = Ch.ClassId; D.Sign = Ch.SignId;
	D.bFemale = Ch.bFemale;
	D.bNewGame = Ch.bNewGame;
	D.SkillGains = Ch.SkillGains;
	D.AttributeChange = Ch.AttributeChange;
	D.SkillProgress = Ch.SkillProgress;
	D.LevelProgress = Ch.LevelProgress;
	const auto& C = Ch.Controls;
	D.Controls = {C.bControls, C.bJumping, C.bFighting, C.bMagic, C.bViewSwitch, C.bInventoryMenu, C.bMagicMenu, C.bMapMenu, C.bStatsMenu, C.bRest};

	UAshCombatSubsystem& Co = *GI->GetSubsystem<UAshCombatSubsystem>();
	const ash::combat::Stats& Stats = Co.PlayerStats();
	D.PlayerHealth = Stats.health; D.PlayerMagicka = Stats.magicka; D.PlayerFatigue = Stats.fatigue;
	D.bWeaponReady = Co.bWeaponReady;
	D.Air = Co.Air;
	D.Bounty = Co.Bounty;
	D.Deaths = Co.Deaths;
}

bool UAshSaveSubsystem::Snapshot(TArray<uint8>& Bytes, FAshSaveData& D, FString* Why)
{
	if (!Capture(D, Why)) return false;
	Bytes.Reset();
	FMemoryWriter A(Bytes, /*bIsPersistent*/ true);
	uint32 Magic = kSaveMagic;
	int32 Version = kSaveVersion;
	A << Magic << Version;
	D.Serialize(A, kSaveVersion);
	return true;
}

bool UAshSaveSubsystem::Save(const FString& Name, FString* Why)
{
	FAshSaveData D;
	TArray<uint8> Bytes;
	if (!Snapshot(Bytes, D, Why)) return false;
	// Written beside the old file and then moved over it, so a crash never leaves half a save.
	const FString File = Path(Name), Temp = File + TEXT(".tmp");
	if (!FFileHelper::SaveArrayToFile(Bytes, *Temp) || !IFileManager::Get().Move(*File, *Temp))
	{
		if (Why) *Why = TEXT("the file could not be written");
		return false;
	}
	Read.Remove(Name);
	PlaySinceSave = 0.f;
	AutosavesFailed = 0;
	Checkpoint = Bytes;
	UE_LOG(LogAshSave, Display, TEXT("Saved %s (%d bytes) at %s: %s"), *Name, Bytes.Num(), *D.Location.ToString(), *D.Summary());
	return true;
}

bool UAshSaveSubsystem::Load(const FString& Name, FString* Why)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path(Name), FILEREAD_Silent))
	{
		UE_LOG(LogAshSave, Warning, TEXT("No save '%s'"), *Name);
		if (Why) *Why = TEXT("the file is not there or cannot be opened");
		return false;
	}
	return LoadBytes(Bytes, Name, Why);
}

bool UAshSaveSubsystem::Respawn()
{
	if (Checkpoint.IsEmpty() || !LoadBytes(Checkpoint, TEXT("the last checkpoint"))) return false;
	bFromCheckpoint = true;
	return true;
}

bool UAshSaveSubsystem::LoadBytes(const TArray<uint8>& Source, const FString& Name, FString* Why)
{
	const TArray<uint8> Bytes = Source;  // may be the checkpoint itself
	FMemoryReader A(Bytes, true);
	uint32 Magic = 0;
	int32 Version = 0;
	A << Magic << Version;
	TSharedPtr<FAshSaveData> D = MakeShared<FAshSaveData>();
	const bool bKnown = Version >= 2 && Version <= kSaveVersion;
	if (Magic == kSaveMagic && bKnown) D->Serialize(A, Version);
	if (Magic != kSaveMagic || !bKnown || A.IsError() || D->Map.IsEmpty())
	{
		UE_LOG(LogAshSave, Warning, TEXT("Save '%s' cannot be read (version %d)"), *Name, Version);
		if (Why) *Why = Magic == kSaveMagic && Version > kSaveVersion ? TEXT("it was made by a newer version of this game") : TEXT("the file is damaged");
		return false;
	}
	// Plugins the save was made with: one that is missing is told of, one that numbers its things in another way cannot be mended here.
	TArray<FString> Missing;
	for (const FString& C : D->Content)
	{
		TArray<FString> Parts;
		if (C.ParseIntoArray(Parts, TEXT(":")) < 3) continue;
		const AshMods::FActive* Now = AshMods::Active().FindByPredicate([&](const AshMods::FActive& A) { return A.Name.Equals(Parts[0], ESearchCase::IgnoreCase); });
		if (!Now)
		{
			Missing.Add(Parts[0]);
			const int32 Had = FCString::Atoi(*Parts[2]);
			if (const AshMods::FActive* Heir = AshMods::Active().FindByPredicate([&](const AshMods::FActive& A) { return A.Slot && A.Slot == Had; }))
			{
				if (Why) *Why = FString::Printf(TEXT("%s is missing, and %s has its number now"), *Parts[0], *Heir->Name);
				return false;
			}
		}
		else if (Now->Slot != FCString::Atoi(*Parts[2]))
		{
			if (Why) *Why = FString::Printf(TEXT("it was made where %s had another number (Saved/Plugins.txt)"), *Parts[0]);
			UE_LOG(LogAshSave, Warning, TEXT("Save '%s': %s has slot %d, had %s"), *Name, *Parts[0], Now->Slot, *Parts[2]);
			return false;
		}
	}
	if (Missing.Num())
	{
		FString Room;
		if (D->Map.Split(TEXT("AshCell="), nullptr, &Room))
		{
			bool bThere = false;
			if (const UAshScriptSubsystem* All = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>(); All && All->World())
				for (const auto& [Key, Cell] : All->World()->interiors()) if (FAshCellBuilder::InteriorMap(UTF8_TO_TCHAR(Cell.header.name.c_str())).Equals(D->Map, ESearchCase::IgnoreCase)) { bThere = true; break; }
			if (bThere) Room.Reset();
		}
		if (!Room.IsEmpty())
		{
			if (Why) *Why = FString::Printf(TEXT("it was made in a place (%s) which comes from a plugin that is not loaded (%s)"), *Room, *FString::Join(Missing, TEXT(", ")));
			return false;
		}
		D->Without = FString::Join(Missing, TEXT(", "));
	}
	if (D->Content != SaveContent())
		UE_LOG(LogAshSave, Warning, TEXT("Save '%s' was made with different game files (%s, now %s)"), *Name, *FString::Join(D->Content, TEXT(", ")),
			*FString::Join(SaveContent(), TEXT(", ")));
	UGameInstance* GI = GetGameInstance();
	CloseEverything();
	Pending = D;
	Checkpoint = Bytes;
	bCheckpointDue = false;
	DoorSaveIn = -1.f;
	UE_LOG(LogAshSave, Display, TEXT("Loading %s"), *Name);
	GI->GetSubsystem<UAshTravelSubsystem>()->TravelTo(D->Map, D->Location, D->Yaw, D->Pitch);
	return true;
}

void UAshSaveSubsystem::ApplyPending(UWorld* World)
{
	if (!World || !World->IsGameWorld() || World->GetGameInstance() != GetGameInstance()) return;
	// Before anything has happened: what a new game goes back to.
	if (!Pristine)
	{
		Pristine = MakeShared<FAshSaveData>();
		CaptureState(*Pristine);
	}
	if (!Pending) return;
	FAshSaveData D = MoveTemp(*Pending);
	D.DropStale(GetGameInstance());
	if (UAshLivelySubsystem* L = GetGameInstance()->GetSubsystem<UAshLivelySubsystem>()) L->Reset();
	Pending.Reset();
	SettleFrames = D.bFresh ? 0 : 3;  // a new game begins like any first start
	if (!bFromCheckpoint) PlaySinceSave = 0.f;
	bFromCheckpoint = false;
	Who = D.Who;
	UGameInstance* GI = GetGameInstance();

	UAshClockSubsystem& Clock = *GI->GetSubsystem<UAshClockSubsystem>();
	Clock.bInit = true;
	Clock.Hour = D.Hour; Clock.Day = D.Day; Clock.ElapsedHours = D.ElapsedHours; Clock.TimeScale = D.TimeScale;
	Clock.WeatherRegion = D.WeatherRegion; Clock.SavedCurrent = D.WeatherCurrent; Clock.SavedNext = D.WeatherNext;
	Clock.SavedBlend = D.WeatherBlend; Clock.SavedHoursToChange = D.WeatherHours; Clock.SavedAtHours = D.WeatherAt;

	UAshReferenceState& R = *GI->GetSubsystem<UAshReferenceState>();
	R.Disabled = D.Disabled;
	R.Dead = D.Dead;
	R.DiedAt = D.DiedAt;
	R.Health = D.Health;
	R.Locks = D.Locks;
	R.OpenDoors = D.OpenDoors;
	R.Moved = D.Moved;
	R.Deleted = TSet<FString>(D.Deleted);
	R.Scale = D.Scale;
	R.NextRefNum = D.NextRefNum;
	R.Forbidden = TSet<FString>(D.Forbidden);
	R.MapMarks = TSet<FString>(D.MapMarks);
	R.Explored = TSet<FIntPoint>(D.Explored);
	R.Plans = D.Plans;
	R.Notes = D.Notes;
	R.Disarmed = TSet<FString>(D.Disarmed);
	R.ReadBooks = TSet<FString>(D.ReadBooks);
	R.ToolWear = D.ToolWear;
	R.FollowedQuest = D.FollowedQuest;
	R.QuickKeys = D.QuickKeys;
	R.Companions = D.Companions;
	R.ItemWear = D.ItemWear;
	R.NextItem = FMath::Max(1, D.NextItem);
	R.ItemSoul = D.ItemSoul;
	R.Reactions = D.Reactions;
	R.RegionChances = D.RegionChances;
	R.WeatherToCome = D.WeatherToCome;
	AshCompanions::Hunters() = D.Hunters;
	R.StatChanges = D.StatChanges;
	R.Rolls = D.Rolls;
	if (const ash::esm::WorldDatabase* Records = GI->GetSubsystem<UAshScriptSubsystem>()->World())
	{
		// Back to the records as shipped, then what this save had changed.
		for (int32 I = R.ListEdits.Num() - 1; I >= 0; --I) AshListEdit(*Records, R.ListEdits[I], true);
		for (const FString& Edit : D.ListEdits) AshListEdit(*Records, Edit, false);
	}
	R.ListEdits = D.ListEdits;
	R.Flags = TSet<FString>(D.Flags);
	R.Unsaved.Reset();
	R.Werewolves = D.Werewolves;
	R.WerewolfWorn = D.WerewolfWorn;
	R.WerewolfKills = D.WerewolfKills;
	R.Orders = D.Orders;
	R.Posed = D.Posed;
	R.Strayed = D.Strayed;
	R.PosedAngles = D.PosedAngles;
	R.Slack = D.Slack;
	AshLua::Begin(GetGameInstance(), D.LuaMods, D.bFresh);
	AshRide::Begin(D.Mounts);
	R.Water = D.Water;

	UAshScriptSubsystem& S = *GI->GetSubsystem<UAshScriptSubsystem>();
	S.Globals.clear();
	if (S.World())  // those of a plugin that came after the save begin as its data says
		for (const auto& [Name, V] : S.World()->globals()) S.Globals[Name] = FMath::IsNaN(V) ? 0.0 : double(V);
	for (const auto& [Name, V] : D.Globals)
		S.Globals[SaveUtf8(Name)] = S.World() && S.World()->wholeGlobal(SaveUtf8(Name)) ? std::trunc(V) : V;  // saves from before D106
	S.Journal = D.Journal;
	S.RefLocals.clear();
	S.PendingLocals = D.Locals;
	S.HandleByKey.Reset();
	S.RefByHandle.Reset();
	S.NextHandle = 2;
	S.PendingActivation.Reset();
	S.ActivationThisFrame.Reset();
	S.StartTransforms.Reset();
	S.LastPlayerCell.Reset();
	S.SpellsAdded = D.SpellsAdded;
	S.SpellsRemoved = D.SpellsRemoved;
	S.ResetVm();  // no running scripts, then the saved ones
	ScriptsOfOthers.Reset();
	for (const FAshSavedScript& Sv : D.Scripts)
	{
		ash::script::RefHandle Target;
		if (!Sv.Target.IsEmpty())
		{
			uint64& H = S.HandleByKey.FindOrAdd(Sv.Target, 0);
			if (H == 0) H = S.NextHandle++;
			Target.id = H;
		}
		const std::string Id = SaveUtf8(Sv.Id);
		if (!S.Vm->startScript(Id, Target)) { ScriptsOfOthers.Add(Sv); continue; }
		if (ash::script::GlobalInstance* G = S.Vm->globalScript(Id))
		{
			Sv.Locals.GiveTo(G->locals);
		}
		if (!Sv.bActive) S.Vm->stopScript(Id);
	}

	UAshDialogueSubsystem& Dl = *GI->GetSubsystem<UAshDialogueSubsystem>();
	Dl.JournalEntries = D.Entries;
	Dl.Heard = D.Heard;
	Dl.KnownTopics = D.KnownTopics;
	Dl.TalkedTo = D.TalkedTo;
	Dl.TopicNames = D.TopicNames;
	Dl.DispositionChange = D.Disposition;
	Dl.Passing = D.Passing;
	Dl.Factions.book.clear();
	for (const auto& [Key, Rank] : D.FactionRank)
		Dl.Factions.book[SaveUtf8(Key)] = {Rank, D.FactionReputation.FindRef(Key), D.Expelled.Contains(Key)};
	Dl.Reputation = D.Reputation;
	if (UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>())
	{
		Mg->Clear();
		auto& Me = Mg->States.FindOrAdd(TEXT("player"));
		for (const FAshSavedEffect& E : D.Effects) Me.Effects.list.push_back({E.Effect, E.Arg, E.Magnitude, E.Remaining, false, SaveUtf8(E.Source)});
		// What is no longer known or worn goes by itself (UpdateInnate); what still is keeps its strength.
		for (const FAshSavedEffect& E : D.Standing) Me.Effects.list.push_back({E.Effect, E.Arg, E.Magnitude, E.Remaining, true, SaveUtf8(E.Source)});
		for (int32 I = 0; I < FMath::Min(D.DamagedAttributes.Num(), int32(ash::character::AttributeCount)); ++I) Me.Effects.damagedAttribute[I] = D.DamagedAttributes[I];
		for (int32 I = 0; I < FMath::Min(D.DamagedSkills.Num(), int32(ash::character::kSkillCount)); ++I) Me.Effects.damagedSkill[I] = D.DamagedSkills[I];
		for (const auto& [Key, U] : D.Others)
		{
			auto& State = Mg->States.FindOrAdd(Key);
			for (const FAshSavedEffect& E : U.Passing) State.Effects.list.push_back({E.Effect, E.Arg, E.Magnitude, E.Remaining, false, SaveUtf8(E.Source)});
			for (const FAshSavedEffect& E : U.Given) State.Effects.list.push_back({E.Effect, E.Arg, E.Magnitude, E.Remaining, true, SaveUtf8(E.Source)});
			for (int32 I = 0; I < FMath::Min(U.DamagedAttributes.Num(), int32(ash::character::AttributeCount)); ++I) State.Effects.damagedAttribute[I] = U.DamagedAttributes[I];
			for (int32 I = 0; I < FMath::Min(U.DamagedSkills.Num(), int32(ash::character::kSkillCount)); ++I) State.Effects.damagedSkill[I] = U.DamagedSkills[I];
			State.bBack = true;
			State.bTheirs = D.TheirMagic.Contains(Key);
		}
		Mg->PowerUsedAt = D.PowerUsedAt;
		Mg->Selected = D.Selected;
		Mg->ChargeUsed = D.ChargeUsed;
		Mg->MarkMap = D.MarkMap;
		Mg->MarkLocation = D.MarkLocation;
		Mg->MarkMap2 = D.MarkMap2;
		Mg->MarkLocation2 = D.MarkLocation2;
		Mg->BladePoison = D.BladePoison;
		Mg->BladeStrokes = D.BladeStrokes;
	}
	Dl.FightChange = D.FightChange;
	UAshServicesSubsystem& Sv = *GI->GetSubsystem<UAshServicesSubsystem>();
	Sv.Gold = D.MerchantGold;
	Sv.GoldAt = D.MerchantGoldAt;

	UAshInventorySubsystem& Inv = *GI->GetSubsystem<UAshInventorySubsystem>();
	LoadStacks(Inv.Player, D.Items);
	Inv.KnowAll();
	Inv.Holders.Reset();
	for (const auto& [Key, Stacks] : D.Holders) LoadStacks(Inv.Holders.Add(Key), Stacks);
	Inv.Equipped = D.Equipped;
	Inv.Lit = D.Lit;
	Inv.Burnt = D.Burnt;
	Inv.Carried = D.Carried;
	{
		// Uses of tools were counted by kind until version 31.
		TArray<FString> Begun;
		R.ToolWear.GetKeys(Begun);
		for (const FString& Kind : Begun)
		{
			const FString One = Inv.Single(Inv.Player, Kind);
			if (int32 Used = 0; One != Kind && R.ToolWear.RemoveAndCopyValue(Kind, Used)) R.ToolWear.Add(One, Used);
		}
	}
	// From before each thing had a history of its own: what a kind had lost is the one's in use, or the first's.
	if (D.NextItem == 0)
	{
		UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>();
		TArray<FString> Worn;
		R.ItemWear.GetKeys(Worn);
		for (const FString& Kind : Worn)
		{
			const FString One = Inv.Single(Inv.Player, Kind);
			float Lost = 0.f;
			if (One != Kind && R.ItemWear.RemoveAndCopyValue(Kind, Lost)) R.ItemWear.Add(One, Lost);
			if (float Used = 0.f; One != Kind && Mg && Mg->ChargeUsed.RemoveAndCopyValue(Kind, Used)) Mg->ChargeUsed.Add(One, Used);
		}
		TArray<FString> Drawn;
		if (Mg) Mg->ChargeUsed.GetKeys(Drawn);
		for (const FString& Kind : Drawn)
		{
			const FString One = Inv.Single(Inv.Player, Kind);
			if (float Used = 0.f; One != Kind && Mg->ChargeUsed.RemoveAndCopyValue(Kind, Used)) Mg->ChargeUsed.Add(One, Used);
		}
	}

	UAshCharacterSubsystem& Ch = *GI->GetSubsystem<UAshCharacterSubsystem>();
	Ch.FaceId = D.Face; Ch.HairId = D.Hair; Ch.OwnClass = D.OwnClass; Ch.StartSpells = D.StartSpells;
	Ch.Name = D.Name; Ch.RaceId = D.Race; Ch.ClassId = D.Class; Ch.SignId = D.Sign;
	Ch.bFemale = D.bFemale;
	Ch.bNewGame = D.bNewGame;
	Ch.SkillGains = D.SkillGains;
	Ch.AttributeChange = D.AttributeChange;
	Ch.SkillProgress = D.SkillProgress;
	Ch.LevelProgress = D.LevelProgress;
	Ch.LevelsGained = D.LevelsGained;
	Ch.LevelHealth = D.LevelHealth;
	Ch.AttributeIncreases = D.AttributeIncreases;
	if (D.Controls.Num() == 10)
	{
		auto& C = Ch.Controls;
		bool* Flags[10] = {&C.bControls, &C.bJumping, &C.bFighting, &C.bMagic, &C.bViewSwitch, &C.bInventoryMenu, &C.bMagicMenu, &C.bMapMenu, &C.bStatsMenu, &C.bRest};
		for (int32 I = 0; I < 10; ++I) *Flags[I] = D.Controls[I];
	}

	UAshCombatSubsystem& Co = *GI->GetSubsystem<UAshCombatSubsystem>();
	Co.bPlayerDead = false;
	Co.GetUp();
	Co.bCharGenChecked = true;
	Co.bWindingUp = false;
	Co.SwingTime = -1.f;
	Co.Bounty = D.Bounty;
	Co.Deaths = D.Deaths;
	AshChatter::Reset();
	Co.JustDied = D.JustDied;  // a script has yet to hear of these
	Co.Murders = D.Murders;
	Co.SeenDeaths.Reset();
	Co.SeenMurders.Reset();
	Ch.Rebuild();
	Co.OnCharacterChanged();
	ash::combat::Stats& Stats = Co.PlayerStats();  // taken after: rebuilding replaces them
	Stats.health = D.PlayerHealth; Stats.magicka = D.PlayerMagicka; Stats.fatigue = D.PlayerFatigue;
	Co.bWeaponReady = D.bWeaponReady;
	Co.Air = D.Air;
	if (D.bFresh) Co.RestorePlayer();
	if (!D.Without.IsEmpty())
		if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Show(FString::Printf(TEXT("This game was saved with plugins that are not loaded now: %s. What they brought is missing."), *D.Without));
	S.StartStartScripts();
	if (const auto Opening = S.Globals.find("chargenstate"); Opening != S.Globals.end() && Opening->second < 0.0)
	{
		if (D.bFresh) S.StartAfterOpening();
		else if (D.bStartupDue)
		{
			// Whom the script hides, unless the story has already brought them out or they have died.
			S.RunOnce("startup");
			S.Vm->startScript("vampirecheck");
			for (const FString& Key : D.Dead) R.Disabled.Remove(Key);
			R.Disabled.Append(D.Disabled);
			// The ship has sailed: with it go the plank and the crate that stayed (another of each was hidden instead).
			if (R.Disabled.FindRef(TEXT("-2,-9#172850#chargen boat")))
			{
				R.Disabled.Add(TEXT("-2,-9#397559#chargen_plank"), true);
				R.Disabled.Add(TEXT("-1,-9#297459#chargen_crate_01_empty"), true);
				R.Disabled.Remove(TEXT("-22,16#14696#chargen_plank"));
			}
			UE_LOG(LogAshSave, Display, TEXT("An older save: people the story has not brought out yet are hidden (%d, before %d)"), R.Disabled.Num(), D.Disabled.Num());
		}
	}
}

void UAshSaveSubsystem::NewGame(const FString& Map)
{
	if (!GetGameInstance()->GetWorld() || !Pristine || AshFilm::Playing()) return;
	CloseEverything();
	if (!Map.IsEmpty()) { StartAnew(Map); return; }
	AshFilm::Play(GetGameInstance(), TEXT("mw_intro.bik"), [Weak = TWeakObjectPtr<UAshSaveSubsystem>(this)]() { if (Weak.IsValid()) Weak->StartAnew(FString()); });
}

void UAshSaveSubsystem::StartAnew(const FString& Map)
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (!W || !Pristine) return;
	Pending = MakeShared<FAshSaveData>(*Pristine);
	Pending->bFresh = true;
	Pending->Who = FGuid::NewGuid().ToString();  // someone new
	if (!Map.IsEmpty()) Pending->Globals.Add(TEXT("chargenstate"), -1.0);
	Checkpoint.Reset();
	DoorSaveIn = -1.f;
	UE_LOG(LogAshSave, Display, TEXT("New game"));
	FAshCellBuilder::OpenMap(W, Map.IsEmpty() ? FAshCellBuilder::InteriorMap(TEXT("Imperial Prison Ship")) : Map);
}

// Anything open belongs to the game being left.
void UAshSaveSubsystem::CloseEverything()
{
	UGameInstance* GI = GetGameInstance();
	AshLua::End();
	if (UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>()) M->Clear();
	if (UAshServicesSubsystem* Sv = GI->GetSubsystem<UAshServicesSubsystem>()) Sv->Close();
	if (UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>()) Mg->Clear();
	if (UAshDialogueSubsystem* Dl = GI->GetSubsystem<UAshDialogueSubsystem>())
	{
		Dl->End();
		if (Dl->IsJournalOpen()) Dl->ToggleJournal();
	}
	if (UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>()) Inv->CloseWindow();
	if (UAshCharacterSubsystem* Ch = GI->GetSubsystem<UAshCharacterSubsystem>())
	{
		Ch->CloseMenu();
		if (Ch->IsSheetOpen()) Ch->ToggleSheet();
	}
	if (UAshMapSubsystem* Mp = GI->GetSubsystem<UAshMapSubsystem>()) Mp->Close();
	if (UAshVoiceSubsystem* V = GI->GetSubsystem<UAshVoiceSubsystem>()) V->StopAll();
}

void UAshSaveSubsystem::OpenMenu()
{
	UGameInstance* GI = GetGameInstance();
	UAshMessageSubsystem* M = GI->GetSubsystem<UAshMessageSubsystem>();
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	if (!M || !Sc || Sc->IsMenuMode() || IsLoading()) return;
	M->ShowWithCallback(TEXT("Game paused"), {TEXT("Continue"), TEXT("Save game"), TEXT("Load game"), TEXT("New game"), TEXT("Quit"), TEXT("Options"), TEXT("Controls")},
		[WeakThis = TWeakObjectPtr<UAshSaveSubsystem>(this)](int32 Button)
		{
			UAshSaveSubsystem* Self = WeakThis.Get();
			UWorld* W = Self ? Self->GetGameInstance()->GetWorld() : nullptr;
			if (!W) return;
			UGameplayStatics::SetGamePaused(W, false);
			// After the box has gone: saving refuses while one is up.
			W->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Self, [Self, W, Button]()
			{
				if (Button == 1) Self->OpenSaveMenu();
				else if (Button == 2) Self->OpenLoadMenu();
				else if (Button == 3) Self->AskBeforeLeaving(TEXT("Start a new game?"), TEXT("Save, then start"), TEXT("Start without saving"), [](UAshSaveSubsystem& S) { S.NewGame(); });
				else if (Button == 4) Self->AskBeforeLeaving(TEXT("Quit?"), TEXT("Save and quit"), TEXT("Quit without saving"), [](UAshSaveSubsystem& S) { S.Quit(); });
				else if (Button == 5) Self->OpenOptions(false);
				else if (Button == 6)
				{
					Self->OpenOptions(false);
					if (UAshGamepadSubsystem* G = Self->GetGameInstance()->GetSubsystem<UAshGamepadSubsystem>()) G->ToggleGuide();
				}
			}));
		});
	// The whole world holds still behind the game menu: people, animation, physics and sound.
	UGameplayStatics::SetGamePaused(GI->GetWorld(), true);
}

namespace
{
constexpr int32 kSaveRows = 7;  // saves to a page of a menu

FString SaveWhen(const FAshSaveInfo& I)
{
	return (I.When + (FDateTime::Now() - FDateTime::UtcNow())).ToString(TEXT("%d/%m %H:%M"));
}

// "autosave2" says nothing to a player.
// The file's own name, without the character's folder.
FString SaveFile(const FString& Slot) { return FPaths::GetCleanFilename(Slot); }

// Every character has a folder of their own and counts their own saves from 1 in it (the owner, 30 December): "Ann/save 3 - Balmora".
void SaveNumbers(TArray<FAshSaveInfo>& All)
{
	for (FAshSaveInfo& I : All)
	{
		const FString File = SaveFile(I.Slot);
		I.Number = File.StartsWith(TEXT("save ")) && File.Split(TEXT(" - "), nullptr, &I.Place) ? FCString::Atoi(*File.RightChop(5)) : 0;
	}
}

FString SaveLabel(const FAshSaveInfo& I)
{
	return FString::Printf(TEXT("%s  -  %s"), I.bAuto ? TEXT("Autosave") : I.bQuick ? TEXT("Quick save") : I.Number > 0 ? *FString::Printf(TEXT("Save %d - %s"), I.Number, *I.Place) : *SaveFile(I.Slot), *SaveWhen(I));
}

FString SaveWords(const FString& S)
{
	FString Out = S;
	for (int32 I = 0; I < Out.Len(); ++I) if (I == 0 || Out[I - 1] == TEXT(' ')) Out[I] = FChar::ToUpper(Out[I]);
	return Out;
}
}  // namespace

TArray<FAshSaveInfo> UAshSaveSubsystem::Saves() const
{
	if (!bTidied)
	{
		bTidied = true;
		const_cast<UAshSaveSubsystem*>(this)->Tidy();
	}
	const FString Dir = SaveDir();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.ashsave")), true, false);
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(Dir / TEXT("*")), false, true);
	for (const FString& In : Folders)
	{
		if (In == TEXT("Deleted") || IsTests(In)) continue;
		TArray<FString> Inside;
		IFileManager::Get().FindFiles(Inside, *(Dir / In / TEXT("*.ashsave")), true, false);
		for (const FString& F : Inside) Files.Add(In + TEXT("/") + F);
	}
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::esm::WorldDatabase* Db = Sc ? Sc->World() : nullptr;
	TArray<FAshSaveInfo> Out;
	for (const FString& F : Files)
	{
		const FString Slot = F.LeftChop(8);  // ".ashsave"
		const FDateTime When = IFileManager::Get().GetTimeStamp(*(Dir / F));
		FAshSaveInfo& Known = Read.FindOrAdd(Slot);
		if (Known.Slot.IsEmpty() || Known.Stamp != When)
		{
			Known = FAshSaveInfo();
			Known.Slot = Slot;
			Known.When = Known.Stamp = When;
			Known.bAuto = SaveFile(Slot).StartsWith(TEXT("autosave"));
			Known.bQuick = SaveFile(Slot).StartsWith(TEXT("quicksave"));
			Known.Name = TEXT("Unknown");
			TArray<uint8> Bytes;
			FFileHelper::LoadFileToArray(Bytes, *(Dir / F), FILEREAD_Silent);
			FMemoryReader A(Bytes, true);
			uint32 Magic = 0;
			int32 Version = 0;
			A << Magic << Version;
			FAshSaveData D;
			if (Magic == kSaveMagic && Version >= 2 && Version <= kSaveVersion) D.Serialize(A, Version);
			if (!A.IsError() && !D.Map.IsEmpty())
			{
				Known.Who = D.Who;
				if (D.Written) Known.When = FDateTime(D.Written);
				Known.Name = D.Name;
				const ash::esm::RaceData* Race = Db ? Db->findRace(SaveUtf8(D.Race)) : nullptr;
				const ash::esm::ClassData* Class = Db ? Db->findClass(SaveUtf8(D.Class)) : nullptr;
				Known.About = FString::Printf(TEXT("level %d %s %s"), D.LevelsGained + 1, Race && !Race->name.empty() ? *SaveFromUtf8(Race->name) : *SaveWords(D.Race),
					Class && !Class->name.empty() ? *SaveFromUtf8(Class->name) : D.Class.StartsWith(TEXT("custom:")) ? (D.OwnClass.IsEmpty() ? TEXT("of an own class") : *D.OwnClass) : *SaveWords(D.Class));
			}
		}
		Out.Add(Known);
	}
	Out.Sort([](const FAshSaveInfo& A, const FAshSaveInfo& B) { return A.When > B.When; });
	SaveNumbers(Out);
	return Out;
}

TArray<FAshSaveInfo> UAshSaveSubsystem::MySaves() const
{
	return Saves().FilterByPredicate([this](const FAshSaveInfo& I) { return I.Who == Who; });
}

int32 UAshSaveSubsystem::People() const
{
	TSet<FString> Out;
	for (const FAshSaveInfo& I : Saves()) Out.Add(I.Who);
	return Out.Num();
}

FString UAshSaveSubsystem::FreeName(const FString& Base, bool bFromOne)
{
	for (int32 I = 1;; ++I)
	{
		const FString Name = I == 1 && !bFromOne ? Base : FString::Printf(TEXT("%s%d"), *Base, I);
		if (!IFileManager::Get().FileExists(*Path(Name))) return Name;
	}
}

// A list to choose from, with the game held still; what follows happens once the box has gone.
void UAshSaveSubsystem::Choose(const FString& Heading, const TArray<FString>& Buttons, TFunction<void(UAshSaveSubsystem&, int32)> Then)
{
	UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
	if (!M) return;
	UE_LOG(LogAshSave, Display, TEXT("%s: %s"), *Heading.Replace(TEXT("\n"), TEXT(", ")), *FString::Join(Buttons, TEXT(" | ")));
	UGameplayStatics::SetGamePaused(GetGameInstance()->GetWorld(), true);
	M->ShowWithCallback(Heading, Buttons, [WeakThis = TWeakObjectPtr<UAshSaveSubsystem>(this), Then](int32 Button)
	{
		UAshSaveSubsystem* Self = WeakThis.Get();
		UWorld* W = Self ? Self->GetGameInstance()->GetWorld() : nullptr;
		if (!W) return;
		UGameplayStatics::SetGamePaused(W, false);
		W->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Self, [Self, Then, Button]() { Then(*Self, Button); }));
	});
}

void UAshSaveSubsystem::Quit()
{
	UWorld* W = GetGameInstance()->GetWorld();
	UKismetSystemLibrary::QuitGame(W, W->GetFirstPlayerController(), EQuitPreference::Quit, false);
}

FString UAshSaveSubsystem::NextSlot() const
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	int32 Highest = 0;
	for (const FAshSaveInfo& I : MySaves()) Highest = FMath::Max(Highest, I.Number);
	const FString Where = FPaths::MakeValidFileName(Sc ? Sc->PlayerCellName() : FString(), TEXT('_'));
	return FString::Printf(TEXT("%s/save %d - %s"), *Folder(), Highest + 1, *Where);
}

// Where this character's saves are: the folder they have, else one by their name that nobody else has.
FString UAshSaveSubsystem::FolderOf(const FString& Whose, const FString& Named) const
{
	TSet<FString> Taken;
	for (const FAshSaveInfo& I : Saves())
	{
		FString In;
		if (!I.Slot.Split(TEXT("/"), &In, nullptr)) continue;
		if (I.Who == Whose) return In;
		Taken.Add(In.ToLower());
	}
	FString Base = FPaths::MakeValidFileName(Named, TEXT('_')).TrimStartAndEnd();
	if (Base.IsEmpty() || Base == TEXT("Deleted") || IsTests(Base)) Base = TEXT("Nobody");
	FString Out = Base;
	for (int32 N = 2; Taken.Contains(Out.ToLower()); ++N) Out = FString::Printf(TEXT("%s %d"), *Base, N);
	return Out;
}

FString UAshSaveSubsystem::Folder() const
{
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	return FolderOf(Who, Ch ? Ch->Name : FString());
}

// Folders beside the player's that are not a character's: those of test runs.
bool UAshSaveSubsystem::IsTests(const FString& Named)
{
	return Named.StartsWith(TEXT("Regress")) || Named == TEXT("Test") || Named == TEXT("OwnerCopy");
}

// Saves from before the folders go into them, once: numbered from the character's first, the quick save and autosaves under their old names. Nothing is
// written over and nothing is rewritten; what has another name, or cannot be read, stays where it is.
void UAshSaveSubsystem::Tidy()
{
	TArray<FAshSaveInfo> All = Saves();
	TMap<FString, int32> First;
	for (const FAshSaveInfo& I : All)
		if (!I.Slot.Contains(TEXT("/")) && I.Number > 0) { int32& N = First.FindOrAdd(I.Who, MAX_int32); N = FMath::Min(N, I.Number); }
	All.Sort([](const FAshSaveInfo& A, const FAshSaveInfo& B) { return A.When < B.When; });
	int32 Moved = 0;
	for (const FAshSaveInfo& I : All)
	{
		if (I.Slot.Contains(TEXT("/")) || I.Who.IsEmpty() || !(I.bAuto || I.bQuick || I.Number > 0)) continue;
		const FString In = FolderOf(I.Who, I.Name);
		const FString To = In + TEXT("/") + (I.Number > 0 ? FString::Printf(TEXT("save %d - %s"), I.Number - First[I.Who] + 1, *I.Place) : I.Slot);
		if (IFileManager::Get().FileExists(*Path(To))) continue;
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path(To)), true);
		if (IFileManager::Get().Move(*Path(To), *Path(I.Slot), false)) { ++Moved; UE_LOG(LogAshSave, Display, TEXT("Save '%s' is now '%s'"), *I.Slot, *To); }
	}
	if (Moved) UE_LOG(LogAshSave, Display, TEXT("%d saves put into their characters' folders"), Moved);
}

void UAshSaveSubsystem::AskBeforeLeaving(const FString& Heading, const FString& SaveFirst, const FString& Without, TFunction<void(UAshSaveSubsystem&)> Go)
{
	if (PlaySinceSave < 5.f) { Go(*this); return; }  // nothing to lose
	const int32 Minutes = FMath::RoundToInt(PlaySinceSave / 60.f);
	const FString Ago = Minutes < 1 ? FString(TEXT("less than a minute")) : Minutes == 1 ? FString(TEXT("a minute")) : FString::Printf(TEXT("%d minutes"), Minutes);
	const FString Since = MySaves().IsEmpty() ? FString(TEXT("This game has not been saved yet.")) : FString::Printf(TEXT("The last save is %s of play ago."), *Ago);
	Choose(Heading + TEXT("\n") + Since, {SaveFirst, Without, TEXT("Cancel")}, [Go](UAshSaveSubsystem& Self, int32 Button)
	{
		if (Button == 0)
		{
			FString Why;
			if (!Self.Save(Self.NextSlot(), &Why))
			{
				// Not saved: not left either.
				Self.Choose(FString::Printf(TEXT("Cannot save: %s."), *Why), {TEXT("Back")}, [](UAshSaveSubsystem& S, int32) { S.OpenMenu(); });
				return;
			}
		}
		if (Button == 0 || Button == 1) Go(Self);
		else Self.OpenMenu();
	});
}

void UAshSaveSubsystem::LoadOr(const FString& Slot, TFunction<void(UAshSaveSubsystem&)> Else)
{
	FString Why;
	if (Load(Slot, &Why)) return;
	Choose(FString::Printf(TEXT("\"%s\" cannot be loaded: %s."), *Slot, *Why), {TEXT("Back")}, [Else](UAshSaveSubsystem& Self, int32) { Else(Self); });
}

void UAshSaveSubsystem::LeaveLoadMenu()
{
	if (UAshCombatSubsystem* C = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>(); C && C->IsPlayerDead()) C->ShowDeath();
	else if (bOptionsFromTitle) OpenTitle();
}

// Not destroyed at once: the last ten thrown away lie in a folder beside the saves.
bool UAshSaveSubsystem::Discard(const FString& Slot)
{
	IFileManager& Files = IFileManager::Get();
	const FString Bin = SaveDir() / TEXT("Deleted");
	Files.MakeDirectory(*Bin, true);
	const FString To = Bin / FString::Printf(TEXT("%s (%s).ashsave"), *FPaths::MakeValidFileName(Slot), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H.%M.%S")));
	if (!Files.Move(*To, *Path(Slot))) return false;
	Files.SetTimeStamp(*To, FDateTime::UtcNow());
	if (Slot.Contains(TEXT("/"))) Files.DeleteDirectory(*FPaths::GetPath(Path(Slot)), false, false);  // only an empty one goes
	Read.Remove(Slot);
	UE_LOG(LogAshSave, Display, TEXT("Threw away %s"), *Slot);
	TArray<FString> Old;
	Files.FindFiles(Old, *(Bin / TEXT("*.ashsave")), true, false);
	Old.Sort([&](const FString& A, const FString& B) { return Files.GetTimeStamp(*(Bin / A)) > Files.GetTimeStamp(*(Bin / B)); });
	for (int32 I = 10; I < Old.Num(); ++I) Files.Delete(*(Bin / Old[I]));
	return true;
}

// In a game: the saves of whoever is being played, and from there the others. From the title: the characters by name, then their saves. Each is
// known by an id of their own (FAshSaveData::Who), so two of the same name stay two.
void UAshSaveSubsystem::OpenLoadMenu()
{
	if (!bOptionsFromTitle && !Who.IsEmpty() && Saves().ContainsByPredicate([this](const FAshSaveInfo& I) { return I.Who == Who; })) OpenLoadMenuOf(Who, 0);
	else OpenLoadPeople();
}

void UAshSaveSubsystem::OpenLoadPeople(int32 From)
{
	const TArray<FAshSaveInfo> All = Saves();
	if (All.IsEmpty()) { Say(TEXT("There is no saved game.")); LeaveLoadMenu(); return; }
	TArray<const FAshSaveInfo*> Newest;  // of each character
	TMap<FString, int32> Count;
	for (const FAshSaveInfo& I : All)
		if (++Count.FindOrAdd(I.Who) == 1) Newest.Add(&I);
	if (Newest.Num() == 1) { OpenLoadMenuOf(Newest[0]->Who, 0); return; }
	From = FMath::Clamp(From, 0, Newest.Num() - 1);
	TArray<FString> Buttons, People_;
	for (int32 K = From; K < Newest.Num() && K < From + kSaveRows; ++K)
	{
		const FAshSaveInfo* I = Newest[K];
		const int32 N = Count[I->Who];
		Buttons.Add(FString::Printf(TEXT("%s  >    %s, %d %s"), *I->Name, *I->About, N, N == 1 ? TEXT("save") : TEXT("saves")));
		People_.Add(I->Who);
	}
	const int32 More = From + People_.Num() < Newest.Num() ? Buttons.Add(FString::Printf(TEXT("More characters (%d)"), Newest.Num() - From - People_.Num())) : INDEX_NONE;
	const bool bOwn = From == 0 && !bOptionsFromTitle && !Who.IsEmpty() && Count.Contains(Who);
	Buttons.Add(From > 0 || bOwn ? TEXT("Back") : TEXT("Cancel"));
	Choose(TEXT("Load game: which character?"), Buttons, [People_, More, From, bOwn](UAshSaveSubsystem& Self, int32 Button)
	{
		if (People_.IsValidIndex(Button)) Self.OpenLoadMenuOf(People_[Button], 0);
		else if (More != INDEX_NONE && Button == More) Self.OpenLoadPeople(From + kSaveRows);
		else if (From > 0) Self.OpenLoadPeople(From - kSaveRows);
		else if (bOwn) Self.OpenLoadMenuOf(Self.Who, 0);
		else Self.LeaveLoadMenu();
	});
}

void UAshSaveSubsystem::OpenLoadMenuOf(const FString& Whose, int32 From, bool bDelete)
{
	const TArray<FAshSaveInfo> Mine = Saves().FilterByPredicate([&](const FAshSaveInfo& I) { return I.Who == Whose; });
	if (Mine.IsEmpty()) { OpenLoadPeople(); return; }  // the last one was thrown away
	From = FMath::Clamp(From, 0, Mine.Num() - 1);
	TArray<FString> Buttons, Slots;
	for (int32 I = From; I < Mine.Num() && I < From + kSaveRows; ++I)
	{
		Buttons.Add(SaveLabel(Mine[I]));
		Slots.Add(Mine[I].Slot);
	}
	const int32 Older = From + Slots.Num() < Mine.Num() ? Buttons.Add(FString::Printf(TEXT("Older saves (%d)"), Mine.Num() - From - Slots.Num())) : INDEX_NONE;
	const int32 Throw = bDelete ? INDEX_NONE : Buttons.Add(TEXT("Delete a save..."));
	// One's own saves are where the menu begins; the others are a step further in.
	const bool bMine = !bOptionsFromTitle && Whose == Who;
	const int32 Others = bMine && !bDelete && From == 0 && People() > 1 ? Buttons.Add(TEXT("Other characters...")) : INDEX_NONE;
	const bool bBack = bDelete || From > 0 || (!bMine && People() > 1);
	Buttons.Add(bBack ? TEXT("Back") : TEXT("Cancel"));
	const TArray<FString> Labels = Buttons;
	Choose(FString::Printf(TEXT("%s\n%s, %s"), bDelete ? TEXT("Delete which save?") : TEXT("Load game"), *Mine[0].Name, *Mine[0].About), Buttons, [Slots, Labels, Older, Throw, Others, bBack, bDelete, Whose, From](UAshSaveSubsystem& Self, int32 Button)
	{
		const auto Again = [Whose, From, bDelete](UAshSaveSubsystem& S) { S.OpenLoadMenuOf(Whose, From, bDelete); };
		if (Slots.IsValidIndex(Button) && bDelete)
			Self.Choose(FString::Printf(TEXT("Delete this save?\n%s"), *Labels[Button]), {TEXT("Delete"), TEXT("Cancel")}, [Slot = Slots[Button], Whose, Again](UAshSaveSubsystem& S, int32 Sure)
			{
				if (Sure != 0) { Again(S); return; }
				if (!S.Discard(Slot)) S.Say(TEXT("It could not be deleted."));
				S.OpenLoadMenuOf(Whose, 0);
			});
		else if (Slots.IsValidIndex(Button)) Self.LoadOr(Slots[Button], Again);
		else if (Older != INDEX_NONE && Button == Older) Self.OpenLoadMenuOf(Whose, From + kSaveRows, bDelete);
		else if (Throw != INDEX_NONE && Button == Throw) Self.OpenLoadMenuOf(Whose, From, true);
		else if (Others != INDEX_NONE && Button == Others) Self.OpenLoadPeople();
		else if (From > 0) Self.OpenLoadMenuOf(Whose, From - kSaveRows, bDelete);
		else if (bDelete) Self.OpenLoadMenuOf(Whose, 0);
		else if (bBack) Self.OpenLoadPeople();
		else Self.LeaveLoadMenu();
	});
}

FString UAshSaveSubsystem::Latest() const
{
	const TArray<FAshSaveInfo> All = Saves();
	return All.Num() ? All[0].Slot : FString();
}

// A new numbered save named for where the player is, or over one of this character's newest.
void UAshSaveSubsystem::OpenSaveMenu()
{
	TArray<FString> Buttons = {TEXT("New save")}, Slots = {FString()};
	for (const FAshSaveInfo& I : Saves())
	{
		if (I.Number <= 0) continue;
		if (I.Who != Who || Slots.Num() > kSaveRows) continue;
		Buttons.Add(TEXT("Replace ") + SaveLabel(I));
		Slots.Add(I.Slot);
	}
	Slots[0] = NextSlot();
	Buttons.Add(TEXT("Cancel"));
	const TArray<FString> Labels = Buttons;
	Choose(TEXT("Save game"), Buttons, [Slots, Labels](UAshSaveSubsystem& Self, int32 Button)
	{
		if (!Slots.IsValidIndex(Button)) return;
		const auto Write = [Slot = Slots[Button]](UAshSaveSubsystem& S)
		{
			FString Why;
			S.Say(S.Save(Slot, &Why) ? FString(TEXT("Game saved.")) : FString::Printf(TEXT("Cannot save: %s."), *Why));
		};
		if (Button == 0) { Write(Self); return; }
		Self.Choose(FString::Printf(TEXT("%s?\nWhat it holds will be lost."), *Labels[Button]), {TEXT("Replace"), TEXT("Cancel")}, [Write](UAshSaveSubsystem& S, int32 Sure)
		{
			if (Sure == 0) Write(S);
			else S.OpenSaveMenu();
		});
	});
}

static FAutoConsoleCommandWithWorld GAshSaveMenuCmd(TEXT("Ash.SaveMenu"), TEXT("Open the save slot menu"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		if (W && W->GetGameInstance())
			if (UAshSaveSubsystem* S = W->GetGameInstance()->GetSubsystem<UAshSaveSubsystem>()) S->OpenSaveMenu();
	}));

// Each character has one quick save and their own autosaves, so starting someone new never writes over another's.
void UAshSaveSubsystem::QuickSave()
{
	const FAshSaveInfo* Had = nullptr;
	const TArray<FAshSaveInfo> Mine = MySaves();
	for (const FAshSaveInfo& I : Mine) if (I.bQuick && !Had) Had = &I;
	FString Why;
	Say(Save(Had ? Had->Slot : FreeName(Folder() + TEXT("/quicksave"), false), &Why) ? FString(TEXT("Game saved.")) : FString::Printf(TEXT("Cannot save: %s."), *Why));
}

void UAshSaveSubsystem::QuickLoad()
{
	for (const FAshSaveInfo& I : MySaves())
		if (I.bQuick)
		{
			FString Why;
			if (!Load(I.Slot, &Why)) Say(FString::Printf(TEXT("The quick save cannot be loaded: %s."), *Why));
			return;
		}
	Say(TEXT("There is no quick save."));
}

void UAshSaveSubsystem::Autosave(const TCHAR* Reason)
{
	// The oldest of this character's rotating slots, once they have all of them.
	FString Slot;
	int32 Have = 0;
	for (const FAshSaveInfo& I : MySaves())
		if (I.bAuto) { ++Have; Slot = I.Slot; }  // newest first: the last is the oldest
	if (Have < kSaveAutosaveSlots) Slot = FreeName(Folder() + TEXT("/autosave"), true);
	FString Why;
	if (Save(Slot, &Why))
	{
		UE_LOG(LogAshSave, Display, TEXT("Autosave (%s) in %s"), Reason, *Slot);
		return;
	}
	// The player counts on these. Tried again after the next while of play, not every frame.
	++AutosavesFailed;
	Say(FString::Printf(TEXT("The autosave failed: %s."), *Why));
}

void UAshSaveSubsystem::Tick(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	if (!W || !W->IsGameWorld() || !W->HasBegunPlay()) return;
	if (Title.IsValid() || WantsScenery()) PoseScenery();
	if (SettleFrames > 0) { --SettleFrames; return; }
	const float Minutes = CVarAshAutosaveMinutes.GetValueOnGameThread() >= 0.f ? CVarAshAutosaveMinutes.GetValueOnGameThread() : AshOptions::AutosaveMinutes();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (Sc && !Sc->IsMenuMode()) PlaySinceSave += DeltaTime;
	if (DoorSaveIn >= 0.f && (DoorSaveIn -= DeltaTime) < 0.f) bCheckpointDue = true;
	// The checkpoint a death returns to: taken on arriving somewhere (and at the start), when nothing stands in the way.
	if (DoorSaveIn < 0.f && (bCheckpointDue || Checkpoint.IsEmpty()) && CanSave(nullptr) && !InCombat())
	{
		FAshSaveData D;
		if (Snapshot(Checkpoint, D, nullptr)) UE_LOG(LogAshSave, Display, TEXT("Checkpoint: %s"), *D.Summary());
		bCheckpointDue = false;
		if (!bTitleConsidered)
		{
			const bool bScenery = WantsScenery();
			bTitleConsidered = true;
			AshOptions::Apply();
			if (bScenery) OpenTitle();  // not the two logo films first: they would say that Bethesda presents this (D-21)
		}
		if (Minutes > 0.f && PlaySinceSave >= kSaveDoorGapSeconds && bArrived) Autosave(TEXT("door"));
		bArrived = false;
	}
	// Due but not possible now (a fight, a menu): tried again on a later frame.
	if (Minutes > 0.f && PlaySinceSave >= Minutes * 60.f * (1 + AutosavesFailed) && CanSave(nullptr) && !InCombat()) Autosave(TEXT("timer"));
}

void UAshSaveSubsystem::FocusMenu(TSharedPtr<SWidget> Widget)
{
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	UGameplayStatics::SetGamePaused(GetGameInstance()->GetWorld(), Widget.IsValid());
	if (!PC) return;
	PC->SetShowMouseCursor(Widget.IsValid());
	if (Widget)
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Widget);
		PC->SetInputMode(Mode);
		FSlateApplication::Get().SetKeyboardFocus(Widget);
	}
	else AshPad::Restore(GetGameInstance());
}

const FVector UAshSaveSubsystem::SceneryAt(36500.0, 129500.0, 500.0);

bool UAshSaveSubsystem::WantsScenery() const
{
	const FString Line = FCommandLine::Get();
	return !bTitleConsidered && !Line.Contains(TEXT("ExecCmds=")) && !Line.Contains(TEXT("AshCell=")) && !FParse::Param(*Line, TEXT("AshNoTitle"));
}

// The eye hangs still in the air and sways a little; it is nine in the morning and the sky is clear.
void UAshSaveSubsystem::PoseScenery()
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr;
	if (!P || !FAshCellBuilder::IsExteriorUrl(W)) return;
	if (!P->IsFlying()) P->ToggleFly();
	if (FVector::Dist(P->GetActorLocation(), SceneryAt) > 5.0)
	{
		P->SetActorLocation(SceneryAt, false, nullptr, ETeleportType::TeleportPhysics);
		if (UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) Clock->SetHour(9.f);  // the sun stands behind the rock
		for (TActorIterator<AAshSky> It(W); It; ++It) It->ForceWeather(int32(EAshWeather::Clear), true);
	}
	// The days go by behind the menu, to show the light: an hour of the morning, noon and evening in ten seconds, of the night in four (the owner's wish).
	// Only the hour turns: no day is counted, and a game begun or loaded sets its own.
	else if (UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>(); Clock && Title.IsValid())
	{
		const float H = Clock->GetHour(), Stick = float(AshPad::RightStick().X);
		// The right stick hurries the sun, or sends it back (the owner's idea): up to an hour and a half a second either way.
		const float Pace = FMath::Abs(Stick) < 0.12f ? 1.f / (H > 21.f || H < 4.f ? 4.f : 10.f) : FMath::Sign(Stick) * FMath::Square(Stick) * 1.5f;
		Clock->SetHour(FMath::Fmod(H + FMath::Min(float(FApp::GetDeltaTime()), 0.1f) * Pace + 24.f, 24.f));
	}
	const double T = FPlatformTime::Seconds();
	PC->SetControlRotation(FRotator(34.0 + 0.7 * FMath::Sin(T * 0.11), 12.0 + 1.6 * FMath::Sin(T * 0.07), 0.0));
}

void UAshSaveSubsystem::OpenTitle()
{
	if (!GEngine || !GEngine->GameViewport || Title.IsValid()) return;
	bOptionsFromTitle = false;
	// The world behind the title is only scenery: nothing it said belongs on the menu.
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>()) M->Clear();
	TArray<FString> Choices;
	TArray<int32> Actions;  // 0 continue, 1 new, 2 load, 3 options, 4 quit, 5 plugins
	if (!Latest().IsEmpty()) { Choices.Add(TEXT("Continue")); Actions.Add(0); }
	Choices.Add(TEXT("New game")); Actions.Add(1);
	if (!Latest().IsEmpty()) { Choices.Add(TEXT("Load game")); Actions.Add(2); }
	Choices.Add(TEXT("Plugins")); Actions.Add(5);
	Choices.Add(TEXT("Enhancements")); Actions.Add(6);
	Choices.Add(TEXT("Options")); Actions.Add(3);
	Choices.Add(TEXT("Quit")); Actions.Add(4);
	TitleActions = Actions;
	Title = SNew(SAshTitleWindow).Choices(Choices).OnChoice(SAshTitleWindow::FOnChoice::CreateLambda([this](int32 Index) { PickTitle(Index); }));
	GEngine->GameViewport->AddViewportWidgetContent(Title.ToSharedRef(), 90);
	AshPad::Menu(Title.ToSharedRef(), 90, TEXT("A: choose    Right stick: the time of day"));
	UE_LOG(LogAshSave, Display, TEXT("Title: %s"), *FString::Join(Choices, TEXT(" | ")));
	FocusMenu(Title);
	UGameplayStatics::SetGamePaused(GetGameInstance()->GetWorld(), false);  // water and clouds go on; people stand, as in every menu
}

void UAshSaveSubsystem::PickTitle(int32 Index)
{
	if (!Title.IsValid() || !TitleActions.IsValidIndex(Index)) return;
	const int32 Action = TitleActions[Index];  // 0 continue, 1 new, 2 load, 3 options, 4 quit
	UWorld* W = GetGameInstance()->GetWorld();
	if (Action == 4) { UKismetSystemLibrary::QuitGame(W, W->GetFirstPlayerController(), EQuitPreference::Quit, false); return; }
	CloseTitle();
	if (Action == 0) LoadOr(Latest(), [](UAshSaveSubsystem& S) { S.OpenTitle(); });
	else if (Action == 1) 
	{
		if (UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) Clock->SetHour(9.f);  // behind the menu it was any time of day
		NewGame();
	}
	else if (Action == 2) { bOptionsFromTitle = true; OpenLoadMenu(); }
	else if (Action == 5) OpenPlugins(true);
	else if (Action == 6) OpenEnhancements(true);
	else OpenOptions(true);
}

void UAshSaveSubsystem::CloseTitle()
{
	if (!Title.IsValid()) return;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Title.ToSharedRef());
	Title.Reset();
	FocusMenu(nullptr);
}

void UAshSaveSubsystem::OpenOptions(bool bFromTitle)
{
	if (!GEngine || !GEngine->GameViewport || Options.IsValid()) return;
	bOptionsFromTitle = bFromTitle;
	Options = SNew(SAshListWindow).OnClose(FSimpleDelegate::CreateUObject(this, &UAshSaveSubsystem::CloseOptions));
	GEngine->GameViewport->AddViewportWidgetContent(Options.ToSharedRef(), 91);
	AshPad::Menu(Options.ToSharedRef(), 91);
	FillOptions();
	FocusMenu(Options);
}

void UAshSaveSubsystem::OpenPlugins(bool bFromTitle)
{
	OpenOptions(bFromTitle);
	if (!Options.IsValid()) return;
	AshMods::Fill(Options.ToSharedRef(), GetGameInstance(), [this]() { CloseOptions(); });
	FocusMenu(Options);
}

void UAshSaveSubsystem::OpenEnhancements(bool bFromTitle)
{
	OpenOptions(bFromTitle);
	UAshEnhance* E = GetGameInstance()->GetSubsystem<UAshEnhance>();
	if (!Options.IsValid() || !E) return;
	E->Fill(Options.ToSharedRef(), [this]() { CloseOptions(); });
	FocusMenu(Options);
}

void UAshSaveSubsystem::CloseOptions()
{
	AshScreenPage::Cancel();
	if (!Options.IsValid()) return;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Options.ToSharedRef());
	Options.Reset();
	bBindingKeys = bBindingPad = bResetOptions = false;
	FocusMenu(nullptr);
	if (bOptionsFromTitle) OpenTitle();
}

void UAshSaveSubsystem::FillBindings()
{
	const auto Apply = [this]()
	{
		UWorld* W = GetGameInstance()->GetWorld();
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (AAshPlayerCharacter* P = PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr) P->Rebind();
		if (UAshTravelSubsystem* T = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>()) T->Rebind(W);
	};
	AshKeyPage::Fill(Options.ToSharedRef(), Apply, [this]() { bBindingKeys = bBindingPad = false; FillOptions(); }, FString(), bBindingPad);
}

void UAshSaveSubsystem::FillOptions()
{
	if (!Options.IsValid()) return;
	if (bBindingKeys) { FillBindings(); return; }
	static const TCHAR* Qualities[4] = {TEXT("low"), TEXT("medium"), TEXT("high"), TEXT("epic")};
	TArray<FAshRow> Rows;
	auto Row = [this, &Rows](int32 Column, const FString& Label, TFunction<void()> Change)
	{
		Rows.Add({Label, Column, true, [this, Change]() { Change(); FillOptions(); }});
	};
	const float Autosave = AshOptions::AutosaveMinutes();
	const bool bResetAsked = bResetOptions;  // the next press of anything else forgets that it was asked
	bResetOptions = false;
	const auto Level = [](int32 L) { return L < 0 ? TEXT("as the quality") : Qualities[FMath::Clamp(L, 0, 3)]; };
	const auto Hundredths = [](float V) { return FMath::RoundToInt(V * 100.f); };
	Row(0, FString::Printf(TEXT("Mouse sensitivity: %d%%"), FMath::RoundToInt(AshOptions::LookSensitivity() * 100)), []() { AshOptions::NextLookSensitivity(); });
	Row(0, FString::Printf(TEXT("Invert mouse up and down: %s"), AshOptions::InvertY() ? TEXT("yes") : TEXT("no")), []() { AshOptions::ToggleInvertY(); });
	Row(0, FString::Printf(TEXT("Stick speed: %d%%"), Hundredths(AshOptions::StickSpeed())), []() { AshOptions::NextStickSpeed(); });
	Row(0, FString::Printf(TEXT("Dead zone of the sticks: %d%%"), Hundredths(AshOptions::DeadZone())), []() { AshOptions::NextDeadZone(); });
	Row(0, AshOptions::Vibration() > 0.f ? FString::Printf(TEXT("Vibration: %d%%"), Hundredths(AshOptions::Vibration())) : FString(TEXT("Vibration: off")), []() { AshOptions::NextVibration(); });
	static const TCHAR* const Makes[4] = {TEXT("by the controller"), TEXT("Xbox"), TEXT("PlayStation"), TEXT("Nintendo")};
	Row(0, FString::Printf(TEXT("Names of the buttons: %s"), Makes[AshOptions::PadNames() + 1]), []() { AshOptions::NextPadNames(); });
	Row(0, FString::Printf(TEXT("Always the best blow: %s"), AshOptions::BestBlow() ? TEXT("yes") : TEXT("no")), []() { AshOptions::ToggleBestBlow(); });
	Row(0, FString::Printf(TEXT("Field of view: %d"), int32(AshOptions::FieldOfView())), []() { AshOptions::NextFieldOfView(); });
	Row(0, FString::Printf(TEXT("Motion blur: %s"), AshOptions::MotionBlur() ? TEXT("yes") : TEXT("no")), []() { AshOptions::ToggleMotionBlur(); });
	Row(0, FString::Printf(TEXT("Volume of everything: %d%%"), FMath::RoundToInt(AshOptions::Volume() * 100)), []() { AshOptions::NextVolume(); });
	Row(1, FString::Printf(TEXT("Graphics quality: %s"), Qualities[FMath::Clamp(AshOptions::Quality(), 0, 3)]), []() { AshOptions::NextQuality(); });
	static const TCHAR* const Reach[4] = {TEXT("near"), TEXT("usual"), TEXT("far (slower)"), TEXT("very far (much slower)")};
	Row(1, FString::Printf(TEXT("View distance: %s"), Reach[AshOptions::ViewDistance() - 1]), []() { AshOptions::NextViewDistance(); });
	const int32 Share = AshOptions::Upscaling();
	Row(1, FString::Printf(TEXT("Upscaling: %s"), Share <= 0 ? TEXT("automatic") : Share >= 100 ? TEXT("off (every pixel, slowest)") : Share >= 75 ? TEXT("sharp (75%)") : Share >= 67 ? TEXT("balanced (67%)") : Share >= 58 ? TEXT("fast (58%)") : TEXT("fastest (50%)")), []() { AshOptions::NextUpscaling(); });
	Row(1, FString::Printf(TEXT("Shadows: %s"), Level(AshOptions::Shadows())), []() { AshOptions::NextShadows(); });
	Row(1, FString::Printf(TEXT("Vertical sync: %s"), AshOptions::VSync() ? TEXT("on") : TEXT("off")), []() { AshOptions::ToggleVSync(); });
	Row(1, AshOptions::FrameLimit() > 0 ? FString::Printf(TEXT("Frame limit: %d"), AshOptions::FrameLimit()) : FString(TEXT("Frame limit: none")), []() { AshOptions::NextFrameLimit(); });
	Row(1, FString::Printf(TEXT("Colours for the colour-blind: %s"), AshOptions::PlainColours() ? TEXT("on") : TEXT("off")), []() { AshOptions::TogglePlainColours(); });
	Row(1, Autosave > 0.f ? FString::Printf(TEXT("Autosave: every %d minutes"), int32(Autosave)) : FString(TEXT("Autosave: off")), []() { AshOptions::NextAutosaveMinutes(); });
	Row(0, FString::Printf(TEXT("Music: %d%%"), FMath::RoundToInt(AshOptions::MusicVolume() * 100)), []() { AshOptions::NextMusicVolume(); });
	Row(0, FString::Printf(TEXT("Voices: %d%%"), FMath::RoundToInt(AshOptions::VoiceVolume() * 100)), []() { AshOptions::NextVoiceVolume(); });
	Row(0, FString::Printf(TEXT("Effects: %d%%"), FMath::RoundToInt(AshOptions::EffectsVolume() * 100)), []() { AshOptions::NextEffectsVolume(); });
	Row(0, FString::Printf(TEXT("Footsteps: %d%%"), FMath::RoundToInt(AshOptions::FootstepsVolume() * 100)), []() { AshOptions::NextFootstepsVolume(); });
	Row(0, FString::Printf(TEXT("Subtitles: %s"), AshOptions::Subtitles() ? TEXT("on") : TEXT("off")), []() { AshOptions::ToggleSubtitles(); });
	Rows.Add({TEXT("Screen: ") + AshScreenPage::Now() + TEXT("..."), 1, true, [this]() { AshScreenPage::Fill(Options.ToSharedRef(), [this]() { FillOptions(); }); }});
	if (AshLua::HasMods()) Rows.Add({TEXT("Settings of mods..."), 1, true, [this]() { AshLua::Settings(Options.ToSharedRef(), [this]() { FillOptions(); }); }});
	Rows.Add({TEXT("Rules: new or classic..."), 1, true, [this]() { AshRules::Fill(Options.ToSharedRef(), [this]() { FillOptions(); }); }});
	Row(1, FString::Printf(TEXT("Text and menu size: %d%%"), FMath::RoundToInt(AshOptions::TextSize() * 100)), []() { AshOptions::NextTextSize(); });
	Row(1, FString::Printf(TEXT("Brightness: %.1f"), AshOptions::Brightness()), []() { AshOptions::NextBrightness(); });
	Row(1, FString::Printf(TEXT("Fire: %s"), AshOptions::RealFire() ? TEXT("with depth") : TEXT("original")), []() { AshOptions::ToggleRealFire(); });
	Row(1, FString::Printf(TEXT("Smooth the original models: %s"), AshOptions::SmoothModels() ? TEXT("on") : TEXT("off")), []() { AshOptions::ToggleSmoothModels(); });
	if (AshLook::Supported())
		Row(1, FString::Printf(TEXT("Light and air: %s"), AshOptions::UnrealLight() ? TEXT("unreal") : TEXT("classic")), []() { AshOptions::ToggleUnrealLight(); });
	else
		Row(1, TEXT("Light and air: classic (unreal needs ray tracing)"), []() {});
	const float Hard = AshOptions::Difficulty();
	Row(1, FString::Printf(TEXT("Difficulty: %s"), Hard < 0.6f ? TEXT("very easy") : Hard < 0.9f ? TEXT("easy") : Hard < 1.2f ? TEXT("normal") : Hard < 1.7f ? TEXT("hard") : TEXT("very hard")), []() { AshOptions::NextDifficulty(); });
	Row(0, FString::Printf(TEXT("Walking speed: %d%%"), FMath::RoundToInt(AshOptions::WalkingPace() * 100)), []() { AshOptions::NextWalkingPace(); });
	static const TCHAR* const Many[3] = {TEXT("off"), TEXT("some"), TEXT("many")};
	if (UAshLivelySubsystem* L = GetGameInstance()->GetSubsystem<UAshLivelySubsystem>(); L && L->IsInstalled())
		Row(1, FString::Printf(TEXT("More enemies in the wilds: %s"), Many[AshOptions::MoreEnemies()]), []() { AshOptions::NextMoreEnemies(); });
	static const TCHAR* const Dense[4] = {TEXT("off"), TEXT("low"), TEXT("medium"), TEXT("high")};
	if (UAshScatterSubsystem* S = GetGameInstance()->GetSubsystem<UAshScatterSubsystem>(); S && S->IsInstalled())
		Row(1, FString::Printf(TEXT("Grass and clutter: %s"), Dense[AshOptions::GrassAndClutter()]), []() { AshOptions::NextGrassAndClutter(); });
	Row(1, FString::Printf(TEXT("Frames per second: %s"), AshOptions::ShowFps() ? TEXT("shown") : TEXT("hidden")), []() { AshOptions::ToggleShowFps(); });
	Rows.Add({TEXT("Key bindings..."), 0, true, [this]() { bBindingKeys = true; FillOptions(); }});
	Rows.Add({TEXT("Controller buttons..."), 0, true, [this]() { bBindingKeys = bBindingPad = true; FillOptions(); }});
	Row(0, TEXT("Controls..."), [this]() { if (UAshGamepadSubsystem* G = GetGameInstance()->GetSubsystem<UAshGamepadSubsystem>()) G->ToggleGuide(); });
	Row(0, TEXT("Credits..."), [this]() { if (UAshGamepadSubsystem* G = GetGameInstance()->GetSubsystem<UAshGamepadSubsystem>()) G->ToggleCredits(); });
	Rows.Add({bResetAsked ? TEXT("Reset the options: press again to do it") : TEXT("Reset the options (not keys and screen)"), 1, true, [this, bResetAsked]()
	{
		if (bResetAsked) AshOptions::ResetAll();
		else bResetOptions = true;
		FillOptions();
	}});
	Rows.Add({TEXT("Back"), 1, true, [this]() { CloseOptions(); }});
	Options->Set(TEXT("Options"), AshPad::Active() ? AshPad::Say(TEXT("A: change an option    B: go back")) : FString(TEXT("Click an option, or go to it with the arrows and press Enter, to change it. Escape to go back.")), {TEXT("Controls and sound"), TEXT("Game")}, MoveTemp(Rows));
}

static FAutoConsoleCommandWithWorld GAshTitleCmd(TEXT("Ash.Title"), TEXT("Ash.Title: show the title screen"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->OpenTitle();
	}));
// The title's buttons by number, for tests: the same path a click takes.
static FAutoConsoleCommandWithWorldAndArgs GAshTitlePickCmd(TEXT("Ash.TitlePick"), TEXT("Ash.TitlePick <row>: choose on the title screen"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W); S && A.Num()) S->PickTitle(A[0] == TEXT("new") ? S->TitleRowOf(1) : FCString::Atoi(*A[0]));
	}));
static FAutoConsoleCommandWithWorld GAshOptionsCmd(TEXT("Ash.Options"), TEXT("Ash.Options: open the options"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->OpenOptions(false);
	}));
static FAutoConsoleCommandWithWorld GAshEnhancePageCmd(TEXT("Ash.Enhancements"), TEXT("Ash.Enhancements: open the page of enhancements"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->OpenEnhancements(false);
	}));
static FAutoConsoleCommandWithWorld GAshPluginsCmd(TEXT("Ash.Plugins"), TEXT("Ash.Plugins: open the page of plugins"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->OpenPlugins(false);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshOptionPickCmd(TEXT("Ash.OptionPick"), TEXT("Ash.OptionPick <start of a row>: choose it, as a click does (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W);
		SAshListWindow* L = S ? S->OptionsWindow() : nullptr;
		if (!L) return;
		const FString What = FString::Join(A, TEXT(" "));  // the whole row before one that only begins so ("Back" the way out, not the key)
		const int32 Whole = L->GetRows().IndexOfByPredicate([&](const FAshRow& R) { return R.Label == What; });
		L->Pick(Whole != INDEX_NONE ? Whole : L->GetRows().IndexOfByPredicate([&](const FAshRow& R) { return R.Label.StartsWith(What); }));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshSaveCmd(TEXT("Ash.Save"), TEXT("Ash.Save [name]: save the game"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W);
		if (!S) return;
		FString Why;
		if (!S->Save(A.Num() ? A[0] : FString(TEXT("quicksave")), &Why)) UE_LOG(LogAshSave, Warning, TEXT("Not saved: %s"), *Why);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshAutosaveCmd(TEXT("Ash.Autosave"), TEXT("Ash.Autosave: an autosave now (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->Autosave(TEXT("asked for"));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshLoadMenuCmd(TEXT("Ash.LoadMenu"), TEXT("Ash.LoadMenu: open the load menu"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->OpenLoadMenu();
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshAnewCmd(TEXT("Ash.Anew"), TEXT("Ash.Anew <interior>: a new game there, with the opening behind (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->NewGame(A.Num() ? FAshCellBuilder::InteriorMap(FString::Join(A, TEXT(" "))) : FString());
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshNameCmd(TEXT("Ash.Name"), TEXT("Ash.Name <name>: name the player (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (UAshCharacterSubsystem* C = W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>() : nullptr) C->SetName(FString::Join(A, TEXT(" ")));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshLoadCmd(TEXT("Ash.Load"), TEXT("Ash.Load [name]: load a saved game (default: the newest)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->Load(A.Num() ? FString::Join(A, TEXT(" ")) : S->Latest());
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshSpoilCmd(TEXT("Ash.SpoilSave"), TEXT("Ash.SpoilSave <name>: cut a save of a test run short, so that it cannot be read"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld*) {
		FString Sub;
		if (A.IsEmpty() || !FParse::Value(FCommandLine::Get(), TEXT("AshSaves="), Sub)) return;  // never the player's own
		const FString File = FPaths::ProjectSavedDir() / TEXT("SaveGames") / FPaths::MakeValidFileName(Sub) / (FPaths::MakeValidFileName(A[0]) + TEXT(".ashsave"));
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *File) && Bytes.Num() > 64) 
		{
			Bytes.SetNum(64);
			FFileHelper::SaveArrayToFile(Bytes, *File);
			IFileManager::Get().SetTimeStamp(*File, FDateTime::UtcNow() + FTimespan::FromSeconds(5));  // seen as changed, and the newest
		}
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshMenuCmd(TEXT("Ash.Menu"), TEXT("Ash.Menu: open the game menu (Escape)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W) {
		if (UAshSaveSubsystem* S = UAshSaveSubsystem::Get(W)) S->OpenMenu();
	}));

// Regression cases run inside the game (docs/testing.md "Cases"). -AshCases=<file> names a plan: the case files to run
// and, after "only", the cases wanted. Each case starts from a new game in its own cell, then does its steps one after
// another: act, wait for something with a limit, compare the game's state with what it should be. Results go to
// -AshResults=<file>, a line per event written at once, so a crash still says which case it was in. No case passes
// unless it reached its end and compared something on the way.
#include "CoreMinimal.h"
#include "AshAssets.h"
#include "AshEnhance.h"
#include "AshWanderComponent.h"
#include "Kismet/GameplayStatics.h"
#include "AshActors.h"
#include "AshFilm.h"
#include "AshWheel.h"
#include "ActiveSound.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "AshPortrait.h"
#include "Engine/SkeletalMesh.h"
#include "AshAmbience.h"
#include "AshLua.h"
#include "AshMusic.h"
#include "AshNav.h"
#include "AshSound.h"
#include "AshVoice.h"
#include "AshWear.h"
#include "AshStreet.h"
#include "AshWerewolf.h"

#include "AshCells.h"
#include "AshCharacter.h"
#include "AshFirstPerson.h"
#include "AshCombat.h"
#include "AshRules.h"
#include "AshPick.h"
#include "AshHold.h"
#include "AshLimp.h"
#include "AshLook.h"
#include "AshPerks.h"
#include "AshFigure.h"
#include "AshDrift.h"
#include "AshBehind.h"
#include "AshRipples.h"
#include "AshSaddle.h"
#include "AshStorm.h"
#include "AshCombatComponent.h"
#include "AshCount.h"
#include "AshFade.h"
#include "AshGamepad.h"
#include "AshQuickKeys.h"
#include "AshMap.h"
#include "AshTravelMap.h"
#include "AshDialogue.h"
#include "AshDialogueWindow.h"
#include "AshJournalWindow.h"
#include "AshDoors.h"
#include "AshMoving.h"
#include "AshWorld.h"
#include "AshInventory.h"
#include "AshLive.h"
#include "AshBag.h"
#include "AshPages.h"
#include "Widgets/Layout/SScrollBox.h"
#include "AshActors.h"
#include "AshLively.h"
#include "AshScatter.h"
#include "AshListWindow.h"
#include "AshLoadingScreen.h"
#include "AshColours.h"
#include "AshHandy.h"
#include "AshMagic.h"
#include "AshSpellShow.h"
#include "AshMap.h"
#include "AshMessages.h"
#include "AshOptions.h"
#include "AshQuests.h"
#include "AshPlayer.h"
#include "AshRide.h"
#include "AshReference.h"
#include "AshSave.h"
#include "AshScripts.h"
#include "AshServices.h"
#include "AshSky.h"
#include "AshUnits.h"
#include "AshVoice.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/UserInterfaceSettings.h"
#include "Sound/SoundClass.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "AshInventoryWindow.h"
#include "AshTone.h"
#include "AshWrite.h"
#include "EngineUtils.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWave.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"
#include "ash/magic/Magic.h"
#include "ash/script/Vm.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCase, Log, All);

namespace AshCases
{
std::string S8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString F8(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
constexpr float kUnit = 1.32f;            // cm in an original unit
constexpr float kWait = 20.f;             // game seconds a wait lasts unless it says otherwise
constexpr double kCaseWallLimit = 240.0;  // real seconds before a case is given up, unless it says "limit:"
constexpr float kWalk = 60.f;             // game seconds a walk may take before the rest of it is a teleport
constexpr float kLook = 1.2f;             // seconds between looks at whether a walker gets anywhere
constexpr int32 kTries = 5;               // times a walker steps aside before it gives up

// Errors anything logs, and what the game has told the player, since the case began.
class FListener final : public FOutputDevice
{
public:
	virtual bool CanBeUsedOnAnyThread() const override { return true; }
	virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		FScopeLock L(&Lock);
		// The engine complains about its own input mode on every map change, and about focus for our windows.
		if (const int32 Level = Verbosity & ELogVerbosity::VerbosityMask; Level > 0 && Level <= ELogVerbosity::Error && Category != TEXT("LogEnhancedInput") && Category != TEXT("LogPlayerController")) Errors.Add(Category.ToString() + TEXT(": ") + V);
		if (Category == TEXT("LogAshMessages")) Messages.Add(V);
		if (Category.ToString().StartsWith(TEXT("LogAsh")) && Category != TEXT("LogAshCase"))
		{
			Recent.Add(FString(V).Left(160));
			if (Recent.Num() > Keep) Recent.RemoveAt(0);
		}
	}
	void Reset() { FScopeLock L(&Lock); Errors.Reset(); Messages.Reset(); Recent.Reset(); }
	TArray<FString> GetErrors() { FScopeLock L(&Lock); return Errors; }
	TArray<FString> GetRecent() { FScopeLock L(&Lock); return Recent; }
	int32 Keep = 6;  // recent lines
	bool Told(const FString& What)
	{
		FScopeLock L(&Lock);
		return Messages.ContainsByPredicate([&](const FString& M) { return M.Contains(What); });
	}
private:
	FCriticalSection Lock;
	TArray<FString> Errors, Messages, Recent;
};

struct FStep { FString Verb, Rest; int32 Line = 0; };
struct FCase
{
	FString Name, File, Cell, Known, KnownAt;
	TArray<FString> AllowErrors;
	bool bRealPace = false;
	double Limit = kCaseWallLimit;
	TArray<FStep> Steps;
};

// The two sides of "query op value".
struct FCondition { FString Query, Op, Value; bool bValid = false; };

FCondition ParseCondition(const FString& Text)
{
	static const TCHAR* Ops[] = {TEXT("=="), TEXT("!="), TEXT(">="), TEXT("<="), TEXT(">"), TEXT("<"), TEXT("~"), TEXT("!~")};
	FCondition C;
	for (const TCHAR* Op : Ops)
	{
		const FString Mark = FString::Printf(TEXT(" %s "), Op);
		FString L, R;
		if (!Text.Split(Mark, &L, &R)) continue;
		C = {L.TrimStartAndEnd(), Op, R.TrimStartAndEnd().TrimQuotes(), true};
		break;
	}
	return C;
}

class FRunner
{
public:
	bool Start()
	{
		FString Plan;
		if (!FParse::Value(FCommandLine::Get(), TEXT("AshCases="), Plan)) return false;
		FParse::Value(FCommandLine::Get(), TEXT("AshResults="), ResultFile);
		GLog->AddOutputDevice(&Listener);
		FString Problem;
		if (!ReadPlan(Plan, Problem)) { Report(TEXT("BAD"), Problem); FPlatformMisc::RequestExit(false); return false; }
		Report(TEXT("PLAN"), FString::FromInt(Cases.Num()));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FRunner::Tick));
		return true;
	}

	// ---- One step at a time, in a game somebody plays (AshLive.h) ----
	void LiveListen(bool bOn)
	{
		Listener.Keep = 60;
		if (bOn) GLog->AddOutputDevice(&Listener); else GLog->RemoveOutputDevice(&Listener);
	}
	bool LiveAsk(const FString& Text, FString& Out)
	{
		if (!Ready()) { Out = TEXT("the player is not in a place: a title, a journey or a load"); return false; }
		if (Query(Fill(Text), Out)) return true;
		Out = Why;
		return false;
	}
	ELive LiveStep(const FString& Line, bool bFirst, float Dt, FString& Said)
	{
		FStep S;
		if (!Line.Split(TEXT(" "), &S.Verb, &S.Rest)) S.Verb = Line;
		S.Rest.TrimStartAndEndInline();
		if (bFirst) { StepTime = 0.f; bLiveWaited = false; } else StepTime += Dt;
		const bool bJourney = S.Verb == TEXT("travelled") || S.Verb == TEXT("go");
		// A console command may be what starts a game. Anything else waits until there is one.
		if (!World() || (!Ready() && S.Verb != TEXT("do") && !(bJourney && !bFirst)))
		{
			bLiveWaited = true;
			if (StepTime < 60.f) return ELive::Going;
			Said = TEXT("the player is not in a place");
			return ELive::Failed;
		}
		if (bLiveWaited) { bLiveWaited = false; bFirst = true; StepTime = 0.f; }
		if ((S.Verb == TEXT("expect") || S.Verb == TEXT("wait") || S.Verb == TEXT("hold")) && !ParseCondition(S.Rest).bValid) { Said = TEXT("no comparison"); return ELive::Failed; }
		if (bFirst && !bJourney && S.Verb != TEXT("expect") && S.Verb != TEXT("let")) LeftWorld = World();
		const EStep R = Do(S, bFirst);
		if (R == EStep::Failed) Said = TEXT("wanted ") + Expected + TEXT(", found ") + Actual;
		return R == EStep::Done ? ELive::Done : R == EStep::Again ? ELive::Going : ELive::Failed;
	}
	void LiveLetGo() { LetGo(); }
	TArray<FString> LiveRecent()
	{
		TArray<FString> L = Listener.GetErrors();
		if (L.Num() > 20) L.RemoveAt(0, L.Num() - 20);
		for (FString& E : L) E = TEXT("error: ") + E.Left(300);
		L.Append(Listener.GetRecent());
		return L;
	}

private:
	bool bLiveWaited = false;
	FListener Listener;
	FString ResultFile;
	TArray<FCase> Cases;
	int32 At = -1, StepAt = 0, Compared = 0;
	bool bOpening = false, bBegun = false;
	TWeakObjectPtr<UWorld> LeftWorld;
	FVector GlideAt = FVector::ZeroVector;
	float GlideWay = 0.f;
	int32 ReadyFrames = 0;
	float StepTime = 0.f, CaseTime = 0.f, NextDo = 0.f;
	double WallStart = 0.0;
	TMap<FString, FString> Vars;
	FKey Held, Aside;  // Aside: the second key of a walker
	FAshPath Route;
	FVector WalkedFrom = FVector::ZeroVector, WalkedLast = FVector::ZeroVector;
	float LookedAt = 0.f, AsideUntil = 0.f, PutAt = -1.f, Walked = 0.f;
	int32 Tries = 0;
	FString Why;  // why a query had no answer

	void Report(const FString& Kind, const FString& Text)
	{
		const FString Clean = Text.Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" / "));
		UE_LOG(LogAshCase, Display, TEXT("%s|%s"), *Kind, *Clean);
		if (!ResultFile.IsEmpty())
			FFileHelper::SaveStringToFile(Kind + TEXT("|") + Clean + TEXT("\n"), *ResultFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
				&IFileManager::Get(), FILEWRITE_Append | FILEWRITE_AllowRead);
	}

	// ---- Reading ----
	bool ReadPlan(const FString& Plan, FString& Problem)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Plan)) { Problem = TEXT("no plan ") + Plan; return false; }
		TArray<FString> Only;
		for (const FString& L : Lines)
		{
			FString Name;
			if (L.Split(TEXT("only "), nullptr, &Name)) Only.Add(Name.TrimStartAndEnd());
			else if (!L.TrimStartAndEnd().IsEmpty() && !ReadCases(L.TrimStartAndEnd(), Problem)) return false;
		}
		TArray<FCase> Wanted;
		for (const FString& N : Only)
		{
			const FCase* C = Cases.FindByPredicate([&](const FCase& X) { return X.Name == N; });
			if (!C) { Problem = TEXT("no case ") + N; return false; }
			Wanted.Add(*C);
		}
		if (Only.Num()) Cases = MoveTemp(Wanted);
		if (Cases.IsEmpty()) { Problem = TEXT("no cases"); return false; }
		return true;
	}

	bool ReadCases(const FString& File, FString& Problem)
	{
		static const TSet<FString> Verbs = {TEXT("do"), TEXT("run"), TEXT("wait"), TEXT("expect"), TEXT("hold"), TEXT("until"), TEXT("glides"), TEXT("let"), TEXT("calc"),
			TEXT("pick"), TEXT("answer"), TEXT("press"), TEXT("keep"), TEXT("go"), TEXT("pause"), TEXT("face"), TEXT("place"), TEXT("ask"), TEXT("choose"), TEXT("travelled"),
			TEXT("walk"), TEXT("stage")};
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *File)) { Problem = TEXT("no case file ") + File; return false; }
		for (int32 I = 0; I < Lines.Num(); ++I)
		{
			const FString L = Lines[I].TrimStartAndEnd();
			const FString Where = FString::Printf(TEXT("%s:%d"), *FPaths::GetCleanFilename(File), I + 1);
			if (L.IsEmpty() || L.StartsWith(TEXT("#"))) continue;
			FString Head, Rest;
			if (!L.Split(TEXT(" "), &Head, &Rest)) Head = L;
			Rest.TrimStartAndEndInline();
			if (Head == TEXT("case:"))
			{
				if (Cases.ContainsByPredicate([&](const FCase& C) { return C.Name == Rest; })) { Problem = Where + TEXT(" a second case ") + Rest; return false; }
				FCase& C = Cases.AddDefaulted_GetRef();
				C.Name = Rest;
				C.File = FPaths::GetCleanFilename(File);
				continue;
			}
			if (Cases.IsEmpty()) { Problem = Where + TEXT(" before any case"); return false; }
			FCase& C = Cases.Last();
			if (Head == TEXT("cell:")) C.Cell = Rest;
			else if (Head == TEXT("known:")) C.Known = Rest;
			else if (Head == TEXT("known-at:")) C.KnownAt = Rest;
			else if (Head == TEXT("allow-error:")) C.AllowErrors.Add(Rest);
			else if (Head == TEXT("pace:") && Rest == TEXT("real")) C.bRealPace = true;
			else if (Head == TEXT("limit:") && FCString::Atod(*Rest) > 0.0) C.Limit = FCString::Atod(*Rest);
			else if (Head == TEXT("tags:")) {}  // the runner script's
			else if (Verbs.Contains(Head))
			{
				if ((Head == TEXT("expect") || Head == TEXT("wait") || Head == TEXT("hold")) && !ParseCondition(Rest).bValid)
				{
					Problem = Where + TEXT(" no comparison in: ") + L;
					return false;
				}
				C.Steps.Add({Head, Rest, I + 1});
			}
			else { Problem = Where + TEXT(" not understood: ") + L; return false; }
		}
		return true;
	}

	// ---- The game's parts ----
	static UWorld* World()
	{
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
			if (UWorld* W = Ctx.World(); W && W->IsGameWorld()) return W;
		return nullptr;
	}
	template <class T> static T* Sub() { UWorld* W = World(); return W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<T>() : nullptr; }
	static APlayerController* Pc() { UWorld* W = World(); return W ? W->GetFirstPlayerController() : nullptr; }
	static APawn* Pawn() { APlayerController* P = Pc(); return P ? P->GetPawn() : nullptr; }
	static const ash::esm::WorldDatabase* Db() { UAshScriptSubsystem* S = Sub<UAshScriptSubsystem>(); return S ? S->World() : nullptr; }

	// By id, the nearest that is enabled (else the nearest); or by reference number, "#58087".
	// By its ID, or a numbered thing by its kind.
	static bool Called(const UAshReferenceComponent* R, const FString& Id)
	{
		const FString Mine = R->BaseId.ToString();
		return Mine.Equals(Id, ESearchCase::IgnoreCase) || Mine.StartsWith(Id + TEXT("#"), ESearchCase::IgnoreCase);
	}
	static UAshReferenceComponent* Ref(const FString& Id)
	{
		UWorld* W = World();
		const APawn* P = Pawn();
		if (!W || !P) return nullptr;
		if (Id == TEXT("added"))  // the nearest of those a plugin has added
		{
			const TArray<UAshReferenceComponent*> Added = Sub<UAshLivelySubsystem>()->Here();
			return Added.Num() ? Added[0] : nullptr;
		}
		UAshReferenceComponent* Best = nullptr;
		double BestScore = 1e30;
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		{
			UAshReferenceComponent* R = *It;
			if (R->GetWorld() != W || !R->GetOwner() || !R->IsRegistered()) continue;
			if (Id.StartsWith(TEXT("#")) ? R->RefNum != FCString::Atoi(*Id + 1) : !Called(R, Id)) continue;
			const double Score = FVector::Dist(R->GetOwner()->GetActorLocation(), P->GetActorLocation()) + (R->IsDisabled() ? 1e9 : 0.0);
			if (Score < BestScore) { BestScore = Score; Best = R; }
		}
		return Best;
	}
	static FVector Middle(const UAshReferenceComponent* R)
	{
		FVector Origin, Extent;
		R->GetOwner()->GetActorBounds(true, Origin, Extent);
		return Extent.IsNearlyZero() ? R->GetOwner()->GetActorLocation() : Origin;
	}
	static int32 Index(const FString& Name, bool bSkill)
	{
		const int32 N = bSkill ? ash::character::kSkillCount : int32(ash::character::AttributeCount);
		for (int32 I = 0; I < N; ++I)
			if (Name.Equals(UTF8_TO_TCHAR(bSkill ? ash::character::skillName(I) : ash::character::attributeName(I)), ESearchCase::IgnoreCase)) return I;
		return -1;
	}
	static FString Num(double V) { return FMath::IsNearlyEqual(V, FMath::RoundToDouble(V), 1e-6) ? FString::Printf(TEXT("%lld"), int64(FMath::RoundToDouble(V))) : FString::Printf(TEXT("%.3f"), V); }

	static bool Ready()
	{
		UWorld* W = World();
		const UAshTravelSubsystem* T = Sub<UAshTravelSubsystem>();
		const UAshSaveSubsystem* Sv = Sub<UAshSaveSubsystem>();
		return W && W->HasBegunPlay() && Pawn() && Db() && T && !T->IsTravelling() && Sv && !Sv->IsLoading();
	}

	// ---- Asking the game ----
	// The answer to a query, or false with the reason in Why. Reads the state itself, not the log.
	bool Query(const FString& Text, FString& Out)
	{
		FString Head, Rest;
		if (!Text.Split(TEXT(" "), &Head, &Rest)) Head = Text;
		Rest = Rest.TrimStartAndEnd().TrimQuotes();
		const FString Low = Rest.ToLower();
		Why.Reset();
		auto No = [this](const FString& R) { Why = R; return false; };
		auto Yes = [&Out](const FString& V) { Out = V; return true; };
		auto N = [&Out](double V) { Out = Num(V); return true; };

		UAshInventorySubsystem* Inv = Sub<UAshInventorySubsystem>();
		UAshCombatSubsystem* Cb = Sub<UAshCombatSubsystem>();
		UAshCharacterSubsystem* Ch = Sub<UAshCharacterSubsystem>();
		UAshDialogueSubsystem* Dl = Sub<UAshDialogueSubsystem>();
		UAshScriptSubsystem* Sc = Sub<UAshScriptSubsystem>();
		UAshMagicSubsystem* Mg = Sub<UAshMagicSubsystem>();
		UAshServicesSubsystem* Sv = Sub<UAshServicesSubsystem>();
		UAshClockSubsystem* Clock = Sub<UAshClockSubsystem>();
		UAshReferenceState* State = Sub<UAshReferenceState>();
		UAshMessageSubsystem* Msg = Sub<UAshMessageSubsystem>();
		const ash::esm::WorldDatabase* D = Db();
		APawn* P = Pawn();
		if (!Inv || !Cb || !Ch || !Dl || !Sc || !Mg || !Sv || !Clock || !State || !Msg || !D || !P) return No(TEXT("the game is not running"));

		// The player's things.
		if (Head == TEXT("item"))
		{
			FString Item = Rest, Holder;
			if (!D->findItem(S8(Low)) && Rest.Split(TEXT(" of "), &Item, &Holder))
			{
				const UAshReferenceComponent* R = Ref(Holder);
				return R ? N(Inv->InventoryOf(R).count(S8(Item.ToLower()))) : No(TEXT("no ") + Holder + TEXT(" here"));
			}
			if (!D->findItem(S8(Item)) && Low != TEXT("gold_001")) return No(TEXT("no such item in the data: ") + Item);
			return N(Inv->PlayerInventory().count(S8(Low)));
		}
		if (Head == TEXT("gold")) return N(Inv->PlayerInventory().gold());
		if (Head == TEXT("stacks")) return N(double(Inv->PlayerStacks().size()));
		if (Head == TEXT("worn")) return N(Inv->IsKindEquipped(Low) ? 1 : 0);
		if (Head == TEXT("lit")) return N(Inv->Lit.Equals(Low) ? 1 : 0);  // the light in hand
		if (Head == TEXT("burnt")) return N(Inv->Burnt.FindRef(Low));  // seconds of it used up
		if (Head == TEXT("shakes"))  // how often someone went back and forth between frames, since the first asking
		{
			UAshPoseComponent::bCountShakes = true;
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshPoseComponent* Body = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			return Body ? N(Body->Shakes) : No(TEXT("no ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("from-home"))  // cm a fish or flyer has gone from its place
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshDriftComponent* Fr = R ? R->GetOwner()->FindComponentByClass<UAshDriftComponent>() : nullptr;
			return Fr ? N(Fr->FromHome()) : No(Rest + TEXT(" does not drift"));
		}
		if (Head == TEXT("puddles"))  // how much of the open, level ground within 20 m is under water (%)
		{
			const UAshStormComponent* S = UAshStormComponent::Of(World());
			int32 All = 0, Under = 0;
			for (int32 X = -20; S && X <= 20; ++X)
				for (int32 Y = -20; Y <= 20; ++Y)
				{
					const FVector Spot = Pawn()->GetActorLocation() + FVector(X * 100.0, Y * 100.0, 0.0);
					FHitResult Hit;
					if (!World()->LineTraceSingleByChannel(Hit, Spot + FVector(0, 0, 400), Spot - FVector(0, 0, 600), ECC_Visibility, FCollisionQueryParams(NAME_None, false, Pawn())) || Hit.bStartPenetrating || Hit.ImpactNormal.Z < 0.9 || S->IsUnderRoof(Hit.ImpactPoint)) continue;
					++All;
					Under += S->PuddleAt(Hit.ImpactPoint, float(Hit.ImpactNormal.Z)) > 0.f;
				}
			return N(All ? 100.f * Under / All : 0.f);
		}
		if (Head == TEXT("puddles-full")) { const UAshStormComponent* S = UAshStormComponent::Of(World()); return N(S ? S->Full : 0.f); }
		if (Head == TEXT("puddle"))  // how deep the rain stands under the player's feet, 0 to 1
		{
			const UAshStormComponent* S = UAshStormComponent::Of(World());
			return N(S ? S->PuddleAt(Pawn()->GetActorLocation() - FVector(0, 0, Pawn()->GetDefaultHalfHeight()), 1.f) : 0.f);
		}
		if (Head == TEXT("ground") || Head == TEXT("sheltered"))  // "ground wet|white|dusty": how much of it lies; whether a roof is over the player
		{
			for (TActorIterator<AAshSky> It(World()); It; ++It)
				if (const UAshStormComponent* S = It->GetStorm()) return N(Head == TEXT("sheltered") ? (S->IsUnderRoof(Pawn()->GetActorLocation()) ? 1 : 0) : Rest == TEXT("white") ? S->White : Rest == TEXT("dusty") ? S->Dusty : S->Wet);
			return N(0);
		}
		if (Head == TEXT("takes-puddles"))  // <id>: how many of its parts the wet of the ground is drawn on
		{
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return No(TEXT("no ") + Rest);
			int32 Many = 0;
			R->GetOwner()->ForEachComponent<UMeshComponent>(true, [&Many](const UMeshComponent* M) { Many += M->bReceivesDecals; });
			return N(Many);
		}
		if (Head == TEXT("splashes") || Head == TEXT("splash-power")) { const UAshRippleSubsystem* S = World()->GetSubsystem<UAshRippleSubsystem>(); return N(!S ? 0.f : Head == TEXT("splashes") ? float(S->Splashes) : S->LastPower); }  // water thrown up so far; how fast the last went up
		if (Head == TEXT("effects")) return Yes(AshBag::Effects(World()->GetGameInstance(), Rest));  // of a thing, as its page says them
		if (Head == TEXT("off-spot") || Head == TEXT("apart-step"))  // cm that the hips are beside the place somebody stands at; <a>|<b>: how many seconds apart two of them are in their movement
		{
			const auto PoseOf = [this](const FString& Id) { const UAshReferenceComponent* R = Ref(Id); return R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr; };
			FString One = Rest, Other;
			Rest.Split(TEXT("|"), &One, &Other);
			const UAshPoseComponent *A = PoseOf(One), *B = Other.IsEmpty() ? nullptr : PoseOf(Other);
			if (!A || (!Other.IsEmpty() && !B)) return No(TEXT("no ") + Rest);
			if (!B) return N(FVector::Dist2D(A->GetBoneLocation(TEXT("Bip01 Pelvis")), A->GetComponentLocation()));
			return N(FMath::Abs(AshAnim::Position(const_cast<UAshPoseComponent*>(A)) - AshAnim::Position(const_cast<UAshPoseComponent*>(B))));
		}
		if (Head == TEXT("sees"))  // whether somebody has the player in sight
		{
			for (const UAshCombatComponent* C : UAshCombatComponent::All(World()))
				if (const UAshReferenceComponent* Who = C->GetOwner()->FindComponentByClass<UAshReferenceComponent>(); Who && Who->BaseId.ToString().Equals(Rest, ESearchCase::IgnoreCase)) return N(C->CanSee(UGameplayStatics::GetPlayerPawn(World(), 0)) ? 1 : 0);
			return N(-1);
		}
		if (Head == TEXT("lua-log")) return Yes(AshLua::Log());  // what mods in Lua have printed
		if (Head == TEXT("lua")) return Yes(AshLua::Said());  // what the last Ash.Lua printed, or what was wrong
		if (Head == TEXT("in-the-air"))  // cm between the lowest of somebody's feet, as they are drawn, and what is under them
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshPoseComponent* Pose = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			const float Lowest = Pose ? Pose->LowestFoot(Pose->BoneSpaceTransforms) : MAX_flt;
			if (Lowest >= MAX_flt) return No(TEXT("no feet of ") + Rest);
			const FVector Stood = R->GetOwner()->GetActorLocation();
			FHitResult Hit;
			if (!World()->LineTraceSingleByChannel(Hit, Stood + FVector(0, 0, 60), Stood - FVector(0, 0, 200), ECC_Visibility, FCollisionQueryParams(NAME_None, false, R->GetOwner()))) return No(TEXT("no ground"));
			return N(Stood.Z + Lowest * Pose->GetComponentScale().Z - Hit.ImpactPoint.Z);
		}
		if (Head == TEXT("torch-off"))  // cm from the wrist to where the torch somebody carries is held
		{
			const UAshReferenceComponent* R = Ref(Rest);
			float Off = -1.f;
			if (R) R->GetOwner()->ForEachComponent<UStaticMeshComponent>(false, [&](const UStaticMeshComponent* M) { if (M->GetAttachSocketName() == TEXT("Left Hand")) Off = float(M->GetRelativeLocation().Size()); });
			return Off < 0.f ? No(TEXT("no torch in the left hand of ") + Rest) : N(Off);
		}
		if (Head == TEXT("torch-tilt"))  // degrees out of the upright of the torch somebody carries; "player" from behind
		{
			const UAshReferenceComponent* R = Rest == TEXT("player") ? nullptr : Ref(Rest);
			const AActor* A = Rest == TEXT("player") ? static_cast<const AActor*>(P) : R ? R->GetOwner() : nullptr;
			float Tilt = -1.f;
			if (A) A->ForEachComponent<UStaticMeshComponent>(false, [&](const UStaticMeshComponent* M) { if (M->GetAttachSocketName() == TEXT("Left Hand")) Tilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(M->GetUpVector().Z), -1.f, 1.f))); });
			return Tilt < 0.f ? No(TEXT("no torch in the hand of ") + Rest) : N(Tilt);
		}
		if (Head == TEXT("wall-near"))  // cm from the middle of somebody to the nearest upright wall at chest height, up to 100
		{
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return No(TEXT("no ") + Rest);
			const FVector Mid = R->GetOwner()->GetActorLocation() + FVector(0, 0, 90);
			float Near = 100.f;
			for (int32 I = 0; I < 16; ++I)
			{
				FHitResult H;
				if (World()->LineTraceSingleByChannel(H, Mid, Mid + FVector(100, 0, 0).RotateAngleAxis(I * 22.5f, FVector::UpVector), ECC_Visibility, FCollisionQueryParams(NAME_None, false, R->GetOwner())) && FMath::Abs(H.ImpactNormal.Z) < 0.5f) Near = FMath::Min(Near, H.Distance);
			}
			return N(Near);
		}
		if (Head == TEXT("bone-size"))  // bone-size <id> <bone>: how large it is; nothing when the file switches it off
		{
			FString Who, Bone;
			if (!Rest.Split(TEXT(" "), &Who, &Bone, ESearchCase::CaseSensitive, ESearchDir::FromEnd)) return No(TEXT("bone-size <id> <bone>"));
			const UAshReferenceComponent* R = Ref(Who);
			UAshPoseComponent* Pose = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			return Pose && Pose->GetBoneIndex(FName(*Bone)) != INDEX_NONE ? N(Pose->EndSize(Pose->GetBoneIndex(FName(*Bone)))) : No(TEXT("no such bone or person"));
		}
		if (Head == TEXT("moved-from-home") || Head == TEXT("home-off"))  // cm somebody stands from where they were put; and the middle of their round
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshWanderComponent* Walk = R ? R->GetOwner()->FindComponentByClass<UAshWanderComponent>() : nullptr;
			if (!Walk) return No(TEXT("no ") + Rest);
			return N(FVector::Dist2D(Head == TEXT("home-off") ? Walk->HomeAt() : R->GetOwner()->GetActorLocation(), R->PutAt.GetLocation()));
		}
		if (Head == TEXT("strays"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshPoseComponent* Pose = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			return Pose ? N(Pose->Strays()) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("bent"))  // how far the shapes of a creature are from rest, all together
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshPoseComponent* Pose = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			return Pose ? N(Pose->BentBy()) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("figure-seen") || Head == TEXT("figure-does"))  // of a figure that is no creature: how much of it is seen, 0 to 1; its group of movements
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshFigureComponent* F = R ? R->GetOwner()->FindComponentByClass<UAshFigureComponent>() : nullptr;
			if (!F) return No(TEXT("no figure ") + Rest);
			return Head == TEXT("figure-seen") ? N(F->Seen()) : Yes(F->Doing());
		}
		if (Head == TEXT("solid"))  // whether one bumps into a thing, by its model
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const ash::esm::BaseObject* B = R ? D->findBase(S8(R->BaseId.ToString())) : nullptr;
			UAshAssetSubsystem* A = UAshAssetSubsystem::Get(World());
			return B && A ? N(A->StaticMesh(B->model).bNoCollision ? 0 : 1) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("versions") || Head == TEXT("burning-versions"))  // of a thing's model: its versions for distance; those among them with a flame or smoke
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const ash::esm::BaseObject* B = R ? D->findBase(S8(R->BaseId.ToString())) : nullptr;
			UAshAssetSubsystem* A = UAshAssetSubsystem::Get(World());
			const UStaticMesh* M = B && A ? A->StaticMesh(B->model).Mesh : nullptr;
			if (!M || !M->GetRenderData()) return No(TEXT("no ") + Rest);
			int32 Count = 0;
			for (const FStaticMeshLODResources& L : M->GetRenderData()->LODResources)
				Count += Head == TEXT("versions") || L.Sections.ContainsByPredicate([](const FStaticMeshSection& S) { return !S.bCastShadow && !S.bVisibleInRayTracing; }) ? 1 : 0;
			return N(Count);
		}
		if (Head == TEXT("water-dull"))  // whether water looks as it does from below
		{
			const UAshAssetSubsystem* A = UAshAssetSubsystem::Get(World());
			UMaterialInstanceDynamic* Look = A ? A->WaterMaterial() : nullptr;
			return Look ? N(Look->K2_GetScalarParameterValue(TEXT("Roughness")) > 0.5f ? 1 : 0) : No(TEXT("no water"));
		}
		if (Head == TEXT("enhance"))
		{
			UAshEnhance* E = UAshEnhance::Get(World());
			FString Not;
			const float V = E ? E->Ask(Rest, Not) : -1.f;
			return Not.IsEmpty() ? N(V) : No(Not);
		}
		if (Head == TEXT("ring-cut")) { const UAshRippleSubsystem* S = World()->GetSubsystem<UAshRippleSubsystem>(); return N(S ? S->Cut : 0.f); }
		if (Head == TEXT("rings")) { const UAshRippleSubsystem* S = World()->GetSubsystem<UAshRippleSubsystem>(); return N(S ? S->Made : 0); }
		if (Head == TEXT("afloat") || Head == TEXT("air"))  // whether someone swims; how long their breath lasts
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* Body = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return Body ? N(Head == TEXT("air") ? Body->Air : Body->bAfloat ? 1 : 0) : No(TEXT("no ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("behind") || Head == TEXT("view-away") || Head == TEXT("own-body") || Head == TEXT("own-facing") || Head == TEXT("own-body-of"))  // the view from behind; the clip of the player's own body
		{
			const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(Pawn());
			const UAshBehindComponent* Body = Cb->GetOwnBody();
			if (Head == TEXT("behind")) return N(Me && Me->IsBehind() ? 1 : 0);
			if (Head == TEXT("view-away")) return N(Me ? Me->ViewAway() : 0.f);
			if (Head == TEXT("own-facing")) return N(Body ? Body->Facing() : 0.f);
			if (Head == TEXT("own-body-of")) return Yes(Body ? Body->BuiltOn() : FString());
			return Yes(Body && Me && Me->SeenFromBehind() ? Body->Doing : FString(TEXT("nothing")));
		}
		if (Head == TEXT("shield-carried"))  // how far the shield is raised to the corner of one's own view, 0 to 1
		{
			const APawn* Me = Pawn();
			const UAshFirstPersonComponent* Mine = Me ? Me->FindComponentByClass<UAshFirstPersonComponent>() : nullptr;
			return N(Mine ? Mine->ShieldInSight() : 0.f);
		}
		if (Head == TEXT("arms-of"))  // whose arms are in sight from one's own eyes, and their movement
		{
			const APawn* Me = Pawn();
			const UAshFirstPersonComponent* Mine = Me ? Me->FindComponentByClass<UAshFirstPersonComponent>() : nullptr;
			return Yes(Mine ? Mine->Showing() : FString(TEXT("none")));
		}
		if (Head == TEXT("leaps") || Head == TEXT("drawn") || Head == TEXT("put-away") || Head == TEXT("does"))  // of somebody: leaps made, weapons drawn and put away, the clip that the fight plays
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* B = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			if (!B) return No(TEXT("no ") + Rest + TEXT(" here"));
			if (Head == TEXT("does")) { const UAshClip* K = Cast<UAshClip>(B->Moving()); return Yes(K ? K->Named : FString(TEXT("nothing"))); }
			return N(Head == TEXT("leaps") ? B->Leaps : Head == TEXT("drawn") ? B->Drawn : B->PutAway);
		}
		if (Head == TEXT("strike-with"))  // <weapon> <id, no blanks>: what a blow of 50 with it takes from them
		{
			FString Arm, Whom;
			if (!Rest.Split(TEXT(" "), &Arm, &Whom, ESearchCase::IgnoreCase, ESearchDir::FromEnd)) return No(TEXT("<weapon> <id>"));
			const UAshReferenceComponent* R = Ref(Whom);
			UAshCombatComponent* B = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			const ash::esm::BaseObject* W = Db() ? Db()->findItem(TCHAR_TO_UTF8(*Arm)) : nullptr;
			if (!B || !W) return No(B ? TEXT("no such weapon") : TEXT("nobody here"));
			const float Was = B->Health();
			Cb->DeliverHit(Pawn(), R->GetOwner(), 50.f, 0.f, false, W, nullptr, false);
			return N(Was - B->Health());
		}
		if (Head == TEXT("layers-of"))  // surfaces of a thing that show more than a base picture
		{
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return No(TEXT("no ") + Rest + TEXT(" here"));
			TInlineComponentArray<UMeshComponent*> Shapes(R->GetOwner());
			int32 Count = 0;
			for (const UMeshComponent* C : Shapes)
				for (int32 I = 0; I < C->GetNumMaterials(); ++I)
					if (const UMaterialInterface* M = C->GetMaterial(I); M && M->GetMaterial() && M->GetMaterial()->GetName().StartsWith(TEXT("M_AshLayer"))) ++Count;
			return N(Count);
		}
		if (Head == TEXT("spells-of")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(Sub<UAshScriptSubsystem>()->ActorSpells(R).Num()) : No(TEXT("no ") + Rest + TEXT(" here")); }
		if (Head == TEXT("date"))  // as the rest window and the map say it
		{
			const UAshClockSubsystem* Now = Sub<UAshClockSubsystem>();
			return Yes(SAshJournalWindow::WhenText(Now->GetDay(), Now->GetHour()));
		}
		if (Head == TEXT("film")) return Yes(AshFilm::Status());
		if (Head == TEXT("map-when")) return Yes(Sub<UAshMapSubsystem>()->MapWhen());
		if (Head == TEXT("lies-as"))  // which way of dying a body shows, 1 to 5
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* Body = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return Body && Body->IsDead() ? N(Body->Deaths.IndexOfByKey(Body->Death) + 1) : No(Rest + TEXT(" is not dead"));
		}
		if (Head == TEXT("swim-top")) { const ACharacter* Me = Cast<ACharacter>(Pawn()); return N(Me ? Me->GetCharacterMovement()->MaxFlySpeed : 0.f); }
		if (Head == TEXT("leap")) { const ACharacter* Me = Cast<ACharacter>(Pawn()); return N(Me ? Me->GetCharacterMovement()->JumpZVelocity : 0.f); }
		if (Head == TEXT("outfit"))  // what somebody has put on
		{
			UAshReferenceComponent* R = Ref(Rest);
			return R ? Yes(FString::Join(AshOutfit(*R), TEXT(" "))) : No(TEXT("no ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("loops-without-end"))  // <part of a name>: sounds of it that go on and on, and those that come and go
		{
			int32 Ever = 0;
			for (TObjectIterator<UAudioComponent> It; It; ++It)
				if (const USoundWave* Wave = It->GetWorld() == World() ? Cast<USoundWave>(It->Sound) : nullptr; Wave && Wave->bLooping && Wave->GetName().Contains(Rest)) ++Ever;
			return N(Ever);
		}
		if (Head == TEXT("alike") || Head == TEXT("alike-heard") || Head == TEXT("roar") || Head == TEXT("roar-before"))  // <part of a name>: how many loops of it are heard here; how loud they are together, the strongest being 1, as shared out and as they would be
		{
			const UAshAmbienceSubsystem* A = World()->GetSubsystem<UAshAmbienceSubsystem>();
			for (const auto& T : A ? A->Together : TArray<UAshAmbienceSubsystem::FTogether>())
				if (Rest.IsEmpty() || T.Name.Contains(Rest)) return N(Head == TEXT("alike") ? T.Count : Head == TEXT("alike-heard") ? T.Left : Head == TEXT("roar") ? T.After : T.Before);
			return N(0);
		}
		if (Head == TEXT("creaks")) { const UAshAmbienceSubsystem* A = World()->GetSubsystem<UAshAmbienceSubsystem>(); return N(A ? A->Creaks : 0); }
		if (Head == TEXT("cast-movement"))  // the player's hands have a movement for the last spell
		{
			const UAshFirstPersonComponent* Arms = World() && World()->GetFirstPlayerController() && World()->GetFirstPlayerController()->GetPawn() ? World()->GetFirstPlayerController()->GetPawn()->FindComponentByClass<UAshFirstPersonComponent>() : nullptr;
			return N(Arms && Arms->LastCast ? 1 : 0);
		}
		if (Head == TEXT("friendly-hits"))  // what those struck by mistake complain of
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* Cc = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return N(Cc ? Cc->FriendlyHits() : -1);
		}
		if (Head == TEXT("busy"))  // fighting anybody
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* A = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return A ? N(A->IsFighting() ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("torch")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(AshStreet::HasTorch(R->GetOwner()) ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here")); }
		if (Head == TEXT("fleeing"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* A = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return A ? N(A->IsFleeing() ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("weapon-of"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			UAshCombatComponent* A = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return A ? N(A->WeaponId().IsEmpty() ? 0 : 1) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("weapon")) return Yes(Inv->EquippedWeapon());
		if (Head == TEXT("armour"))
		{
			std::vector<std::string> Worn;
			for (const FString& Id : Inv->EquippedArmor()) Worn.push_back(S8(Id));
			return N(ash::combat::armorRating(*D, Cb->PlayerStats(), Worn));
		}
		if (Head == TEXT("book"))  // the open book: title, pages, page (the left one, from 1), pictures, missing, letters (Daedric), text (of the open pages)
		{
			const SAshBookWindow* B = Inv->OpenBookWindow();
			if (!B) return Rest == TEXT("open") ? N(0) : No(TEXT("no book is open"));
			if (Rest == TEXT("open")) return N(1);
			if (Rest == TEXT("title")) return Yes(B->Title);
			if (Rest == TEXT("pages")) return N(B->Pages());
			if (Rest == TEXT("page")) return N(B->Page() + 1);
			if (Rest == TEXT("pictures")) return N(B->Pictures());
			if (Rest == TEXT("missing")) return N(B->PicturesMissing());
			if (Rest == TEXT("letters")) return N(B->Letters());
			if (Rest == TEXT("text")) return Yes(B->Shown());
			return No(TEXT("book ") + Rest);
		}
		if (Head == TEXT("leans") || Head == TEXT("off-the-ground"))  // the nearest of this kind: degrees it leans; cm between the lowest of its hide and the ground
		{
			const UAshPoseComponent* Best = nullptr;
			for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
				if (It->GetWorld() == World() && It->IsRegistered() && It->GetOwner() && It->BaseId.ToString().Equals(Rest, ESearchCase::IgnoreCase))
					if (const UAshPoseComponent* B = It->GetOwner()->FindComponentByClass<UAshPoseComponent>(); B && (!Best || FVector::DistSquared(B->GetComponentLocation(), P->GetActorLocation()) < FVector::DistSquared(Best->GetComponentLocation(), P->GetActorLocation()))) Best = B;
			FAshHide Hide;
			if (!Best || !Hide.Read(Best)) return No(TEXT("nobody of that name here"));
			if (Head == TEXT("leans")) return N(Best->Leans.Size());
			const_cast<UAshPoseComponent*>(Best)->Seek(Best->GetTime());  // without a screen nobody has posed it since
			const FVector Sole = Hide.LowestNow(Best);
			FHitResult G;
			FCollisionQueryParams Q(NAME_None, false, Best->GetOwner());
			Q.AddIgnoredActor(P);
			return World()->LineTraceSingleByChannel(G, Sole + FVector(0, 0, 100), Sole - FVector(0, 0, 3000), ECC_Visibility, Q) ? N(Sole.Z - G.ImpactPoint.Z) : No(TEXT("no ground"));
		}
		if (Head == TEXT("mount-answers")) return N(AshRide::Answers());
		if (Head == TEXT("tone")) return Yes(AshTone::Last());    // the last sound of a menu or a thing in the hand (SOUN id)
		if (Head == TEXT("tones")) return N(AshTone::Heard());   // how many so far
		if (Head == TEXT("item-sound"))  // up|down <item id>: what its kind sounds like, "none" if the game has no such sound
		{
			FString Way, Of;
			if (!Rest.Split(TEXT(" "), &Way, &Of)) return No(TEXT("item-sound up|down <item>"));
			const FString Id = AshTone::ItemSound(World()->GetGameInstance(), Of, Way == TEXT("up"));
			return Yes(D->findSound(S8(Id)) ? Id : FString(TEXT("none")));
		}
		if (Head == TEXT("inventory-open")) return N(Inv->IsWindowOpen() ? 1 : 0);
		if (Head == TEXT("focus")) return Yes(Inv->Focused());
		if (Head == TEXT("page"))  // the open magic menu or character sheet: page tab, marked, rows, right <id>, card, state, line <name>, note <n>, side <name>, scroll|can-scroll <list|card|side>, in-view
		{
			const TSharedPtr<SAshPagesWindow> W = Sub<UAshServicesSubsystem>()->MagicMenu.IsValid() ? Sub<UAshServicesSubsystem>()->MagicMenu : Ch->SheetWindow();
			if (!W) return No(TEXT("no such window is open"));
			FString What, Of;
			if (!Rest.Split(TEXT(" "), &What, &Of)) What = Rest;
			if (What == TEXT("tab")) return N(W->Tab());
			if (What == TEXT("marked")) return Yes(W->Marked());
			if (What == TEXT("rows")) return N(W->Ids().Num());
			if (What == TEXT("has")) return N(W->Ids().Contains(Of) ? 1 : 0);
			if (What == TEXT("card")) return Yes(W->CardShown().Title);
			if (What == TEXT("state")) return Yes(W->CardShown().State);
			if (What == TEXT("in-view")) return N(W->MarkedInView() ? 1 : 0);
			if (What == TEXT("line") || What == TEXT("side"))
			{
				for (const FAshPageRow& R : What == TEXT("line") ? W->CardShown().Lines : W->SideShown()) if (R.Name.Equals(Of, ESearchCase::IgnoreCase)) return Yes(R.Right);
				return No(TEXT("no such line: ") + Of);
			}
			if (What == TEXT("scroll") || What == TEXT("can-scroll"))
			{
				const TSharedPtr<SScrollBox> B = W->Panel(Of == TEXT("list") ? 0 : Of == TEXT("card") ? 1 : 2);
				return N(What == TEXT("scroll") ? B->GetScrollOffset() : B->GetScrollOffsetOfEnd());
			}
			return No(TEXT("unknown: page ") + Rest);
		}
		if (Head == TEXT("bag"))  // the open inventory: bag marked, bag kind, bag comparing, bag rows, bag their-rows, bag row <n>
		{
			const TSharedPtr<SAshBagWindow> Bag = Inv->Bag();
			if (!Bag) return No(TEXT("the inventory is not open"));
			if (Low == TEXT("marked")) return Yes(Bag->Marked());
			if (Low == TEXT("kind")) return Yes(FString(AshBag::Name(Bag->Kind())).ToLower());
			if (Low == TEXT("comparing")) return N(Bag->Comparing() ? 1 : 0);
			if (Low == TEXT("rows")) return N(Bag->Shown(true).Num());
			if (Low == TEXT("their-rows")) return N(Bag->Shown(false).Num());
			if (Low.StartsWith(TEXT("row "))) { const TArray<FString> Ids = Bag->Shown(true); const int32 I = FCString::Atoi(*Low.Mid(4)) - 1; return Ids.IsValidIndex(I) ? Yes(Ids[I]) : No(TEXT("no such row")); }
			return No(TEXT("unknown: bag ") + Rest);
		}
		if (Head == TEXT("gain"))  // gain <label>: <item>: what it adds to that line against the first thing in use there
		{
			FString What, Item;
			if (!Rest.Split(TEXT(": "), &What, &Item)) return No(TEXT("gain <line>: <item>"));
			const FAshItemFacts F = AshBag::Facts(World()->GetGameInstance(), Item.ToLower());
			const TArray<FString> Others = AshBag::Rivals(World()->GetGameInstance(), Item.ToLower());
			if (Others.IsEmpty()) return No(TEXT("nothing in use there"));
			for (const FAshItemFacts::FLine& L : F.Lines)
				if (L.Label.Equals(What, ESearchCase::IgnoreCase)) { float Difference = 0.f; AshBag::Gain(L, AshBag::Facts(World()->GetGameInstance(), Others[0]), Difference); return N(Difference); }
			return No(TEXT("no such line"));
		}

		// Quests and talk.
		if (Head == TEXT("journal"))
		{
			if (!Sc->DialogueData() || !Sc->DialogueData()->find(S8(Rest))) return No(TEXT("no such quest in the data: ") + Rest);
			return N(Sc->Journal.FindRef(Low));
		}
		if (Head == TEXT("entries"))
		{
			int32 Found = 0;
			for (const FAshJournalEntry& E : Dl->JournalEntries) Found += Rest.IsEmpty() || E.Quest.Equals(Rest, ESearchCase::IgnoreCase) ? 1 : 0;
			return N(Found);
		}
		if (Head == TEXT("topic")) return N(Dl->KnownTopics.Contains(Low) ? 1 : 0);
		if (Head == TEXT("said")) return Yes(Dl->Heard.IsEmpty() ? FString() : Dl->Heard.Last().Text);  // the last answer worth keeping
		if (Head == TEXT("heard")) { int32 Found = 0; for (const FAshHeard& H : Dl->Heard) Found += Rest.IsEmpty() || H.Topic.Equals(Rest, ESearchCase::IgnoreCase) ? 1 : 0; return N(Found); }
		if (Head == TEXT("opinion")) return Dl->TalkWindow() ? Yes(Dl->TalkWindow()->OpinionText()) : No(TEXT("no conversation is open"));
		if (Head == TEXT("journal-topics") || Head == TEXT("journal-links"))
		{
			const SAshJournalWindow* J = Dl->JournalWindowWidget();
			return J ? Yes(Head == TEXT("journal-links") ? FString::Join(J->Linked(), TEXT("; ")) : J->Written()) : No(TEXT("the journal is shut"));
		}
		if (Head == TEXT("subtitles")) return Yes(FString::Join(Sub<UAshVoiceSubsystem>()->Subtitles(), TEXT(" / ")));
		if (Head == TEXT("speaker")) return Yes(Dl->IsOpen() && Dl->CurrentSpeaker() ? Dl->CurrentSpeaker()->BaseId.ToString().ToLower() : FString(TEXT("nobody")));
		if (Head == TEXT("must-choose")) return N(Dl->IsOpen() && Dl->MustChoose() ? 1 : 0);
		if (Head == TEXT("disposition")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(Dl->Disposition(R)) : No(TEXT("no ") + Rest + TEXT(" here")); }
		if (Head == TEXT("rank")) return N(Dl->FactionRank(Rest));
		if (Head == TEXT("faction-reputation")) return N(Dl->Factions.reputation(S8(Rest)));

		// Quest targets: what the compass and the map show (looked at twice a second, so wait for these).
		if (UAshMapSubsystem* Map = Sub<UAshMapSubsystem>())
		{
			const FAshQuestMark& M = Map->QuestMark();
			const FAshQuestSpot* Spot = M.Spots.FindByPredicate([&](const FAshQuestSpot& S) { return S.Id.Equals(Rest, ESearchCase::IgnoreCase); });
			if (Head == TEXT("marked-quest")) return Yes(M.IsSet() ? M.QuestId : FString(TEXT("none")));
			if (Head == TEXT("markers")) return N(M.Spots.Num());
			if (Head == TEXT("marker")) return N(Spot ? 1 : 0);
			if (Head == TEXT("marker-area")) return Spot ? N(Spot->Radius) : No(TEXT("no marker for ") + Rest);
			if (Head == TEXT("mark-ahead")) return Yes(Map->QuestAhead());
			if (Head == TEXT("marker-y")) return Spot && Spot->bHere ? N(Spot->At.Y) : No(TEXT("no marker here for ") + Rest);
			if (Head == TEXT("objective")) return Yes(M.Objective);
			if (Head == TEXT("marker-x")) return Spot && Spot->bHere ? N(Spot->At.X) : No(TEXT("no marker here for ") + Rest);
			if (Head == TEXT("marker-from"))  // cm over the ground between the marker for someone and where they (or "at" another) stand
			{
				FString Who = Rest, Where = Rest;
				Rest.Split(TEXT(" at "), &Who, &Where);
				Spot = M.Spots.FindByPredicate([&](const FAshQuestSpot& S) { return S.Id.Equals(Who, ESearchCase::IgnoreCase); });
				const UAshReferenceComponent* R = Ref(Where);
				if (!Spot || !Spot->bHere || !R) return No(TEXT("no marker for ") + Who + TEXT(", or nothing to compare it with"));
				return N(FVector::Dist2D(R->GetOwner()->GetActorLocation(), FVector(Spot->At.X, -Spot->At.Y, 0) * AshConvert::DefaultUnitScale));
			}
			if (Head == TEXT("map-open")) return N(Map->IsOpen() ? 1 : 0);
			if (Head == TEXT("map-mounts")) return Yes(Map->MountsShown());
			if (Head == TEXT("map-quests")) return N(Map->MapQuests());
			if (Head == TEXT("map-unpainted")) return N(Map->MapUnpainted());
			if (Head == TEXT("map-close-ups")) return N(Map->MapCloseUps());
			if (Head == TEXT("map-things")) return N(Map->MapThings());
			if (Head == TEXT("map-door-names")) return N(Map->MapDoorNames());
			if (Head == TEXT("map-seen"))  // how far a point (original units) has been explored, as the open map shows it
			{
				TArray<FString> A;
				Rest.ParseIntoArrayWS(A);
				return A.Num() == 2 ? N(Map->SeenAt(FVector2D(FCString::Atod(*A[0]), FCString::Atod(*A[1])))) : No(TEXT("map-seen <x> <y>"));
			}
			if (Head == TEXT("map-local")) return N(Map->ShowsPlan() ? 1 : 0);
			if (Head == TEXT("map-storey")) return N(Map->PlanStorey());
			if (Head == TEXT("map-quests-here")) return Yes(FString::Join(Map->PlanQuests(), TEXT("; ")));
			if (Head == TEXT("map-doors")) return Yes(FString::Join(Map->PlanDoors(), TEXT("; ")));
			if (Head == TEXT("map-notes")) return Yes(FString::Join(Map->PlanNotes(), TEXT("; ")));
			if (Head == TEXT("room-seen"))  // whether the plan of this room has a point (original units), on the storey nearest to z
			{
				TArray<FString> A;
				Rest.ParseIntoArrayWS(A);
				if (A.Num() != 3) return No(TEXT("room-seen <x> <y> <z>"));
				const FAshPlan* Plan = State->Plans.Find(Sc->CurrentCellName().ToLower());
				return N(Plan && AshPlan::DoorSeen(*Plan, FVector(FCString::Atod(*A[0]), FCString::Atod(*A[1]), FCString::Atod(*A[2]))) ? 1 : 0);
			}
			if (Head == TEXT("writing")) return N(AshWrite::IsOpen() ? 1 : 0);
			if (Head == TEXT("written")) return Yes(AshWrite::Text());
			if (Head == TEXT("map-away")) return N(Map->PlanAway());
			if (Head == TEXT("map-3d")) return N(Map->Has3D() ? 1 : 0);
			if (Head == TEXT("map-lifted")) return N(Map->MapLifted(Rest));  // how far above the ground that door or target is shown, original units
			if (Head == TEXT("travel-map") || Head == TEXT("travel-marked"))  // the places on the map beside the journeys; the one marked
			{
				const TSharedPtr<SAshTravelMap> Way = Sv->TravelMap.Pin();
				if (!Way) return Yes(TEXT("none"));
				if (Rest == TEXT("here"))  // travel-map here: the place nearest to where one is shown
				{
					const FAshStop* Near = nullptr;
					for (const FAshStop& S : Way->Stops) if (!Near || FVector2D::DistSquared(S.At, Way->Here) < FVector2D::DistSquared(Near->At, Way->Here)) Near = &S;
					return Yes(Near ? Near->Name : FString());
				}
				TArray<FString> Names;
				for (const FAshStop& S : Way->Stops) if (Head == TEXT("travel-map") ? Way->Inside(S) : S.Row == Way->Marked()) Names.Add(S.Name);
				return Yes(FString::Join(Names, TEXT("; ")));
			}
			if (Head == TEXT("map-chosen")) return Yes(Map->MapChosen());
			if (Head == TEXT("map-click-here")) return N(Map->ClickOnPlan(Rest) ? 1 : 0);  // as a click on the mark with that name, on the map of the surroundings
			if (Head == TEXT("map-click")) return N(Map->ClickQuest(Low) ? 1 : 0);
			if (Head == TEXT("map-x") || Head == TEXT("map-y"))  // the map point seen at a part (0-1) of the open map
			{
				TArray<FString> A;
				Rest.ParseIntoArrayWS(A);
				FVector2D Ground;
				if (A.Num() != 2 || !Map->ScreenPoint(FVector2D(FCString::Atod(*A[0]), FCString::Atod(*A[1])), Ground)) return No(TEXT("no ground there, or no map open"));
				return N(Head == TEXT("map-x") ? Ground.X : Ground.Y);
			}
		}
		if (Head == TEXT("quest-over")) { UAshQuestSubsystem* Q = Sub<UAshQuestSubsystem>(); return N(Q && Q->IsOver(Low) ? 1 : 0); }
		if (Head == TEXT("journal-entries")) return N(Sub<UAshDialogueSubsystem>()->JournalEntries.Num());
		if (Head == TEXT("quests-told")) return N(Sub<UAshDialogueSubsystem>()->Announced);
		if (Head == TEXT("quest-finished")) { UAshQuestSubsystem* Q = Sub<UAshQuestSubsystem>(); return N(Q && Q->Finished().Contains(Low) ? 1 : 0); }
		if (Head == TEXT("noted")) return N(State->Flags.Contains(Low) ? 1 : 0);  // a key kept for a quest target

		// The body: "health" is the player's, "health <id>" someone else's.
		for (const TCHAR* Stat : {TEXT("health"), TEXT("magicka"), TEXT("fatigue")})
		{
			const bool bMax = Head == FString(TEXT("max-")) + Stat;
			if (Head != Stat && !bMax) continue;
			ash::combat::Stats* S = nullptr;
			if (Rest.IsEmpty()) S = &Cb->PlayerStats();
			else if (const UAshReferenceComponent* R = Ref(Rest))
				if (UAshCombatComponent* C = R->GetOwner()->FindComponentByClass<UAshCombatComponent>()) S = &C->GetStats();
			if (!S) return No(TEXT("no one called ") + Rest + TEXT(" here"));
			return N(Stat[0] == 'h' ? (bMax ? S->maxHealth : S->health) : Stat[0] == 'm' ? (bMax ? S->maxMagicka : S->magicka) : (bMax ? S->maxFatigue : S->fatigue));
		}
		if (Head == TEXT("attribute-now")) { const int32 I = Index(Rest, false); return I < 0 ? No(TEXT("no ") + Text) : N(Cb->PlayerStats().attributes[I]); }  // with what magic does to it
		if (Head == TEXT("skill") || Head == TEXT("attribute"))
		{
			const int32 I = Index(Rest, Head == TEXT("skill"));
			if (I < 0) return No(TEXT("no ") + Text);
			return N(Head == TEXT("skill") ? Ch->Pc().skills[I] : Ch->Pc().attributes[I]);
		}
		if (Head == TEXT("skill-progress")) { const int32 I = Index(Rest, true); return I < 0 ? No(TEXT("no ") + Text) : N(Ch->Pc().skillProgress[I]); }
		if (Head == TEXT("level")) return N(Ch->Pc().level);
		if (Head == TEXT("skills")) { int32 All = 0; for (const int32 S : Ch->Pc().skills) All += S; return N(All); }  // all of them together
		if (Head == TEXT("can-level")) return N(Ch->CanLevelUp() ? 1 : 0);
		if (Head == TEXT("name")) return Yes(F8(Ch->Pc().name));
		if (Head == TEXT("race")) return Yes(Ch->RaceName());
		if (Head == TEXT("class")) return Yes(Ch->ClassName());
		if (Head == TEXT("birthsign")) return Yes(Ch->BirthsignName());
		if (Head == TEXT("carries"))  // how many things of this name, as the player reads it
		{
			int32 Found = 0;
			for (const ash::items::ItemStack& S : Inv->PlayerStacks()) if (Inv->DisplayName(UTF8_TO_TCHAR(S.id.c_str())).Equals(Rest, ESearchCase::IgnoreCase)) Found += S.count;
			return N(Found);
		}
		if (Head == TEXT("plain")) return N(Inv->PlayerInventory().have(S8(Rest)));  // of a kind, those without a history of their own
		if (Head == TEXT("condition"))  // in percent: of the one in the hand or worn, else of the one an order for it would take
		{
			FString Which = Inv->Held(Rest);
			for (const auto& [Slot, Item] : Inv->Equipped) if (Item == Low || Item.StartsWith(Low + TEXT("#"))) Which = Item;
			return N(FMath::RoundToInt(100.f * AshWear::Condition(World()->GetGameInstance(), Which)));
		}
		if (Head == TEXT("chargen-menu")) return N(Ch->IsMenuOpen() ? int32(Ch->OpenMenuKind()) : 0);
		if (Head == TEXT("chargen")) return Yes(Ch->Tell(Low));  // face, hair, faces, hairs, selected, question, questions, step, so far, spells, about
		
		if (Head == TEXT("spell-ready")) return Yes(Mg->GetSelected().IsEmpty() ? FString(TEXT("none")) : Mg->GetSelected());
		if (Head == TEXT("squares-built")) { TActorIterator<AAshWorldStreamer> It(World()); return It ? N(It->SquaresBuilt()) : No(TEXT("not outdoors")); }
		if (Head == TEXT("display-hidden")) return N(AshHandy::DisplayHidden() ? 1 : 0);
		if (Head == TEXT("best-blow")) { const ash::esm::BaseObject* B = D->findItem(S8(Rest)); return B ? N(AshHandy::BestBlow(B)) : No(TEXT("no such weapon in the data: ") + Rest); }
		if (Head == TEXT("pad-says")) return Yes(AshPad::Say(Rest));  // a line as it is shown with the controller, or the keys, in use
		if (Head == TEXT("pad-shakes")) return N(AshPad::Shakes());
		if (Head == TEXT("pad-stick")) return N(AshPad::DeadZone(FCString::Atof(*Rest), 0.f).X);  // what a push of the stick counts for
		if (Head == TEXT("key-of")) return Yes(AshOptions::KeyName(*Rest));
		if (Head == TEXT("loading-share")) return N(SAshLoadingScreen::Share());
		if (Head == TEXT("colour")) { const FLinearColor& C = Low == TEXT("health") ? AshColours::Health : Low == TEXT("fatigue") ? AshColours::Fatigue : Low == TEXT("quest") ? AshColours::Quest : AshColours::Enemy; return Yes(C.ToFColorSRGB().ToHex().Left(6)); }
		if (Head == TEXT("controls")) return N(Ch->Controls.bControls ? 1 : 0);
		if (Head == TEXT("may-fight")) return N(Ch->Controls.bFighting ? 1 : 0);
		if (Head == TEXT("may-cast")) return N(Ch->Controls.bMagic ? 1 : 0);
		if (Head == TEXT("may-open-inventory")) return N(Ch->Controls.bInventoryMenu ? 1 : 0);
		if (Head == TEXT("player-dead")) return N(Cb->IsPlayerDead() ? 1 : 0);
		if (Head == TEXT("player-down")) return N(Cb->IsKnockedOut() ? 2 : Cb->IsDown() ? 1 : 0);
		if (Head == TEXT("out")) 
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* A = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return A ? N(A->IsOut() ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("searching"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* A = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return A ? N(A->IsSearching() ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("weapon-ready")) return N(Cb->IsWeaponReady() ? 1 : 0);
		if (Head == TEXT("werewolf"))  // the player, or someone here, in the beast's shape
		{
			const UAshReferenceComponent* R = Rest.IsEmpty() ? nullptr : Ref(Rest);
			return !Rest.IsEmpty() && !R ? No(TEXT("no one called ") + Rest + TEXT(" here")) : N(AshWerewolf::Is(World()->GetGameInstance(), R) ? 1 : 0);
		}
		if (Head == TEXT("beast-eyes")) return N(AshWerewolf::Sees(World()->GetGameInstance()) ? 1 : 0);
		if (double Looks = 0; Head == TEXT("shows") || Head == TEXT("spell-lights") || Head == TEXT("sight") || Head == TEXT("glows") || Head == TEXT("seen"))  // how magic looks (AshSpellShow.h)
		{
			const UAshReferenceComponent* R = Rest.IsEmpty() || Low == TEXT("player") ? nullptr : Ref(Rest);
			APlayerController* PC = World()->GetFirstPlayerController();
			const UAshSpellShowSubsystem* Sh = Sub<UAshSpellShowSubsystem>();
			return Sh->Ask(Head, Low, R ? R->GetOwner() : Low == TEXT("player") && PC ? PC->GetPawn() : nullptr, Looks) ? N(Looks) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("laden"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* A = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return A ? N(A->IsLaden() ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("werewolf-kills")) return N(AshWerewolf::Kills(World()->GetGameInstance()));
		if (Head == TEXT("bounty")) return N(Cb->Bounty);
		if (Head == TEXT("knows")) return D->findSpell(S8(Rest)) ? N(Mg->Knows(Low) ? 1 : 0) : No(TEXT("no such spell in the data: ") + Rest);
		if (Head == TEXT("effect"))
		{
			FString What = Rest, On;
			const UAshReferenceComponent* R = nullptr;
			if (Rest.Split(TEXT(" on "), &What, &On) && !(R = Ref(On))) return No(TEXT("no ") + On + TEXT(" here"));
			return N(Mg->Total(FCString::Atoi(*What), R));
		}

		// Others and things.
		if (Head == TEXT("dead"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* C = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return C ? N(C->IsDead() ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("woken-by")) return Yes(Sub<UAshServicesSubsystem>()->WokenBy.ToLower());
		if (Head == TEXT("sunk"))  // cm that what they walk on, as it is drawn, stands above their soles
		{
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return No(TEXT("no one called ") + Rest + TEXT(" here"));
			const AActor* A = R->GetOwner();
			FVector Mid, Half;
			A->GetActorBounds(true, Mid, Half);
			const USceneComponent* Root = A->GetRootComponent();
			const FVector Foot = Root ? Root->GetComponentLocation() : A->GetActorLocation();
			FCollisionQueryParams Q(NAME_None, false, A);
			FHitResult Hit;
			const float Soles = float(Mid.Z - Half.Z);
			const bool bHit = World()->LineTraceSingleByChannel(Hit, FVector(Foot.X, Foot.Y, Soles + 110.f), FVector(Foot.X, Foot.Y, Soles - 60.f), ECC_Visibility, Q);
			return N(bHit ? FMath::RoundToFloat(Hit.ImpactPoint.Z - Soles) : -60.f);
		}
		if (Head == TEXT("weather-changes")) { TActorIterator<AAshSky> Sky(World()); return Sky ? N(Sky->WeatherThrown) : No(TEXT("no sky here")); }
		if (Head == TEXT("weather")) { TActorIterator<AAshSky> Sky(World()); return Sky ? N(Sky->GetNextWeather()) : No(TEXT("no sky here")); }  // the one it is or turns into (0 clear ... 9 blizzard)
		if (Head == TEXT("expelled")) { const UAshDialogueSubsystem* Talk = Sub<UAshDialogueSubsystem>(); return N(Talk->Factions.expelled(S8(Rest)) ? 1 : 0); }
		if (Head == TEXT("unheard")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(Cb->IsUnheard(R->Key()) ? 1 : 0) : No(TEXT("no ") + Rest); }  // a death no script has seen yet
		if (Head == TEXT("middle-below-land"))  // <id>: cm that the middle of it is below the land
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshPoseComponent* Pose = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			const UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(World());
			if (!Pose || !Assets) return No(TEXT("no ") + Rest);
			const FVector Mid = Pose->Bounds.Origin;
			TArray<FHitResult> All;
			World()->LineTraceMultiByObjectType(All, Mid + FVector(0, 0, 2500), Mid, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(NAME_None, false, R->GetOwner()));
			double Deep = 0.0;
			for (const FHitResult& H : All)
				if (const UStaticMeshComponent* L = Cast<UStaticMeshComponent>(H.GetComponent()); L && Assets->IsLand(L->GetStaticMesh())) Deep = FMath::Max(Deep, H.ImpactPoint.Z - Mid.Z);
			return N(Deep);
		}
		if (Head == TEXT("riding")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P); return N(Me && Me->IsRiding() ? 1 : 0); }
		if (Head == TEXT("eye-up")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P); return N(Me ? Me->OwnEye().Z - Me->GetActorLocation().Z + Me->GetSimpleCollisionHalfHeight() : 0.0); }  // cm over the ground one stands or rides on
		if (Head == TEXT("mount-carries")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(AshRide::Carries(R)) : No(TEXT("no ") + Rest); }
		if (Head == TEXT("mine")) return N(AshRide::Keep(World()).Num());
		if (Head == TEXT("distance-mine"))
		{
			for (TObjectIterator<UAshReferenceComponent> It; It && P; ++It)
				if (It->GetWorld() == World() && It->IsRegistered() && It->GetOwner() && AshRide::IsMine(*It)) return N(FVector::Dist(It->GetOwner()->GetActorLocation(), P->GetActorLocation()));
			return N(1e6);
		}
		if (Head == TEXT("saddled")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(R->GetOwner()->FindComponentByClass<UAshSaddleComponent>() ? 1 : 0) : No(TEXT("no ") + Rest); }
		if (Head == TEXT("ride-speed")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P); return N(Me && Me->IsRiding() ? Me->GetVelocity().Size2D() : 0.f); }
		if (Head == TEXT("after-another"))  // <id>: whether it is somebody other than the player they fight
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* C = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return C ? N(C->IsFighting() && C->GetTarget() && C->GetTarget() != Pawn() ? 1 : 0) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("fighting"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* C = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return C ? N(C->IsFighting() && C->GetTarget() == P ? 1 : 0) : No(TEXT("no one called ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("deaths")) return D->findBase(S8(Rest)) ? N(Cb->DeadCount(Rest)) : No(TEXT("no such person in the data: ") + Rest);
		if (Head == TEXT("here"))  // how many stand or lie in the loaded place, enabled
		{
			int32 Found = 0;
			for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
				if (It->GetWorld() == World() && It->IsRegistered() && !It->IsDisabled() && Called(*It, Rest)) ++Found;
			return N(Found);
		}
		if (Head == TEXT("moon") || Head == TEXT("moon-phase") || Head == TEXT("moon-red") || Head == TEXT("stars") || Head == TEXT("clouds-moved"))
		{
			// "moon Masser", "moon-phase Secunda" (0 new, 4 full): how much of it is to be seen, 0 to 1. Clouds: metres.
			TActorIterator<AAshSky> Sky(World());
			if (!Sky) return No(TEXT("no sky here"));
			const AAshSky::FNightSky& Now = Sky->NightSky();
			const int32 I = Low == TEXT("secunda") ? 1 : 0;
			return N(Head == TEXT("moon") ? Now.Shown[I] : Head == TEXT("moon-phase") ? Now.Phase[I] : Head == TEXT("moon-red") ? (Now.bRed ? 1 : 0) : Head == TEXT("stars") ? Now.Stars : Sky->CloudsMoved);
		}
		if (Head == TEXT("music")) { const FString Now = Sub<UAshMusicSubsystem>()->Now(); return Yes(Now.IsEmpty() ? FString(TEXT("none")) : FPaths::GetCleanFilename(FPaths::GetPath(Now)) / FPaths::GetBaseFilename(Now)); }  // "Battle/MW battle1"
		if (Head == TEXT("doing")) { const UAshReferenceComponent* R = Ref(Rest); const UAshWanderComponent* W = R ? R->GetOwner()->FindComponentByClass<UAshWanderComponent>() : nullptr; return W ? Yes(W->Doing()) : No(TEXT("nobody")); }
		if (Head == TEXT("runs")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P); return N(Me && Me->Runs() ? 1 : 0); }
		if (Head == TEXT("holds")) return Yes(AshHold::Held());                      // what the hand has lifted, by id
		if (Head == TEXT("hold-says")) return Yes(AshHold::Words());
		if (Head == TEXT("off-place"))  // cm a thing lies from where the data put it
		{
			const UAshReferenceComponent* R = Ref(Rest);
			return R ? N(FVector::Dist(R->GetOwner()->GetActorLocation(), R->PlacedAt.GetLocation())) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("things-moving")) return N(AshHold::Awake());
		if (Head == TEXT("perks")) return N(AshPerks::Count());
		if (Head == TEXT("at-lock")) return Yes(AshPick::Said());                    // "no", "lock" or "trap"
		if (Head == TEXT("pick-at")) return N(AshPick::Points());                    // where the pick points, degrees
		if (Head == TEXT("lock-spot")) return N(AshPick::Spot());                    // where it gives, degrees
		if (Head == TEXT("lock-turned")) return N(AshPick::Turned());                // 0 to 1
		if (Head == TEXT("wheel")) return Yes(!AshWheel::IsOpen() ? FString(TEXT("shut")) : FString::Printf(TEXT("%s %d"), AshWheel::InGame() ? TEXT("open") : TEXT("putting"), AshWheel::Pointed()));
		if (Head == TEXT("film-behind")) return N(AshFilm::Behind());
		if (Head == TEXT("film-sound"))  // whether the sound system itself still plays one of a film (needs a game with sound)
		{
			FAudioDeviceHandle Device = World()->GetAudioDevice();
			if (!Device) return No(TEXT("no sound system"));
			int32 Count = 0;
			FAudioThread::RunCommandOnAudioThread([&Count, D = Device.GetAudioDevice()]()
			{
				for (const FActiveSound* S : D->GetActiveSounds()) Count += S && S->GetSound() && S->GetSound()->GetName().StartsWith(TEXT("FilmSound")) ? 1 : 0;
			});
			FAudioCommandFence Fence;
			Fence.BeginFence();
			Fence.Wait();
			return N(Count);
		}
		if (Head == TEXT("sounding"))  // sounds that play now and are not held back
		{
			int32 Count = 0;
			for (TObjectIterator<UAudioComponent> It; It; ++It) Count += It->IsPlaying() && !It->bIsPaused ? 1 : 0;
			return N(Count);
		}
		if (Head == TEXT("water-near")) return N(World()->GetSubsystem<UAshAmbienceSubsystem>()->WaterNear());  // 0 to 1, as it is heard
		if (Head == TEXT("ears-under")) return N(World()->GetSubsystem<UAshAmbienceSubsystem>()->IsUnder() ? 1 : 0);
		if (Head == TEXT("sound-full") || Head == TEXT("sound-silent"))  // cm to which a sound (its record's id, or a file below Sound) is at full strength, and from which it is not heard
		{
			const ash::esm::SoundData* Snd = D->findSound(S8(Rest));
			const UAshSoundWave* Wave = AshSoundAsset(World(), Snd ? F8(Snd->file) : Rest);
			if (!Wave || !Wave->AttenuationSettings) return No(TEXT("no sound ") + Rest);
			const FSoundAttenuationSettings& A = Wave->AttenuationSettings->Attenuation;
			return N(FMath::RoundToInt(A.AttenuationShapeExtents.X + (Head == TEXT("sound-silent") ? A.FalloffDistance : 0.f)));
		}
		if (Head == TEXT("light-away"))  // cm that the nearest light of a lamp is from the lamp itself: <id>
		{
			// The lamp itself, not the light, which goes by the same name.
			const UStaticMeshComponent* Lamp = nullptr;
			for (TObjectIterator<UAshReferenceComponent> It; It && !Lamp; ++It)
				if (It->GetWorld() == World() && It->IsRegistered() && It->GetOwner() && It->BaseId.ToString().Equals(Rest, ESearchCase::IgnoreCase)) Lamp = It->GetOwner()->FindComponentByClass<UStaticMeshComponent>();
			double Best = 1e6;
			for (TObjectIterator<UPointLightComponent> It; It && Lamp; ++It)
				if (It->GetWorld() == World() && It->IsRegistered()) Best = FMath::Min(Best, FVector::Dist(It->GetComponentLocation(), Lamp->Bounds.Origin));
			return Lamp ? N(Best) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("mirrored-lights"))  // <id>: how many lights of this kind are mirrored in what is smooth
		{
			int32 Count = 0;
			for (TObjectIterator<UPointLightComponent> It; It; ++It)
				if (const UAshReferenceComponent* R = It->GetWorld() == World() && It->GetOwner() ? It->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr; R && R->BaseId.ToString().Equals(Rest, ESearchCase::IgnoreCase) && It->SpecularScale > 0.f) ++Count;
			return N(Count);
		}
		if (Head == TEXT("light-above"))  // cm from the lamp's own point up to where its light is
		{
			for (TObjectIterator<UPointLightComponent> It; It; ++It)
				if (const UAshReferenceComponent* R = It->GetWorld() == World() && It->GetOwner() ? It->GetOwner()->FindComponentByClass<UAshReferenceComponent>() : nullptr; R && Rest.StartsWith(TEXT("#")) && R->RefNum == FCString::Atoi(*Rest + 1))
					return N(It->GetComponentLocation().Z - It->GetOwner()->GetActorLocation().Z);
			return No(TEXT("no lamp ") + Rest);
		}
		if (Head == TEXT("there"))  // there #<number>: how many of the placed thing with this number are in the loaded place, enabled
		{
			int32 Found = 0;
			for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
				if (It->GetWorld() == World() && It->IsRegistered() && !It->IsDisabled() && Rest.StartsWith(TEXT("#")) && It->RefNum == FCString::Atoi(*Rest + 1)) ++Found;
			return N(Found);
		}
		if (Head == TEXT("rolled"))  // rolled <cell>#<number>: what a placed levelled list holds
		{
			const FString* Had = State->Rolls.Find(Rest);
			return Yes(!Had ? FString(TEXT("not read")) : Had->IsEmpty() ? FString(TEXT("nothing")) : Had->ToLower());
		}
		if (Head == TEXT("apart")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(FVector::Dist2D(R->GetOwner()->GetActorLocation(), P->GetActorLocation())) : No(TEXT("no ") + Rest + TEXT(" here")); }  // along the ground
		if (Head == TEXT("more-enemies")) return N(AshOptions::MoreEnemies());
		if (Head == TEXT("grass")) return N(AshOptions::GrassAndClutter());
		if (Head == TEXT("scattered")) return N(Sub<UAshScatterSubsystem>()->Here().Num());                // pieces of grass and clutter in the world
		if (Head == TEXT("scattered-all")) return N(Sub<UAshScatterSubsystem>()->IsSettled() ? 1 : 0);      // nothing near is still to come
		if (Head == TEXT("scattered-solid")) return N(Sub<UAshScatterSubsystem>()->Solid());                // groups of them that could be hit, aimed at or cast a shadow
		if (Head == TEXT("scattered-below")) { const double Z = FCString::Atod(*Rest); return N(Sub<UAshScatterSubsystem>()->Here().FilterByPredicate([Z](const FVector& V) { return V.Z < Z; }).Num()); }
		if (Head == TEXT("scattered-near")) { const double Cm = FCString::Atod(*Rest); return N(Sub<UAshScatterSubsystem>()->Here().FilterByPredicate([&](const FVector& V) { return FVector::Dist2D(V, P->GetActorLocation()) < Cm; }).Num()); }
		if (Head == TEXT("scattered-near-door") || Head == TEXT("scattered-near-plant") || Head == TEXT("doors-about") || Head == TEXT("plants-about"))
		{
			// Within so many cm of a door, or of a plant one can harvest, of the nine cells about the player, as the data places them.
			const double Cm = FCString::Atod(*Rest);
			const FVector Me = P->GetActorLocation();
			const FIntPoint C(FMath::FloorToInt(Me.X / AshConvert::DefaultUnitScale / 8192.0), FMath::FloorToInt(-Me.Y / AshConvert::DefaultUnitScale / 8192.0));
			const bool bDoor = Head.EndsWith(TEXT("door")) || Head.StartsWith(TEXT("doors"));
			TArray<FVector> Spots;
			for (int32 Y = C.Y - 1; Y <= C.Y + 1; ++Y)
				for (int32 X = C.X - 1; X <= C.X + 1; ++X)
					if (const ash::esm::MergedCell* Cell = D->findExterior(X, Y))
						for (const ash::esm::PlacedRef& R : Cell->refs)
							if (const ash::esm::BaseObject* B = D->findBase(R.ref.baseId); B && (bDoor ? B->type == ash::esm::BaseType::Door : B->container && (B->container->flags & ash::esm::kContainerOrganic)))
								Spots.Add(AshConvert::Position(R.ref.pos, AshConvert::DefaultUnitScale));
			if (Head.EndsWith(TEXT("about"))) return N(Spots.Num());
			return N(Sub<UAshScatterSubsystem>()->Here().FilterByPredicate([&](const FVector& V) { return Spots.ContainsByPredicate([&](const FVector& S) { return FVector::Dist2D(S, V) < Cm; }); }).Num());
		}
		if (Head == TEXT("option"))  // what the row of the options beginning with this says
		{
			const SAshListWindow* L = Sub<UAshSaveSubsystem>()->OptionsWindow();
			const FAshRow* Row = L ? L->GetRows().FindByPredicate([&](const FAshRow& O) { return O.Label.StartsWith(Rest); }) : nullptr;
			return Row ? Yes(Row->Label) : No(L ? TEXT("no such row") : TEXT("the options are not open"));
		}
		if (Head == TEXT("option-note"))  // the word at the right end of that row
		{
			const SAshListWindow* L = Sub<UAshSaveSubsystem>()->OptionsWindow();
			const FAshRow* Row = L ? L->GetRows().FindByPredicate([&](const FAshRow& O) { return O.Label.StartsWith(Rest); }) : nullptr;
			return Row ? Yes(Row->Note) : No(L ? TEXT("no such row") : TEXT("the options are not open"));
		}
		if (Head == TEXT("option-says")) { const SAshListWindow* L = Sub<UAshSaveSubsystem>()->OptionsWindow(); return L ? Yes(L->GetStatus()) : No(TEXT("the options are not open")); }
		if (Head == TEXT("volume-of"))  // of a sound file, by its kind, in hundredths
			return N(FMath::RoundToInt(AshOptions::SoundClass(AshOptions::SoundKind(Rest))->Properties.Volume * 100.f));
		if (Head == TEXT("volume-music")) return N(FMath::RoundToInt(AshOptions::SoundClass(EAshSound::Music)->Properties.Volume * 100.f));
		if (Head == TEXT("volume-carried"))  // the class a sound of the player's files was given
		{
			const UAshSoundWave* W = AshSoundAsset(World(), Rest);
			return W ? Yes(GetNameSafe(W->SoundClassObject)) : No(TEXT("no such sound"));
		}
		if (Head == TEXT("menu-scale")) return N(FMath::RoundToInt(GetDefault<UUserInterfaceSettings>()->ApplicationScale * 100.f));
		if (Head == TEXT("view-angle"))
		{
			const APlayerController* PC = Pc();
			return PC && PC->PlayerCameraManager ? N(FMath::RoundToInt(PC->PlayerCameraManager->GetFOVAngle())) : No(TEXT("no camera"));
		}
		if (Head == TEXT("loading-pictures")) return N(SAshLoadingScreen::Pictures().Num());
		if (Head == TEXT("loading-picture"))
		{
			FString Name;
			FIntPoint Size;
			TArray<uint8> Pixels;
			return SAshLoadingScreen::ReadPicture(Name, Size, Pixels) ? Yes(FString::Printf(TEXT("%d x %d %s"), Size.X, Size.Y, *FPaths::GetBaseFilename(Name))) : No(TEXT("none could be read"));
		}
		if (Head == TEXT("guide")) return Yes(Sub<UAshGamepadSubsystem>()->IsGuideOpen() ? Sub<UAshGamepadSubsystem>()->GuideText() : FString(TEXT("none")));
		if (Head == TEXT("north"))  // north <id>: how far north somebody stands, in the data's units
		{
			const UAshReferenceComponent* R = Ref(Rest);
			return R ? N(float(-R->GetOwner()->GetActorLocation().Y / AshConvert::DefaultUnitScale)) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("grounded") || Head == TEXT("load-share"))
		{
			const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(UGameplayStatics::GetPlayerPawn(World(), 0));
			return !Me ? No(TEXT("no player")) : Head == TEXT("grounded") ? N(Me->GetCharacterMovement()->IsMovingOnGround() ? 1 : 0) : N(Me->LoadShare());  // what is carried, of what they can
		}
		if (Head == TEXT("light-here")) return N(Cb->GetLit());            // how light it is where the player is, 0 to 1
		if (Head == TEXT("heard-ring")) return N(Cb->RingShown() ? 1 : 0);  // the ring about the eye that tells of it
		if (Head == TEXT("noises-heard")) return N(Cb->HeardTimes);             // how often somebody heard them and came to look
		if (Head == TEXT("listens"))  // <id>: whether they are coming to look
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshCombatComponent* C = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			return C ? N(C->IsListening() ? 1 : 0) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("moved-from"))  // <x> <y>, Unreal cm: how far the player is from there
		{
			FString X, Y;
			return Rest.Split(TEXT(" "), &X, &Y) && Pawn() ? N(float(FVector2D::Distance(FVector2D(Pawn()->GetActorLocation()), FVector2D(FCString::Atod(*X), FCString::Atod(*Y))))) : No(TEXT("moved-from <x> <y>"));
		}
		if (Head == TEXT("dodges")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(Pawn()); return N(Me ? Me->Dodges : 0); }
		if (Head == TEXT("breath")) return N(Cb->Air);  // s of air the player has left
		if (Head == TEXT("shots-left")) return Yes(Cb->ShotsLeft());  // as it stands on the screen
		// arrow-shown, bow-bent, arrow-at, with an id of somebody or for one's own arms: whether the arrow lies on the bow, how far the string is drawn (cm)
		// and how far the arrow has come back with it; in-hand <id>: what they hold.
		if (Head == TEXT("arrow-shown") || Head == TEXT("bow-bent") || Head == TEXT("arrow-at") || Head == TEXT("in-hand"))
		{
			const UAshReferenceComponent* R = Rest.IsEmpty() ? nullptr : Ref(Rest);
			const UAshCombatComponent* B = R ? R->GetOwner()->FindComponentByClass<UAshCombatComponent>() : nullptr;
			const UAshFirstPersonComponent* Mine = Rest.IsEmpty() && Pawn() ? Pawn()->FindComponentByClass<UAshFirstPersonComponent>() : nullptr;
			if (!B && !Mine) return No(TEXT("nobody to hold one"));
			if (Head == TEXT("in-hand")) return Yes(B ? B->GetInHand() : FString());
			const FAshNocked& A = B ? B->GetArrow() : Mine->GetArrow();
			return N(Head == TEXT("arrow-shown") ? (A.Shown() ? 1.f : 0.f) : Head == TEXT("bow-bent") ? A.Drawn() : float(A.Place().Size()));
		}
		if (Head == TEXT("light-from-hand"))
		{
			const UAshFirstPersonComponent* Mine = Pawn() ? Pawn()->FindComponentByClass<UAshFirstPersonComponent>() : nullptr;
			return N(Mine ? Mine->LightFromHand() : -1.f);
		}
		if (Head == TEXT("shield-height"))  // of the shield before one's own eyes, cm
		{
			const UAshFirstPersonComponent* Mine = Pawn() ? Pawn()->FindComponentByClass<UAshFirstPersonComponent>() : nullptr;
			return N(Mine ? Mine->ShieldHeight() : 0.f);
		}
		if (Head == TEXT("goods"))  // goods left|right: the things on that side of barter in their order
		{
			const SAshListWindow* L = Sv->Widget();
			if (!L) return No(TEXT("no list is open"));
			TArray<FString> Names;
			for (const FAshRow& R : L->GetRows()) if (!R.Tip.IsEmpty() && R.Column == (Rest == TEXT("right") ? 1 : 0)) Names.Add(R.Label.Left(R.Label.Find(TEXT(" x"), ESearchCase::CaseSensitive, ESearchDir::FromEnd)));
			return Yes(FString::Join(Names, TEXT("; ")));
		}
		if (Head == TEXT("level-shown")) return N(Cb->ShowsLevel() ? 1 : 0);
		if (Head == TEXT("favourite")) return N(AshQuickKeys::NumberOf(World()->GetGameInstance(), Rest));  // its number, or 0
		if (Head == TEXT("marked-row"))  // the same of barter and the other services
		{
			const SAshListWindow* L = Sub<UAshServicesSubsystem>()->Widget();
			return !L ? No(TEXT("no list is open")) : Yes(L->GetRows().IsValidIndex(L->Marked()) ? L->GetRows()[L->Marked()].Label : FString(TEXT("none")));
		}
		if (Head == TEXT("option-row"))  // the row of the options the highlight is on
		{
			const SAshListWindow* L = Sub<UAshSaveSubsystem>()->OptionsWindow();
			if (!L) return No(TEXT("the options are not open"));
			return Yes(L->GetRows().IsValidIndex(L->Marked()) ? L->GetRows()[L->Marked()].Label : FString(TEXT("none")));
		}
		if (Head == TEXT("added")) return N(Sub<UAshLivelySubsystem>()->Here().Num());        // by plugins, alive or dead
		if (Head == TEXT("added-kept")) return N(Sub<UAshLivelySubsystem>()->Kept());         // what the game remembers of them
		if (Head == TEXT("added-who"))  // the nearest one's key
		{
			const UAshReferenceComponent* R = Ref(TEXT("added"));
			return R ? Yes(R->Key()) : No(TEXT("nobody has been added here"));
		}
		if (Head == TEXT("added-there"))  // is the one with this key here?
			return N(Sub<UAshLivelySubsystem>()->Here().ContainsByPredicate([&](const UAshReferenceComponent* R) { return R->Key() == Rest; }) ? 1 : 0);
		if (Head == TEXT("added-dead"))  // is it here, and dead?
			return N(Sub<UAshLivelySubsystem>()->Here().ContainsByPredicate([&](const UAshReferenceComponent* R)
				{ const UAshCombatComponent* C = R->GetOwner()->FindComponentByClass<UAshCombatComponent>(); return R->Key() == Rest && C && C->IsDead(); }) ? 1 : 0);
		if (Head == TEXT("script-finds"))  // how many a script that names this id could mean
			return N(World()->GetSubsystem<UAshReferenceSubsystem>()->Find(FName(*Low)).Num());
		if (Head == TEXT("distance")) { const UAshReferenceComponent* R = Ref(Rest); return R ? N(FVector::Dist(R->GetOwner()->GetActorLocation(), P->GetActorLocation())) : No(TEXT("no ") + Rest + TEXT(" here")); }
		if (Head == TEXT("step")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P); return Yes(Me ? Me->LastStep : FString()); }  // the last footstep's sound
		if (Head == TEXT("stands-at"))  // <id>: how high it is in the world, cm
		{
			const UAshReferenceComponent* R = Ref(Rest);
			return R ? N(R->GetOwner()->GetActorLocation().Z) : No(TEXT("no ") + Rest);
		}
		if (Head == TEXT("height"))  // cm from the lowest to the highest point drawn
		{
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return No(TEXT("no ") + Rest);
			FBox Box(ForceInit);
			R->GetOwner()->ForEachComponent<UStaticMeshComponent>(false, [&](const UStaticMeshComponent* M) { if (M->GetStaticMesh() && M->IsVisible()) Box += M->GetStaticMesh()->GetRenderData()->Bounds.GetBox().TransformBy(M->GetComponentTransform()); });  // without the room a banner or a flame has to move in
			return N(Box.IsValid ? Box.GetSize().Z : 0);
		}
		if (Head == TEXT("tilt"))  // degrees out of the upright
		{
			const UAshReferenceComponent* R = Ref(Rest);
			return R ? N(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(R->GetOwner()->GetActorUpVector().Z, -1.0, 1.0)))) : No(TEXT("no ") + Rest + TEXT(" here"));
		}
		if (Head == TEXT("trunk-lean") || Head == TEXT("under-water") || Head == TEXT("hips-apart") || Head == TEXT("hands-up") || Head == TEXT("hands-apart") || Head == TEXT("feet-up") || Head == TEXT("beyond-joints") || Head == TEXT("back-bent") || Head == TEXT("below-land") || Head == TEXT("limp") || Head == TEXT("bone-height") || Head == TEXT("bones-outside") || Head == TEXT("bones-outside-engine") || Head == TEXT("looks") || Head == TEXT("legs") || Head == TEXT("foot") || Head == TEXT("foot-left") || Head == TEXT("foot-right") || Head == TEXT("facing") || Head == TEXT("mouth") || Head == TEXT("eyes") || Head == TEXT("face") || Head == TEXT("levels"))
		{
			// Of a person: how far the head is turned (degrees), how much the legs go their own way (0-1), how uneven the ground
			// under the two feet is taken to be (cm), and how far off the player is from straight ahead of the body (degrees).
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshPoseComponent* Pose = R ? R->GetOwner()->FindComponentByClass<UAshPoseComponent>() : nullptr;
			if (!Pose) return No(TEXT("no ") + Rest);
			if (Head == TEXT("mouth")) return N(Pose->MouthOpen());  // 0 shut to 1 wide open
			if (Head == TEXT("eyes")) return N(Pose->EyesShut());
			if (Head == TEXT("levels")) return N(Cast<USkeletalMesh>(Pose->GetSkinnedAsset()) ? Cast<USkeletalMesh>(Pose->GetSkinnedAsset())->GetLODNum() : 0);  // versions for distance: 1 for the original's people
			if (Head == TEXT("face")) return N(Pose->HasFace() ? 1 : 0);
			if (Head == TEXT("looks")) return N(Pose->LookYaw());
			if (Head == TEXT("beyond-joints") || Head == TEXT("back-bent"))  // degrees: the worst joint beyond what it can do; the back from the hips up
			{
				FAshLimpBody Now;
				if (!Now.Begin(*Pose)) return No(TEXT("too few joints"));
				Now.Settled();
				FString Worst;
				const double Off = Head == TEXT("back-bent") ? Now.Bent() : Now.Beyond(Worst);
				if (!Worst.IsEmpty()) UE_LOG(LogAshCase, Display, TEXT("%s: %s is %.0f degrees beyond"), *Rest, *Worst, Off);
				return N(Off);
			}
			if (Head == TEXT("trunk-lean") || Head == TEXT("under-water"))  // degrees from upright (90: on its side); cm that its hips are below the water
			{
				FAshLimpBody Now;
				if (!Now.Begin(*Pose)) return No(TEXT("too few joints"));
				const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(Pawn());
				return N(Head == TEXT("trunk-lean") ? Now.Lean() : Me && Me->HasWater() ? Me->GetWaterLevel() - Now.Middle().Z : -1e6);
			}
			if (Head == TEXT("below-land"))  // cm that the lowest of its joints is below the land
			{
				FAshLimpBody Now;
				double Deepest = 0.0;
				if (!Now.Begin(*Pose)) return No(TEXT("too few joints"));
				Now.Sunk(World(), Deepest);
				return N(Deepest);
			}
			if (Head == TEXT("limp")) return N(Pose->IsLimp() ? 1 : 0);
			if (Head == TEXT("bone-height")) return N(Pose->GetBoneLocation(TEXT("Bip01 L Foot")).Z - Pose->GetComponentLocation().Z);
			if (Head == TEXT("hips-apart"))  // cm from the piece between trunk and legs to the middle of the two thighs' joints
				return N(FVector::Dist(Pose->GetBoneLocation(TEXT("Groin")), 0.5 * (Pose->GetBoneLocation(TEXT("Bip01 L Thigh")) + Pose->GetBoneLocation(TEXT("Bip01 R Thigh")))));
			if (Head == TEXT("hands-up"))  // cm that the higher hand is above the hips
				return N(FMath::Max(Pose->GetBoneLocation(TEXT("Bip01 L Hand")).Z, Pose->GetBoneLocation(TEXT("Bip01 R Hand")).Z) - Pose->GetBoneLocation(TEXT("Bip01 Pelvis")).Z);
			if (Head == TEXT("hands-apart")) return N(FVector::Dist(Pose->GetBoneLocation(TEXT("Bip01 L Hand")), Pose->GetBoneLocation(TEXT("Bip01 R Hand"))));  // cm; some 160 with arms stretched out
			if (Head == TEXT("feet-up"))  // cm that the higher foot is above the ground the player stands on
				return N(FMath::Max(Pose->GetBoneLocation(TEXT("Bip01 L Foot")).Z, Pose->GetBoneLocation(TEXT("Bip01 R Foot")).Z) - Pawn()->GetActorLocation().Z + Pawn()->GetDefaultHalfHeight());
			if (Head == TEXT("bones-outside")) return N(Pose->BonesOutside());  // of the box by which it is decided whether they are drawn
			if (Head == TEXT("bones-outside-engine")) return N(Pose->BonesOutside(true));
			if (Head == TEXT("legs")) return N(Pose->LegWeight());
			if (Head == TEXT("foot-left")) return N(Pose->FootLift(0));
			if (Head == TEXT("foot-right")) return N(Pose->FootLift(1));
			if (Head == TEXT("foot")) return N(FMath::Abs(Pose->FootLift(0) - Pose->FootLift(1)));
			return N(FMath::Abs(FMath::FindDeltaAngleDegrees(float(R->GetOwner()->GetActorRotation().Yaw) - 90.f, float((P->GetActorLocation() - R->GetOwner()->GetActorLocation()).Rotation().Yaw))));
		}
		if (Head == TEXT("outruns")) { TActorIterator<AAshWorldStreamer> It(World()); return N(It ? It->Outruns : 0); }  // how often the player was faster than the land
		if (Head == TEXT("place-shown")) { TActorIterator<AAshWorldStreamer> It(World()); return Yes(It ? It->PlaceShown() : FString()); }  // the last place name shown on walking in
		if (Head == TEXT("far-things"))  // far-things <x>,<y>: how many things of a square stand for it from afar, and are not hidden by a quest
		{
			FString X, Y;
			TActorIterator<AAshWorldStreamer> It(World());
			return It && Rest.Split(TEXT(","), &X, &Y) ? N(It->FarThings(FIntPoint(FCString::Atoi(*X), FCString::Atoi(*Y)))) : No(TEXT("no far view here"));
		}
		if (Head == TEXT("circling")) { const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P); return N(Me && Me->IsCircling() ? 1 : 0); }
		if (Head == TEXT("round"))  // how many places of their round somebody has reached
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshWanderComponent* W = R ? R->GetOwner()->FindComponentByClass<UAshWanderComponent>() : nullptr;
			return W ? N(W->RoundsWalked) : No(Rest + TEXT(" does not walk"));
		}
		if (Head == TEXT("player-look")) { ash::esm::BaseObject Me; FString Key; return Sc->World() && AshPlayerRecord(World()->GetGameInstance(), *Sc->World(), Me, Key) ? Yes(UTF8_TO_TCHAR(Me.actor->head.c_str())) : No(TEXT("nobody yet")); }
		if (Head == TEXT("pieces"))  // of a thing that comes and goes in parts: how many of them are to be seen
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshMovingComponent* M = R ? R->GetOwner()->FindComponentByClass<UAshMovingComponent>() : nullptr;
			return M ? N(M->Seen().X) : No(Rest + TEXT(" does not move by itself"));
		}
		if (Head == TEXT("moved") || Head == TEXT("moving"))  // of a lever or machine: how far its furthest piece has gone (cm or degrees); whether a script has it moving
		{
			const UAshReferenceComponent* R = Ref(Rest);
			const UAshMovingComponent* M = R ? R->GetOwner()->FindComponentByClass<UAshMovingComponent>() : nullptr;
			return M ? N(Head == TEXT("moved") ? M->Furthest() : M->IsMoving() ? 1 : 0) : No(Rest + TEXT(" does not move by itself"));
		}
		if (Head == TEXT("door-open") || Head == TEXT("door-swung") || Head == TEXT("lock"))
		{
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return No(TEXT("no ") + Rest + TEXT(" here"));
			const UAshDoorComponent* Door = R->GetOwner()->FindComponentByClass<UAshDoorComponent>();
			if (Head == TEXT("door-swung")) return Door ? N(Door->Swung()) : No(Rest + TEXT(" is not a door"));  // degrees
			if (Head == TEXT("door-open")) return Door ? N(Door->IsOpen() ? 1 : 0) : No(Rest + TEXT(" is not a door"));
			const int32* Now = State->Locks.Find(R->Key());
			return N(Door ? Door->LockLevel : Now ? *Now : R->LockLevel);
		}
		if (Head == TEXT("local"))
		{
			FString Id, Var;
			if (!Rest.Split(TEXT(" "), &Id, &Var, ESearchCase::IgnoreCase, ESearchDir::FromEnd)) return No(TEXT("local <id> <variable>"));
			UAshReferenceComponent* R = Ref(Id.TrimQuotes());
			ash::script::Locals* L = R ? Sc->LocalsFor(R) : nullptr;
			ash::script::LocalSlot Slot;
			return L && L->find(S8(Var), Slot) ? N(L->get(Slot)) : No(TEXT("no local ") + Rest);
		}
		if (Head == TEXT("global"))
		{
			const auto It = Sc->GlobalValues().find(S8(Low));
			return It != Sc->GlobalValues().end() ? N(It->second) : No(TEXT("no global ") + Rest);
		}

		// Place and time.
		if (Head == TEXT("cell")) return Yes(Sc->CurrentCellName());
		if (Head == TEXT("indoors")) return N(FAshCellBuilder::UrlCell(World()).IsEmpty() ? 0 : 1);
		if (Head == TEXT("drop"))  // cm from the player's soles down to what is solid
		{
			FHitResult Hit;
			FCollisionQueryParams Q(NAME_None, false, P);
			const FVector Soles = P->GetActorLocation() - FVector(0, 0, P->GetDefaultHalfHeight());
			return World()->LineTraceSingleByChannel(Hit, Soles, Soles - FVector(0, 0, 100000), ECC_Pawn, Q) ? N(Hit.Distance) : No(TEXT("nothing below"));
		}
		if (Head == TEXT("kept"))  // kept models|pictures|materials|sounds|people|movements: in memory; "kept gone": let go of so far
		{
			const UAshAssetSubsystem::FKept K = UAshAssetSubsystem::Get(World())->Kept();
			return N(Low == TEXT("models") ? K.Models : Low == TEXT("pictures") ? K.Pictures : Low == TEXT("materials") ? K.Materials : Low == TEXT("sounds") ? K.Sounds : Low == TEXT("people") ? K.People
				: Low == TEXT("movements") ? K.Clips : UAshAssetSubsystem::Get(World())->LetGoSoFar);
		}
		if (Head == TEXT("under-sky")) return N(FAshCellBuilder::IsUnderSky(World()) ? 1 : 0);
		if (Head == TEXT("cave")) return N(AshLook::Cave());  // 0 to 1: how much of a cave this place is, for its light
		if (Head == TEXT("x")) return N(P->GetActorLocation().X);
		if (Head == TEXT("land-ahead"))  // <cm>: how high the ground is that far ahead
		{
			const FVector There = P->GetActorLocation() + FRotator(0.f, P->GetControlRotation().Yaw, 0.f).Vector() * FCString::Atod(*Rest);
			FHitResult Hit;
			return World()->LineTraceSingleByObjectType(Hit, There + FVector(0, 0, 50000), There - FVector(0, 0, 50000), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(NAME_None, true, P)) ? N(Hit.ImpactPoint.Z) : No(TEXT("no ground there"));
		}
		if (Head == TEXT("land-ends"))  // 0 to 1: how close the end of a plugin's land is
		{
			const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P);
			return N(Me ? Me->NearEdge() : 0);
		}
		if (Head == TEXT("turned-back"))  // whether that was said just now
		{
			const AAshPlayerCharacter* Me = Cast<AAshPlayerCharacter>(P);
			return N(Me && Me->WasTurnedBack() ? 1 : 0);
		}
		if (Head == TEXT("y")) return N(P->GetActorLocation().Y);
		if (Head == TEXT("z")) return N(P->GetActorLocation().Z);
		if (Head == TEXT("off") || Head == TEXT("held-up"))  // off <x> <y> <id>: cm over the ground of somebody from a point in the data's units; held-up <id>: s an errand of theirs stood before something
		{
			FString X, Y, Whom = Rest;
			if (Head == TEXT("off") && !(Rest.Split(TEXT(" "), &X, &Whom) && FString(Whom).Split(TEXT(" "), &Y, &Whom))) return No(TEXT("off <x> <y> <id>"));
			const UAshReferenceComponent* R = Ref(Whom);
			if (!R) return No(TEXT("no ") + Whom + TEXT(" here"));
			if (Head == TEXT("off")) return N(FVector::Dist2D(R->GetOwner()->GetActorLocation(), FVector(FCString::Atod(*X) * kUnit, -FCString::Atod(*Y) * kUnit, 0)));
			const UAshWanderComponent* W = R->GetOwner()->FindComponentByClass<UAshWanderComponent>();
			return N(W ? W->LongestStuck : 0.f);
		}
		if (Head == TEXT("away"))  // cm over the ground from a point given in the data's own units
		{
			TArray<FString> A;
			Rest.ParseIntoArrayWS(A);
			if (A.Num() < 2) return No(TEXT("away <x> <y>"));
			return N(FVector::Dist2D(P->GetActorLocation(), FVector(FCString::Atod(*A[0]) * kUnit, -FCString::Atod(*A[1]) * kUnit, 0)));
		}
		if (Head == TEXT("yaw")) return N(FRotator::ClampAxis(Pc()->GetControlRotation().Yaw));
		if (Head == TEXT("on-ground")) return N(P->GetMovementComponent() && P->GetMovementComponent()->IsMovingOnGround() ? 1 : 0);
		if (Head == TEXT("hour")) return N(Clock->GetHour());
		if (Head == TEXT("day")) return N(Clock->GetDay());
		if (Head == TEXT("hours")) return N(Clock->GetElapsedHours());

		// Windows.
		if (Head == TEXT("sound-pitch")) return N(Sub<UAshVoiceSubsystem>()->LastPitch());  // of the last swing, blow or fall
		if (Head == TEXT("menu")) return N(Sc->IsMenuMode() ? 1 : 0);
		if (Head == TEXT("box")) return N(Msg->IsMenuMode() ? 1 : 0);
		if (Head == TEXT("box-button")) { const int32 I = FCString::Atoi(*Rest); return Msg->IsMenuMode() && Msg->Offered().IsValidIndex(I) ? Yes(Msg->Offered()[I]) : No(TEXT("no such button")); }
		if (Head == TEXT("last-words")) return Yes(Msg->Told);  // the last few words shown at the side
		if (Head == TEXT("box-text")) return Msg->IsMenuMode() ? Yes(Msg->Asked()) : No(TEXT("no box is open"));
		if (Head == TEXT("box-buttons")) return N(Msg->IsMenuMode() ? Msg->Offered().Num() : 0);
		if (Head == TEXT("saves-mine")) return N(Sub<UAshSaveSubsystem>()->MySaves().Num());
		if (Head == TEXT("saves-people")) return N(Sub<UAshSaveSubsystem>()->People());
		if (Head == TEXT("told")) return N(Listener.Told(Rest) ? 1 : 0);
		if (Head == TEXT("service")) return N(Sv->IsOpen() ? 1 : 0);
		if (Head == TEXT("count")) return N(AshCount::Shown());  // "how many?": the number, 0 when closed
		if (Head == TEXT("count-max")) return N(AshCount::Most());
		if (Head == TEXT("dark")) return N(AshFade::Darkness());
		if (Head == TEXT("scrolled")) return N(AshPad::Scrolled());
		if (Head == TEXT("fps")) { const FString F = Cb->HudFps(); return Yes(F.IsEmpty() ? FString(TEXT("none")) : F); }
		if (Head == TEXT("enemy-dots")) return N(Sub<UAshMapSubsystem>()->EnemyDots().Num());
		if (Head == TEXT("enemy-dot") || Head == TEXT("enemy-off"))  // the largest: its size, its degrees off ahead
		{
			FVector2f Top(0.f, 0.f);
			for (const FVector2f& Dot : Sub<UAshMapSubsystem>()->EnemyDots()) if (Dot.Y > Top.Y) Top = Dot;
			return Top.Y > 0.f ? N(Head == TEXT("enemy-dot") ? Top.Y : FMath::Abs(Top.X)) : No(TEXT("no enemy on the compass"));
		}
		if (Head == TEXT("followed")) { const FString& F = Sub<UAshReferenceState>()->FollowedQuest; return Yes(F.IsEmpty() ? FString(TEXT("none")) : F); }
		if (Head == TEXT("count-text")) return AshCount::IsOpen() ? Yes(AshCount::Text()) : No(TEXT("no such box is open"));
		if (Head == TEXT("status")) return Sv->Widget() ? Yes(Sv->Widget()->GetStatus()) : No(TEXT("no list is open"));
		if (Head == TEXT("note") || Head == TEXT("tip") || Head == TEXT("can-pick"))
		{
			const int32 I = Row(Rest);
			if (I < 0) return No(TEXT("no row ") + Rest);
			const FAshRow& Found = Sv->Widget()->GetRows()[I];
			return Head == TEXT("can-pick") ? N(Found.bEnabled ? 1 : 0) : Yes(Head == TEXT("note") ? Found.Note : Found.Tip);
		}
		if (Head == TEXT("row") || Head == TEXT("price") || Head == TEXT("rows"))
		{
			if (!Sv->Widget()) return No(TEXT("no list is open"));
			if (Head == TEXT("rows")) return N(Sv->Widget()->GetRows().Num());
			const int32 I = Row(Rest);
			if (I < 0) return No(TEXT("no row ") + Rest);
			const FString Label = Sv->Widget()->GetRows()[I].Label;
			if (Head == TEXT("row")) return Yes(Label);
			FString Before;
			if (!Label.Split(TEXT(" gold"), &Before, nullptr, ESearchCase::IgnoreCase, ESearchDir::FromEnd)) return No(TEXT("no price on: ") + Label);
			int32 End = Before.Len();
			while (End > 0 && FChar::IsDigit(Before[End - 1])) --End;
			return End < Before.Len() ? Yes(Before.RightChop(End)) : No(TEXT("no price on: ") + Label);
		}

		// The data, for what should be.
		if (Head == TEXT("gmst"))
		{
			const float A = D->gameFloat(S8(Rest), -12345.f), B = D->gameFloat(S8(Rest), 12345.f);
			if (A == B) return N(A);
			const int32 IA = D->gameInt(S8(Rest), -12345), IB = D->gameInt(S8(Rest), 12345);
			return IA == IB ? N(IA) : No(TEXT("no setting ") + Rest);
		}
		if (Head == TEXT("item-value")) { const ash::esm::BaseObject* B = D->findItem(S8(Rest)); return B && B->item ? N(B->item->value) : No(TEXT("no such item in the data: ") + Rest); }
		if (Head == TEXT("spell-cost")) { const ash::esm::SpellData* Sp = D->findSpell(S8(Rest)); return Sp ? N(ash::magic::baseCost(*D, *Sp)) : No(TEXT("no such spell in the data: ") + Rest); }
		return No(TEXT("not a query: ") + Head);
	}

	// A row of the open list: "left <text>" or "right <text>" (the column), or just the text.
	static int32 Row(const FString& What)
	{
		UAshServicesSubsystem* Sv = Sub<UAshServicesSubsystem>();
		if (!Sv || !Sv->Widget()) return -1;
		FString Text = What;
		int32 Column = -1;
		if (Text.RemoveFromStart(TEXT("left "))) Column = 0;
		else if (Text.RemoveFromStart(TEXT("right "))) Column = 1;
		const TArray<FAshRow>& Rows = Sv->Widget()->GetRows();
		return Rows.IndexOfByPredicate([&](const FAshRow& R) { return (Column < 0 || R.Column == Column) && R.Label.StartsWith(Text.TrimQuotes()); });
	}

	// ---- Sums: + - * / ^ ( ), floor() ceil() min(,) max(,), numbers, $variables ----
	struct FSum
	{
		const FString& T;
		int32 I = 0;
		bool bOk = true;
		void Skip() { while (I < T.Len() && FChar::IsWhitespace(T[I])) ++I; }
		bool Eat(TCHAR C) { Skip(); if (I < T.Len() && T[I] == C) { ++I; return true; } return false; }
		double Add() { double V = Mul(); for (;;) { if (Eat('+')) V += Mul(); else if (Eat('-')) V -= Mul(); else return V; } }
		double Mul() { double V = Pow(); for (;;) { if (Eat('*')) V *= Pow(); else if (Eat('/')) V /= Pow(); else return V; } }
		double Pow() { const double V = Atom(); return Eat('^') ? FMath::Pow(V, Pow()) : V; }
		double Atom()
		{
			if (Eat('-')) return -Atom();
			if (Eat('(')) { const double V = Add(); bOk &= Eat(')'); return V; }
			Skip();
			const int32 From = I;
			if (I < T.Len() && FChar::IsAlpha(T[I]))
			{
				while (I < T.Len() && FChar::IsAlpha(T[I])) ++I;
				const FString Fn = T.Mid(From, I - From);
				bOk &= Eat('(');
				const double A = Add();
				const double B = Eat(',') ? Add() : 0.0;
				bOk &= Eat(')');
				if (Fn == TEXT("floor")) return FMath::FloorToDouble(A + 1e-6);
				if (Fn == TEXT("ceil")) return FMath::CeilToDouble(A - 1e-6);
				if (Fn == TEXT("min")) return FMath::Min(A, B);
				if (Fn == TEXT("max")) return FMath::Max(A, B);
				bOk = false;
				return 0.0;
			}
			while (I < T.Len() && (FChar::IsDigit(T[I]) || T[I] == '.')) ++I;
			bOk &= I > From;
			return FCString::Atod(*T.Mid(From, I - From));
		}
	};
	FString Fill(FString Text) const
	{
		TArray<FString> Names;
		Vars.GetKeys(Names);
		Names.Sort([](const FString& A, const FString& B) { return A.Len() > B.Len(); });
		for (const FString& V : Names) Text.ReplaceInline(*(TEXT("$") + V), *Vars[V], ESearchCase::CaseSensitive);
		return Text;
	}
	static bool Sum(const FString& Text, double& Out)
	{
		FSum S{Text};
		Out = S.Add();
		S.Skip();
		return S.bOk && S.I == Text.Len() && FMath::IsFinite(Out);
	}

	// Compares; Found says what there was, Wanted the right side worked out. False with bUnknown when there is no answer.
	bool Holds(const FCondition& C, FString& Found, FString& Wanted, bool& bUnknown)
	{
		bUnknown = false;
		Wanted = Fill(C.Value);
		if (!Query(Fill(C.Query), Found)) { bUnknown = true; Found = Why; return false; }
		if (C.Op == TEXT("~")) return Found.Contains(Wanted);
		if (C.Op == TEXT("!~")) return !Found.Contains(Wanted);
		double B = 0.0;
		if (!Found.IsEmpty() && Found.IsNumeric() && Sum(Wanted, B))
		{
			const double A = FCString::Atod(*Found);
			Wanted = Num(B);
			if (C.Op == TEXT("==")) return FMath::IsNearlyEqual(A, B, 0.002);
			if (C.Op == TEXT("!=")) return !FMath::IsNearlyEqual(A, B, 0.002);
			return C.Op == TEXT(">=") ? A >= B - 0.002 : C.Op == TEXT("<=") ? A <= B + 0.002 : C.Op == TEXT(">") ? A > B : A < B;
		}
		if (C.Op == TEXT("==")) return Found.Equals(Wanted, ESearchCase::IgnoreCase);
		if (C.Op == TEXT("!=")) return !Found.Equals(Wanted, ESearchCase::IgnoreCase);
		bUnknown = true;
		Found = FString::Printf(TEXT("'%s', which cannot be compared with '%s'"), *Found, *Wanted);
		return false;
	}

	// ---- Running ----
	enum class EStep : uint8 { Done, Again, Failed };
	FString Expected, Actual;

	EStep Bad(const FString& Want, const FString& Got) { Expected = Want; Actual = Got; return EStep::Failed; }

	static bool Command(const FString& Line)
	{
		return IConsoleManager::Get().ProcessUserConsoleInput(*Line, *GLog, World()) || GEngine->Exec(World(), *Line, *GLog);  // the engine's own, such as "quit"
	}
	static void Key(const FKey& K, EInputEvent E)
	{
		if (APlayerController* P = Pc()) P->InputKey(FInputKeyEventArgs::CreateSimulated(K, E, E == IE_Pressed ? 1.f : 0.f));
	}
	void LetGo()
	{
		for (FKey* K : {&Held, &Aside}) if (K->IsValid()) { Key(*K, IE_Released); *K = FKey(); }
	}
	// Takes " <word> <number>" off the end of a line.
	static float Tail(FString& Text, const TCHAR* Word, float Default)
	{
		FString L, R;
		if (!Text.Split(FString::Printf(TEXT(" %s "), Word), &L, &R, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || !R.TrimStartAndEnd().IsNumeric()) return Default;
		Text = L;
		return FCString::Atof(*R);
	}

	EStep Do(const FStep& S, bool bFirst)
	{
		FString Rest = S.Rest;
		FString Got, Want;
		bool bUnknown = false;
		if (S.Verb == TEXT("expect"))
		{
			++Compared;
			return Holds(ParseCondition(Rest), Got, Want, bUnknown) ? EStep::Done : Bad(Fill(Rest) + TEXT("   [") + Want + TEXT("]"), Got);
		}
		if (S.Verb == TEXT("wait"))
		{
			const float Limit = Tail(Rest, TEXT("within"), kWait);
			if (Holds(ParseCondition(Rest), Got, Want, bUnknown)) { ++Compared; return EStep::Done; }
			return StepTime < Limit ? EStep::Again : Bad(FString::Printf(TEXT("%s within %g s   [%s]"), *Fill(Rest), Limit, *Want), Got);
		}
		if (S.Verb == TEXT("hold"))  // stays true for so long
		{
			const float Span = Tail(Rest, TEXT("for"), 2.f);
			if (!Holds(ParseCondition(Rest), Got, Want, bUnknown)) return Bad(FString::Printf(TEXT("%s for all of %g s"), *Fill(Rest), Span), FString::Printf(TEXT("%s after %.1f s"), *Got, StepTime));
			if (StepTime < Span) return EStep::Again;
			++Compared;
			return EStep::Done;
		}
		if (S.Verb == TEXT("glides"))  // glides <id> under <cm a second> for <s>: no leap from one frame to the next
		{
			FString Who, Most;
			const float Span = Tail(Rest, TEXT("for"), 5.f);
			if (!Rest.Split(TEXT(" under "), &Who, &Most)) return Bad(TEXT("glides <id> under <speed> for <s>"), Rest);
			const UAshReferenceComponent* R = Ref(Who);
			if (!R) return Bad(TEXT("someone called ") + Who, TEXT("nobody here"));
			const FVector Now = R->GetOwner()->GetActorLocation();
			const float Dt = FMath::Max(0.001f, World()->GetDeltaSeconds());
			if (bFirst) { GlideWay = 0.f; }
			else
			{
				const float Step = float(FVector::Dist(Now, GlideAt));
				GlideWay += Step;
				if (Step / Dt > FCString::Atof(*Most)) return Bad(Who + TEXT(" to move smoothly, under ") + Most + TEXT(" cm a second"), FString::Printf(TEXT("%.0f cm in %.3f s, after %.1f s, by %s to %s"), Step, Dt, StepTime, *(Now - GlideAt).ToCompactString(), *Now.ToCompactString()));
			}
			GlideAt = Now;
			if (StepTime < Span) return EStep::Again;
			return GlideWay > 100.f ? EStep::Done : Bad(Who + TEXT(" to move at all"), FString::Printf(TEXT("%.0f cm in all"), GlideWay));
		}
		if (S.Verb == TEXT("until"))  // until <condition> do <command> every <s> within <s>
		{
			const float Limit = Tail(Rest, TEXT("within"), 60.f), Gap = Tail(Rest, TEXT("every"), 1.f);
			FString Cond, Cmd;
			if (!Rest.Split(TEXT(" do "), &Cond, &Cmd) || !ParseCondition(Cond).bValid) return Bad(TEXT("until <condition> do <command>"), Rest);
			if (Holds(ParseCondition(Cond), Got, Want, bUnknown)) { ++Compared; return EStep::Done; }
			if (StepTime > Limit) return Bad(FString::Printf(TEXT("%s within %g s   [%s]"), *Fill(Cond), Limit, *Want), Got);
			if (bFirst) NextDo = 0.f;
			if (StepTime < NextDo) return EStep::Again;
			NextDo = StepTime + Gap;
			if (Cmd.RemoveFromStart(TEXT("face ")))
			{
				// Turn to them and strike: "face <id> then <command>".
				FString Who, Then;
				if (!Cmd.Split(TEXT(" then "), &Who, &Then)) return Bad(TEXT("face <id> then <command>"), Cmd);
				if (const UAshReferenceComponent* R = Ref(Who)) LookAt(Middle(R));
				Cmd = Then;
			}
			return Command(Fill(Cmd)) ? EStep::Again : Bad(TEXT("a console command"), Cmd);
		}
		if (S.Verb == TEXT("do")) return Command(Fill(Rest)) ? EStep::Done : Bad(TEXT("a console command"), TEXT("the game does not know: ") + Rest);
		if (S.Verb == TEXT("run"))  // run [@id] <script line>
		{
			Rest = Fill(Rest);
			UAshScriptSubsystem* Sc = Sub<UAshScriptSubsystem>();
			ash::script::RefHandle Self{1};
			if (Rest.StartsWith(TEXT("@")))
			{
				FString Id, Line;
				Rest.RightChop(1).Split(TEXT(": "), &Id, &Line);
				UAshReferenceComponent* R = Ref(Id);
				if (!R) return Bad(TEXT("someone called ") + Id, TEXT("nobody here"));
				Self = {Sc->HandleFor(R)};
				Rest = Line;
			}
			return Sc->GetVm()->runFragment(S8(Rest), Self) == ash::script::RunStatus::Ok ? EStep::Done : Bad(TEXT("the script line runs: ") + Rest, TEXT("it failed"));
		}
		if (S.Verb == TEXT("let") || S.Verb == TEXT("calc"))
		{
			FString Name, Value;
			if (!Rest.Split(TEXT(" = "), &Name, &Value)) return Bad(TEXT("<name> = <value>"), Rest);
			if (S.Verb == TEXT("let")) { if (!Query(Fill(Value), Got)) return Bad(TEXT("an answer to: ") + Value, Why); }
			else { double V = 0.0; if (!Sum(Fill(Value), V)) return Bad(TEXT("a sum"), Fill(Value)); Got = Num(V); }
			Vars.Add(Name.TrimStartAndEnd(), Got);
			UE_LOG(LogAshCase, Display, TEXT("  %s = %s"), *Name, *Got);
			return EStep::Done;
		}
		if (S.Verb == TEXT("pick"))
		{
			const int32 I = Row(Fill(Rest));
			if (I < 0) return StepTime < 3.f ? EStep::Again : Bad(TEXT("a row ") + Rest, Rows());
			return Sub<UAshServicesSubsystem>()->Widget()->Pick(I) ? EStep::Done : Bad(TEXT("a row that can be clicked: ") + Rest, TEXT("it is greyed out"));
		}
		if (S.Verb == TEXT("answer"))  // the open box's nth button
		{
			UAshMessageSubsystem* M = Sub<UAshMessageSubsystem>();
			if (!M->IsMenuMode()) return StepTime < 5.f ? EStep::Again : Bad(TEXT("a box to answer"), TEXT("none is open"));
			M->Answer(FCString::Atoi(*Rest));
			return EStep::Done;
		}
		if (S.Verb == TEXT("ask") || S.Verb == TEXT("choose"))
		{
			UAshDialogueSubsystem* Dl = Sub<UAshDialogueSubsystem>();
			if (!Dl->IsOpen()) return Bad(TEXT("a conversation to ask in"), TEXT("none is open"));
			// The window only lists what the player has heard of.
			if (S.Verb == TEXT("ask") && !Dl->KnownTopics.Contains(Rest.ToLower())) return Bad(TEXT("the player has heard of ") + Rest, TEXT("not a topic they know"));
			if (S.Verb == TEXT("ask") && Dl->IsOver()) return Bad(TEXT("someone who still listens"), TEXT("they have said goodbye"));
			if (S.Verb == TEXT("ask") && Dl->MustChoose()) return Bad(TEXT("free to ask"), TEXT("a choice must be made first"));
			if (S.Verb == TEXT("choose") && !Dl->MustChoose()) return Bad(TEXT("a choice to make"), TEXT("none is offered"));
			if (S.Verb == TEXT("choose") && !Dl->Offered().Contains(FCString::Atoi(*Rest))) return Bad(TEXT("the answer ") + Rest + TEXT(" on offer"), TEXT("offered: ") + Dl->OfferedText());
			if (S.Verb == TEXT("ask")) Dl->Ask(Rest); else Dl->Choose(FCString::Atoi(*Rest));
			return EStep::Done;
		}
		if (S.Verb == TEXT("press") || S.Verb == TEXT("keep"))  // press <key>; keep <key> for <s>
		{
			const float Span = S.Verb == TEXT("keep") ? Tail(Rest, TEXT("for"), 0.5f) : 0.f;
			const FKey K(*Rest);
			if (!K.IsValid()) return Bad(TEXT("a key"), Rest);
			if (bFirst)
			{
				if (Sub<UAshScriptSubsystem>()->IsMenuMode()) return Bad(TEXT("no window in the way of the key ") + Rest, TEXT("a window or box is open"));
				Key(K, IE_Pressed);
				Held = K;
				return EStep::Again;
			}
			if (StepTime < Span) return EStep::Again;
			Key(K, IE_Released);
			Held = FKey();
			return EStep::Done;
		}
		if (S.Verb == TEXT("face"))
		{
			const float Above = Tail(Rest, TEXT("above"), 0.f);  // cm over their middle: for an arrow, which falls on its way
			const UAshReferenceComponent* R = Ref(Rest);
			if (!R) return Bad(TEXT("something to face: ") + Rest, TEXT("not here"));
			LookAt(Middle(R) + FVector(0, 0, Above));
			return StepTime < 0.2f ? EStep::Again : EStep::Done;  // the crosshair needs a moment
		}
		if (S.Verb == TEXT("place"))  // place <x> <y> <z>, in the data's units: feet there
		{
			TArray<FString> A;
			Rest.ParseIntoArrayWS(A);
			if (A.Num() != 3) return Bad(TEXT("place <x> <y> <z>"), Rest);
			Pawn()->SetActorLocation(FVector(FCString::Atod(*A[0]) * kUnit, -FCString::Atod(*A[1]) * kUnit, FCString::Atod(*A[2]) * kUnit + 92.0), false, nullptr, ETeleportType::TeleportPhysics);
			return EStep::Done;
		}
		if (S.Verb == TEXT("walk")) return Walk(S, bFirst);
		if (S.Verb == TEXT("stage"))  // stage <name>: says how far a long case is, with a picture where -AshShots=<folder> asks for them
		{
			if (bFirst)
			{
				const FString Case = Cases.IsValidIndex(At) ? Cases[At].Name : TEXT("live");
				Report(TEXT("STAGE"), Case + TEXT("|") + Rest);
				FString Folder;
				if (!FApp::CanEverRender() || !FParse::Value(FCommandLine::Get(), TEXT("AshShots="), Folder)) return EStep::Done;
				FScreenshotRequest::RequestScreenshot(Folder / (Case + TEXT("-") + Rest.Replace(TEXT(" "), TEXT("-")) + TEXT(".png")), true, false);
			}
			return StepTime < 0.5f ? EStep::Again : EStep::Done;
		}
		if (S.Verb == TEXT("go"))  // straight to another place, everything else kept
		{
			Rest = Fill(Rest);
			if (bFirst)
			{
				LeftWorld = World();
				ReadyFrames = 0;
				// By the door, as a player: with a floor looked for, and whoever follows coming along.
				FTransform Door;
				TArray<FString> To;
				if (Rest.StartsWith(TEXT("outdoors by ")) && Rest.Mid(12).ParseIntoArrayWS(To) == 3)  // out by a door that leads to there (original units)
				{
					ash::esm::DoorDestination D;
					D.pos = {FCString::Atof(*To[0]), FCString::Atof(*To[1]), FCString::Atof(*To[2])};
					D.rot = {0.f, 0.f, 0.f};
					Sub<UAshTravelSubsystem>()->Journey(Pc(), FAshCellBuilder::ExteriorMap(), FAshCellBuilder::DoorArrival(D), TEXT("outdoors"));
					return EStep::Again;
				}
				if (Rest != TEXT("outdoors") && FAshCellBuilder::ArrivalInto(Rest, Door)) Sub<UAshTravelSubsystem>()->Journey(Pc(), FAshCellBuilder::InteriorMap(Rest), Door, Rest);
				else FAshCellBuilder::OpenMap(World(), Rest == TEXT("outdoors") ? FAshCellBuilder::ExteriorMap() : FAshCellBuilder::InteriorMap(Rest));
				return EStep::Again;
			}
			return Arrived() ? EStep::Done : StepTime < 60.f ? EStep::Again : Bad(TEXT("to be in ") + Rest, TEXT("still travelling"));
		}
		if (S.Verb == TEXT("travelled"))  // a journey, load or door taken in the last step has ended
		{
			if (bFirst) { ReadyFrames = 0; }
			if (Arrived()) return EStep::Done;
			return StepTime < 60.f ? EStep::Again : Bad(TEXT("to arrive somewhere"), LeftWorld == World() ? TEXT("the player never left") : TEXT("still travelling"));
		}
		if (S.Verb == TEXT("pause")) return StepTime < FCString::Atof(*Rest) ? EStep::Again : EStep::Done;
		return Bad(TEXT("a step"), S.Verb);
	}

	// walk to <id, #refnum or x y z> [near <cm>] [within <s>] [until box]: on foot with the player's own keys, round what is in the way by the paths
	// people take. Who gets nowhere steps aside a few times and is then put there, which is reported (TELEPORT) and fails nothing.
	// "until box": something said on the way ends the walk.
	EStep Walk(const FStep& S, bool bFirst)
	{
		FString Rest = Fill(S.Rest);
		const bool bBox = Rest.RemoveFromEnd(TEXT(" until box"));
		const float Limit = Tail(Rest, TEXT("within"), kWalk);
		const float Told = Tail(Rest, TEXT("near"), 0.f);
		if (!Rest.RemoveFromStart(TEXT("to "))) return Bad(TEXT("walk to <somebody, something or x y z>"), Rest);
		const auto Over = [this](EStep R) { LetGo(); return R; };

		APawn* Me = Pawn();
		const FVector Here = Me->GetActorLocation();
		TArray<FString> A;
		Rest.ParseIntoArrayWS(A);
		const bool bPoint = A.Num() == 3 && A[0].IsNumeric() && A[1].IsNumeric() && A[2].IsNumeric();
		const UAshReferenceComponent* R = bPoint ? nullptr : Ref(Rest);
		if (!bPoint && !R) return Over(Bad(TEXT("something to walk to: ") + Rest, TEXT("not here")));
		const FVector Goal = bPoint ? FVector(FCString::Atod(*A[0]) * kUnit, -FCString::Atod(*A[1]) * kUnit, FCString::Atod(*A[2]) * kUnit + 92.0) : Middle(R);
		const float Near = Told > 0.f ? Told : bPoint ? 60.f : 150.f;

		const UAshCharacterSubsystem* Ch = Sub<UAshCharacterSubsystem>();
		if (bFirst)
		{
			if (!Ch->Controls.bControls) return Bad(TEXT("a player who may walk"), TEXT("the controls are taken away"));
			Route.Reset();
			WalkedFrom = WalkedLast = Here;
			LookedAt = AsideUntil = Walked = 0.f;
			PutAt = -1.f;
			Tries = 0;
		}
		if (Sub<UAshScriptSubsystem>()->IsMenuMode())
		{
			if (bBox && Sub<UAshMessageSubsystem>()->IsMenuMode()) return Over(EStep::Done);
			return Over(Bad(TEXT("a free way to ") + Rest, TEXT("a window or box is open")));
		}
		if (PutAt >= 0.f) return StepTime < PutAt + 0.5f ? EStep::Again : EStep::Done;  // the feet find the floor

		Walked += float(FVector::Dist2D(Here, WalkedLast));
		WalkedLast = Here;
		if (FVector::Dist2D(Here, Goal) < Near && FMath::Abs(Here.Z - Goal.Z) < 150.0)
		{
			UE_LOG(LogAshCase, Display, TEXT("Walked %.0f cm to %s in %.1f s"), Walked, *Rest, StepTime);
			return Over(EStep::Done);
		}

		if (StepTime - LookedAt >= kLook)
		{
			if (FVector::Dist2D(Here, WalkedFrom) < 40.0)
			{
				++Tries;
				if (Aside.IsValid()) Key(Aside, IE_Released);
				Aside = Tries % 2 ? EKeys::D : EKeys::A;
				Key(Aside, IE_Pressed);
				AsideUntil = StepTime + 0.3f + 0.15f * float(Tries);
			}
			WalkedFrom = Here;
			LookedAt = StepTime;
		}
		if (Aside.IsValid() && StepTime > AsideUntil) { Key(Aside, IE_Released); Aside = FKey(); }
		if (Tries >= kTries || StepTime > Limit)
		{
			LetGo();
			const FString Case = Cases.IsValidIndex(At) ? Cases[At].Name : TEXT("live"), File = Cases.IsValidIndex(At) ? Cases[At].File : FString();
			Report(TEXT("TELEPORT"), FString::Printf(TEXT("%s|%s:%d to %s: %s after %.0f s at %.0f %.0f %.0f, %.0f cm short"), *Case, *File, S.Line, *Rest, Tries >= kTries ? TEXT("stuck") : TEXT("not there"),
				StepTime, Here.X / kUnit, -Here.Y / kUnit, (Here.Z - 92.0) / kUnit, FVector::Dist2D(Here, Goal)));
			Me->SetActorLocation(bPoint ? Goal : Beside(R, Goal, Near * 0.8f), false, nullptr, ETeleportType::TeleportPhysics);
			LookAt(Goal);
			PutAt = StepTime;
			return EStep::Again;
		}

		const FVector To = Route.Next(Me, Goal, R ? R->GetOwner() : nullptr, FApp::GetDeltaTime());
		Pc()->SetControlRotation(FRotator(0.0, (To - Here).Rotation().Yaw, 0.0));
		if (!Held.IsValid()) { Held = EKeys::W; Key(Held, IE_Pressed); }
		return EStep::Again;
	}
	// Room to stand by a thing, with a floor and nothing between: before somebody's face first, then round about.
	static FVector Beside(const UAshReferenceComponent* R, const FVector& Goal, float Far)
	{
		const APawn* Me = Pawn();
		const ACharacter* Body = Cast<ACharacter>(Me);
		FCollisionQueryParams Q(SCENE_QUERY_STAT(AshCaseBeside), false, Me);
		Q.AddIgnoredActor(R->GetOwner());
		const float Half = Body ? Body->GetSimpleCollisionHalfHeight() : 92.f, Wide = Body ? Body->GetSimpleCollisionRadius() : 35.f;
		for (int32 I = 0; I < 12; ++I)
		{
			const FVector At = Goal + FRotator(0.0, R->GetOwner()->GetActorRotation().Yaw - 90.0 + 30.0 * (I % 2 ? (I + 1) / 2 : -I / 2), 0.0).Vector() * Far;
			FHitResult Hit;
			if (!World()->LineTraceSingleByChannel(Hit, At + FVector(0, 0, 60), At - FVector(0, 0, 300), ECC_Visibility, Q)) continue;
			const FVector Stand = Hit.ImpactPoint + FVector(0, 0, Half + 3.f);
			if (World()->LineTraceTestByChannel(Stand + FVector(0, 0, 40), Goal, ECC_Visibility, Q)) continue;
			if (!World()->OverlapBlockingTestByChannel(Stand, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Wide, Half), Q)) return Stand;
		}
		return Goal + FRotator(0.0, R->GetOwner()->GetActorRotation().Yaw - 90.0, 0.0).Vector() * Far + FVector(0, 0, 40);
	}

	static FString Rows()
	{
		UAshServicesSubsystem* Sv = Sub<UAshServicesSubsystem>();
		if (!Sv || !Sv->Widget()) return TEXT("no list is open");
		TArray<FString> L;
		for (const FAshRow& R : Sv->Widget()->GetRows()) L.Add(R.Label);
		return FString::Printf(TEXT("%d rows: "), L.Num()) + FString::Join(L, TEXT("; ")).Left(300);
	}
	static void LookAt(const FVector& To)
	{
		FVector Eye;
		FRotator Rot;
		Pc()->GetPlayerViewPoint(Eye, Rot);
		Pc()->SetControlRotation((To - Eye).Rotation());
	}
	// In a new world, everything built, the last case's black screen gone, and a few frames on.
	bool Arrived()
	{
		if (!Ready() || LeftWorld == World() || AshFade::Darkness() > 0.f) { ReadyFrames = 0; return false; }
		return ++ReadyFrames > 5;
	}

	void Next()
	{
		LetGo();
		if (UAshDialogueSubsystem* D = Sub<UAshDialogueSubsystem>(); D && D->IsJournalOpen()) D->ToggleJournal();  // a new game leaves it open
		AshOptions::ResetTest();  // after the last case too: other test runs share them
		if (UAshLivelySubsystem* L = Sub<UAshLivelySubsystem>()) L->ReadFrom(FString());
		if (++At >= Cases.Num())
		{
			Report(TEXT("DONE"), FString::FromInt(Cases.Num()));
			GLog->RemoveOutputDevice(&Listener);  // this module goes before the log does
			FPlatformMisc::RequestExit(false);
			return;
		}
		const FCase& C = Cases[At];
		AshRules::AllNew();
		Report(TEXT("START"), C.Name);
		StepAt = Compared = 0;
		StepTime = CaseTime = 0.f;
		WallStart = FPlatformTime::Seconds();
		Vars.Reset();
		Listener.Reset();
		bBegun = false;
		bOpening = true;
		ReadyFrames = 0;
		LeftWorld = World();
		// The same dice every time, as far as the frames fall the same.
		FMath::RandInit(1234);
		FMath::SRandInit(1234);
		const FString Map = C.Cell == TEXT("outdoors") ? FAshCellBuilder::ExteriorMap() : C.Cell == TEXT("new game") ? FString() : FAshCellBuilder::InteriorMap(C.Cell);
		Sub<UAshSaveSubsystem>()->NewGame(Map);
	}

	// What a new game must be before a case may trust it.
	FString NotClean()
	{
		const UAshScriptSubsystem* Sc = Sub<UAshScriptSubsystem>();
		const UAshDialogueSubsystem* Dl = Sub<UAshDialogueSubsystem>();
		UAshCombatSubsystem* Cb = Sub<UAshCombatSubsystem>();
		const UAshInventorySubsystem* Inv = Sub<UAshInventorySubsystem>();
		const UAshReferenceState* R = Sub<UAshReferenceState>();
		if (!FMath::IsNearlyEqual(AshOptions::Difficulty(), 1.f)) return TEXT("the test options have another difficulty");
		int32 Extra = 0;  // beyond the clothes the data gives
		for (const auto& S : Inv->PlayerStacks())
		{
			const ash::esm::BaseObject* Me = Db() ? Db()->findBase("player") : nullptr;
			bool bOwn = false;
			if (Me && Me->actor) for (const auto& [N, Id] : Me->actor->inventory) bOwn = bOwn || ash::esm::toLowerAscii(Id) == ash::esm::toLowerAscii(S.id);
			Extra += !bOwn;
		}
		if (Extra) return FString::Printf(TEXT("the player already carries %d kinds of thing"), Extra);
		if (Sc->Journal.Num() || Dl->JournalEntries.Num()) return TEXT("the journal is not empty");
		if (Cb->Bounty) return FString::Printf(TEXT("a bounty of %d"), Cb->Bounty);
		if (Cb->PlayerStats().health < Cb->PlayerStats().maxHealth) return TEXT("the player is hurt");
		if (R->Dead.Num() || R->Locks.Num()) return TEXT("someone is dead or a lock changed already");
		return FString();
	}

	void Finish(bool bOk)
	{
		const FCase& C = Cases[At];
		if (bOk && Compared == 0) { bOk = false; Expected = TEXT("a case that checks something"); Actual = TEXT("no comparison was made"); }
		if (bOk)
			for (const FString& E : Listener.GetErrors())
				if (!C.AllowErrors.ContainsByPredicate([&](const FString& A) { return E.Contains(A); }))
				{
					bOk = false;
					Expected = TEXT("no errors in the log");
					Actual = E.Left(300);
					break;
				}
		const FString Times = FString::Printf(TEXT("%.1f|%.1f"), CaseTime, FPlatformTime::Seconds() - WallStart);
		if (bOk) Report(TEXT("PASS"), C.Name + TEXT("|") + Times);
		else
		{
			const FString Step = C.Steps.IsValidIndex(StepAt) ? FString::Printf(TEXT("%s:%d"), *C.File, C.Steps[StepAt].Line) : C.File;
			Report(TEXT("FAIL"), FString::Printf(TEXT("%s|%s|%s|%s|%s"), *C.Name, *Times, *Step, *Expected.Replace(TEXT("|"), TEXT("/")), *Actual.Replace(TEXT("|"), TEXT("/"))));
			FString Where;
			if (const APawn* P = Pawn())
			{
				FString Cell, Menu, Health;
				Query(TEXT("cell"), Cell); Query(TEXT("menu"), Menu); Query(TEXT("health"), Health);
				Where = FString::Printf(TEXT("in '%s' at %s, health %s, menu %s"), *Cell, *P->GetActorLocation().ToCompactString(), *Health, *Menu);
			}
			Report(TEXT("STATE"), C.Name + TEXT("|") + Where);
			for (const FString& L : Listener.GetRecent()) Report(TEXT("RECENT"), C.Name + TEXT("|") + L.Replace(TEXT("|"), TEXT("/")));
		}
		Next();
	}

	bool Tick(float Dt)
	{
		if (At >= Cases.Num() || !GEngine) return At < Cases.Num();
		if (At < 0) { if (Ready() && ++ReadyFrames > 5) Next(); return true; }
		StepTime += Dt;
		CaseTime += Dt;
		// Voices play no faster than they were spoken: a case that waits on them must not let the rest of the game run ahead.
		if (Cases[At].bRealPace)
			if (const double Ahead = CaseTime - (FPlatformTime::Seconds() - WallStart); Ahead > 0.0) FPlatformProcess::Sleep(float(FMath::Min(Ahead, 0.1)));
		if (FPlatformTime::Seconds() - WallStart > Cases[At].Limit)
		{
			Bad(FString::Printf(TEXT("the case to end within %g real seconds"), Cases[At].Limit), TEXT("still at this step"));
			Finish(false);
			return true;
		}
		if (bOpening)
		{
			if (!Arrived())
			{
				if (StepTime > 60.f) { Bad(TEXT("the case's cell to open"), Cases[At].Cell); Finish(false); }
				return true;
			}
			bOpening = false;
			StepTime = 0.f;
			if (const FString Not = NotClean(); !Not.IsEmpty()) { Bad(TEXT("a clean new game"), Not); Finish(false); return true; }
		}
		// Several quick steps may pass in a frame only when they look, not when they act.
		if (!Pawn()) { return true; }
		const FCase& C = Cases[At];
		while (C.Steps.IsValidIndex(StepAt))
		{
			const FStep& S = C.Steps[StepAt];
			const bool bFirst = !bBegun;
			bBegun = true;
			// A step that acts may take the player away: remember where from, for "travelled".
			if (bFirst && S.Verb != TEXT("travelled") && S.Verb != TEXT("expect") && S.Verb != TEXT("let")) LeftWorld = World();
			const EStep R = Do(S, bFirst);
			if (R == EStep::Again) return true;
			if (R == EStep::Failed) { Finish(false); return true; }
			++StepAt;
			bBegun = false;
			StepTime = 0.f;
			if (S.Verb != TEXT("expect") && S.Verb != TEXT("let") && S.Verb != TEXT("calc")) return true;
		}
		Finish(true);
		return true;
	}
};

FRunner& Runner() { static FRunner* R = new FRunner; return *R; }

void Listen(bool bOn) { Runner().LiveListen(bOn); }
bool Ask(const FString& Query, FString& Answer) { return Runner().LiveAsk(Query, Answer); }
ELive Step(const FString& Line, bool bFirst, float Dt, FString& Said) { return Runner().LiveStep(Line, bFirst, Dt, Said); }
void LetGo() { Runner().LiveLetGo(); }
TArray<FString> Recent() { return Runner().LiveRecent(); }

FDelayedAutoRegisterHelper GAshCasesStart(EDelayedRegisterRunPhase::EndOfEngineInit, []() { Runner().Start(); });
}  // namespace AshCases

#include "AshLively.h"
#include "ash/character/Character.h"

#include "AshActors.h"
#include "AshCells.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshData.h"
#include "AshDoors.h"
#include "AshInventory.h"
#include "AshOptions.h"
#include "AshQuests.h"
#include "AshReference.h"
#include "AshSave.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshUnits.h"
#include "AshWorld.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/lively/Lively.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshLively, Log, All);

namespace
{
constexpr float kLivelyUnit = AshConvert::DefaultUnitScale;
constexpr int32 kLivelyFirstNumber = 0x6000000;  // reference numbers: above the data's, below those scripts make
constexpr float kLivelyFar = 15000.f;            // cm: beyond this nobody sees anyone appear
constexpr double kLivelyFresh = 5.0;             // seconds after a cell is ready in which its beings may simply be there
TAutoConsoleVariable<int32> CVarLivelyMost(TEXT("ash.LivelyMost"), 24, TEXT("The most beings of plugins awake at once"));

FString LivelyF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string LivelyS(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString LivelyHome(const FString& Plugin, FIntPoint Cell) { return FString::Printf(TEXT("%s%s:%d,%d"), AshLively::Mark, *Plugin, Cell.X, Cell.Y); }
FVector LivelyPlace(const std::array<float, 3>& P) { return FVector(P[0], -P[1], P[2]) * kLivelyUnit; }

APawn* LivelyPlayer(const UWorld* W)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}
bool LivelyIn(const ash::lively::Enemies& E, const std::string& Region)
{
	return std::find(E.regions.begin(), E.regions.end(), ash::esm::toLowerAscii(Region)) != E.regions.end();
}
}  // namespace

bool AshLively::IsStale(const UGameInstance* GI, const FString& Key)
{
	if (!IsKey(Key)) return false;
	UAshLivelySubsystem* L = GI ? GI->GetSubsystem<UAshLivelySubsystem>() : nullptr;
	FString Plugin;
	return !L || !AshOptions::MoreEnemies() || !Key.RightChop(FCString::Strlen(Mark)).Split(TEXT(":"), &Plugin, nullptr) || !L->Has(Plugin);
}

UAshLivelySubsystem* UAshLivelySubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W && W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UAshLivelySubsystem>() : nullptr;
}

// ---- The plugins ----

bool UAshLivelySubsystem::Load()
{
	if (bLoaded) return true;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc || !Sc->World()) return false;
	bLoaded = true;
	Plugins.Reset();
	TArray<FString> Folders;
	if (!Only.IsEmpty()) Folders.Add(Only);
	else
	{
		FString More;
		if (FParse::Value(FCommandLine::Get(), TEXT("AshPlugins="), More)) Folders.Add(More);  // for making plugins: theirs come first
		Folders.Add(UAshDataSubsystem::DataDir() / TEXT("Ashlands/Plugins"));
		Folders.Add(FPaths::ProjectContentDir() / TEXT("Ashlands/Plugins"));  // the one that comes with the game
	}
	for (const FString& Folder : Folders)
	{
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *(Folder / TEXT("*")), false, true);
		Names.Sort();
		for (const FString& Name : Names)
		{
			TArray<uint8> Bytes;
			if (!FFileHelper::LoadFileToArray(Bytes, *(Folder / Name / TEXT("plugin.json")), FILEREAD_Silent)) continue;
			auto P = std::make_shared<ash::lively::Plugin>();
			std::string Err;
			if (!ash::lively::readPlugin({reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())}, *P, Err))
			{
				UE_LOG(LogAshLively, Warning, TEXT("Plugin %s is left out: %s"), *Name, *LivelyF(Err));
				continue;
			}
			if (Has(LivelyF(P->id))) { UE_LOG(LogAshLively, Warning, TEXT("A second plugin called %s is left out (%s)"), *LivelyF(P->id), *(Folder / Name)); continue; }
			ash::lively::dropUnknown(*Sc->World(), *P);
			for (const std::string& Note : P->notes) UE_LOG(LogAshLively, Warning, TEXT("Plugin %s: %s"), *LivelyF(P->id), *LivelyF(Note));
			UE_LOG(LogAshLively, Display, TEXT("Plugin %s %s: %d kinds of enemies (%s)"), *LivelyF(P->id), *LivelyF(P->version), int32(P->enemies.size()), *(Folder / Name));
			Plugins.Add(P);
		}
	}
	return true;
}

bool UAshLivelySubsystem::IsInstalled()
{
	Load();
	return Plugins.ContainsByPredicate([](const auto& P) { return !P->enemies.empty(); });
}

bool UAshLivelySubsystem::Has(const FString& PluginId)
{
	Load();
	return Plugins.ContainsByPredicate([&](const auto& P) { return LivelyF(P->id) == PluginId; });
}

void UAshLivelySubsystem::ReadFrom(const FString& Folder)
{
	const FString Path = Folder.IsEmpty() ? FString() : FPaths::IsRelative(Folder) ? FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("..") / Folder) : Folder;
	if (Path == Only) return;
	SendAway();
	Only = Path;
	bLoaded = false;
	Reset();
	Load();
	UAshReferenceState& S = *GetGameInstance()->GetSubsystem<UAshReferenceState>();
	for (auto It = S.Rolls.CreateIterator(); It; ++It) if (AshLively::IsKey(It.Key())) It.RemoveCurrent();  // what other plugins came up with
}

void UAshLivelySubsystem::Reset()
{
	Cells.Reset();
	ReadySince.Reset();
	Shown.Reset();
	Coming.Reset();
	ToRoll.Reset();
	LookIn = 0.f;
}

// ---- What is remembered ----

int32 UAshLivelySubsystem::NumberOf(const ash::lively::Group& G, int32 I) { return kLivelyFirstNumber + G.number * ash::lively::kMostInGroup + I; }
FString UAshLivelySubsystem::KeyOf(const FString& Home, const ash::lively::Group& G, int32 I)
{
	return FString::Printf(TEXT("%s#%d#%s"), *Home, NumberOf(G, I), *FName(*LivelyF(G.beings[size_t(I)].creature)).ToString());  // as UAshReferenceComponent::Key
}

ash::lively::Rolled& UAshLivelySubsystem::RolledFor(const FString& Home)
{
	std::shared_ptr<ash::lively::Rolled>& R = Cells.FindOrAdd(Home);
	if (R) return *R;
	R = std::make_shared<ash::lively::Rolled>();
	if (const FString* Text = GetGameInstance()->GetSubsystem<UAshReferenceState>()->Rolls.Find(Home))
		if (!ash::lively::fromText(LivelyS(*Text), *R)) UE_LOG(LogAshLively, Warning, TEXT("What was kept for %s cannot be read: rolled anew"), *Home);
	return *R;
}

void UAshLivelySubsystem::Keep(const FString& Home)
{
	GetGameInstance()->GetSubsystem<UAshReferenceState>()->Rolls.Add(Home, LivelyF(ash::lively::toText(RolledFor(Home))));
}

float UAshLivelySubsystem::Now() const
{
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	return Clock ? Clock->GetDay() * 24.f + Clock->GetHour() : 0.f;  // as the times of death are kept
}

void UAshLivelySubsystem::Forget(const FString& Key)
{
	UAshReferenceState& S = *GetGameInstance()->GetSubsystem<UAshReferenceState>();
	S.Dead.Remove(Key);
	S.Health.Remove(Key);
	S.DiedAt.Remove(Key);
	S.Posed.Remove(Key);
	S.Slack.Remove(Key);
	S.StatChanges.Remove(Key);
	S.Disabled.Remove(Key);
	if (UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) Inv->ForgetHolder(Key);
}

// ---- The world ----

void UAshLivelySubsystem::SendAway()
{
	for (const auto& [Key, A] : Shown) if (A.IsValid()) A->Destroy();
	Shown.Reset();
	Coming.Reset();
}

bool UAshLivelySubsystem::Seen(UWorld* W, const FVector& Eye, const FVector& At) const
{
	if (FVector::Dist(Eye, At) > kLivelyFar) return false;
	FHitResult Hit;
	return !W->LineTraceSingleByChannel(Hit, Eye, At + FVector(0, 0, 80), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AshLivelySeen), false, LivelyPlayer(W)));
}

// Open ground as the records say, and as the world has it: nothing over or through the spot, and not before the player's eyes.
bool UAshLivelySubsystem::Stands(UWorld* W, const FVector& Eye, float Clear, std::array<float, 3>& At) const
{
	const FVector Land = LivelyPlace(At);
	if (FVector::Dist2D(Land, Eye) < Clear) return false;
	const FCollisionQueryParams Q(SCENE_QUERY_STAT(AshLivelyGround), false, LivelyPlayer(W));
	FHitResult Hit;
	if (!W->LineTraceSingleByChannel(Hit, Land + FVector(0, 0, 1500), Land - FVector(0, 0, 100), ECC_Visibility, Q)) return false;
	if (FMath::Abs(Hit.ImpactPoint.Z - Land.Z) > 50.0 || Hit.ImpactNormal.Z < 0.8) return false;
	if (W->OverlapBlockingTestByChannel(Hit.ImpactPoint + FVector(0, 0, 130), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(90.f), Q)) return false;
	if (Seen(W, Eye, Hit.ImpactPoint)) return false;
	At[2] = float(Hit.ImpactPoint.Z / kLivelyUnit);
	return true;
}

// Who should be here now, who is missing, and which cells have yet to be rolled.
void UAshLivelySubsystem::Look(UWorld* W, AAshWorldStreamer& Streamer, const FVector& Eye, int32 Amount)
{
	const ash::esm::WorldDatabase& Db = *GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()->World();
	const UAshReferenceState& State = *GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>();
	const float Hour = Clock ? Clock->GetHour() : 12.f, Time = Now();
	int32 Weather = -1;
	for (TActorIterator<AAshSky> It(W); It; ++It) { Weather = It->GetWeather(); break; }

	const TArray<FIntPoint> Ready = Streamer.ReadyCells();
	for (auto It = ReadySince.CreateIterator(); It; ++It) if (!Ready.Contains(It.Key())) It.RemoveCurrent();
	for (const FIntPoint& C : Ready) ReadySince.FindOrAdd(C, W->GetTimeSeconds());
	for (auto It = Shown.CreateIterator(); It; ++It) if (!It.Value().IsValid()) It.RemoveCurrent();

	ToRoll.Reset();
	TArray<FWanted> Wanted;
	for (const FIntPoint& C : Ready)
	{
		const ash::esm::MergedCell* Cell = Db.findExterior(C.X, C.Y);
		if (!Cell || !Cell->header.name.empty()) continue;
		for (int32 P = 0; P < Plugins.Num(); ++P)
		{
			const std::vector<ash::lively::Enemies>& All = Plugins[P]->enemies;
			if (std::none_of(All.begin(), All.end(), [&](const auto& E) { return LivelyIn(E, Cell->header.region); })) continue;
			const FString Home = LivelyHome(LivelyF(Plugins[P]->id), C);
			const ash::lively::Rolled& R = RolledFor(Home);
			if (R.shares < Amount) ToRoll.Add({C, P, -1});
			for (size_t G = 0; G < R.groups.size(); ++G)
			{
				const ash::lively::Group& Group = R.groups[G];
				const auto E = std::find_if(All.begin(), All.end(), [&](const auto& X) { return X.id == Group.entry; });
				if (Group.share >= Amount || E == All.end()) continue;
				const bool bTime = ash::lively::isTime(*E, Hour, Weather);
				float Died = -1.f;
				bool bWatched = false;
				const int32 First = Wanted.Num();
				for (int32 I = 0; I < int32(Group.beings.size()); ++I)
				{
					const ash::lively::Being& B = Group.beings[size_t(I)];
					FWanted One;
					One.Key = KeyOf(Home, Group, I);
					One.Home = Home;
					One.Cell = C;
					One.Creature = LivelyF(B.creature);
					One.At = LivelyPlace(B.at);
					One.Yaw = B.yaw;
					One.RefNum = NumberOf(Group, I);
					One.bDead = State.Dead.Contains(One.Key);
					if (const float* At = State.DiedAt.Find(One.Key)) Died = FMath::Max(Died, *At);
					const TWeakObjectPtr<AActor>* A = Shown.Find(One.Key);
					bWatched |= A && A->IsValid() && Seen(W, Eye, (*A)->GetActorLocation());
					One.Distance = float(FVector::Dist2D(Eye, A && A->IsValid() ? (*A)->GetActorLocation() : One.At));
					if (One.bDead || bTime) Wanted.Add(MoveTemp(One));
				}
				// Once the last of them has been dead long enough, another group takes their place.
				if (Died < 0.f || Time - Died < E->returnsAfterDays * 24.f) continue;
				if (!bWatched) ToRoll.Add({C, P, int32(G)});
				// Until there is room for them, the old bodies are gone all the same, unless they still lie here.
				for (int32 I = Wanted.Num() - 1; I >= First; --I) if (Wanted[I].bDead && !Shown.Contains(Wanted[I].Key)) Wanted.RemoveAt(I);
			}
		}
	}
	// Bodies stay; of the living, the nearest.
	Wanted.Sort([](const FWanted& A, const FWanted& B) { return A.bDead != B.bDead ? A.bDead : A.Distance < B.Distance; });
	int32 Living = 0;
	Wanted.RemoveAll([&](const FWanted& A) { return !A.bDead && ++Living > CVarLivelyMost.GetValueOnGameThread(); });

	TSet<FString> Keys;
	for (const FWanted& A : Wanted) Keys.Add(A.Key);
	for (auto It = Shown.CreateIterator(); It; ++It)
	{
		if (Keys.Contains(It.Key())) continue;
		AActor* A = It.Value().Get();
		const UAshCombatComponent* C = A->FindComponentByClass<UAshCombatComponent>();
		if ((C && C->IsFighting()) || Seen(W, Eye, A->GetActorLocation())) continue;
		A->Destroy();
		It.RemoveCurrent();
	}
	Coming.Reset();
	for (int32 I = Wanted.Num() - 1; I >= 0; --I)
	{
		const FWanted& A = Wanted[I];
		if (Shown.Contains(A.Key)) continue;
		const bool bFresh = W->GetTimeSeconds() - ReadySince.FindRef(A.Cell) < kLivelyFresh;
		if (bFresh || !Seen(W, Eye, A.At)) Coming.Add(A);
	}
}

// One cell's groups, or one group anew. At most one a frame.
bool UAshLivelySubsystem::RollOne(UWorld* W, const FVector& Eye, int32 Amount)
{
	if (ToRoll.IsEmpty()) return false;
	const FToRoll Job = ToRoll.Pop(EAllowShrinking::No);
	const ash::esm::WorldDatabase& Db = *GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()->World();
	if (!bQuests)
	{
		if (UAshQuestSubsystem* Q = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>()) Quests = Q->OutdoorPlaces();
		bQuests = true;
		UE_LOG(LogAshLively, Display, TEXT("%d quest places outdoors are kept free"), int32(Quests.size()));
	}
	const double From = FPlatformTime::Seconds();
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	const int32 Level = Ch ? const_cast<UAshCharacterSubsystem*>(Ch)->Pc().level : 1;
	ash::items::Rng Rng((uint64(uint32(FMath::Rand())) << 32) ^ uint64(uint32(FMath::Rand())));
	const FString Home = LivelyHome(LivelyF(Plugins[Job.Plugin]->id), Job.Cell);
	ash::lively::Rolled& R = RolledFor(Home);
	const ash::esm::MergedCell* Cell = Db.findExterior(Job.Cell.X, Job.Cell.Y);
	const auto Look = [&](const ash::lively::Enemies& E) { return [this, W, Eye, Clear = E.clear.player * 100.f](ash::nav::Point& At) { return Stands(W, Eye, Clear, At); }; };
	const std::vector<ash::lively::Enemies>& All = Plugins[Job.Plugin]->enemies;
	if (Job.Group >= 0)
	{
		if (Job.Group >= int32(R.groups.size())) return true;
		const ash::lively::Group Old = R.groups[size_t(Job.Group)];
		const auto E = std::find_if(All.begin(), All.end(), [&](const auto& X) { return X.id == Old.entry; });
		if (E == All.end()) return true;
		R.groups.erase(R.groups.begin() + Job.Group);
		const ash::lively::Ground Ground(Db, Job.Cell.X, Job.Cell.Y, *E, Quests);
		std::optional<ash::lively::Group> New = ash::lively::rollGroup(Db, *E, Ground, Old.share, Level, Rng, Look(*E), R);
		if (!New) { R.groups.push_back(Old); return true; }  // no room out of sight: another time
		for (int32 I = 0; I < int32(Old.beings.size()); ++I)
		{
			const FString Key = KeyOf(Home, Old, I);
			if (TWeakObjectPtr<AActor> A; Shown.RemoveAndCopyValue(Key, A) && A.IsValid()) A->Destroy();
			Forget(Key);
		}
		R.groups.push_back(MoveTemp(*New));
		UE_LOG(LogAshLively, Display, TEXT("%s: another group has come (%d)"), *Home, int32(R.groups.back().beings.size()));
	}
	else
	{
		const size_t Before = R.groups.size();
		for (; R.shares < Amount; ++R.shares)
			for (const ash::lively::Enemies& E : All)
				if (LivelyIn(E, Cell->header.region))
					ash::lively::rollShare(Db, E, ash::lively::Ground(Db, Job.Cell.X, Job.Cell.Y, E, Quests), R.shares, Level, Rng, Look(E), R);
		int32 Beings = 0;
		for (size_t G = Before; G < R.groups.size(); ++G) Beings += int32(R.groups[G].beings.size());
		UE_LOG(LogAshLively, Display, TEXT("%s: %d groups, %d beings, %.1f ms"), *Home, int32(R.groups.size() - Before), Beings, (FPlatformTime::Seconds() - From) * 1000.0);
	}
	Keep(Home);
	LookIn = 0.f;
	return true;
}

void UAshLivelySubsystem::Bring(UWorld* W, AAshWorldStreamer& Streamer, const FWanted& Who)
{
	const ash::esm::WorldDatabase& Db = *GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()->World();
	const ash::esm::BaseObject* Base = Db.findBase(LivelyS(Who.Creature));
	const ash::esm::MergedCell* Cell = Db.findExterior(Who.Cell.X, Who.Cell.Y);
	// Asked again here: an old save may name what the game no longer has.
	if (!Base || !Cell || !ash::lively::mayBeAdded(*Base)) return;
	ash::esm::CellRef Ref;
	Ref.refNum = uint32(Who.RefNum);
	Ref.baseId = LivelyS(Who.Creature);
	Ref.persistent = true;
	Ref.pos = {float(Who.At.X / kLivelyUnit), float(-Who.At.Y / kLivelyUnit), float(Who.At.Z / kLivelyUnit)};
	if (Base->actor->flags & 0x20) Ref.pos[2] += 2.5f * ash::lively::kMetre;  // a flyer keeps its height
	Ref.rot = {0.f, 0.f, Who.Yaw};
	AActor* A = AshSpawnActor(W, Ref, *Base, Cell->header, Who.Home);
	if (!A) { UE_LOG(LogAshLively, Warning, TEXT("%s could not be built"), *Who.Creature); return; }
	Shown.Add(Who.Key, A);
	Streamer.Adopt(Who.Cell, {A});  // goes when its cell does
}

void UAshLivelySubsystem::Tick(float DeltaTime)
{
	const int32 Amount = AshOptions::MoreEnemies();
	UWorld* W = GetGameInstance()->GetWorld();
	if (Amount <= 0)
	{
		if (Shown.Num()) SendAway();
		return;
	}
	if (!W || !W->IsGameWorld() || !W->HasBegunPlay() || !FAshCellBuilder::IsExteriorUrl(W)) return;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshSaveSubsystem* Sv = GetGameInstance()->GetSubsystem<UAshSaveSubsystem>();
	const UAshTravelSubsystem* T = GetGameInstance()->GetSubsystem<UAshTravelSubsystem>();
	const APawn* Player = LivelyPlayer(W);
	FVector Arrival;
	if (!Player || !Sc || !Sc->World() || Sc->IsMenuMode() || !Sv || Sv->IsLoading() || (T && (T->IsTravelling() || T->GetPendingArrival(Arrival)))) return;
	// Not before the opening is over.
	const auto Opening = Sc->GlobalValues().find("chargenstate");
	if (Opening == Sc->GlobalValues().end() || Opening->second >= 0.0 || !IsInstalled()) return;
	TActorIterator<AAshWorldStreamer> Streamer(W);
	if (!Streamer) return;
	const FVector Eye = Player->GetPawnViewLocation();
	if ((LookIn -= DeltaTime) <= 0.f) { LookIn = 0.5f; Look(W, **Streamer, Eye, Amount); }
	if (RollOne(W, Eye, Amount)) return;
	if (Coming.Num()) Bring(W, **Streamer, Coming.Pop(EAllowShrinking::No));
}

// ---- Tests ----

TArray<UAshReferenceComponent*> UAshLivelySubsystem::Here() const
{
	TArray<UAshReferenceComponent*> Out;
	const APawn* P = LivelyPlayer(GetGameInstance()->GetWorld());
	for (const auto& [Key, A] : Shown)
		if (UAshReferenceComponent* R = A.IsValid() ? A->FindComponentByClass<UAshReferenceComponent>() : nullptr) Out.Add(R);
	if (P) Out.Sort([At = P->GetActorLocation()](const UAshReferenceComponent& A, const UAshReferenceComponent& B)
		{ return FVector::DistSquared(A.GetOwner()->GetActorLocation(), At) < FVector::DistSquared(B.GetOwner()->GetActorLocation(), At); });
	return Out;
}

int32 UAshLivelySubsystem::Kept() const
{
	const UAshReferenceState& S = *GetGameInstance()->GetSubsystem<UAshReferenceState>();
	TSet<FString> All;
	const auto Count = [&All](const auto& Map) { for (const auto& P : Map) if (AshLively::IsKey(P.Key)) All.Add(P.Key); };
	Count(S.Rolls); Count(S.Health); Count(S.DiedAt); Count(S.Posed); Count(S.StatChanges); Count(S.Disabled); Count(S.Moved); Count(S.Orders);
	for (const FString& K : S.Dead) if (AshLively::IsKey(K)) All.Add(K);
	return All.Num();
}

void UAshLivelySubsystem::LogState()
{
	UE_LOG(LogAshLively, Display, TEXT("More enemies: %d; %d plugins, %d here, %d to come, %d keys kept"), AshOptions::MoreEnemies(), Plugins.Num(), Shown.Num(), Coming.Num(), Kept());
	for (const UAshReferenceComponent* R : Here())
	{
		UAshCombatComponent* C = R->GetOwner()->FindComponentByClass<UAshCombatComponent>();
		UE_LOG(LogAshLively, Display, TEXT("  %s at %s%s"), *R->Key(), *R->GetOwner()->GetActorLocation().ToCompactString(), C && C->IsDead() ? TEXT(", dead") : C && C->IsFighting() ? TEXT(", fighting") : TEXT(""));
	}
}

// Ash.Lively: who has been added. Ash.Lively kill: the player strikes the nearest down. Ash.Lively near: stand 5 m from the nearest, looking at it.
// Ash.Lively from [folder]: plugins of this folder alone (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshLivelyCmd(TEXT("Ash.Lively"), TEXT("Ash.Lively [kill | near | from <folder>]: log the beings of plugins here, strike down the nearest, stand by it, or read plugins from this folder alone (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshLivelySubsystem* L = UAshLivelySubsystem::Get(W);
		if (!L) return;
		const FString What = A.Num() ? A[0] : FString();
		if (What == TEXT("from")) { L->ReadFrom(A.Num() > 1 ? A[1] : FString()); return; }
		if (What.IsEmpty()) { L->LogState(); return; }
		APawn* P = LivelyPlayer(W);
		for (const UAshReferenceComponent* R : L->Here())
		{
			UAshCombatComponent* C = R->GetOwner()->FindComponentByClass<UAshCombatComponent>();
			if (!P || !C || C->IsDead()) continue;
			if (What == TEXT("kill")) UAshCombatSubsystem::Get(W)->DeliverHit(P, R->GetOwner(), 9999.f, 0.f, false, nullptr);
			else if (What == TEXT("near"))
			{
				const FVector At = R->GetOwner()->GetActorLocation(), From = At + FVector(500, 0, 200);
				P->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
				if (AController* C2 = P->GetController()) C2->SetControlRotation((At - P->GetPawnViewLocation()).Rotation());
			}
			return;
		}
	}));

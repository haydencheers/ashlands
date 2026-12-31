#include "AshQuests.h"
#include <deque>

#include "AshCombat.h"
#include "AshData.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshJournalWindow.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "AshWorld.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/lively/Lively.h"
#include "ash/quest/TargetFile.h"
#include "ash/quest/Targets.h"
#include "ash/quest/Wording.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshQuests, Log, All);

namespace
{
FString QuestF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string QuestS(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

// "a", "a and b", "a, b and c"; more than four are not all named.
FString QuestList(const TArray<FString>& Names)
{
	if (Names.Num() > 4) return FString::Printf(TEXT("%s, %s, %s and others"), *Names[0], *Names[1], *Names[2]);
	FString Out;
	for (int32 I = 0; I < Names.Num(); ++I) Out += (I == 0 ? TEXT("") : I == Names.Num() - 1 ? TEXT(" and ") : TEXT(", ")) + Names[I];
	return Out;
}

// The first person the text calls by name (a name only one NPC has) whom the player has yet to speak to.
std::string NamedPerson(const ash::esm::WorldDatabase& Db, const ash::quest::Targets& Places, const FString& Text, const TSet<FString>& TalkedTo)
{
	static TMap<FString, TArray<std::string>> Found;  // text -> the people in it, in order of mention
	TArray<std::string>* Had = Found.Find(Text);
	if (!Had)
	{
		TMap<FString, TPair<int32, std::string>> Names;  // name -> how many have it, one of them
		for (const auto& [Key, B] : Db.baseObjects())
			if (B.type == ash::esm::BaseType::Npc && B.name.size() >= 4)
			{
				auto& N = Names.FindOrAdd(QuestF(B.name));
				++N.Key;
				N.Value = B.id;
			}
		TArray<TPair<int32, std::string>> Mentioned;
		for (const auto& [Name, N] : Names)
		{
			if (N.Key != 1) continue;
			const int32 At = Text.Find(Name, ESearchCase::CaseSensitive);
			if (At == INDEX_NONE) continue;
			const int32 End = At + Name.Len();
			if ((At > 0 && FChar::IsAlpha(Text[At - 1])) || (End < Text.Len() && FChar::IsAlpha(Text[End]))) continue;
			if (Places.locate(N.Value)) Mentioned.Emplace(At, N.Value);
		}
		Mentioned.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		Had = &Found.Add(Text);
		for (const auto& M : Mentioned) Had->Add(M.Value);
	}
	for (const std::string& Id : *Had)
	{
		bool bMet = false;
		for (const FString& Key : TalkedTo) bMet |= Key.EndsWith(TEXT("#") + QuestF(Id), ESearchCase::IgnoreCase);
		if (!bMet) return Id;
	}
	return {};
}
}  // namespace

FString FAshQuestMark::Labels() const
{
	TArray<FString> L;
	for (const FAshQuestSpot& S : Spots) L.Add(S.Label);
	return FString::Join(L, TEXT(", "));
}

UAshQuestSubsystem* UAshQuestSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshQuestSubsystem>() : nullptr;
}

// ---- The files ----------------------------------------------------------------------------------------------

bool UAshQuestSubsystem::Load()
{
	if (Files) return true;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc || !Sc->World() || !Sc->DialogueData()) return false;
	Places = std::make_shared<ash::quest::Targets>();
	Places->build(*Sc->World(), *Sc->DialogueData());
	Files = std::make_shared<ash::quest::TargetFiles>();
	ash::quest::TargetFiles::Report Report;
	int32 Read = 0;

	// Ours first, then the mods': whoever comes later is heard first.
	TArray<uint8> Bytes;
	if (FFileHelper::LoadFileToArray(Bytes, *(FPaths::ProjectContentDir() / TEXT("Ashlands/Data/quest-targets.json"))))
		Read += Files->add({reinterpret_cast<const char*>(Bytes.GetData()), size_t(Bytes.Num())}, "quest-targets.json", Report);
	else
		UE_LOG(LogAshQuests, Warning, TEXT("Quest targets: our own file cannot be read"));
	if (const UAshDataSubsystem* Data = GetGameInstance()->GetSubsystem<UAshDataSubsystem>())
	{
		const ash::vfs::FileSystem& Fs = Data->Files();
		for (size_t L = 0; L < Fs.layerCount(); ++L)
		{
			if (Fs.layer(L).kind() != ash::vfs::LayerKind::Original) continue;  // art packs have no say in quests
			std::vector<std::string> Names;
			Fs.layer(L).forEach([&](const std::string& Path, uint64_t)
			{
				if (Path.starts_with("ashlands/quests/") && Path.ends_with(".json")) Names.push_back(Path);
			});
			std::sort(Names.begin(), Names.end());
			for (const std::string& Name : Names)
			{
				ash::vfs::Hit Hit;
				if (!Fs.find(Name, Hit, true) || Hit.layerIndex != L) continue;  // a later mod has a file of the same name
				std::vector<uint8_t> Text;
				std::string Err;
				if (Fs.read(Name, Text, Err, true)) Read += Files->add({reinterpret_cast<const char*>(Text.data()), Text.size()}, Name, Report);
				else Report.push_back(Name + ": " + Err);
			}
		}
	}
	const int32 Entries = Files->dropUnknown(*Sc->World(), *Sc->DialogueData(), Report);
	for (const std::string& Line : Report) UE_LOG(LogAshQuests, Warning, TEXT("Quest targets: %s"), *QuestF(Line));
	UE_LOG(LogAshQuests, Display, TEXT("Quest targets: %d entries from %d files, %d problems"), Entries, Read, int32(Report.size()));
	return true;
}

std::vector<ash::lively::Circle> UAshQuestSubsystem::OutdoorPlaces()
{
	return Load() ? ash::lively::questPlaces(*Files, *Places) : std::vector<ash::lively::Circle>();
}

// ---- Progress -----------------------------------------------------------------------------------------------

// The cell's own name; empty in the nameless outdoors, where scripts would be told the region.
std::string UAshQuestSubsystem::PlayerCell()
{
	if (CellFrame == GFrameCounter) return CellNow;
	CellFrame = GFrameCounter;
	CellNow.clear();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UWorld* W = GetGameInstance()->GetWorld();
	if (!Sc || !Sc->World() || !W) return CellNow;
	for (TActorIterator<AAshWorldStreamer> It(W); It; ++It)
	{
		const APlayerController* PC = W->GetFirstPlayerController();
		if (!PC || !PC->GetPawn()) return CellNow;
		const FIntPoint C = It->CellAt(PC->GetPawn()->GetActorLocation());
		if (const ash::esm::MergedCell* Cell = Sc->World()->findExterior(C.X, C.Y)) CellNow = Cell->header.name;
		return CellNow;
	}
	return CellNow = QuestS(Sc->CurrentCellName());
}

ash::quest::Progress UAshQuestSubsystem::Look(const FString& Quest, int32 Index, const FString& Speaker, const FString& Book)
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!Sc || !Cb || !Inv || !State) return {};
	ash::quest::World W;
	W.dead = [Cb](const std::string& Id) { return Cb->DeadCount(QuestF(Id)); };
	W.carried = [Inv](const std::string& Id) { return int(Inv->PlayerInventory().count(Id)); };
	W.journal = [Sc](const std::string& Id) { return Sc->Journal.FindRef(QuestF(Id)); };
	W.remembered = [State](const std::string& Key) { return State->Flags.Contains(QuestF(Key)); };
	W.cell = PlayerCell();
	W.speaker = QuestS(Speaker.ToLower());
	W.book = QuestS(Book.ToLower());
	ash::quest::Progress P = Files->progress(QuestS(Quest), Index, W);
	for (const std::string& Key : P.remember)
	{
		State->Flags.Add(QuestF(Key));  // (saved)
		UE_LOG(LogAshQuests, Display, TEXT("Quest targets: noted %s"), *QuestF(Key));
	}
	return P;
}

void UAshQuestSubsystem::Spoke(const FString& ActorId)
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Load() || ActorId.IsEmpty()) return;
	for (const auto& [Quest, Index] : Sc->Journal) Look(Quest, Index, ActorId);
}

void UAshQuestSubsystem::ReadBook(const FString& ItemId)
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc || !Load() || ItemId.IsEmpty()) return;
	for (const auto& [Quest, Index] : Sc->Journal) Look(Quest, Index, FString(), ItemId);
}

bool UAshQuestSubsystem::FinishedInJournal(const FString& Quest, int32 Index) const
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::dialogue::Topic* T = Sc->DialogueData()->find(QuestS(Quest));
	const ash::dialogue::Response* E = T ? T->journalEntry(Index) : nullptr;
	return E && E->questFinished;
}

TSet<FString> UAshQuestSubsystem::Finished()
{
	TSet<FString> Done;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	if (!State || !Dl || !Load()) return Done;
	for (const auto& [Quest, Index] : Sc->Journal)
	{
		const ash::quest::Progress P = Look(Quest, Index);
		// Once finished it stays so while the entry stands, whatever is bought or lost again. Saves from before the
		// target files name the quest alone.
		const FString Old = TEXT("done|") + Quest, Flag = FString::Printf(TEXT("done|%s|%d"), *Quest, Index);
		if (P.finished && !State->Flags.Contains(Flag) && !State->Flags.Contains(Old) && !FinishedInJournal(Quest, Index))
		{
			State->Flags.Add(Flag);
			UE_LOG(LogAshQuests, Display, TEXT("Quest finished by our rules: %s"), *Quest);
		}
		if (State->Flags.Contains(Flag) || State->Flags.Contains(Old)) Done.Add(Quest);
	}
	// Told once for each title. A save from before this rule says nothing of what was over by then.
	const FString Kept = TEXT("over|");
	const bool bQuiet = !State->Flags.Contains(Kept);
	if (bQuiet) State->Flags.Add(Kept);
	for (const FString& T : OverTitles(Done))
	{
		const FString Flag = Kept + T.ToLower();
		if (State->Flags.Contains(Flag)) continue;
		State->Flags.Add(Flag);
		if (!bQuiet) Dl->AnnounceFinished(T);
	}
	return Done;
}

TSet<FString> UAshQuestSubsystem::OverTitles(const TSet<FString>& Ours)
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const auto IsPart = [this](const FString& Quest, int32 Index)
	{
		const auto Q = Files->all().find(QuestS(Quest));
		if (Q == Files->all().end()) return false;
		const auto E = Q->second.find(Index);
		return E != Q->second.end() && !E->second.empty() && E->second.back().part;
	};
	if (EndingIds.IsEmpty())
		for (const ash::dialogue::Topic& T : Sc->DialogueData()->topics())
			if (T.type == ash::dialogue::TopicType::Journal)
				for (const ash::dialogue::Response& R : T.responses)
					if (const FString Id = QuestF(T.id).ToLower(); R.questFinished && !IsPart(Id, R.journalIndex())) { EndingIds.Add(Id); EndingTitles.Add(Title(Id)); break; }
	TSet<FString> Over, Open, Done;
	for (const auto& [Quest, Index] : Sc->Journal)
	{
		const FString T = Title(Quest);
		const bool bMarked = FinishedInJournal(Quest, Index), bPart = bMarked && IsPart(Quest, Index);
		if (bMarked && !bPart) Over.Add(T);
		else if (Ours.Contains(Quest))
		{
			// Our rule for one of several does not end a tale whose end the game marks elsewhere ("Sleepers Awake").
			if (EndingIds.Contains(Quest) || !EndingTitles.Contains(T)) Done.Add(T);
		}
		else if (!bPart) Open.Add(T);
	}
	for (const FString& T : Done) if (!Open.Contains(T)) Over.Add(T);
	return Over;
}

TSet<FString> UAshQuestSubsystem::Closed()
{
	TSet<FString> Out = Finished();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	for (const auto& [Quest, Index] : Sc->Journal) if (FinishedInJournal(Quest, Index)) Out.Add(Quest);
	return Out;
}

bool UAshQuestSubsystem::IsOver(const FString& Quest)
{
	if (OverFrame != GFrameCounter)
	{
		const TSet<FString> Ours = Finished();
		OverNow = Files ? OverTitles(Ours) : TSet<FString>();
		OverFrame = GFrameCounter;
	}
	return OverNow.Contains(Title(Quest.ToLower()));
}

// ---- Places ------------------------------------------------------------------------------------------------

FString UAshQuestSubsystem::Title(const FString& Quest) const
{
	if (const FString* Known = TitleOf.Find(Quest)) return *Known;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const ash::dialogue::Topic* T = Sc->DialogueData()->find(QuestS(Quest));
	const ash::dialogue::Response* N = T ? T->questNameEntry() : nullptr;
	return TitleOf.Add(Quest, SAshJournalWindow::QuestTitle(N ? QuestF(N->text) : FString(), T ? QuestF(T->id) : Quest));
}

FString UAshQuestSubsystem::LabelOf(const ash::quest::Goal& Goal) const
{
	const ash::esm::WorldDatabase& D = *GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()->World();
	if (Goal.where == ash::quest::Where::Circle) return TEXT("the marked area");
	if (Goal.where == ash::quest::Where::Region)
	{
		const ash::esm::Region* R = D.findRegion(Goal.id);
		return R ? QuestF(R->name) : QuestF(Goal.id);
	}
	if (Goal.where != ash::quest::Where::Place)
	{
		const ash::esm::BaseObject* B = D.findBase(Goal.id);
		return B && !B->name.empty() ? QuestF(B->name) : QuestF(Goal.id);
	}
	// The name as the cells spell it.
	static TMap<FString, FString> Spelled;
	FString& Name = Spelled.FindOrAdd(QuestF(Goal.id));
	const auto Try = [&](const std::string& Cell)
	{
		if (Name.IsEmpty() && ash::quest::partOfPlace(Cell, Goal.id)) Name = QuestF(Cell.substr(0, Goal.id.size()));
	};
	if (Name.IsEmpty())
	{
		for (const auto& [At, Cell] : D.exteriors()) Try(Cell.header.name);
		for (const auto& [Key, Cell] : D.interiors()) Try(Cell.header.name);
	}
	return Name.IsEmpty() ? QuestF(Goal.id) : Name;
}

bool UAshQuestSubsystem::DoorOf(const FString& Room, FVector2D& At) const
{
	if (!Places && !const_cast<UAshQuestSubsystem*>(this)->Load()) return false;
	const std::vector<ash::quest::Place>& Doors = Places->starts(std::string(), {QuestS(Room.ToLower()), {}});
	if (Doors.empty()) return false;
	At = FVector2D(Doors[0].pos[0], Doors[0].pos[1]);
	return true;
}

// Where a target is now: of all that stand in the world the nearest that is there and, for people, alive.
bool UAshQuestSubsystem::Locate(const ash::quest::Goal& Goal, const FFrom& From, FAshQuestSpot& Out) const
{
	using ash::quest::Place;
	Out.Id = QuestF(Goal.id);
	Out.Label = LabelOf(Goal);
	const std::string Cell = QuestS(From.Cell);
	std::vector<Place> Found;
	if (Goal.where == ash::quest::Where::Actor || Goal.where == ash::quest::Where::Object)
	{
		const UAshReferenceState& State = *GetGameInstance()->GetSubsystem<UAshReferenceState>();
		// A body still counts while something on it is wanted.
		const bool bBody = std::any_of(Goal.done.begin(), Goal.done.end(), [](const auto& C) { return C.test == ash::quest::Test::Carried; });
		const auto There = [&](const FString& Key)
		{
			const bool* Off = State.Disabled.Find(Key);
			return !(Off && *Off) && !State.Deleted.Contains(Key) && (bBody || !State.Dead.Contains(Key));
		};
		TSet<FString> Seen;
		// Those in the loaded place may have walked, or been put down there.
		if (const UAshReferenceSubsystem* Live = UAshReferenceSubsystem::Get(GetGameInstance()->GetWorld()))
			for (const UAshReferenceComponent* R : Live->Find(FName(*Out.Id)))
			{
				if (!R->GetOwner()) continue;
				Seen.Add(R->Key());
				if (R->IsDisabled() || !There(R->Key())) continue;
				const FVector L = R->GetOwner()->GetActorLocation() / AshConvert::DefaultUnitScale;
				Found.push_back({Cell, {float(L.X), float(-L.Y), float(L.Z)}});
			}
		// Those that scripts or journeys have taken elsewhere, or made.
		for (const auto& [Key, P] : State.Moved)
		{
			if (Seen.Contains(Key) || !P.BaseId.Equals(Out.Id, ESearchCase::IgnoreCase)) continue;
			Seen.Add(Key);
			if (!There(Key)) continue;
			FString X, Y;
			const bool bOutdoors = P.Cell.Split(TEXT(","), &X, &Y) && X.IsNumeric() && Y.IsNumeric();
			Found.push_back({bOutdoors ? std::string() : QuestS(P.Cell.ToLower()), {float(P.Position.X), float(P.Position.Y), float(P.Position.Z)}});
		}
		for (const Place& P : Places->placements(Goal.id))
			if (const FString Key = FString::Printf(TEXT("%s#%d#%s"), *QuestF(P.home), int32(P.ref), *Out.Id); !Seen.Contains(Key) && There(Key)) Found.push_back(P);
	}
	else
	{
		const ash::quest::Targets::Spot S = Places->spot(Goal);
		Found = S.places;
		Out.Radius = S.radius;
	}

	// Near is measured in the same room, else over the ground outdoors from the way out to the way in.
	int32 BestRank = 3;
	double Best = 0.0;
	for (const Place& P : Found)
	{
		FAshQuestSpot S;
		// Of several doors as good, the nearest.
		const auto Nearest = [&](const std::string& Start, const FVector2D& Me) -> const Place*
		{
			if (Start == P.cell) return &P;
			const Place* Door = nullptr;
			for (const Place& D : Places->starts(Start, P))
				if (!Door || FVector2D::DistSquared(Me, FVector2D(D.pos[0], D.pos[1])) < FVector2D::DistSquared(Me, FVector2D(Door->pos[0], Door->pos[1]))) Door = &D;
			return Door;
		};
		if (const Place* Step = Nearest(Cell, From.Here)) { S.bHere = true; S.At = FVector2D(Step->pos[0], Step->pos[1]); S.AtHigh = float(Step->pos[2]); }
		if (const Place* Way = Nearest(std::string(), From.Outdoors)) { S.bOutside = true; S.Outside = FVector2D(Way->pos[0], Way->pos[1]); S.High = float(Way->pos[2]); }
		if (!S.bHere && !S.bOutside) continue;
		const int32 Rank = P.cell == Cell ? 0 : S.bHere ? 1 : 2;
		const double Away = Rank == 0 ? FVector2D::Distance(S.At, From.Here) : S.bOutside ? FVector2D::Distance(S.Outside, From.Outdoors) : 1e9;
		if (Rank > BestRank || (Rank == BestRank && Away >= Best)) continue;
		BestRank = Rank;
		Best = Away;
		Out.bHere = S.bHere;
		Out.At = S.At;
		Out.AtHigh = S.AtHigh;
		Out.bOutside = S.bOutside;
		Out.Outside = S.Outside;
		Out.High = S.High;
	}
	Out.bAreaHere = Out.Radius > 0.f && Cell.empty();
	// Already there: nowhere further to point.
	if (Goal.where == ash::quest::Where::Place && !Cell.empty() && ash::quest::partOfPlace(Cell, Goal.id)) Out.bHere = false;
	return Out.bHere || Out.bOutside;
}

FAshQuestMark UAshQuestSubsystem::Mark(const FString& Quest, const FFrom& From, bool bFinished)
{
	FAshQuestMark M;
	M.QuestId = Quest;
	M.Quest = Title(Quest);
	M.bFinished = bFinished;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const int32 Index = Sc->Journal.FindRef(Quest);
	if (State->Flags.Contains(TEXT("done|") + Quest)) return M;  // finished under the old rules, which had nothing more to show
	const ash::quest::Progress P = Look(Quest, Index);
	std::vector<const ash::quest::Goal*> Goals = P.targets;
	ash::quest::Goal Guess;
	if (!P.entry && !bFinished)
	{
		// No file covers it: whoever moves the quest on next, else the person the newest entry names.
		ash::quest::Target T = Places->next(QuestS(Quest), Index, [Inv](const std::string& Id) { return Inv && Inv->PlayerInventory().count(Id) > 0; });
		if (T.kind == ash::quest::TargetKind::None)
			for (int32 J = Dl->JournalEntries.Num() - 1; J >= 0; --J)
				if (Dl->JournalEntries[J].Quest.Equals(Quest, ESearchCase::IgnoreCase))
				{
					if (const std::string Named = NamedPerson(*Sc->World(), *Places, Dl->JournalEntries[J].Text, Dl->TalkedTo); !Named.empty())
						T = {ash::quest::TargetKind::Actor, ash::esm::toLowerAscii(Named)};
					break;
				}
		if (T.kind != ash::quest::TargetKind::None)
		{
			Guess.where = T.kind == ash::quest::TargetKind::Actor ? ash::quest::Where::Actor : ash::quest::Where::Object;
			Guess.id = T.id;
			Goals = {&Guess};
		}
	}
	// Somebody whose part in this has a tale of its own, now under way: what comes next there comes next here (the owner, 1 January 2027: the informant
	// would say nothing before the tax agent was gone, and the quest went on pointing at the informant).
	std::vector<ash::quest::Progress> Parts;
	{
		std::vector<const ash::quest::Goal*> Next;
		for (const ash::quest::Goal* G : Goals)
		{
			bool bOwn = false;
			for (const ash::quest::Condition& C : G->done)
			{
				const FString Part = QuestF(C.id).ToLower();
				const int32* At = C.test == ash::quest::Test::Journal && Part != Quest.ToLower() ? Sc->Journal.Find(Part) : nullptr;
				if (!At || *At <= 0 || FinishedInJournal(Part, *At)) continue;
				Parts.push_back(Look(Part, *At));
				if (!Parts.back().entry || Parts.back().finished || Parts.back().targets.empty()) continue;
				for (const ash::quest::Goal* Own : Parts.back().targets) if (std::find(Next.begin(), Next.end(), Own) == Next.end()) Next.push_back(Own);
				bOwn = true;
				break;
			}
			if (!bOwn) Next.push_back(G);
		}
		Goals = std::move(Next);
	}
	// A person the journal names is marked where they are, not by the town around them (the owner, 1 January 2027). Whom it does not name, a murderer
	// say, is for the player to find: there it stays the place.
	std::deque<ash::quest::Goal> Named;
	for (const ash::quest::Goal*& G : Goals)
	{
		if (G->where != ash::quest::Where::Place) continue;
		for (const ash::quest::Condition& C : G->done)
		{
			if ((C.test != ash::quest::Test::Spoken && C.test != ash::quest::Test::Dead) || C.number > 1) continue;
			const ash::esm::BaseObject* Who = Sc->World()->findBase(C.id);
			const std::vector<ash::quest::Place>& Stands = Places->placements(C.id);
			if (!Who || Who->name.empty() || Stands.size() != 1) continue;
			std::string Room = Stands[0].cell;
			FString X, Y;
			if (Room.empty() && QuestF(Stands[0].home).Split(TEXT(","), &X, &Y))
				if (const ash::esm::MergedCell* Cell = Sc->World()->findExterior(FCString::Atoi(*X), FCString::Atoi(*Y))) Room = Cell->header.name;
			if (!ash::quest::partOfPlace(Room, G->id)) continue;
			const FString Name = QuestF(Who->name);
			if (!Dl->JournalEntries.ContainsByPredicate([&](const auto& E) { return E.Quest.Equals(Quest, ESearchCase::IgnoreCase) && E.Text.Contains(Name); })) continue;
			ash::quest::Goal Person = *G;
			Person.where = ash::quest::Where::Actor;
			Person.id = C.id;
			FAshQuestSpot There;
			if (!Locate(Person, From, There)) continue;
			Named.push_back(std::move(Person));
			G = &Named.back();
			break;
		}
	}
	for (const ash::quest::Goal* G : Goals)
	{
		FAshQuestSpot S;
		const bool bFound = Locate(*G, From, S);
		if (bFound && !M.Spots.ContainsByPredicate([&](const FAshQuestSpot& O) { return O.Same(S); })) M.Spots.Add(S);
	}
	static const ash::quest::Entry NoEntry;
	static const ash::quest::Step NoStep;
	M.Goal = QuestF(ash::quest::goalLine(P.entry ? *P.entry : NoEntry, P.step ? *P.step : NoStep, Goals, *Sc->World(), *Places, QuestS(From.Cell), QuestS(Quest), Index));
	if (!M.Goal.IsEmpty()) M.Objective = M.Quest + TEXT(" - ") + M.Goal;
	return M;
}

TArray<FString> UAshQuestSubsystem::NewestFirst() const
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	TArray<FString> Out;
	TSet<FString> Seen;
	for (int32 I = Dl->JournalEntries.Num() - 1; I >= 0; --I)
	{
		const FString Quest = Dl->JournalEntries[I].Quest.ToLower();
		bool bHad = false;
		Seen.Add(Quest, &bHad);
		if (!bHad && Sc->Journal.Contains(Quest)) Out.Add(Quest);
	}
	return Out;
}

FAshQuestMark UAshQuestSubsystem::Active(const FString& Cell, const FVector2D& Here, const FVector2D& Outdoors)
{
	const TSet<FString> Ids = Closed();
	if (!Files) return {};
	const TSet<FString> Titles = OverTitles(Ids);
	const FFrom From{Cell, Here, Outdoors};
	const TArray<FString> Order = NewestFirst();
	const auto Over = [&](const FString& Quest) { return Ids.Contains(Quest) || Titles.Contains(Title(Quest)); };
	if (FString Chosen = Followed(); !Chosen.IsEmpty())
	{
		// Several journal IDs can share a title; the journal shows them as one quest, so the newest of them still open counts.
		const FString Heading = Title(Chosen);
		const FString* Newest = Order.FindByPredicate([&](const FString& Q) { return Title(Q) == Heading && !Ids.Contains(Q); });
		if (!Newest) Newest = Order.FindByPredicate([&](const FString& Q) { return Title(Q) == Heading; });
		if (Newest)
		{
			const bool bOver = Titles.Contains(Heading);
			FAshQuestMark M = Mark(*Newest, From, bOver);
			// Chosen stays chosen, with or without somewhere to go (D114).
			if (M.Objective.IsEmpty()) M.Objective = M.Quest;
			if (!bOver || M.Spots.Num()) return M;
		}
	}
	for (const bool bOver : {false, true})
		for (const FString& Quest : Order)
			if (Over(Quest) == bOver)
				if (FAshQuestMark M = Mark(Quest, From, bOver); M.Spots.Num()) return M;
	return {};
}

TArray<FAshQuestMark> UAshQuestSubsystem::Open(const FString& Cell, const FVector2D& Here, const FVector2D& Outdoors)
{
	TArray<FAshQuestMark> Out;
	const TSet<FString> Ids = Closed();
	if (!Files) return Out;
	const TSet<FString> Titles = OverTitles(Ids);
	const TArray<FString> Order = NewestFirst();
	for (const FString& Quest : Order)
		if (!Ids.Contains(Quest) && !Titles.Contains(Title(Quest))) Out.Add(Mark(Quest, {Cell, Here, Outdoors}, false));
	// A tale that goes on though all heard of it so far is done.
	for (const FString& Quest : Order)
		if (Ids.Contains(Quest) && !Titles.Contains(Title(Quest)) && !Out.ContainsByPredicate([&](const FAshQuestMark& M) { return M.Quest == Title(Quest); }))
			Out.Add(Mark(Quest, {Cell, Here, Outdoors}, false));
	return Out;
}

FString UAshQuestSubsystem::Followed() const
{
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	return State ? State->FollowedQuest.ToLower() : FString();
}

void UAshQuestSubsystem::Follow(const FString& Quest)
{
	if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>()) State->FollowedQuest = Quest.ToLower();
}

static FAutoConsoleCommandWithWorldAndArgs GAshTrackCmd(TEXT("Ash.Track"), TEXT("Ash.Track <quest id>: mark this quest, as the journal's Follow button does"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshQuestSubsystem* Q = UAshQuestSubsystem::Get(W); Q && A.Num()) Q->Follow(A[0]);
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshNotedCmd(TEXT("Ash.Noted"), TEXT("Ash.Noted <key>: put a switch into the save, as older versions of the game did (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshReferenceState* State = UAshReferenceState::Get(W); State && A.Num()) State->Flags.Add(FString::Join(A, TEXT(" ")).ToLower());
	}));

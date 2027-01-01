#include "AshCharacter.h"
#include "AshLua.h"
#include "AshPerks.h"
#include "AshMusic.h"
#include "AshQuestions.h"
#include "AshVoice.h"
#include "AshWrite.h"
#include "AshPages.h"
#include "ash/magic/Magic.h"
#include "AshListWindow.h"
#include "AshGamepad.h"
#include "AshMagic.h"
#include "AshInventory.h"
#include "AshSheetWindow.h"
#include "ash/social/Social.h"
#include <algorithm>

#include "AshCombat.h"
#include "AshDialogue.h"
#include "AshMessages.h"
#include "AshScripts.h"
#include "AshTone.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ash/character/Character.h"
#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshCharacter, Log, All);

namespace
{
std::string CUtf8(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }
FString CStr(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
FString CharLower(const std::string& S) { return CStr(S).ToLower(); }
}

UAshCharacterSubsystem* UAshCharacterSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
}

const ash::esm::WorldDatabase* UAshCharacterSubsystem::Db() const
{
	const UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	return S ? S->World() : nullptr;
}

const ash::character::Character& UAshCharacterSubsystem::Pc()
{
	if (!Character.IsValid()) Rebuild();
	return *Character;
}

void UAshCharacterSubsystem::Rebuild()
{
	if (!Character.IsValid()) Character = MakeShared<ash::character::Character>();
	if (const ash::esm::WorldDatabase* D = Db())
		*Character = ash::character::makeCharacter(*D, CUtf8(Name), CUtf8(RaceId), bFemale, CUtf8(ClassId), CUtf8(SignId));
	// Skill gains from practice carry over (the menus only change the starting point).
	if (const ash::esm::WorldDatabase* D = Db())
	{
		SkillGains.SetNumZeroed(ash::character::kSkillCount);
		SkillProgress.SetNumZeroed(ash::character::kSkillCount);
		bool bGained = false;
		for (int32 I = 0; I < ash::character::kSkillCount; ++I)
		{
			Character->skills[I] += SkillGains[I];
			Character->skillProgress[I] = SkillProgress[I];
			bGained |= SkillGains[I] != 0;
		}
		AttributeChange.SetNumZeroed(ash::character::AttributeCount);
		for (int32 I = 0; I < ash::character::AttributeCount; ++I) Character->attributes[I] += AttributeChange[I];
		Character->levelProgress = LevelProgress;
		AttributeIncreases.SetNumZeroed(ash::character::AttributeCount);
		for (int32 I = 0; I < ash::character::AttributeCount; ++I)
		{
			Character->attributeIncreases[I] = AttributeIncreases[I];
		}
		Character->level += LevelsGained;
		if (LevelHealth < 0.f) LevelHealth = float(LevelsGained) * D->gameFloat("fLevelUpHealthEndMult", 0.1f) * float(Character->attributes[ash::character::Endurance]);
		Character->levelHealth = LevelHealth;
		if (bGained || LevelsGained) ash::character::recompute(*D, *Character);
	}
	else
		Character->name = CUtf8(Name);
	// The sheet dialogue conditions and text (%PCName, %PCRace, %PCClass) read.
	if (UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>())
	{
		FAshPlayerSheet& P = Dl->Player;
		P.Name = Name;
		P.Race = RaceName();
		P.Class = ClassName();
		P.bFemale = bFemale;
		P.Level = Character->level;
		P.Attributes.SetNum(ash::character::AttributeCount);
		for (int32 I = 0; I < ash::character::AttributeCount; ++I) P.Attributes[I] = Character->attributes[I];
		P.Skills.SetNum(ash::character::kSkillCount);
		for (int32 I = 0; I < ash::character::kSkillCount; ++I) P.Skills[I] = Character->skills[I];
		P.Health = Character->health;
		P.Magicka = Character->magicka;
		P.Fatigue = Character->fatigue;
	}
	if (UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>()) Cb->OnCharacterChanged();
	if (UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) Bag->TakeOffMisfits();  // the race may be another now
}

FString UAshCharacterSubsystem::RaceName() const
{
	const ash::esm::WorldDatabase* D = Db();
	if (D)
		if (auto It = D->races().find(CUtf8(RaceId.ToLower())); It != D->races().end()) return CStr(It->second.name);
	return RaceId;
}

FString UAshCharacterSubsystem::ClassName() const
{
	const ash::esm::WorldDatabase* D = Db();
	if (D)
		if (auto It = D->classes().find(CUtf8(ClassId.ToLower())); It != D->classes().end()) return CStr(It->second.name);
	if (ash::esm::ClassData Own; ash::character::parseCustomClass(CUtf8(ClassId), Own))
		return !OwnClass.IsEmpty() ? OwnClass : D ? CStr(D->gameString("sCustomClassName", Own.name)) : CStr(Own.name);
	return ClassId;
}

FString UAshCharacterSubsystem::BirthsignName() const
{
	const ash::esm::WorldDatabase* D = Db();
	if (D)
		if (auto It = D->birthsigns().find(CUtf8(SignId.ToLower())); It != D->birthsigns().end()) return CStr(It->second.name);
	return SignId;
}

void UAshCharacterSubsystem::SetName(const FString& InName) { Name = InName; Rebuild(); }
void UAshCharacterSubsystem::SetRace(const FString& Id, bool bInFemale) { RaceId = Id; bFemale = bInFemale; Rebuild(); TeachStart(); }
void UAshCharacterSubsystem::SetClass(const FString& Id) { ClassId = Id; Rebuild(); TeachStart(); }
void UAshCharacterSubsystem::SetBirthsign(const FString& Id) { SignId = Id; Rebuild(); TeachStart(); }
void UAshCharacterSubsystem::SetLook(const FString& Face, const FString& Hair) { FaceId = Face.ToLower(); HairId = Hair.ToLower(); }

FString UAshCharacterSubsystem::LookPart(const FString& Chosen, int32 Part) const
{
	const TArray<FString>& Have = Looks(RaceId, bFemale, Part);
	return Have.IsEmpty() || Have.Contains(Chosen) ? Chosen : Have[0];
}

const TArray<FString>& UAshCharacterSubsystem::Looks(const FString& Race, bool bF, int32 Part) const
{
	const FString Key = FString::Printf(TEXT("%s|%d|%d"), *Race.ToLower(), bF ? 1 : 0, Part);
	if (const TArray<FString>* Known = LooksKnown.Find(Key)) return *Known;
	static const TArray<FString> None;
	const ash::esm::WorldDatabase* D = Db();
	if (!D) return None;
	TArray<FString>& Out = LooksKnown.Add(Key);
	for (const std::string& Id : ash::character::looks(*D, CUtf8(Race), bF, Part)) Out.Add(CStr(Id));
	return Out;
}

// What the skills of the start teach (B-038): known like anything learnt. A changed mind about race, class or sign takes it back.
void UAshCharacterSubsystem::TeachStart()
{
	const ash::esm::WorldDatabase* D = Db();
	UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!D || !S) return;
	TSet<FString>& Known = S->SpellsAdded.FindOrAdd(TEXT("player"));
	for (const FString& Id : StartSpells) Known.Remove(Id);
	StartSpells.Reset();
	// By what the choices give, not by what was practised since.
	const ash::character::Character New = ash::character::makeCharacter(*D, CUtf8(Name), CUtf8(RaceId), bFemale, CUtf8(ClassId), CUtf8(SignId));
	for (const std::string& Id : ash::character::startingSpells(*D, New))
		if (const FString Spell = CStr(Id); !Known.Contains(Spell))
		{
			Known.Add(Spell);
			StartSpells.Add(Spell);
		}
	UE_LOG(LogAshCharacter, Display, TEXT("Spells of the start: %s"), StartSpells.IsEmpty() ? TEXT("none") : *FString::Join(StartSpells, TEXT(", ")));
}

bool UAshCharacterSubsystem::IsMenuOpen() const { return Window.IsValid() || Builder.IsValid() || (Current != EAshChargenMenu::None && AshWrite::IsOpen()); }

TArray<FString> UAshCharacterSubsystem::SheetLines()
{
	using namespace ash::character;
	const ash::character::Character& C = Pc();
	TArray<FString> L;
	L.Add(FString::Printf(TEXT("Name: %s"), *Name));
	L.Add(FString::Printf(TEXT("Race: %s (%s)"), *RaceName(), bFemale ? TEXT("female") : TEXT("male")));
	L.Add(FString::Printf(TEXT("Class: %s"), *ClassName()));
	L.Add(FString::Printf(TEXT("Birthsign: %s"), SignId.IsEmpty() ? TEXT("none") : *BirthsignName()));
	L.Add(FString::Printf(TEXT("Level %d    Health %d    Magicka %d    Fatigue %d"), C.level, C.health, C.magicka, C.fatigue));
	L.Add(TEXT("# Attributes"));
	FString Row;
	for (int32 I = 0; I < AttributeCount; ++I)
		Row += FString::Printf(TEXT("%s %d%s"), UTF8_TO_TCHAR(attributeName(I)), C.attributes[I], I + 1 < AttributeCount ? TEXT("    ") : TEXT(""));
	L.Add(Row);
	auto Skills = [&](const TCHAR* Title, const std::vector<int32_t>& Ids)
	{
		L.Add(FString::Printf(TEXT("# %s"), Title));
		for (int32_t S : Ids) if (S >= 0 && S < kSkillCount) L.Add(FString::Printf(TEXT("%s  %d"), UTF8_TO_TCHAR(skillName(S)), C.skills[S]));
	};
	Skills(TEXT("Major skills"), C.majorSkills);
	Skills(TEXT("Minor skills"), C.minorSkills);
	std::vector<int32_t> Misc;
	for (int32_t S = 0; S < kSkillCount; ++S)
		if (std::find(C.majorSkills.begin(), C.majorSkills.end(), S) == C.majorSkills.end() && std::find(C.minorSkills.begin(), C.minorSkills.end(), S) == C.minorSkills.end())
			Misc.push_back(S);
	Skills(TEXT("Miscellaneous skills"), Misc);
	if (!C.spells.empty() || StartSpells.Num())
	{
		L.Add(TEXT("# Powers, abilities and spells"));
		const ash::esm::WorldDatabase* D = Db();
		for (const std::string& Id : C.spells)
		{
			const auto* Sp = D ? D->findSpell(Id) : nullptr;
			L.Add(Sp && !Sp->name.empty() ? CStr(Sp->name) : CStr(Id));
		}
		for (const FString& Id : StartSpells)
		{
			const auto* Sp = D ? D->findSpell(CUtf8(Id)) : nullptr;
			L.Add(Sp && !Sp->name.empty() ? CStr(Sp->name) : Id);
		}
	}
	return L;
}

TArray<FString> UAshCharacterSubsystem::DetailsFor(EAshChargenMenu Menu, const FString& Key) const
{
	using namespace ash::character;
	TArray<FString> L;
	const ash::esm::WorldDatabase* D = Db();
	if (!D) return L;
	FString Id = Key;
	const bool bF = Id.RemoveFromEnd(TEXT("|f"));
	const std::string K = CUtf8(Id.ToLower());
	auto SpellLines = [&](const std::vector<std::string>& Spells)
	{
		if (Spells.empty()) return;
		L.Add(TEXT("# Specials"));
		for (const std::string& S : Spells)
		{
			const auto* Sp = D->findSpell(S);
			const FString Named = Sp && !Sp->name.empty() ? CStr(Sp->name) : CStr(S);
			if (!Sp) { L.Add(Named); continue; }
			// What it is, then what it does.
			const bool bAlways = Sp->type == ash::magic::kAbility, bPower = Sp->type == ash::magic::kPower;
			L.Add(Named + (bAlways ? TEXT("  (always in effect)") : bPower ? TEXT("  (power: once a day)") : Sp->type == ash::magic::kSpell ? TEXT("  (spell)") : TEXT("  (affliction)")));
			for (const ash::esm::MagicEffect& E : Sp->effects)
			{
				FString Line = UTF8_TO_TCHAR(ash::magic::effectName(E.effect));
				if (E.attribute >= 0) Line = Line.Replace(TEXT("Attribute"), UTF8_TO_TCHAR(attributeName(E.attribute)));
				if (E.skill >= 0) Line = Line.Replace(TEXT("Skill"), UTF8_TO_TCHAR(skillName(E.skill)));
				if (E.effect == 84) Line += FString::Printf(TEXT(": +%.1f x Intelligence"), E.magnitudeMax / 10.f);
				else if (E.magnitudeMax > 0) Line += E.magnitudeMin == E.magnitudeMax ? FString::Printf(TEXT(" %d"), E.magnitudeMax) : FString::Printf(TEXT(" %d-%d"), E.magnitudeMin, E.magnitudeMax);
				if (!bAlways && E.duration > 1) Line += FString::Printf(TEXT(" for %d s"), E.duration);
				if (E.range == ash::magic::kRangeTouch) Line += TEXT(" on touch");
				else if (E.range == ash::magic::kRangeTarget) Line += TEXT(" on a target");
				L.Add(TEXT("  ") + Line);
			}
		}
	};
	if (Menu == EAshChargenMenu::Race)
		if (auto It = D->races().find(K); It != D->races().end())
		{
			const ash::esm::RaceData& R = It->second;
			L.Add(FString::Printf(TEXT("# %s"), *CStr(R.name)));
			L.Add(CStr(R.description));
			L.Add(TEXT("# Attributes"));
			FString Row;
			for (int32 A = 0; A < AttributeCount; ++A) Row += FString::Printf(TEXT("%s %d    "), UTF8_TO_TCHAR(attributeName(A)), R.attributes[A][bF ? 1 : 0]);
			L.Add(Row);
			L.Add(TEXT("# Skill bonuses"));
			for (const auto& [S, B] : R.skillBonuses) L.Add(FString::Printf(TEXT("%s  +%d"), UTF8_TO_TCHAR(skillName(S)), B));
			SpellLines(R.spells);
		}
	if (Menu == EAshChargenMenu::Class)
	{
		ash::esm::ClassData Own;
		const ash::esm::ClassData* Found = D->findClass(K);
		const bool bOwn = !Found && ash::character::parseCustomClass(K, Own);
		if (Found || bOwn)
		{
			const ash::esm::ClassData& C = bOwn ? Own : *Found;
			L.Add(FString::Printf(TEXT("# %s"), bOwn ? *ClassName() : *CStr(C.name)));
			if (!C.description.empty()) L.Add(CStr(C.description));
			L.Add(FString::Printf(TEXT("Specialization: %s"), UTF8_TO_TCHAR(specializationName(C.specialization))));
			L.Add(FString::Printf(TEXT("Favoured attributes: %s, %s"), UTF8_TO_TCHAR(attributeName(C.attributes[0])), UTF8_TO_TCHAR(attributeName(C.attributes[1]))));
			FString Major, Minor;
			for (int32 I = 0; I < 5; ++I)
			{
				Minor += FString::Printf(TEXT("%s%s"), I ? TEXT(", ") : TEXT(""), UTF8_TO_TCHAR(skillName(C.skills[I * 2])));
				Major += FString::Printf(TEXT("%s%s"), I ? TEXT(", ") : TEXT(""), UTF8_TO_TCHAR(skillName(C.skills[I * 2 + 1])));
			}
			L.Add(TEXT("# Major skills"));
			L.Add(Major);
			L.Add(TEXT("# Minor skills"));
			L.Add(Minor);
		}
	}
	if (Menu == EAshChargenMenu::Birthsign)
		if (auto It = D->birthsigns().find(K); It != D->birthsigns().end())
		{
			const ash::esm::BirthsignData& B = It->second;
			L.Add(FString::Printf(TEXT("# %s"), *CStr(B.name)));
			L.Add(CStr(B.description));
			SpellLines(B.spells);
		}
	return L;
}

void UAshCharacterSubsystem::OpenMenu(EAshChargenMenu Menu)
{
	CloseMenu();
	const ash::esm::WorldDatabase* D = Db();
	if (!D || !GEngine || !GEngine->GameViewport || Menu == EAshChargenMenu::None) return;
	if (Menu == EAshChargenMenu::Name) { AskName(); return; }
	TArray<SAshChargenWindow::FChoice> Choices;
	FString Title, Selected, Asked;
	const bool bAsks = Menu == EAshChargenMenu::Questions;
	if (bAsks || Menu == EAshChargenMenu::Class) Questions = AshQuestions::Read();
	if (bAsks && !Questions.IsValidIndex(Answers.Num())) { Answers.Reset(); if (Questions.IsEmpty()) { OpenMenu(EAshChargenMenu::Class); return; } }
	switch (Menu)
	{
	case EAshChargenMenu::Race:
		Title = TEXT("Choose your race");
		for (const ash::esm::RaceData* R : ash::character::playableRaces(*D)) Choices.Add({CharLower(R->id), CStr(R->name)});
		Selected = RaceId.ToLower();
		break;
	case EAshChargenMenu::Class:
		Title = TEXT("Choose your class");
		for (const ash::esm::ClassData* C : ash::character::playableClasses(*D)) Choices.Add({CharLower(C->id), CStr(C->name)});
		// One of their own is a row like the others, to look at and to keep.
		if (ClassId.StartsWith(TEXT("custom:"))) Choices.Insert({ClassId, ClassName()}, 0);
		Selected = ClassId.ToLower();
		if (Questions.Num() && Answers.Num() == Questions.Num())
		{
			int32 Of[3] = {};
			for (const int32 A : Answers) ++Of[FMath::Clamp(A, 0, 2)];
			Selected = CStr(ash::character::classForAnswers(*D, Of[0], Of[1], Of[2]));
			const ash::esm::ClassData* Suits = D->findClass(CUtf8(Selected));
			if (Suits) Title = FString::Printf(TEXT("Your answers suit this class: %s"), *CStr(Suits->name));
			UE_LOG(LogAshCharacter, Display, TEXT("Answers: %d combat, %d magic, %d stealth: %s"), Of[0], Of[1], Of[2], *Selected);
		}
		Answers.Reset();
		break;
	case EAshChargenMenu::Questions:
	{
		const FAshQuestion& Q = Questions[Answers.Num()];
		Title = FString::Printf(TEXT("Question %d of %d"), Answers.Num() + 1, Questions.Num());
		Asked = Q.Text;
		for (int32 I = 0; I < 3; ++I) Choices.Add({FString::FromInt(I), Q.Answers[I]});
		Selected = TEXT("0");
		if (UAshVoiceSubsystem* V = Q.Sound.IsEmpty() ? nullptr : GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>()) V->Say(nullptr, Q.Sound, FString());
		break;
	}
	case EAshChargenMenu::Birthsign:
		Title = TEXT("Choose your birthsign");
		for (const ash::esm::BirthsignData* B : ash::character::birthsigns(*D)) Choices.Add({CharLower(B->id), CStr(B->name)});
		Selected = SignId.ToLower();
		break;
	case EAshChargenMenu::Review: Title = TEXT("Your character"); break;
	default: break;
	}
	if (Menu != EAshChargenMenu::Review && !Choices.ContainsByPredicate([&](const auto& C) { return C.Id == Selected; }))
		Selected.Reset();
	Current = Menu;
	FSimpleDelegate Back;
	if (bAsks) Back = FSimpleDelegate::CreateWeakLambda(this, [this]()
	{
		if (Answers.Num()) { Answers.Pop(); OpenMenu(EAshChargenMenu::Questions); }
		else OpenMenu(EAshChargenMenu::Class);
	});
	else if (bBackToReview && Menu != EAshChargenMenu::Review) Back = FSimpleDelegate::CreateWeakLambda(this, [this]() { OpenMenu(EAshChargenMenu::Review); });
	const TSharedPtr<FSlateBrush> Seen = Menu == EAshChargenMenu::Race ? Figure.Open(GetGameInstance()->GetWorld(), true) : nullptr;
	TSharedRef<SAshChargenWindow> W = SNew(SAshChargenWindow)
		.Menu(Menu)
		.Asked(Asked)
		.Questions(Questions.Num() > 0)
		.Face(Face())
		.Hair(Hair())
		.Figure(Seen)
		.Looks([this](const FString& Race, bool bF, int32 Part) { return Looks(Race, bF, Part); })
		.OnLook([this](const FString& Race, bool bF, const FString& F, const FString& H) { if (Figure.Actor.IsValid()) Figure.Actor->Try(Race, bF, F, H); })
		.OnTurn([this](float By) { if (Figure.Actor.IsValid()) Figure.Actor->Turn(By); })
		.OnBack(Back)
		.Title(Title)
		.Choices(Choices)
		.Selected(Selected)
		.Female(bFemale)
		.Review(Menu == EAshChargenMenu::Review ? SheetLines() : TArray<FString>())
		.Details(SAshChargenWindow::FDetails::CreateLambda([this, Menu](const FString& Key) { return DetailsFor(Menu, Key); }))
		.OnDone(SAshChargenWindow::FOnDone::CreateUObject(this, &UAshCharacterSubsystem::Done))
		.OnEdit(SAshChargenWindow::FOnEdit::CreateWeakLambda(this, [this](EAshChargenMenu M)
		{
			if (Current == EAshChargenMenu::Review) { bBackToReview = true; OpenMenu(M); }
			else if (M == EAshChargenMenu::Questions) { Answers.Reset(); if (Questions.Num()) OpenMenu(M); }
			else
			{
				CloseMenu();
				Current = EAshChargenMenu::Class;
				Built.Reset();
				ShowBuilder();
			}
		}));
	Window = W;
	GEngine->GameViewport->AddViewportWidgetContent(W, 80);
	AshPad::Menu(W, 80, Menu == EAshChargenMenu::Race ? TEXT("A: choose    LB / RB: face    LT / RT: hair    Left stick click: sex    Right stick: turn and scroll    X: go on")
		: Menu == EAshChargenMenu::Class ? TEXT("A: choose    LB: ten questions    RB: make your own    Right stick: scroll    X: go on")
		: bAsks ? TEXT("D-pad: move    A: answer    B: back") : Back.IsBound() ? TEXT("A: choose    Right stick: scroll    X: go on    B: back") : TEXT("A: choose    Right stick: scroll    X: go on"));
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(W);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetKeyboardFocus(W);
	UE_LOG(LogAshCharacter, Display, TEXT("Menu %s opened (%d choices)"), *Title, Choices.Num());
}

void UAshCharacterSubsystem::CloseMenu()
{
	EndBuilder();
	if (Current != EAshChargenMenu::None && AshWrite::IsOpen()) { Current = EAshChargenMenu::None; AshWrite::Close(); }
	Figure.Close();
	if (!Window.IsValid()) return;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	Window.Reset();
	Current = EAshChargenMenu::None;
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		AshPad::Restore(PC->GetGameInstance());
	}
}

void UAshCharacterSubsystem::Done(const FString& Value, bool bInFemale)
{
	const EAshChargenMenu Was = Current;
	switch (Was)
	{
	case EAshChargenMenu::Name: SetName(Value); break;
	case EAshChargenMenu::Race:
		if (Window) SetLook(Window->Face(), Window->Hair());
		SetRace(Value, bInFemale);
		break;
	case EAshChargenMenu::Questions:
		Answers.Add(FCString::Atoi(*Value));
		OpenMenu(Answers.Num() < Questions.Num() ? EAshChargenMenu::Questions : EAshChargenMenu::Class);
		return;
	case EAshChargenMenu::Class: SetClass(Value); break;
	case EAshChargenMenu::Birthsign: SetBirthsign(Value); break;
	default: break;
	}
	UE_LOG(LogAshCharacter, Display, TEXT("Chose %s; character: %s, %s %s, %s, %s"), *Value, *Name, bFemale ? TEXT("female") : TEXT("male"),
		*RaceName(), *ClassName(), *BirthsignName());
	CloseMenu();
	if (bBackToReview && Was != EAshChargenMenu::Review) OpenMenu(EAshChargenMenu::Review);
	else bBackToReview = false;
	if (Was == EAshChargenMenu::Review) bBackToReview = false;
}

// The name, on a keyboard or letter by letter with the controller. The start takes no answer but a name.
void UAshCharacterSubsystem::AskName()
{
	Current = EAshChargenMenu::Name;
	AshWrite::FQuestion Q;
	Q.Title = TEXT("What is your name?");
	Q.Text = Name;
	Q.Max = 31;
	Q.Yes = TEXT("OK");
	Q.bMust = !bBackToReview;
	Q.bReplace = true;
	Q.Done = [this](const FString& Written) { Done(Written, bFemale); };
	Q.Refused = [this]() { if (Current != EAshChargenMenu::Name) return; Current = EAshChargenMenu::None; if (bBackToReview) OpenMenu(EAshChargenMenu::Review); };
	AshWrite::Ask(GetGameInstance(), MoveTemp(Q));
	UE_LOG(LogAshCharacter, Display, TEXT("Menu What is your name? opened"));
}

FString UAshCharacterSubsystem::Tell(const FString& What)
{
	const auto Count = [&](int32 Part) { return FString::FromInt(Looks(Window && Current == EAshChargenMenu::Race ? Window->Chosen() : RaceId, bFemale, Part).Num()); };
	if (What == TEXT("face")) return Window && Current == EAshChargenMenu::Race ? Window->Face() : Face();
	if (What == TEXT("hair")) return Window && Current == EAshChargenMenu::Race ? Window->Hair() : Hair();
	if (What == TEXT("faces")) return Count(0);
	if (What == TEXT("hairs")) return Count(1);
	if (What == TEXT("selected")) return Window ? Window->Chosen() : FString(TEXT("none"));
	if (What == TEXT("question")) return FString::FromInt(Current == EAshChargenMenu::Questions ? Answers.Num() + 1 : 0);
	if (What == TEXT("questions")) return FString::FromInt(AshQuestions::Read().Num());
	if (What == TEXT("step")) return FString::FromInt(Builder ? Built.Num() + 1 : 0);
	if (What == TEXT("so far")) return BuiltSoFar();
	if (What == TEXT("spells")) return StartSpells.IsEmpty() ? FString(TEXT("none")) : FString::Join(StartSpells, TEXT(", "));
	if (What == TEXT("about")) return FString::Join(SheetLines(), TEXT("; "));
	return FString();
}

// Ash.Chargen <name|race|class|birthsign|review>: open a menu. Ash.ChargenPick <n>: choose row n. Ash.ChargenOk: press OK
// (for the name menu, Ash.ChargenOk <name>). Ash.Pc: log the sheet. Tests and development.
static EAshChargenMenu ParseMenu(const FString& S)
{
	if (S == TEXT("name")) return EAshChargenMenu::Name;
	if (S == TEXT("race")) return EAshChargenMenu::Race;
	if (S == TEXT("class")) return EAshChargenMenu::Class;
	if (S == TEXT("birthsign") || S == TEXT("birth")) return EAshChargenMenu::Birthsign;
	if (S == TEXT("review")) return EAshChargenMenu::Review;
	return EAshChargenMenu::None;
}
static FAutoConsoleCommandWithWorldAndArgs GAshChargenCmd(TEXT("Ash.Chargen"), TEXT("Ash.Chargen <name|race|class|birthsign|review>: open that window of character creation"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W)) C->OpenMenu(ParseMenu(A.Num() ? A[0].ToLower() : FString()));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshChargenPickCmd(TEXT("Ash.ChargenPick"), TEXT("Ash.ChargenPick <row>: choose a row (from 0) in the open window of character creation (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W))
			if (SAshChargenWindow* M = C->MenuWidget()) M->Select(A.Num() ? FCString::Atoi(*A[0]) : 0);
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshChargenOkCmd(TEXT("Ash.ChargenOk"), TEXT("Ash.ChargenOk [name]: press OK in the open window of character creation; in the name window, with this name (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W);
		if (!C) return;
		if (C->OpenMenuKind() == EAshChargenMenu::Name && AshWrite::IsOpen()) { AshWrite::Answer(FString::Join(A, TEXT(" "))); return; }
		if (C->MenuWidget()) C->MenuWidget()->Accept();
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshPcCmd(TEXT("Ash.Pc"), TEXT("Ash.Pc: log the player character"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W))
			for (const FString& L : C->SheetLines()) UE_LOG(LogAshCharacter, Display, TEXT("  %s"), *L);
	}));

void UAshCharacterSubsystem::BeginNewGame()
{
	if (bNewGame) return;
	bNewGame = true;
	if (UAshInventorySubsystem* Bag = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>()) Bag->DressNew();  // a shirt, trousers and shoes
	Controls = FControls();
	Controls.bJumping = Controls.bFighting = Controls.bMagic = Controls.bViewSwitch = false;
	Controls.bInventoryMenu = Controls.bMagicMenu = Controls.bMapMenu = Controls.bStatsMenu = Controls.bRest = false;
	// The engine's part: the data's Main script sees the 1 and starts CharGen, which takes the controls away, and Startup.
	if (UAshScriptSubsystem* S = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>()) S->SetGlobal("chargenstate", 1.0);
	UE_LOG(LogAshCharacter, Display, TEXT("New game: menus, jumping, fighting and magic wait for the opening scripts"));
}

static FAutoConsoleCommandWithWorldAndArgs GAshNewGameCmd(TEXT("Ash.NewGame"), TEXT("Ash.NewGame: put the player at the start of the opening (menus, fighting and magic locked) where they stand, once in a game (tests); the title screen starts a real new game"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W)) C->BeginNewGame();
	}));

void UAshCharacterSubsystem::Practice(int32 Skill, int32 Use, float Times)
{
	if (const ash::esm::WorldDatabase* D = Db()) UseSkill(Skill, ash::combat::skillUseValue(*D, Skill, Use) * Times, Use);
}

void UAshCharacterSubsystem::UseSkill(int32 Skill, float Amount, int32 Use)
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D || Skill < 0 || Skill >= ash::character::kSkillCount) return;
	if (!Character.IsValid()) Rebuild();
	SkillGains.SetNumZeroed(ash::character::kSkillCount);
	SkillProgress.SetNumZeroed(ash::character::kSkillCount);
	const int32 Before = Character->skills[Skill];
	Amount = AshLua::Practised(Skill, Use, Amount);
	const bool bRose = ash::combat::useSkill(*Character, Skill, Amount, *D);
	SkillProgress[Skill] = Character->skillProgress[Skill];
	LevelProgress = Character->levelProgress;
	if (!bRose) return;
	AttributeIncreases.SetNumZeroed(ash::character::AttributeCount);
	for (int32 I = 0; I < ash::character::AttributeCount; ++I) AttributeIncreases[I] = Character->attributeIncreases[I];
	SkillGains[Skill] += Character->skills[Skill] - Before;
	AshLua::Risen(Skill, TEXT("usage"));
	AshTone::PlayAlways(GetGameInstance(), TEXT("skillraise"));
	if (UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>())
		M->Show(FString::Printf(TEXT("Your %s skill increased to %d."), UTF8_TO_TCHAR(ash::character::skillName(Skill)), Character->skills[Skill]));
	AshPerks::Rose(GetGameInstance(), Skill, Before, Character->skills[Skill]);
	Rebuild();
}

void UAshCharacterSubsystem::RaiseSkill(int32 Skill)
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D || Skill < 0 || Skill >= ash::character::kSkillCount) return;
	if (!Character.IsValid()) Rebuild();
	if (Character->skills[Skill] >= 100) return;
	SkillGains.SetNumZeroed(ash::character::kSkillCount);
	AttributeIncreases.SetNumZeroed(ash::character::AttributeCount);
	++SkillGains[Skill];
	AshPerks::Rose(GetGameInstance(), Skill, Character->skills[Skill], Character->skills[Skill] + 1);
	AshTone::PlayAlways(GetGameInstance(), TEXT("skillraise"));
	LevelProgress += ash::social::levelProgressFor(*Character, Skill);
	if (Skill < int32(D->skills().size()))
		if (const int32 A = D->skills()[Skill].attribute; A >= 0 && A < ash::character::AttributeCount) ++AttributeIncreases[A];
	Rebuild();
}

bool UAshCharacterSubsystem::CanLevelUp()
{
	const ash::esm::WorldDatabase* D = Db();
	return D && ash::social::canLevelUp(*D, Pc());
}

int32 UAshCharacterSubsystem::LevelGain(int32 Attribute)
{
	if (!AttributeIncreases.IsValidIndex(Attribute)) AttributeIncreases.SetNumZeroed(ash::character::AttributeCount);
	const int32 Gain = Attribute == ash::character::Luck ? 1 : ash::social::levelUpGain(AttributeIncreases[Attribute]);
	return FMath::Clamp(100 - Pc().attributes[Attribute], 0, Gain);
}

void UAshCharacterSubsystem::LevelUp(const TArray<int32>& Chosen)
{
	const ash::esm::WorldDatabase* D = Db();
	if (!D || !CanLevelUp()) return;
	AttributeChange.SetNumZeroed(ash::character::AttributeCount);
	for (const int32 A : Chosen)
		if (A >= 0 && A < ash::character::AttributeCount) AttributeChange[A] += LevelGain(A);
	AttributeIncreases.Init(0, ash::character::AttributeCount);
	LevelProgress = FMath::Max(0, LevelProgress - D->gameInt("iLevelUpTotal", 10) * ash::social::kLevelProgressUnit);
	++LevelsGained;
	Rebuild();
	LevelHealth += D->gameFloat("fLevelUpHealthEndMult", 0.1f) * float(Character->attributes[ash::character::Endurance]);  // with what was just added
	Rebuild();
}

void UAshCharacterSubsystem::OpenLevelUp(TArray<int32> Chosen)
{
	UAshMessageSubsystem* M = GetGameInstance()->GetSubsystem<UAshMessageSubsystem>();
	if (!M || !CanLevelUp()) return;
	if (UAshMusicSubsystem* Music = Chosen.IsEmpty() ? GetGameInstance()->GetSubsystem<UAshMusicSubsystem>() : nullptr) Music->NewLevel();
	TArray<FString> Buttons;
	TArray<int32> Offered;
	for (int32 A = 0; A < ash::character::AttributeCount; ++A)
	{
		if (Chosen.Contains(A) || LevelGain(A) <= 0) continue;
		const int32 Now = Pc().attributes[A];
		Buttons.Add(FString::Printf(TEXT("%s  x%d   (%d to %d)"), UTF8_TO_TCHAR(ash::character::attributeName(A)), LevelGain(A), Now, Now + LevelGain(A)));
		Offered.Add(A);
	}
	// Fewer than three left below 100: the level is taken with what there was.
	if (Chosen.Num() >= ash::social::kLevelUpChoices || Offered.IsEmpty())
	{
		LevelUp(Chosen);
		M->Show(FString::Printf(TEXT("You are now level %d."), Pc().level));
		UE_LOG(LogAshCharacter, Display, TEXT("Level %d"), Pc().level);
		if (CanLevelUp()) OpenLevelUp();
		return;
	}
	if (Chosen.Num()) Buttons.Add(TEXT("Start again"));
	const FString Title = FString::Printf(TEXT("You have reached level %d. Raise three attributes (%d of %d)."), Pc().level + 1,
		Chosen.Num() + 1, ash::social::kLevelUpChoices);
	UE_LOG(LogAshCharacter, Display, TEXT("%s %s"), *Title, *FString::Join(Buttons, TEXT(" | ")));
	M->ShowWithCallback(Title, Buttons, [WeakThis = TWeakObjectPtr<UAshCharacterSubsystem>(this), Chosen, Offered](int32 Button) mutable
	{
		UAshCharacterSubsystem* Self = WeakThis.Get();
		if (!Self) return;
		if (Offered.IsValidIndex(Button)) Chosen.Add(Offered[Button]);
		else Chosen.Reset();
		Self->OpenLevelUp(Chosen);
	});
}

void UAshCharacterSubsystem::ToggleSheet()
{
	if (!GEngine || !GEngine->GameViewport) return;
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (Sheet.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Sheet.ToSharedRef());
		Sheet.Reset();
		Figure.Close();
		if (PC) { AshPad::Restore(PC->GetGameInstance()); }
		return;
	}
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Db() || !Controls.bStatsMenu || (Sc && Sc->IsMenuMode())) return;

	Pc();  // built if it was not
	TSharedRef<SAshPagesWindow> W = SNew(SAshPagesWindow)
		.Figure(Figure.Open(GetGameInstance()->GetWorld(), false))
		.OnTurn([this](float By) { if (Figure.Actor.IsValid()) Figure.Actor->Turn(By); })
		.Title(FString::Printf(TEXT("%s"), *Name))
		.Tabs({TEXT("Overview"), TEXT("Skills"), TEXT("Factions and fame"), TEXT("Birth and calling")})
		.bSideFirst(true)
		.CloseKey(EKeys::C)
		.Top([Weak = TWeakObjectPtr<UAshCharacterSubsystem>(this)]() { return Weak.IsValid() ? FString::Printf(TEXT("%s, %s, level %d"), *Weak->RaceName(), *Weak->ClassName(), Weak->Pc().level) : FString(); })
		.Rows([Weak = TWeakObjectPtr<UAshCharacterSubsystem>(this)](int32 Tab) { return Weak.IsValid() ? Weak->SheetRows(Tab) : TArray<FAshPageRow>(); })
		.Side([Weak = TWeakObjectPtr<UAshCharacterSubsystem>(this)]() { return Weak.IsValid() ? Weak->SheetSide() : TArray<FAshPageRow>(); })
		.Card([Weak = TWeakObjectPtr<UAshCharacterSubsystem>(this)](const FString& Key) { return Weak.IsValid() ? Weak->SheetCard(Key) : FAshPageCard(); })
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAshCharacterSubsystem::ToggleSheet));
	Sheet = W;
	GEngine->GameViewport->AddViewportWidgetContent(W, 73);
	AshPad::Menu(W, 73, TEXT("LB / RB: page    D-pad: choose    Right stick: scroll and turn    B: close"));
	if (PC)
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(W);
		PC->SetInputMode(Mode);
	}
	FSlateApplication::Get().SetKeyboardFocus(W);
	W->Refresh();
}

static FAutoConsoleCommandWithWorld GAshSheetCmd(TEXT("Ash.Sheet"), TEXT("Ash.Sheet: open or close the character sheet"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W)) C->ToggleSheet();
	}));

TArray<FString> UAshCharacterSubsystem::Rust(int32 Days)
{
	Pc();  // built if it was not
	TArray<FString> Told;
	if (!Character) return Told;
	const TArray<int32> Before = SkillGains;  // what is kept; the sheet is made from it
	constexpr int32 kSecurity = 18, kSneak = 19;
	for (int32 Day = 0; Day < Days; ++Day)
	{
		const int32 I = FMath::RandHelper(ash::character::kSkillCount);
		if (I == kSecurity || I == kSneak) ++SkillGains[I];
		else if (Character->skills[I] + SkillGains[I] - Before[I] > 0) --SkillGains[I];
	}
	Rebuild();
	for (int32 I = 0; I < ash::character::kSkillCount; ++I)
		if (SkillGains[I] != Before[I])
			Told.Add(FString::Printf(TEXT("%s %s to %d."), UTF8_TO_TCHAR(ash::character::skillName(I)), SkillGains[I] > Before[I] ? TEXT("rose") : TEXT("fell"), int32(Character->skills[I])));
	return Told;
}

// ---- A class of one's own ----

void UAshCharacterSubsystem::ShowBuilder()
{
	using namespace ash::character;
	if (!GEngine || !GEngine->GameViewport) return;
	const int32 Step = Built.Num();
	TArray<FAshRow> Rows;
	FString Title;
	if (Step == 0)
	{
		Title = TEXT("Your own class: what is it best at?");
		for (int32 I = 0; I < 3; ++I) Rows.Add({UTF8_TO_TCHAR(specializationName(I)), 0, true, [this, I]() { BuildPick(I); }});
	}
	else if (Step < 3)
	{
		Title = FString::Printf(TEXT("Your own class: favoured attribute %d of 2"), Step);
		for (int32 I = 0; I < AttributeCount - 1; ++I)  // Luck cannot be favoured
			Rows.Add({UTF8_TO_TCHAR(attributeName(I)), 0, Step < 2 || Built[1] != I, [this, I]() { BuildPick(I); }});
	}
	else
	{
		const bool bMajor = Step < 8;
		Title = FString::Printf(TEXT("Your own class: %s skill %d of 5"), bMajor ? TEXT("major") : TEXT("minor"), bMajor ? Step - 2 : Step - 7);
		for (int32 I = 0; I < kSkillCount; ++I)
		{
			bool bTaken = false;
			for (int32 N = 3; N < Step; ++N) bTaken |= Built[N] == I;
			Rows.Add({UTF8_TO_TCHAR(skillName(I)), I % 2, !bTaken, [this, I]() { BuildPick(I); }});
		}
	}
	Rows.Add({Step ? TEXT("Back one step") : TEXT("Back to the classes"), 0, true, [this]() { BuildBack(); }});
	if (!Builder.IsValid())
	{
		TSharedRef<SAshListWindow> W = SNew(SAshListWindow).OnClose(FSimpleDelegate::CreateWeakLambda(this, [this]() { BuildBack(); }));
		Builder = W;
		GEngine->GameViewport->AddViewportWidgetContent(W, 80);
		AshPad::Menu(W, 80);
		if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
		{
			PC->SetShowMouseCursor(true);
			FInputModeUIOnly Mode;
			Mode.SetWidgetToFocus(W);
			PC->SetInputMode(Mode);
		}
		Current = EAshChargenMenu::Class;
		FSlateApplication::Get().SetKeyboardFocus(W);
	}
	Builder->Set(Title, Step ? BuiltSoFar() : FString(TEXT("A class of your own has a specialization, two attributes, five major and five minor skills, and a name.")), {}, MoveTemp(Rows));
}

FString UAshCharacterSubsystem::BuiltSoFar() const
{
	using namespace ash::character;
	FString Out;
	for (int32 I = 0; I < Built.Num(); ++I)
		Out += (I == 0 ? TEXT("") : I == 1 ? TEXT(".  Attributes: ") : I == 3 ? TEXT(".  Major: ") : I == 8 ? TEXT(".  Minor: ") : TEXT(", "))
			+ FString(UTF8_TO_TCHAR((I == 0 ? specializationName(Built[I]) : I < 3 ? attributeName(Built[I]) : skillName(Built[I]))));
	return Out;
}

void UAshCharacterSubsystem::BuildBack()
{
	if (Built.Num()) { Built.Pop(); ShowBuilder(); return; }
	CloseMenu();
	OpenMenu(EAshChargenMenu::Class);
}

void UAshCharacterSubsystem::BuildPick(int32 Value)
{
	if (Built.Num() >= 13) return;
	Built.Add(Value);
	if (Built.Num() < 13) ShowBuilder();
	else NameClass();
}

void UAshCharacterSubsystem::NameClass()
{
	const ash::esm::WorldDatabase* D = Db();
	AshWrite::FQuestion Q;
	Q.Title = TEXT("What is your class called?");
	Q.Text = !OwnClass.IsEmpty() ? OwnClass : D ? CStr(D->gameString("sCustomClassName", "Custom")) : FString(TEXT("Custom"));
	Q.Max = 31;
	Q.Yes = TEXT("OK");
	Q.bReplace = true;
	Q.Refused = [this]() { if (Builder.IsValid()) BuildBack(); };
	Q.Done = [this](const FString& Written)
	{
		FString Id = TEXT("custom:");
		for (const int32 V : Built) Id += FString::Printf(TEXT("%d,"), V);
		OwnClass = Written;
		CloseMenu();
		SetClass(Id);
		UE_LOG(LogAshCharacter, Display, TEXT("Made a class: %s, %s"), *OwnClass, *Id);
		if (bBackToReview) OpenMenu(EAshChargenMenu::Review);
	};
	AshWrite::Ask(GetGameInstance(), MoveTemp(Q));
}

void UAshCharacterSubsystem::EndBuilder()
{
	if (!Builder.IsValid()) return;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Builder.ToSharedRef());
	Builder.Reset();
	Current = EAshChargenMenu::None;
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController()) AshPad::Restore(PC->GetGameInstance());
}

static FAutoConsoleCommandWithWorldAndArgs GAshBuildPickCmd(TEXT("Ash.BuildPick"), TEXT("Ash.BuildPick <value>: a choice in the class builder"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
	{
		if (UAshCharacterSubsystem* C = UAshCharacterSubsystem::Get(W); C && A.Num()) C->BuildPick(FCString::Atoi(*A[0]));
	}));

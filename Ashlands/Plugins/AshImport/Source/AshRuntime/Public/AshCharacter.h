// The player character (PLAN.md M4; docs/importer.md §10.10): name, race, sex, class, birthsign and the numbers that
// follow from them (ash::character), the character-creation menus the opening scripts open (EnableNameMenu ...), and
// the player sheet dialogue conditions read.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "AshChargenWindow.h"
#include "AshPortrait.h"

#include "AshQuestions.h"
#include "AshCharacter.generated.h"

namespace ash::character { struct Character; }
namespace ash::esm { class WorldDatabase; }

UCLASS()
class ASHRUNTIME_API UAshCharacterSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	friend class UAshSaveSubsystem;
public:
	static UAshCharacterSubsystem* Get(const UObject* WorldContext);

	// The character; built on first use with the defaults until the menus change it.
	const ash::character::Character& Pc();
	// Time in jail: a random skill slips each day (Sneak and Security are practised there instead).
	TArray<FString> Rust(int32 Days);  // says what rose and fell

	// The menus. Opening one while another is open replaces it. The Review menu's buttons reopen a menu and come back.
	void OpenMenu(EAshChargenMenu Menu);
	bool IsMenuOpen() const;
	// The class builder's choices (tests use it directly): one row of the current step; the name comes last.
	void BuildPick(int32 Value);
	void BuildBack();  // one step
	EAshChargenMenu OpenMenuKind() const { return Current; }
	void CloseMenu();
	SAshChargenWindow* MenuWidget() const { return Window.Get(); }

	// What character creation shows and has given (tests): title, selected, face, hair, faces, hairs, question, step, spells.
	FString Tell(const FString& What);

	void SetName(const FString& InName);
	// Face and hair, as BODY ids: those chosen, or the first the race and sex have.
	FString Face() const { return LookPart(FaceId, 0); }
	FString Hair() const { return LookPart(HairId, 1); }
	void SetLook(const FString& Face, const FString& Hair);
	void SetRace(const FString& RaceId, bool bFemale);
	void SetClass(const FString& ClassId);
	void SetBirthsign(const FString& SignId);

	FString RaceName() const;
	FString ClassName() const;
	FString BirthsignName() const;
	// The whole sheet as lines (Review menu, Ash.Pc).
	TArray<FString> SheetLines();
	// The character sheet (C).
	void ToggleSheet();
	bool IsSheetOpen() const { return Sheet.IsValid(); }
	TSharedPtr<class SAshPagesWindow> SheetWindow() const { return Sheet; }
	TArray<struct FAshPageRow> SheetRows(int32 Tab);
	struct FAshPageCard SheetCard(const FString& Key);
	TArray<struct FAshPageRow> SheetSide();

	// What the player may do (script EnablePlayerControls, EnableInventoryMenu ...). All on, except after BeginNewGame:
	// the opening turns them on one by one (I: a new game starts with the menus, jumping, fighting and magic off).
	struct FControls
	{
		bool bControls = true, bJumping = true, bFighting = true, bMagic = true, bViewSwitch = true;
		bool bInventoryMenu = true, bMagicMenu = true, bMapMenu = true, bStatsMenu = true, bRest = true;
	} Controls;
	void BeginNewGame();
	bool IsNewGame() const { return bNewGame; }

private:
	const ash::esm::WorldDatabase* Db() const;
public:
	void Rebuild();       // makeCharacter from the choices, then the dialogue sheet
	// Practice (M5): a use of a skill (ash::combat::useSkill). A rise says so and lasts through later rebuilds.
	void UseSkill(int32 Skill, float Amount, int32 Use = -1);
	// Practice at the rate the skill's record gives this use of it (0-3), Times over.
	void Practice(int32 Skill, int32 Use, float Times = 1.f);
	TArray<int32> SkillGains;     // per skill: points gained by use
	TArray<int32> AttributeChange;  // per attribute: what scripts have added or taken (ModStrength ...)
	TArray<float> SkillProgress;  // per skill: progress towards the next point
	int32 LevelProgress = 0;
	// Trained skill (one point). Attributes grow with the skills they govern; a level (taken on rest) adds health and Luck.
	void RaiseSkill(int32 Skill);
	bool CanLevelUp();
	// Takes the level with the three chosen attributes raised.
	void LevelUp(const TArray<int32>& Chosen);
	// The level-up screen: three choices in turn, then the level.
	void OpenLevelUp(TArray<int32> Chosen = {});
	int32 LevelGain(int32 Attribute);
	TArray<int32> AttributeIncreases;        // per attribute: skill points gained since the last level
	int32 LevelsGained = 0;
	float LevelHealth = -1.f;  // what those levels gave to health, each with the Endurance of its day; below 0: to be worked out
private:
	void Done(const FString& Value, bool bFemale);
	TArray<FString> DetailsFor(EAshChargenMenu Menu, const FString& Key) const;

	TSharedPtr<ash::character::Character> Character;  // shared, not unique: the class is exported
	FString Name = TEXT("Outlander");
	FString RaceId = TEXT("dark elf");
	bool bFemale = false;
	FString ClassId = TEXT("warrior");
	FString SignId;
	FString FaceId, HairId;       // empty: none chosen
	FString OwnClass;             // what the player calls a class of their own
	TArray<FString> StartSpells;  // learnt from the skills of the start, taken back if the choices change
	const TArray<FString>& Looks(const FString& Race, bool bF, int32 Part) const;  // what there is to choose from
	mutable TMap<FString, TArray<FString>> LooksKnown;  // the figure asks in every frame
	FString LookPart(const FString& Chosen, int32 Part) const;
	void TeachStart();
	TSharedPtr<SAshChargenWindow> Window;
	FAshFigure Figure;
	TArray<FAshQuestion> Questions;
	TArray<int32> Answers;
	void AskName();
	void NameClass();
	TSharedPtr<class SAshListWindow> Builder;
	TArray<int32> Built;  // specialization, two attributes, five major, five minor
	FString BuiltSoFar() const;
	void ShowBuilder();
	void EndBuilder();
	EAshChargenMenu Current = EAshChargenMenu::None;
	bool bBackToReview = false;
	TSharedPtr<class SAshPagesWindow> Sheet;
	bool bNewGame = false;
};

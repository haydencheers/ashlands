// Character creation menus (PLAN.md M4; docs/importer.md §10.10): name, race and sex, class, birthsign, and the
// stat review. Remaster presentation (I): one panel with a choice list on the left and details on the right.
// Plain Slate; UAshCharacterSubsystem supplies the rows and reacts to the buttons.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class STextBlock;
class SEditableTextBox;

enum class EAshChargenMenu : uint8
{
	None, Name, Race, Class, Birthsign, Review
};

class ASHRUNTIME_API SAshChargenWindow : public SCompoundWidget
{
public:
	struct FChoice
	{
		FString Id;    // lower-case record id
		FString Name;
	};
	// The detail pane: a heading and lines (a line starting with "#" is a sub-heading).
	DECLARE_DELEGATE_RetVal_OneParam(TArray<FString>, FDetails, const FString& /*id*/);
	DECLARE_DELEGATE_TwoParams(FOnDone, const FString& /*id or name*/, bool /*female*/);
	DECLARE_DELEGATE_OneParam(FOnEdit, EAshChargenMenu);

	SLATE_BEGIN_ARGS(SAshChargenWindow) {}
		SLATE_ARGUMENT(EAshChargenMenu, Menu)
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(TArray<FChoice>, Choices)  // Race, Class, Birthsign
		SLATE_ARGUMENT(FString, Selected)         // id (or the current name for Name)
		SLATE_ARGUMENT(bool, Female)              // Race
		SLATE_ARGUMENT(TArray<FString>, Review)   // Review: the lines of the sheet
		SLATE_EVENT(FDetails, Details)
		SLATE_EVENT(FOnDone, OnDone)
		SLATE_EVENT(FOnEdit, OnEdit)              // Review: change one choice
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	// Tests and keyboard: choose a row by index, or press OK.
	void Select(int32 Index);
	void Accept();
	TSharedPtr<SWidget> FocusTarget() const;

private:
	void Refresh();
	TSharedRef<SWidget> MakeList();
	TSharedRef<SWidget> MakeDetails(const TArray<FString>& Lines) const;

	EAshChargenMenu Menu = EAshChargenMenu::None;
	TArray<FChoice> Choices;
	FString Selected;
	bool bFemale = false;
	FDetails Details;
	FOnDone OnDone;
	FOnEdit OnEdit;
	TSharedPtr<SVerticalBox> ListBox, DetailBox;
	TSharedPtr<SEditableTextBox> NameBox;
	TSharedPtr<STextBlock> SexLabel;
};

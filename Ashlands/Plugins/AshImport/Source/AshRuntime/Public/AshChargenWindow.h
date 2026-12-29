// Character creation menus (PLAN.md M4; docs/importer.md §10.10): race, sex, face and hair, class, the ten questions,
// birthsign, and the stat review; the name is asked for by AshWrite.h. Remaster presentation (I): one panel with a choice
// list on the left and details on the right. Plain Slate; UAshCharacterSubsystem supplies the rows and reacts to the buttons.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class STextBlock;
struct FSlateBrush;

enum class EAshChargenMenu : uint8
{
	None, Name, Race, Class, Birthsign, Review, Questions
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
	DECLARE_DELEGATE_TwoParams(FOnDone, const FString& /*id*/, bool /*female*/);
	DECLARE_DELEGATE_OneParam(FOnEdit, EAshChargenMenu);

	SLATE_BEGIN_ARGS(SAshChargenWindow) {}
		SLATE_ARGUMENT(EAshChargenMenu, Menu)
		SLATE_ARGUMENT(FString, Title)
		SLATE_ARGUMENT(TArray<FChoice>, Choices)  // Race, Class, Birthsign; Questions: the answers
		SLATE_ARGUMENT(FString, Selected)         // id
		SLATE_ARGUMENT(FString, Asked)            // Questions: the question
		SLATE_ARGUMENT(bool, Questions)           // Class: whether they can be asked
		SLATE_ARGUMENT(bool, Female)              // Race
		SLATE_ARGUMENT(FString, Face)             // Race: ids; empty: the first there is
		SLATE_ARGUMENT(FString, Hair)
		SLATE_ARGUMENT(TFunction<TArray<FString>(const FString& /*race*/, bool /*female*/, int32 /*0 face, 1 hair*/)>, Looks)
		SLATE_ARGUMENT(TFunction<void(const FString& /*race*/, bool /*female*/, const FString& /*face*/, const FString& /*hair*/)>, OnLook)  // show this one
		SLATE_ARGUMENT(TSharedPtr<FSlateBrush>, Figure)  // Race: the turning figure; none without graphics
		SLATE_ARGUMENT(TFunction<void(float)>, OnTurn)
		SLATE_ARGUMENT(TArray<FString>, Review)   // Review: the lines of the sheet
		SLATE_EVENT(FDetails, Details)
		SLATE_EVENT(FOnDone, OnDone)
		SLATE_EVENT(FOnEdit, OnEdit)              // Review: change one choice; Class: the questions, or Class for one's own
		SLATE_EVENT(FSimpleDelegate, OnBack)      // unbound: there is no way back
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Mouse) override;
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override;
	// Tests and keyboard: choose a row by index, or press OK.
	void Select(int32 Index);
	void Accept();
	// The next or the last face (0) or hair (1), round to the first.
	void NextLook(int32 Part, int32 By);
	void ChangeSex();
	const FString& Face() const { return Look[0]; }
	const FString& Hair() const { return Look[1]; }
	const FString& Chosen() const { return Selected; }

private:
	void Refresh();
	void FitLook();  // face and hair such as the race and sex have
	TSharedRef<SWidget> MakeDetails(const TArray<FString>& Lines) const;

	EAshChargenMenu Menu = EAshChargenMenu::None;
	TArray<FChoice> Choices;
	FString Selected, Look[2];
	TArray<FString> Have[2];
	bool bFemale = false;
	TFunction<TArray<FString>(const FString&, bool, int32)> Looks;
	TFunction<void(const FString&, bool, const FString&, const FString&)> OnLook;
	TFunction<void(float)> OnTurn;
	FDetails Details;
	FOnDone OnDone;
	FOnEdit OnEdit;
	FSimpleDelegate OnBack;
	TArray<TWeakPtr<SWidget>> Buttons;  // one for each choice
	TSharedPtr<SVerticalBox> ListBox, DetailBox;
	TSharedPtr<SWidget> FigureBox;
};

// The conversation window (remaster presentation, I): the speaker's lines on the left with topic hyperlinks, the
// topics the player can ask about on the right, choice buttons under the last line, and Goodbye. Plain Slate,
// driven by UAshDialogueSubsystem (AshDialogue.h), which owns the rules.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class SVerticalBox;
class ISlateStyle;

class ASHRUNTIME_API SAshDialogueWindow : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnTopic, const FString& /*topic*/);
	DECLARE_DELEGATE_OneParam(FOnChoice, int32 /*choice number*/);

	SLATE_BEGIN_ARGS(SAshDialogueWindow) {}
		SLATE_ARGUMENT(FString, SpeakerName)
		SLATE_ARGUMENT(TFunction<int32()>, Opinion)  // what the speaker thinks of the player, 0 to 100; none: not shown
		SLATE_EVENT(FOnTopic, OnTopic)      // a topic in the list or a hyperlink in the text
		SLATE_EVENT(FOnChoice, OnChoice)
		SLATE_EVENT(FSimpleDelegate, OnGoodbye)
		SLATE_EVENT(FOnTopic, OnService)    // Persuade, Barter, Training, Travel
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;  // X on the controller, E on the keyboard: straight to barter
	virtual bool SupportsKeyboardFocus() const override { return true; }
	bool bBarters = false;

	struct FLink { int32 Begin = 0, End = 0; FString Topic; };  // character offsets into Text
	// A line of the conversation: a heading (the topic asked; empty for a greeting) and the text with its links.
	void AddLine(const FString& Heading, const FString& Text, const TArray<FLink>& Links);
	// The links of the line added last, when what can be asked has changed. Nothing if another line followed.
	void Relink(const FString& Text, const TArray<FLink>& Links);
	void AddNote(const FString& Text);  // a line in another colour: "Your journal has been updated." and the like
	void SetTopics(const TArray<FString>& Topics);
	// Choice buttons (from the result script's Choice); empty clears them. Numbers are the script's choice values.
	void SetChoices(const TArray<TPair<FString, int32>>& Choices);
	// Goodbye forced by a script: only the Goodbye button remains.
	void SetGoodbyeOnly(bool bOnly);
	void SetServices(const TArray<FString>& Services);

	// "Disposition 45", and for a few seconds after a change "Disposition 52 (+7)". Empty when none is shown.
	FString OpinionText();

	static const ISlateStyle& Style();
	// Text with its links as rich text; the link style is looked up in the widget's own style set.
	static FString Markup(const FString& Text, const TArray<FLink>& Links, const TCHAR* LinkStyle = TEXT("AshLink"));
	static FString EscapeMarkup(const FString& S);

private:
	FOnTopic OnTopic;
	FOnChoice OnChoice;
	FSimpleDelegate OnGoodbye;
	void NoteOpinion();  // looks again, and remembers a change for a while
	TFunction<int32()> Opinion;
	int32 OpinionNow = -1, OpinionChange = 0;
	double OpinionUntil = 0;  // platform seconds
	FOnTopic OnService;
	TSharedPtr<SVerticalBox> ServiceBox;
	TSharedPtr<SScrollBox> Lines;
	TSharedPtr<class SRichTextBlock> LastLine;
	FString LastText;
	TSharedPtr<SVerticalBox> TopicBox;
	TSharedPtr<SVerticalBox> ChoiceBox;
	TArray<FString> CurrentTopics;
	bool bGoodbyeOnly = false;
	int32 ToEnd = 0;  // frames left in which to stay at the newest line (its height is known only once laid out)
};

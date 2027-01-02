#include "AshMessages.h"
#include "AshGamepad.h"
#include "AshOptions.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMessages, Log, All);

namespace
{
const FLinearColor PanelColour(0.04f, 0.03f, 0.02f, 0.85f);
const FLinearColor BorderText(0.87f, 0.78f, 0.6f, 1.f);  // parchment gold

TSharedRef<SWidget> Panel(TSharedRef<SWidget> Content, float Alpha = PanelColour.A)
{
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(PanelColour.CopyWithNewOpacity(Alpha))
		.Padding(FMargin(18.f, 12.f))
		[Content];
}

TSharedRef<STextBlock> Text(const FString& S, int32 Size = 16)
{
	return SNew(STextBlock)
		.Text(FText::FromString(S))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", Size))
		.ColorAndOpacity(BorderText)
		.AutoWrapText(true)
		.Justification(ETextJustify::Center);
}
}  // namespace

UAshMessageSubsystem* UAshMessageSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshMessageSubsystem>() : nullptr;
}

void UAshMessageSubsystem::EnsureOverlay()
{
	if (Overlay.IsValid() || !GEngine || !GEngine->GameViewport) return;
	TSharedRef<SOverlay> O = SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0, 0, 0, 120))
		[
			SNew(SBox).MaxDesiredWidth(720.f)[SAssignNew(ToastBox, SVerticalBox)]
		];
	Overlay = O;
	GEngine->GameViewport->AddViewportWidgetContent(O, 50);
}

// Key placeholders in message text: "^ActionActivate" and the like name a control (O: CharGen scripts). They become
// the key the player has set (AshOptions.h); unknown actions just lose the "^Action" prefix.
static FString ExpandActionKeys(const FString& In)
{
	static const TPair<const TCHAR*, const TCHAR*> Keys[] = {
		{TEXT("Activate"), TEXT("Activate")}, {TEXT("Journal"), TEXT("Journal")}, {TEXT("Jump"), TEXT("Jump")}, {TEXT("Run"), TEXT("Run")},
		{TEXT("MoveForward"), TEXT("Forward")}, {TEXT("MoveBack"), TEXT("Back")}, {TEXT("MoveLeft"), TEXT("Left")},
		{TEXT("MoveRight"), TEXT("Right")}, {TEXT("Forward"), TEXT("Forward")}, {TEXT("Back"), TEXT("Back")}, {TEXT("SlideLeft"), TEXT("Left")},
		{TEXT("SlideRight"), TEXT("Right")}, {TEXT("ReadyItem"), TEXT("Ready weapon")}, {TEXT("ReadyMagic"), TEXT("Cast")}, {TEXT("RestMenu"), TEXT("Rest")}};  // every ^Action name in the masters
	FString Out;
	int32 I = 0;
	while (I < In.Len())
	{
		if (In.Mid(I, 7).Equals(TEXT("^Action"), ESearchCase::IgnoreCase))
		{
			int32 J = I + 7;
			while (J < In.Len() && FChar::IsAlnum(In[J])) ++J;
			const FString Name = In.Mid(I + 7, J - I - 7);
			FString Key;
			for (const auto& K : Keys) if (Name.Equals(K.Key, ESearchCase::IgnoreCase)) Key = AshOptions::KeyName(K.Value);
			// On the controller the same actions have buttons.
			static const TPair<const TCHAR*, const TCHAR*> Pad[] = {{TEXT("Activate"), TEXT("Pad use")}, {TEXT("Journal"), TEXT("Pad journal")}, {TEXT("Jump"), TEXT("Pad jump")},
				{TEXT("Run"), TEXT("Pad always run")}, {TEXT("ReadyItem"), TEXT("Pad ready weapon")}, {TEXT("ReadyMagic"), TEXT("Pad cast")}, {TEXT("RestMenu"), TEXT("B, then Rest")}};
			if (AshPad::Active())
				for (const auto& K : Pad) if (Name.Equals(K.Key, ESearchCase::IgnoreCase)) Key = AshPad::Button(FCString::Strncmp(K.Value, TEXT("Pad "), 4) == 0 ? AshOptions::KeyName(K.Value) : FString(K.Value));
			Out += Key.IsEmpty() ? Name : Key;
			I = J;
			continue;
		}
		Out.AppendChar(In[I++]);
	}
	return Out;
}

void UAshMessageSubsystem::Show(const FString& RawText, const TArray<FString>& Buttons, const FString& Asker)
{
	const FString InText = ExpandActionKeys(RawText);
	UE_LOG(LogAshMessages, Display, TEXT("MessageBox \"%s\" (%d buttons)"), *InText, Buttons.Num());
	if (Buttons.Num() == 0)
	{
		Told = InText;
		Toasts.Add({InText, ToastSeconds});
		RebuildToasts();
		return;
	}
	Pressed.Remove(Asker);  // a new question: an old answer no longer counts
	Queue.Add({InText, Buttons, nullptr, Asker});
	if (!Modal.IsValid()) OpenNextModal();
}

void UAshMessageSubsystem::ShowWithCallback(const FString& RawText, const TArray<FString>& Buttons, TFunction<void(int32)> OnAnswer)
{
	const FString InText = ExpandActionKeys(RawText);
	UE_LOG(LogAshMessages, Display, TEXT("MessageBox \"%s\" (%d buttons, game)"), *InText, Buttons.Num());
	Queue.Add({InText, Buttons.Num() ? Buttons : TArray<FString>{TEXT("Ok")}, MoveTemp(OnAnswer)});
	if (!Modal.IsValid()) OpenNextModal();
}

void UAshMessageSubsystem::RebuildToasts()
{
	EnsureOverlay();
	if (!ToastBox.IsValid()) return;
	ToastBox->ClearChildren();
	for (const FToast& T : Toasts)
		ToastBox->AddSlot().AutoHeight().Padding(0, 3)[Panel(Text(T.Text))];
}

void UAshMessageSubsystem::OpenNextModal()
{
	if (Queue.Num() == 0 || !GEngine || !GEngine->GameViewport) return;
	const FPending P = Queue[0];
	Queue.RemoveAt(0);
	ModalAsker = P.Asker;
	ModalButtons = P.Buttons;
	ModalText = P.Text;
	ModalAnswer = P.OnAnswer;
	TSharedRef<SVerticalBox> Buttons = SNew(SVerticalBox);
	for (int32 I = 0; I < P.Buttons.Num(); ++I)
		Buttons->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SButton)
				.HAlign(HAlign_Center)
				.ButtonColorAndOpacity(FLinearColor(0.25f, 0.2f, 0.14f, 1.f))
				.OnClicked_Lambda([this, I]() { Answer(I); return FReply::Handled(); })
				[Text(P.Buttons[I], 15)]
		];
	TSharedRef<SWidget> M = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).MaxDesiredWidth(560.f)
			[
				Panel(SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Text(P.Text)]
					+ SVerticalBox::Slot().AutoHeight()[Buttons], 0.98f)
			]
		];
	Modal = M;
	CancelButton = P.Buttons.IndexOfByPredicate([](const FString& B) { return B == TEXT("Continue") || B == TEXT("Cancel") || B == TEXT("Back"); });
	GEngine->GameViewport->AddViewportWidgetContent(M, 85);
	AshPad::Menu(M, 85);
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PC->SetShowMouseCursor(true);
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(M);
		PC->SetInputMode(Mode);
	}
}

bool UAshMessageSubsystem::Cancel()
{
	if (!Modal.IsValid() || !ModalAnswer || CancelButton == INDEX_NONE) return false;
	Answer(CancelButton);
	return true;
}

void UAshMessageSubsystem::Answer(int32 Index)
{
	UE_LOG(LogAshMessages, Display, TEXT("MessageBox button %d"), Index);
	TFunction<void(int32)> Callback = MoveTemp(ModalAnswer);
	ModalAnswer = nullptr;
	if (!Callback) Pressed.Add(ModalAsker, Index);
	if (Modal.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Modal.ToSharedRef());
	Modal.Reset();
	if (Callback) Callback(Index);
	if (Queue.Num() > 0) { OpenNextModal(); return; }
	if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController())
	{
		AshPad::Restore(PC->GetGameInstance());
	}
}

void UAshMessageSubsystem::Clear()
{
	if (Modal.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Modal.ToSharedRef());
	Modal.Reset();
	ModalAnswer = nullptr;
	Pressed.Reset();
	Queue.Reset();
	Toasts.Reset();
	RebuildToasts();
}

int32 UAshMessageSubsystem::TakeButtonPressed(const FString& Asker)
{
	int32 P = -1;
	Pressed.RemoveAndCopyValue(Asker, P);
	return P;
}

void UAshMessageSubsystem::Tick(float DeltaTime)
{
	if (Toasts.Num() == 0) return;
	bool bChanged = false;
	for (int32 I = Toasts.Num() - 1; I >= 0; --I)
		if ((Toasts[I].Remaining -= DeltaTime) <= 0.f) { Toasts.RemoveAt(I); bChanged = true; }
	if (bChanged) RebuildToasts();
}

void UAshMessageSubsystem::Deinitialize()
{
	if (GEngine && GEngine->GameViewport)
	{
		if (Overlay.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
		if (Modal.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(Modal.ToSharedRef());
	}
	Overlay.Reset();
	Modal.Reset();
	ToastBox.Reset();
	Super::Deinitialize();
}

// Ash.Message "text" ["button" ...]: show a message box. Ash.Button: answer the open box with button N (tests).
static FAutoConsoleCommandWithWorldAndArgs GAshMessageCmd(TEXT("Ash.Message"), TEXT("Ash.Message <text, _ for spaces> [buttons...]: show a message, or a box with these buttons"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() == 0) return;
		if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(World))
			M->Show(Args[0].Replace(TEXT("_"), TEXT(" ")), TArray<FString>(Args.GetData() + 1, Args.Num() - 1));
	}));
static FAutoConsoleCommandWithWorldAndArgs GAshButtonCmd(TEXT("Ash.Button"), TEXT("Ash.Button <index>: click a button (from 0) of the open message box"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAshMessageSubsystem* M = UAshMessageSubsystem::Get(World);
		if (M && M->IsMenuMode()) M->Answer(Args.Num() ? FCString::Atoi(*Args[0]) : 0);
	}));

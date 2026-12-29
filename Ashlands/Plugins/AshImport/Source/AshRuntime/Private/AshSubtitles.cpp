// What people say aloud, to be read (UAshVoiceSubsystem): the speaker's name and the words, under the view, gone when
// the voice ends. A voice also ends with its speaker's life.
#include "AshVoice.h"

#include "AshCombatComponent.h"
#include "AshOptions.h"
#include "AshReference.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
constexpr double kSubtitleNear = 2000.0;  // cm: words said unasked further off are not shown (AshChatter's earshot)
constexpr int32 kMost = 3;        // lines at once
}  // namespace

void UAshVoiceSubsystem::SayUnasked(UAshReferenceComponent* Speaker, const FString& SoundPath, const FString& Words)
{
	Say(Speaker, SoundPath, FString());
	if (!Speaker) return;
	FSpeech& S = Speaking.FindOrAdd(Speaker->Key());
	S.Words = Words;
	S.bUnasked = true;
	S.ReadUntil = FPlatformTime::Seconds() + FMath::Max(1.5, Words.Len() / 15.0);
}

TArray<FString> UAshVoiceSubsystem::Subtitles() const
{
	TArray<const FSpeech*> Now;
	const APawn* Player = UGameplayStatics::GetPlayerPawn(GetGameInstance(), 0);
	for (const auto& [Key, S] : Speaking)
	{
		if (S.Words.IsEmpty()) continue;
		if (S.bAudible ? !S.Audio.IsValid() || !S.Audio->IsPlaying() : FPlatformTime::Seconds() >= S.ReadUntil) continue;
		if (S.bUnasked)
		{
			const AActor* Body = S.Who.IsValid() ? S.Who->GetOwner() : nullptr;
			if (!AshOptions::Subtitles() || !Body || !Player || FVector::Dist(Body->GetActorLocation(), Player->GetActorLocation()) > kSubtitleNear) continue;
		}
		// Words of a script that cannot be heard are shown whatever the option says: they may matter.
		else if (!AshOptions::Subtitles() && S.bAudible && AshOptions::VoiceVolume() > 0.f) continue;
		Now.Add(&S);
	}
	Now.Sort([](const FSpeech& A, const FSpeech& B) { return A.Began < B.Began; });
	TArray<FString> Out;
	for (int32 I = FMath::Max(0, Now.Num() - kMost); I < Now.Num(); ++I)
		Out.Add(Now[I]->Name.IsEmpty() ? Now[I]->Words : Now[I]->Name + TEXT(": ") + Now[I]->Words);
	return Out;
}

void UAshVoiceSubsystem::Tick(float)
{
	for (auto& [Key, S] : Speaking)
	{
		if (!S.bAlive || !S.Who.IsValid() || !S.Who->GetOwner()) continue;
		const UAshCombatComponent* Body = S.Who->GetOwner()->FindComponentByClass<UAshCombatComponent>();
		if (!Body || !Body->IsDead()) continue;
		if (S.Audio.IsValid()) S.Audio->Stop();
		S.Words.Reset();
		S.EndTime = 0;
		S.bAlive = false;
	}
	ShowSubtitles();
}

void UAshVoiceSubsystem::ShowSubtitles()
{
	const TArray<FString> Now = Subtitles();
	if (Now == Shown || !GEngine || !GEngine->GameViewport) return;
	Shown = Now;
	if (!Overlay.IsValid())
	{
		// Above the messages, which stand lower down. It never takes the mouse.
		TSharedRef<SOverlay> O = SNew(SOverlay).Visibility(EVisibility::HitTestInvisible)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0, 0, 0, 230))
			[
				SNew(SBox).MaxDesiredWidth(860.f)[SAssignNew(Lines, SVerticalBox)]
			];
		Overlay = O;
		GEngine->GameViewport->AddViewportWidgetContent(O, 49);
	}
	Lines->ClearChildren();
	for (const FString& L : Shown)
		Lines->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0, 2)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.55f))
			.Padding(FMargin(12.f, 5.f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(L))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 16))
				.ColorAndOpacity(FLinearColor(0.95f, 0.92f, 0.84f, 1.f))
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
			]
		];
}

void UAshVoiceSubsystem::Deinitialize()
{
	if (Overlay.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
	Overlay.Reset();
	Lines.Reset();
	Super::Deinitialize();
}

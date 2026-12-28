#include "AshFade.h"

#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
constexpr float kOut = 0.7f, kHold = 0.8f, kIn = 0.9f;  // seconds
constexpr int32 kFadeZ = 600;  // over every window

enum class EFade : uint8 { None, Out, Hold, In };
struct FFade
{
	EFade Phase = EFade::None;
	float Dark = 0.f, Held = 0.f;
	FString Words;
	TFunction<FString()> AtBlack;
	TFunction<void()> After;
	TWeakObjectPtr<UGameInstance> GI;
	TWeakPtr<SWidget> Screen;
	FTSTicker::FDelegateHandle Ticker;
} Fade;

void EndFade()
{
	if (const TSharedPtr<SWidget> S = Fade.Screen.Pin(); S && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(S.ToSharedRef());
	Fade.Screen.Reset();
	Fade.Phase = EFade::None;
	Fade.Dark = 0.f;
	Fade.Ticker.Reset();
}

bool TickFade(float Dt)
{
	if (!Fade.GI.IsValid()) { Fade.AtBlack = nullptr; Fade.After = nullptr; EndFade(); return false; }
	Dt = FMath::Min(Dt, 0.1f);  // a slow frame does not skip it
	if (Fade.Phase == EFade::Out && (Fade.Dark = FMath::Min(1.f, Fade.Dark + Dt / kOut)) >= 1.f)
	{
		Fade.Phase = EFade::Hold;
		Fade.Held = 0.f;
		const TFunction<FString()> Do = MoveTemp(Fade.AtBlack);
		Fade.AtBlack = nullptr;
		if (Do) Fade.Words = Do();
	}
	else if (Fade.Phase == EFade::Hold && (Fade.Held += Dt) >= kHold) Fade.Phase = EFade::In;
	else if (Fade.Phase == EFade::In && (Fade.Dark = FMath::Max(0.f, Fade.Dark - Dt / kIn)) <= 0.f)
	{
		const TFunction<void()> Then = MoveTemp(Fade.After);
		Fade.After = nullptr;
		EndFade();
		if (Then) Then();
		return false;
	}
	return true;
}
}  // namespace

void AshFade::Through(UGameInstance* GI, TFunction<FString()> AtBlack, TFunction<void()> After)
{
	if (!GI || HoldsInput()) return;
	if (Fade.Phase == EFade::In && Fade.After)  // the last one's ending does not get lost
	{
		const TFunction<void()> Then = MoveTemp(Fade.After);
		Fade.After = nullptr;
		Then();
	}
	Fade.GI = GI;
	Fade.AtBlack = MoveTemp(AtBlack);
	Fade.After = MoveTemp(After);
	Fade.Words.Reset();
	Fade.Phase = EFade::Out;
	if (!Fade.Screen.IsValid() && GEngine && GEngine->GameViewport)
	{
		const TSharedRef<SWidget> S = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).HAlign(HAlign_Center).VAlign(VAlign_Center)
			.BorderBackgroundColor_Lambda([]() { return FLinearColor(0, 0, 0, Fade.Dark); })
			[
				SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Regular", 20)).Text_Lambda([]() { return FText::FromString(Fade.Words); })
				.ColorAndOpacity_Lambda([]() { return FSlateColor(FLinearColor(0.93f, 0.84f, 0.62f, Fade.Dark)); })
			];
		S->SetVisibility(EVisibility::HitTestInvisible);
		S->SetRenderTransformPivot(FVector2D(0.5, 0.5));
		S->SetRenderTransform(FSlateRenderTransform(FScale2D(1.02f)));  // over the edges: rounding left a thin line at the bottom
		GEngine->GameViewport->AddViewportWidgetContent(S, kFadeZ);
		Fade.Screen = S;
	}
	if (!Fade.Ticker.IsValid()) Fade.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickFade));
}

bool AshFade::HoldsInput() { return Fade.Phase == EFade::Out || Fade.Phase == EFade::Hold; }
float AshFade::Darkness() { return Fade.Dark; }

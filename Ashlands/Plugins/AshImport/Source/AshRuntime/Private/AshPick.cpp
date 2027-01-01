#include "AshPick.h"

#include "AshCombat.h"
#include "AshGamepad.h"
#include "AshInventory.h"
#include "AshMessages.h"
#include "AshStealth.h"
#include "AshTone.h"
#include "AshWear.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"
#include "ash/items/Craft.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshPick, Log, All);

namespace
{
constexpr int32 kPickZ = 60;      // under every window
constexpr float kFarthest = 90.f;  // degrees to either side
constexpr float kEase = 2.2f;      // seconds of holding still that clear a trap

struct FHands
{
	bool bOpen = false;
	AshPick::FWork Work;
	TWeakObjectPtr<UGameInstance> GI;
	TSharedPtr<SWidget> Widget;
	FVector Stood = FVector::ZeroVector;
	float Health = 0.f;
	float WatchIn = 0.4f;          // until the next look whether somebody sees it
	float WasOut = 0.f;            // how far the stick was pushed a moment ago
	float At = 0.f, Want = 0.f;    // where the pick points, degrees; a probe: -90 to 90 for the needle
	float Turn = 0.f, Strain = 0.f, Slip = 0.f, Time = 0.f;
	float Push = 0.f, Phase = 0.f;  // a needle that will not stay
	bool bLeft = false, bRight = false, bTurn = false, bByStick = false;
	int32 Uses = 0;
	float TestTurn = 0.f;
	bool bSlipped = false;         // once, on this lock
	float Felt = 0.f;              // how long the pick has trembled
	bool bSteady = false;          // tests: a hand that never shakes
} Hands;

FString Name(UGameInstance* GI)
{
	const UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	return Inv ? Inv->DisplayName(Hands.Work.ToolId) : FString();
}

class SAshPick : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshPick) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&) { SetCanTick(false); SetVisibility(EVisibility::HitTestInvisible); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1, 1); }
	virtual bool ComputeVolatility() const override { return true; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		if (!Hands.bOpen || !Hands.GI.IsValid()) return Layer;
		static const auto Circle = [](const FLinearColor& Line, float Thick)
		{
			FSlateBrush B;
			B.DrawAs = ESlateBrushDrawType::RoundedBox;
			B.TintColor = FLinearColor::White;
			B.OutlineSettings = FSlateBrushOutlineSettings(Line, Thick);
			B.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
			return B;
		};
		static const FSlateBrush Plate = Circle(FLinearColor(0.42f, 0.34f, 0.2f), 5.f), Core = Circle(FLinearColor(0.62f, 0.52f, 0.32f), 2.5f), Hole = Circle(FLinearColor::Transparent, 0.f);
		const FVector2f Size(G.GetLocalSize());
		const float R = FMath::Min(Size.X, Size.Y) * 0.15f;
		const FVector2f Mid(Size.X * 0.5f, Size.Y * 0.52f);
		const auto Disc = [&](const FVector2f& At, float W, const FSlateBrush* B, const FLinearColor& C, int32 L)
		{
			FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(FVector2f(W, W), FSlateLayoutTransform(At - FVector2f(W * 0.5f))), B, ESlateDrawEffect::None, C);
		};
		const auto Line = [&](TArray<FVector2f> P, const FLinearColor& C, float Thick, int32 L)
		{
			FSlateDrawElement::MakeLines(Out, L, G.ToPaintGeometry(), MoveTemp(P), ESlateDrawEffect::None, C, true, Thick);
		};
		const auto Text = [&](float Y, const FString& S, int32 Points, const FLinearColor& C)
		{
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", Points);
			const FVector2f W(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(S, Font));
			const FVector2f At(Mid.X - W.X * 0.5f, Y);
			FSlateDrawElement::MakeText(Out, Layer + 7, G.ToPaintGeometry(W, FSlateLayoutTransform(At + FVector2f(1.5f, 1.5f))), S, Font, ESlateDrawEffect::None, FLinearColor(0, 0, 0, 0.8f));
			FSlateDrawElement::MakeText(Out, Layer + 8, G.ToPaintGeometry(W, FSlateLayoutTransform(At)), S, Font, ESlateDrawEffect::None, C);
		};
		const auto Way = [](float Degrees) { const float A = FMath::DegreesToRadians(Degrees); return FVector2f(FMath::Sin(A), -FMath::Cos(A)); };
		const auto Arc = [&](float From, float To, float Radius, const FLinearColor& C, float Thick, int32 L)
		{
			TArray<FVector2f> P;
			for (int32 I = 0; I <= 24; ++I) P.Add(Mid + Way(FMath::Lerp(From, To, I / 24.f)) * Radius);
			Line(MoveTemp(P), C, Thick, L);
		};
		const FLinearColor Ink(0.93f, 0.86f, 0.68f), Dim(0.7f, 0.64f, 0.52f), Steel(0.8f, 0.82f, 0.86f), Shade(0.f, 0.f, 0.f, 0.6f);
		const float Tremble = Hands.Work.bTells && Hands.Felt > 0.f ? 0.5f : 0.f;
		const float Shaking = Tremble * 1.8f * FMath::Sin(Hands.Time * 90.f) + FMath::Clamp(Hands.Strain, 0.f, 1.f) * 1.8f * FMath::Sin(Hands.Time * 70.f);
		Disc(Mid, R * 2.f, &Plate, FLinearColor(0.045f, 0.037f, 0.026f, 0.94f), Layer);
		if (!Hands.Work.bTrap)
		{
			Disc(Mid, R * 1.25f, &Core, FLinearColor(0.13f, 0.105f, 0.065f, 1.f), Layer + 1);
			// The keyhole goes round with the lock.
			const float Round = Hands.Turn * 90.f + Shaking;
			const FVector2f Down = -Way(Round);
			Disc(Mid - Down * R * 0.08f, R * 0.3f, &Hole, FLinearColor(0.005f, 0.004f, 0.003f), Layer + 2);
			Line({Mid, Mid + Down * R * 0.42f}, FLinearColor(0.005f, 0.004f, 0.003f), R * 0.13f, Layer + 2);
			Line({Mid + Down * R * 0.3f, Mid + Down * R * 1.35f}, Shade, 9.f, Layer + 3);
			Line({Mid + Down * R * 0.3f, Mid + Down * R * 1.35f}, FLinearColor(0.55f, 0.5f, 0.42f), 6.f, Layer + 4);
			const FVector2f Up = Way(Hands.At + Shaking * 1.5f);
			Line({Mid, Mid + Up * R * 1.55f}, Shade, 7.f, Layer + 4);
			Line({Mid, Mid + Up * R * 1.55f}, Steel, 4.f, Layer + 5);
			Line({Mid + Up * R * 1.15f, Mid + Up * R * 1.6f}, FLinearColor(0.35f, 0.22f, 0.12f), 10.f, Layer + 6);
			Arc(-kFarthest, kFarthest, R * 1.08f, FLinearColor(0.42f, 0.34f, 0.2f, 0.5f), 2.f, Layer + 1);
			if (Hands.Work.bSide && Hands.bSlipped) Arc(Hands.Work.Spot < 0.f ? -kFarthest : 0.f, Hands.Work.Spot < 0.f ? 0.f : kFarthest, R * 1.08f, FLinearColor(0.45f, 0.75f, 0.4f, 0.7f), 4.f, Layer + 2);
		}
		else
		{
			// The needle, and between which marks it should stay.
			Arc(-kFarthest, kFarthest, R * 0.8f, Dim * 0.6f, 3.f, Layer + 1);
			Arc(-Hands.Work.Half * 2.f, Hands.Work.Half * 2.f, R * 0.8f, FLinearColor(0.45f, 0.75f, 0.4f), 7.f, Layer + 2);
			const FVector2f Up = Way(Hands.At + Shaking);
			Line({Mid, Mid + Up * R * 0.85f}, Shade, 7.f, Layer + 3);
			Line({Mid, Mid + Up * R * 0.85f}, Steel, 4.f, Layer + 4);
			Disc(Mid, R * 0.24f, &Core, FLinearColor(0.13f, 0.105f, 0.065f, 1.f), Layer + 5);
			if (Hands.Turn > 0.f) Arc(0.f, 360.f * Hands.Turn, R * 1.07f, FLinearColor(0.45f, 0.75f, 0.4f), 6.f, Layer + 2);
		}
		if (Hands.Strain > 0.02f) Arc(-90.f, -90.f + 180.f * FMath::Min(1.f, Hands.Strain), R * 1.16f, FLinearColor(0.95f, 0.35f, 0.2f, 0.9f), 4.f, Layer + 3);
		Text(Mid.Y - R * 2.1f, Hands.Work.Title, 16, Ink);
		Text(Mid.Y + R * 1.5f, FString::Printf(TEXT("%s, %d %s"), *Name(Hands.GI.Get()), Hands.Uses, Hands.Uses == 1 ? TEXT("use left") : TEXT("uses left")), 13, Ink);
		const bool bPad = AshPad::Active();
		Text(Mid.Y + R * 1.5f + 28.f, Hands.Work.bTrap
			? bPad ? AshPad::Say(TEXT("Hold RT: ease the spring    Left stick: keep the probe between the marks    B: leave it")) : FString(TEXT("Hold left button: ease the spring    Mouse: keep the probe between the marks    Esc: leave it"))
			: bPad ? AshPad::Say(TEXT("Left stick: the pick    RT: turn the lock    B: leave it")) : FString(TEXT("Mouse: the pick    Left button: turn the lock    Esc: leave it")), 11, Dim);
		return Layer + 9;
	}
};

void Shut()
{
	if (Hands.Widget && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Hands.Widget.ToSharedRef());
	Hands = FHands();
}

int32 UsesLeft()
{
	int32 Left = 0, Most = 0;
	return Hands.GI.IsValid() && AshWear::Uses(Hands.GI.Get(), Hands.Work.ToolId, Left, Most) ? Left : 0;
}

// One use gone. False: that was the last there is, and the hands are off.
bool Spend()
{
	UGameInstance* GI = Hands.GI.Get();
	Hands.Work.ToolId = AshWear::Spend(GI, Hands.Work.ToolId);
	if (Hands.Work.ToolId.IsEmpty() && Hands.Work.Again) Hands.Work.ToolId = Hands.Work.Again();
	Hands.Uses = UsesLeft();
	return !Hands.Work.ToolId.IsEmpty();
}

void Finish(bool bWell)
{
	const TFunction<void()> Then = bWell ? Hands.Work.Done : Hands.Work.Failed;
	Shut();
	UE_LOG(LogAshPick, Display, TEXT("It %s"), bWell ? TEXT("gives") : TEXT("goes wrong"));
	if (Then) Then();
}
}  // namespace

bool AshPick::Begin(UGameInstance* GI, FWork Work)
{
	if (!GI || !GI->GetWorld() || Hands.bOpen) return false;
	APlayerController* PC = GI->GetFirstLocalPlayerController();
	if (!PC || !PC->GetPawn()) return false;
	UAshCombatSubsystem* Cb = GI->GetSubsystem<UAshCombatSubsystem>();
	Hands = FHands();
	Hands.bOpen = true;
	Hands.GI = GI;
	Hands.Work = MoveTemp(Work);
	Hands.Stood = PC->GetPawn()->GetActorLocation();
	Hands.Health = Cb ? Cb->PlayerStats().health : 0.f;
	Hands.Phase = FMath::FRand() * 10.f;
	Hands.Uses = UsesLeft();
	PC->FlushPressedKeys();  // whoever came running stands still
	if (GEngine && GEngine->GameViewport)
	{
		Hands.Widget = SNew(SAshPick);
		GEngine->GameViewport->AddViewportWidgetContent(Hands.Widget.ToSharedRef(), kPickZ);
	}
	UE_LOG(LogAshPick, Display, TEXT("%s: %.1f degrees to either side, %.1f s"), *Hands.Work.Title, Hands.Work.Half, Hands.Work.Strain);
	return true;
}

void AshPick::Leave() { if (Hands.bOpen) Shut(); }
bool AshPick::IsOpen() { return Hands.bOpen; }
FString AshPick::Said() { return !Hands.bOpen ? TEXT("no") : Hands.Work.bTrap ? TEXT("trap") : TEXT("lock"); }
float AshPick::Spot() { return Hands.Work.Spot; }
float AshPick::Turned() { return Hands.Turn; }
float AshPick::Points() { return Hands.At; }

bool AshPick::Key(const FKey& K, bool bDown)
{
	if (!Hands.bOpen) return false;
	if (K == EKeys::A || K == EKeys::Left || K == EKeys::Gamepad_DPad_Left) Hands.bLeft = bDown;
	else if (K == EKeys::D || K == EKeys::Right || K == EKeys::Gamepad_DPad_Right) Hands.bRight = bDown;
	else if (K == EKeys::W || K == EKeys::Up || K == EKeys::SpaceBar || K == EKeys::LeftMouseButton || K == EKeys::Gamepad_RightTrigger) Hands.bTurn = bDown;
	else if (bDown && (K == EKeys::Escape || K == EKeys::S || K == EKeys::RightMouseButton || K == EKeys::Gamepad_FaceButton_Right)) Shut();
	return true;
}

void AshPick::MouseMoved(float By)
{
	if (!Hands.bOpen || AshPad::Active()) return;  // a mouse that lies there while a controller is in the hands
	Hands.bByStick = false;
	if (Hands.Work.bTrap) Hands.Push += By * 0.35f;
	else Hands.Want = FMath::Clamp(Hands.Want + By * 0.25f, -kFarthest, kFarthest);
}

void AshPick::Tick(float DeltaTime)
{
	if (!Hands.bOpen) return;
	UGameInstance* GI = Hands.GI.Get();
	const APlayerController* PC = GI ? GI->GetFirstLocalPlayerController() : nullptr;
	const APawn* P = PC ? PC->GetPawn() : nullptr;
	if (P && UGameplayStatics::IsGamePaused(P)) return;
	UAshCombatSubsystem* Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
	// A blow, a shove or another room, and the hands are off it.
	if (!P || !Cb || Cb->IsPlayerDead() || !Hands.Work.At.IsValid() || Cb->PlayerStats().health < Hands.Health - 0.5f || FVector::Dist(P->GetActorLocation(), Hands.Stood) > 80.0) { Shut(); return; }
	Hands.Health = Cb->PlayerStats().health;
	Hands.Time += DeltaTime;
	if (Hands.Work.Watched && (Hands.WatchIn -= DeltaTime) <= 0.f)
	{
		Hands.WatchIn = 0.7f;
		if (Hands.Work.Watched()) Hands.Work.Watched = nullptr;
	}
	const FVector2D Stick = AshPad::LeftStick();
	const float Press = FMath::Max3(Hands.bTurn ? 1.f : 0.f, FMath::Max(0.f, AshPad::Triggers()), Hands.TestTurn);
	const float Keys = (Hands.bRight ? 1.f : 0.f) - (Hands.bLeft ? 1.f : 0.f);
	if (Hands.Work.bTrap)
	{
		// It leans further the further it leans, and never quite stands still; the hand holds against it.
		const float Lean = FMath::Sin(Hands.Time * 1.9f + Hands.Phase) + 0.7f * FMath::Sin(Hands.Time * 3.1f + Hands.Phase * 2.f);
		Hands.At += ((Hands.At * 0.9f + Lean * 26.f / FMath::Max(0.7f, Hands.Work.Strain)) * Press + (float(Stick.X) + Keys) * 110.f) * DeltaTime + Hands.Push;
		Hands.Push = 0.f;
		if (Hands.bSteady) Hands.At = 0.f;
		if (FMath::Abs(Hands.At) >= kFarthest) { Spend(); Finish(false); return; }
		const bool bWithin = FMath::Abs(Hands.At) <= Hands.Work.Half * 2.f;
		Hands.Strain = bWithin ? 0.f : FMath::Abs(Hands.At) / kFarthest;
		if (Press > 0.3f && bWithin) Hands.Turn += DeltaTime / kEase;
		if (!bWithin && Press > 0.f) AshPad::Shake(0.3f * Hands.Strain, 0.1f);
		if (Hands.Turn >= 1.f) { Spend(); Finish(true); }
		return;
	}
	// As far to the side as the stick is pushed: along its rim the pick points where the stick does, and half way to the right is a third of the way.
	// It went by the angle alone, and only of the upper half: whoever pushed level or a little down had it run to the very end (the owner, 1 January 2027).
	// A stick let go springs back; the pick stays.
	const float Out = float(Stick.Size());
	const bool bSprings = Out < Hands.WasOut - 3.f * DeltaTime;
	Hands.WasOut = Out;
	if (Out > 0.2f && !bSprings) Hands.Want = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(Stick.X), -1.f, 1.f))), -kFarthest, kFarthest);
	Hands.Want = FMath::Clamp(Hands.Want + Keys * 45.f * DeltaTime, -kFarthest, kFarthest);
	Hands.Slip = FMath::Max(0.f, Hands.Slip - DeltaTime);
	// Under load the pick stays where it is.
	if (Press < 0.1f || Hands.Turn < 0.02f) Hands.At = FMath::FInterpConstantTo(Hands.At, Hands.Want, DeltaTime, 260.f);
	const float Gives = ash::items::lockGives(Hands.At - Hands.Work.Spot, Hands.Work.Half);
	const float To = Hands.Slip > 0.f ? 0.f : Press * FMath::Min(Gives, 1.f);
	Hands.Turn = FMath::FInterpConstantTo(Hands.Turn, To, DeltaTime, To > Hands.Turn ? 1.7f : 4.f);
	if (Hands.Turn >= 0.999f && Gives >= 1.f) { Spend(); Finish(true); return; }
	const bool bForced = Press > Gives + 0.02f && Hands.Turn >= Gives - 0.01f && Hands.Slip <= 0.f;
	Hands.Felt = bForced ? Hands.Felt + DeltaTime : 0.f;
	const bool bOnlyFelt = bForced && Hands.Work.bTells && Hands.Felt < 0.45f;  // trembling, no harm yet
	Hands.Strain = bOnlyFelt ? Hands.Strain : bForced ? Hands.Strain + DeltaTime * Press / Hands.Work.Strain : FMath::Max(0.f, Hands.Strain - DeltaTime * 1.5f);
	if (bForced) AshPad::Shake(0.15f + 0.35f * Hands.Strain, 0.1f);
	if (Hands.Strain < 1.f) return;
	// It slips: a use gone, the lock springs back, and that can be heard.
	Hands.Strain = 0.f;
	Hands.Slip = 0.45f;
	Hands.bSlipped = true;
	AshTone::PlayAlways(GI, TEXT("Open Lock Fail"));
	if (UAshCombatSubsystem* Loud = GI->GetSubsystem<UAshCombatSubsystem>()) Loud->MakeNoise(450.f);
	if (Spend()) return;
	if (UAshMessageSubsystem* M = UAshMessageSubsystem::Get(P)) M->Show(TEXT("That was your last pick."));
	Shut();
}

// Ash.Hands <degrees> <0-1>: put the pick there and turn so hard; Ash.Hands steady: a probe that does not shake (tests).
static FAutoConsoleCommand GAshHandsCmd(TEXT("Ash.Hands"), TEXT("Ash.Hands <degrees> <0-1> | away | steady | leave: work the lock in hand (tests)"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		if (!Hands.bOpen || !A.Num()) return;
		if (A[0] == TEXT("leave")) { Shut(); return; }
		if (A[0] == TEXT("away")) { Hands.Want = Hands.At = Hands.Work.Spot > 0.f ? -kFarthest : kFarthest; Hands.TestTurn = 1.f; return; }  // as wrong as can be
		if (A[0] == TEXT("steady")) { Hands.bSteady = true; Hands.TestTurn = 1.f; return; }
		Hands.Want = Hands.At = FCString::Atof(*A[0]);
		Hands.TestTurn = A.Num() > 1 ? FCString::Atof(*A[1]) : 0.f;
	}));

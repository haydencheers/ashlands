#include "AshWheel.h"
#include "AshAssets.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshFilm.h"
#include "AshGamepad.h"
#include "AshInventory.h"
#include "AshMagic.h"
#include "AshOptions.h"
#include "AshQuickKeys.h"
#include "AshReference.h"
#include "AshScripts.h"

#include "Styling/SlateBrush.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SLeafWidget.h"
#include "ash/esm/WorldDatabase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshWheel, Log, All);

namespace
{
constexpr float kHold = 0.18f;    // s: shorter is a tap
constexpr float kForget = 0.35f;  // s after the stick is let go until nothing is pointed at
constexpr int32 kPlaces = 8;
constexpr int32 kWheelZ = 505;    // over every window, under the fade

struct FWheel
{
	bool bPressed = false, bOpen = false, bPutting = false, bWasPaused = false;
	double Since = 0.0, Pointing = 0.0;
	int32 At = 0;
	bool bByMouse = false;
	FVector2D Mouse = FVector2D::ZeroVector;
	TSharedPtr<SWidget> Widget;
} Wheel;

struct FPlace { FString Name, Note; const FSlateBrush* Picture = nullptr; bool bSet = false, bInUse = false, bGone = false; };

// The pictures stay as long as the game runs: a few dozen small ones.
const FSlateBrush* WheelPicture(UGameInstance* GI, const std::string& Icon)
{
	static TMap<FString, TPair<TSharedPtr<FSlateBrush>, TStrongObjectPtr<UTexture2D>>> Known;
	const FString Key = UTF8_TO_TCHAR(Icon.c_str());
	if (Icon.empty() || !FApp::CanEverRender()) return nullptr;
	if (const auto* Found = Known.Find(Key); Found && Found->Value.IsValid()) return Found->Key.Get();
	UAshAssetSubsystem* Assets = GI->GetSubsystem<UAshAssetSubsystem>();
	UTexture2D* T = Assets ? Assets->Icon(Icon) : nullptr;
	if (!T) return nullptr;
	const TSharedPtr<FSlateBrush> B = MakeShared<FSlateBrush>();
	B->SetResourceObject(T);
	B->ImageSize = FVector2D(32, 32);
	Known.Add(Key, {B, TStrongObjectPtr<UTexture2D>(T)});
	return B.Get();
}

FPlace PlaceAt(UGameInstance* GI, int32 Number)
{
	FPlace Out;
	const UAshReferenceState* State = GI->GetSubsystem<UAshReferenceState>();
	const FString* What = State ? State->QuickKeys.Find(Number) : nullptr;
	const UAshScriptSubsystem* Sc = GI->GetSubsystem<UAshScriptSubsystem>();
	UAshInventorySubsystem* Inv = GI->GetSubsystem<UAshInventorySubsystem>();
	const UAshMagicSubsystem* Mg = GI->GetSubsystem<UAshMagicSubsystem>();
	if (!What || !Sc || !Sc->World() || !Inv || !Mg) return Out;
	Out.bSet = true;
	Out.Name = AshQuickKeys::NameOf(GI, *What);
	FString Id = *What;
	if (Id.RemoveFromStart(TEXT("spell:")))
	{
		const ash::esm::SpellData* Sp = Sc->World()->findSpell(TCHAR_TO_UTF8(*Id));
		if (Sp && !Sp->effects.empty())
			if (const auto& All = Sc->World()->magicEffects(); size_t(Sp->effects[0].effect) < All.size()) 
			{
				// The record names the small picture, 16 x 16; beside it lies one of 32 x 32, its name begun with b_.
				const std::string& Small = All[size_t(Sp->effects[0].effect)].icon;
				const size_t Name = Small.find_last_of("\\/") + 1;  // 0 without a folder
				Out.Picture = WheelPicture(GI, Small.substr(0, Name) + "b_" + Small.substr(Name));
				if (!Out.Picture) Out.Picture = WheelPicture(GI, Small);
			}
		Out.bGone = !Mg->Knows(Id);
		Out.bInUse = Mg->GetSelected().Equals(Id, ESearchCase::IgnoreCase);
		if (Sp && Sp->type == ash::magic::kSpell) Out.Note = FString::Printf(TEXT("%d magicka"), Sp->cost);
		return Out;
	}
	const bool bMagic = Id.RemoveFromStart(TEXT("item:"));
	if (const ash::esm::BaseObject* B = Inv->ItemRecord(Id)) Out.Picture = WheelPicture(GI, B->icon);
	const int32 Count = Inv->PlayerInventory().count(TCHAR_TO_UTF8(*Id.ToLower()));
	Out.bGone = Count <= 0;
	Out.bInUse = bMagic ? Mg->GetSelected().Equals(*What, ESearchCase::IgnoreCase) : Inv->IsEquipped(Id);
	Out.Note = Out.bGone ? FString(TEXT("none left")) : Count > 1 ? FString::Printf(TEXT("%d carried"), Count) : bMagic ? FString(TEXT("its magic")) : FString();
	return Out;
}

FVector2D WayTo(int32 Number)
{
	const double A = (Number - 1) * UE_TWO_PI / kPlaces;
	return FVector2D(FMath::Sin(A), -FMath::Cos(A));
}

int32 Towards(const FVector2D& V)  // y up
{
	const double A = FMath::Atan2(V.X, V.Y);
	return (FMath::RoundToInt32(A / (UE_TWO_PI / kPlaces)) + kPlaces) % kPlaces + 1;
}

class SAshWheel : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshWheel) {}
	SLATE_END_ARGS()
	TWeakObjectPtr<UGameInstance> GI;

	void Construct(const FArguments&) { SetCanTick(false); SetVisibility(EVisibility::HitTestInvisible); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1, 1); }
	virtual bool ComputeVolatility() const override { return true; }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		UGameInstance* Game = GI.Get();
		if (!Game) return Layer;
		// Round whatever their size; the colour given with each fills them, the line about them is the brush's.
		static const auto Circle = [](const FLinearColor& Line, float Thick)
		{
			FSlateBrush B;
			B.DrawAs = ESlateBrushDrawType::RoundedBox;
			B.TintColor = FLinearColor::White;
			B.OutlineSettings = FSlateBrushOutlineSettings(Line, Thick);
			B.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
			return B;
		};
		static const FSlateBrush Disc = Circle(FLinearColor::Transparent, 0.f), Ring = Circle(FLinearColor(1.f, 0.78f, 0.32f), 4.f), Rim = Circle(FLinearColor(0.75f, 0.64f, 0.42f, 0.8f), 1.5f);
		const FLinearColor Ink(0.93f, 0.86f, 0.68f), Dim(0.6f, 0.55f, 0.45f);
		const FVector2D Size(G.GetLocalSize()), Mid = Size * 0.5;
		const double Unit = FMath::Min(Size.X, Size.Y), Round = Unit * 0.285, Wide = Unit * 0.135;
		const auto Box = [&](const FVector2D& At, double W, const FSlateBrush* B, const FLinearColor& C, int32 L)
		{
			FSlateDrawElement::MakeBox(Out, L, G.ToPaintGeometry(FVector2f(float(W), float(W)), FSlateLayoutTransform(FVector2f(At - FVector2D(W * 0.5)))), B, ESlateDrawEffect::None, C);
		};
		const auto Text = [&](const FVector2D& At, FString S, int32 Points, const FLinearColor& C, bool bBold, double Most, int32 L)
		{
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Points);
			const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			FVector2D W(Measure->Measure(S, Font));
			while (W.X > Most && S.Len() > 4) { S.LeftChopInline(S.EndsWith(TEXT("...")) ? 4 : 1); S += TEXT("..."); W = FVector2D(Measure->Measure(S, Font)); }
			FSlateDrawElement::MakeText(Out, L, G.ToPaintGeometry(FVector2f(W), FSlateLayoutTransform(FVector2f(At - W * 0.5))), S, Font, ESlateDrawEffect::None, C);
		};
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.5f));
		Box(Mid, Round * 1.18, &Rim, FLinearColor(0.02f, 0.017f, 0.013f, 0.85f), Layer + 1);
		bool bAny = false;
		for (int32 N = 1; N <= kPlaces; ++N)
		{
			const FPlace P = PlaceAt(Game, N);
			bAny |= P.bSet;
			const bool bAt = N == Wheel.At;
			const FVector2D At = Mid + WayTo(N) * Round;
			const double W = Wide * (bAt ? 1.18 : 1.0);
			Box(At, W, bAt ? &Ring : &Rim, bAt ? FLinearColor(0.16f, 0.12f, 0.06f, 0.95f) : FLinearColor(0.03f, 0.025f, 0.018f, 0.88f), Layer + 3);
			if (P.bInUse) Box(At + FVector2D(W * 0.36, -W * 0.36), W * 0.15, &Disc, FLinearColor(0.35f, 0.85f, 0.4f), Layer + 6);
			const float Faint = P.bGone ? 0.3f : 1.f;
			if (P.Picture) Box(At, W * 0.56, P.Picture, FLinearColor(1.f, 1.f, 1.f, Faint), Layer + 5);
			else if (P.bSet) Text(At, P.Name, 11, Ink * Faint, false, W * 0.86, Layer + 5);
			else Text(At, FString::FromInt(N), 12, Dim.CopyWithNewOpacity(0.5f), false, W, Layer + 5);
		}
		const double Most = Round * 1.02;
		const FPlace P = Wheel.At ? PlaceAt(Game, Wheel.At) : FPlace();
		if (Wheel.bPutting)
		{
			Text(Mid - FVector2D(0, 16), Wheel.At ? FString::Printf(TEXT("Put it on %d"), Wheel.At) : FString(TEXT("Point at a place")), 17, Ink, true, Most, Layer + 5);
			Text(Mid + FVector2D(0, 14), P.bSet ? TEXT("instead of ") + P.Name : FString(), 12, Dim, false, Most, Layer + 5);
		}
		else if (P.bSet)
		{
			Text(Mid - FVector2D(0, 14), P.Name, 17, Ink, true, Most, Layer + 5);
			Text(Mid + FVector2D(0, 14), P.Note + (P.bInUse ? FString(P.Note.IsEmpty() ? TEXT("in use") : TEXT(", in use")) : FString()), 12, Dim, false, Most, Layer + 5);
		}
		else if (Wheel.At) Text(Mid, TEXT("Empty"), 15, Dim, false, Most, Layer + 5);
		else if (!bAny)
		{
			Text(Mid - FVector2D(0, 12), TEXT("Nothing here yet"), 15, Ink, true, Most, Layer + 5);
			Text(Mid + FVector2D(0, 14), AshPad::Active() ? AshPad::Say(TEXT("Inventory or magic: hold LT")) : FString(TEXT("Inventory or magic: press 1 to 8")), 11, Dim, false, Most, Layer + 5);
		}
		return Layer + 7;
	}
};

void ShowWheel(UGameInstance* GI, bool bPutting)
{
	Wheel.bOpen = true;
	Wheel.bPutting = bPutting;
	Wheel.At = 0;
	Wheel.Mouse = FVector2D::ZeroVector;
	Wheel.bByMouse = false;
	UWorld* W = GI->GetWorld();
	if (!bPutting)
	{
		Wheel.bWasPaused = UGameplayStatics::IsGamePaused(W);
		UGameplayStatics::SetGamePaused(W, true);
	}
	const TSharedRef<SAshWheel> S = SNew(SAshWheel);
	S->GI = GI;
	Wheel.Widget = S;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->AddViewportWidgetContent(S, kWheelZ);
}

void HideWheel(UGameInstance* GI)
{
	if (Wheel.Widget && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Wheel.Widget.ToSharedRef());
	if (Wheel.bOpen && !Wheel.bPutting && !Wheel.bWasPaused && GI && GI->GetWorld()) UGameplayStatics::SetGamePaused(GI->GetWorld(), false);
	Wheel = FWheel();
}

bool May(UGameInstance* GI)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const UAshCharacterSubsystem* Ch = GI ? GI->GetSubsystem<UAshCharacterSubsystem>() : nullptr;
	const UAshCombatSubsystem* Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
	return Sc && !Sc->IsMenuMode() && !(Cb && Cb->IsPlayerDead()) && !(Ch && (!Ch->Controls.bControls || !Ch->Controls.bInventoryMenu));
}

bool IsWheelKey(const FKey& Key) { return Key == AshOptions::Key(TEXT("Pad quick wheel")) || Key == AshOptions::Key(TEXT("Quick wheel")); }

void SendNumber(int32 N)
{
	static const FKey Keys[kPlaces] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight};
	AshPad::Send(Keys[N - 1]);
}
}  // namespace

bool AshWheel::IsOpen() { return Wheel.bOpen; }
bool AshWheel::InGame() { return Wheel.bOpen && !Wheel.bPutting; }
int32 AshWheel::Pointed() { return Wheel.bOpen ? Wheel.At : 0; }

int32 AshWheel::Place(const FKey& Key)
{
	return Key == EKeys::Gamepad_DPad_Up ? 1 : Key == EKeys::Gamepad_DPad_Right ? 3 : Key == EKeys::Gamepad_DPad_Down ? 5 : Key == EKeys::Gamepad_DPad_Left ? 7 : 0;
}

void AshWheel::Press(UGameInstance* GI)
{
	if (Wheel.bPressed || Wheel.bOpen || !May(GI)) return;
	Wheel.bPressed = true;
	Wheel.Since = FPlatformTime::Seconds();
}

void AshWheel::Tick(UGameInstance* GI, float DeltaTime)
{
	const double Now = FPlatformTime::Seconds();
	if (!GI || !GI->GetWorld()) return;
	if (Wheel.bPressed && !Wheel.bOpen)
	{
		if (!May(GI)) { Wheel = FWheel(); return; }
		if (Now - Wheel.Since >= kHold) ShowWheel(GI, false);
	}
	// Over a window: LT held where the row in hand can go on a key.
	const UAshGamepadSubsystem* Pad = GI->GetSubsystem<UAshGamepadSubsystem>();
	const bool bMayPut = AshPad::TriggerHeld() && Pad && Pad->InMenu() && AshPad::TakesNumbers();
	if (!Wheel.bOpen && !Wheel.bPressed && bMayPut) ShowWheel(GI, true);
	else if (Wheel.bOpen && Wheel.bPutting && !AshPad::TriggerHeld())
	{
		const int32 To = Wheel.At;
		HideWheel(GI);
		if (To) SendNumber(To);
		return;
	}
	if (!Wheel.bOpen) return;
	const FVector2D Stick = AshPad::PointingStick();
	if (Stick.Size() > 0.5)
	{
		Wheel.At = Towards(Stick);
		Wheel.Pointing = Now;
		Wheel.bByMouse = false;
	}
	else if (Wheel.At && !Wheel.bByMouse && Now - Wheel.Pointing > kForget) Wheel.At = 0;
}

void AshWheel::MouseMoved(const FVector2D& By)
{
	if (!Wheel.bOpen) return;
	Wheel.Mouse = (Wheel.Mouse + By).GetClampedToMaxSize(120.0);
	Wheel.bByMouse = true;
	Wheel.At = Wheel.Mouse.Size() > 40.0 ? Towards(FVector2D(Wheel.Mouse.X, -Wheel.Mouse.Y)) : 0;
}

bool AshWheel::KeyDown(UGameInstance* GI, const FKey& Key)
{
	if (!Wheel.bOpen) return false;
	if (IsWheelKey(Key)) return true;
	if (const int32 To = Place(Key)) { Wheel.At = To; Wheel.bByMouse = true; return true; }  // stays until something else points
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right) { HideWheel(GI); return true; }
	return true;
}

bool AshWheel::KeyUp(UGameInstance* GI, const FKey& Key)
{
	if (!IsWheelKey(Key) || !(Wheel.bPressed || InGame())) return false;
	const bool bTap = !Wheel.bOpen;
	const int32 To = Wheel.At;
	HideWheel(GI);
	if (bTap) AshQuickKeys::Back(GI);
	else if (To) AshQuickKeys::Use(GI, To);
	UE_LOG(LogAshWheel, Verbose, TEXT("Wheel: %s %d"), bTap ? TEXT("tap") : TEXT("let go at"), To);
	return true;
}

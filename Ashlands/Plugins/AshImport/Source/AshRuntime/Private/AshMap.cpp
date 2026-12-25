#include "AshMap.h"
#include "AshCharacter.h"
#include "AshDialogue.h"
#include "AshInventory.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshUnits.h"
#include "AshWorld.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UObjectIterator.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "Widgets/SLeafWidget.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/Targets.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMap, Log, All);

namespace
{
constexpr float kMapCell = 8192.f;
constexpr int32 kPixels = 16;               // map pixels per cell side
constexpr float kCompassRange = 3.f * kMapCell;  // how far a known place shows on the compass (I)
constexpr float kHintRange = 1.25f * kMapCell;   // how far an unknown one does (I)
const FLinearColor kInk(0.93f, 0.86f, 0.68f);
const FLinearColor kQuest(0.35f, 0.75f, 1.f);
constexpr float kSearchRadius = 0.8f * kMapCell;  // how wide an area to search is drawn (I)

// A town's districts share the part of their names before the comma.
FString TownName(const FString& Cell)
{
	FString Name, Rest;
	return Cell.Split(TEXT(","), &Name, &Rest) ? Name : Cell;
}

const ash::esm::WorldDatabase* MapDb(const UGameInstance* GI)
{
	const UAshScriptSubsystem* S = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return S ? S->World() : nullptr;
}

void DrawBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2D At, FVector2D Size, FLinearColor C, float Angle = 0.f)
{
	const FPaintGeometry Pg = G.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f(At - Size * 0.5)));
	if (Angle == 0.f) FSlateDrawElement::MakeBox(Out, Layer, Pg, FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, C);
	else FSlateDrawElement::MakeRotatedBox(Out, Layer, Pg, FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Angle,
		TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, C);
}

// Text centred on At, with a shadow.
void DrawLabel(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2D At, const FString& Text, int32 Size, FLinearColor C)
{
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", Size);
	const FVector2D Box = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const FVector2D P = At - Box * 0.5 + (Pass ? FVector2D::ZeroVector : FVector2D(1.5, 1.5));
		FSlateDrawElement::MakeText(Out, Layer + Pass, G.ToPaintGeometry(FVector2f(Box), FSlateLayoutTransform(FVector2f(P))), Text, Font,
			ESlateDrawEffect::None, Pass ? C : FLinearColor(0, 0, 0, C.A * 0.9f));
	}
}
}  // namespace

// ---- Compass ------------------------------------------------------------------------------------------------

class SAshCompass : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshCompass) {}
	SLATE_END_ARGS()

	struct FMark
	{
		float Bearing = 0.f;  // degrees clockwise from north
		float Distance = 0.f;
		FString Name;         // empty: a place not yet known
	};
	float Heading = 0.f;
	TArray<FMark> Marks;
	bool bQuest = false;
	FMark Quest;

	void Construct(const FArguments&) { SetVisibility(EVisibility::HitTestInvisible); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(800, 600); }

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		const FVector2D Size = G.GetLocalSize();
		const double Width = FMath::Min(520.0, Size.X * 0.5), Mid = Size.X * 0.5, Y = 22.0;
		constexpr float kSpan = 90.f;  // degrees either side of straight ahead
		DrawBox(Out, Layer, G, {Mid, Y}, {Width + 16, 22}, FLinearColor(0.01f, 0.01f, 0.01f, 0.45f));
		auto X = [&](float Bearing) { return Mid + FMath::FindDeltaAngleDegrees(Heading, Bearing) / kSpan * Width * 0.5; };
		auto Seen = [&](float Bearing) { return FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, Bearing)) <= kSpan; };
		static const TCHAR* kPoints[] = {TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW")};
		for (int32 I = 0; I < 24; ++I)
		{
			const float B = I * 15.f;
			if (!Seen(B)) continue;
			if (I % 3 == 0) DrawLabel(Out, Layer + 1, G, {X(B), Y}, kPoints[I / 3], I % 6 == 0 ? 13 : 9, kInk);
			else DrawBox(Out, Layer + 1, G, {X(B), Y}, {1, 6}, kInk * 0.6f);
		}
		const FMark* Ahead = nullptr;
		for (const FMark& M : Marks)
		{
			if (!Seen(M.Bearing)) continue;
			const bool bKnown = !M.Name.IsEmpty();
			DrawBox(Out, Layer + 3, G, {X(M.Bearing), Y + 11}, {8, 8}, bKnown ? FLinearColor(0.95f, 0.72f, 0.2f) : FLinearColor(0.55f, 0.55f, 0.55f, 0.8f), PI / 4);
			const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, M.Bearing));
			if (bKnown && Off < 8.f && (!Ahead || M.Distance < Ahead->Distance)) Ahead = &M;
		}
		if (Ahead) DrawLabel(Out, Layer + 4, G, {Mid, Y + 30}, Ahead->Name, 11, kInk);
		if (bQuest)
		{
			const float Turn = FMath::FindDeltaAngleDegrees(Heading, Quest.Bearing);
			const double At = Mid + FMath::Clamp(Turn, -kSpan, kSpan) / kSpan * Width * 0.5;
			DrawBox(Out, Layer + 4, G, {At, Y - 11}, {12, 12}, FLinearColor(0, 0, 0, 0.8f), PI / 4);
			DrawBox(Out, Layer + 5, G, {At, Y - 11}, {8, 8}, kQuest, PI / 4);
			if (FMath::Abs(Turn) < 12.f) DrawLabel(Out, Layer + 5, G, {Mid, Y + 46}, Quest.Name, 11, kQuest);
		}
		return Layer + 7;
	}
};

// ---- Map screen ---------------------------------------------------------------------------------------------

class SAshMapWindow : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAshMapWindow) {}
	SLATE_END_ARGS()

	const FSlateBrush* Map = nullptr;
	FVector2D MapSize = FVector2D(1, 1);  // pixels
	TArray<TPair<FVector2D, FString>> Marks;  // in map pixels
	FVector2D Player = FVector2D::ZeroVector;
	float PlayerHeading = 0.f;
	bool bQuest = false, bQuestArea = false;
	FVector2D Quest = FVector2D::ZeroVector;
	float QuestRadius = 0.f;  // map pixels
	FString QuestLabel;
	FVector2D Centre = FVector2D::ZeroVector;  // the map pixel at the middle of the screen
	float Zoom = 3.f;                          // screen units per map pixel
	FSimpleDelegate OnClose;

	void Construct(const FArguments&) {}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(800, 600); }
	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Key) override
	{
		if (Key.GetKey() == EKeys::Escape || Key.GetKey() == EKeys::N || Key.GetKey() == EKeys::Gamepad_FaceButton_Right) OnClose.ExecuteIfBound();
		return FReply::Handled();
	}
	virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent& E) override
	{
		Zoom = FMath::Clamp(Zoom * (E.GetWheelDelta() > 0 ? 1.25f : 0.8f), 1.f, 14.f);
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& E) override
	{
		if (E.GetEffectingButton() == EKeys::RightMouseButton) { OnClose.ExecuteIfBound(); return FReply::Handled(); }
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override { return FReply::Handled().ReleaseMouseCapture(); }
	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
	{
		if (HasMouseCapture()) Centre -= E.GetCursorDelta() / (G.Scale * Zoom);
		return FReply::Handled();
	}

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		const FVector2D Size = G.GetLocalSize();
		auto Screen = [&](FVector2D P) { return Size * 0.5 + (P - Centre) * Zoom; };
		DrawBox(Out, Layer, G, Size * 0.5, Size, FLinearColor(0.020f, 0.055f, 0.085f));
		if (Map)
			FSlateDrawElement::MakeBox(Out, Layer + 1, G.ToPaintGeometry(FVector2f(MapSize * Zoom), FSlateLayoutTransform(FVector2f(Screen(FVector2D::ZeroVector)))), Map);
		for (const auto& [At, Name] : Marks)
		{
			const FVector2D P = Screen(At);
			DrawBox(Out, Layer + 2, G, P, {10, 10}, FLinearColor(0.02f, 0.01f, 0.f), PI / 4);
			DrawBox(Out, Layer + 3, G, P, {6, 6}, FLinearColor(0.95f, 0.72f, 0.2f), PI / 4);
			DrawLabel(Out, Layer + 4, G, P + FVector2D(0, -14), Name, 11, kInk);
		}
		if (bQuest)
		{
			const FVector2D Q = Screen(Quest);
			if (bQuestArea)
			{
				TArray<FVector2f> Ring;
				for (int32 I = 0; I <= 48; ++I)
				{
					const float A = I * 2.f * PI / 48;
					Ring.Add(FVector2f(Q + FVector2D(FMath::Cos(A), FMath::Sin(A)) * QuestRadius * Zoom));
				}
				FSlateDrawElement::MakeLines(Out, Layer + 5, G.ToPaintGeometry(), Ring, ESlateDrawEffect::None, kQuest, true, 2.5f);
			}
			else
			{
				DrawBox(Out, Layer + 5, G, Q, {14, 14}, FLinearColor(0.f, 0.02f, 0.05f), PI / 4);
				DrawBox(Out, Layer + 6, G, Q, {9, 9}, kQuest, PI / 4);
			}
			DrawLabel(Out, Layer + 7, G, Q + FVector2D(0, 18), QuestLabel, 11, kQuest);
		}
		// The player: a stroke pointing the way they face.
		const FVector2D P = Screen(Player), Dir(FMath::Sin(FMath::DegreesToRadians(PlayerHeading)), -FMath::Cos(FMath::DegreesToRadians(PlayerHeading)));
		DrawBox(Out, Layer + 6, G, P, {10, 10}, FLinearColor(0.85f, 0.08f, 0.05f), PI / 4);
		DrawBox(Out, Layer + 6, G, P + Dir * 10, {14, 4}, FLinearColor(0.85f, 0.08f, 0.05f), FMath::Atan2(float(Dir.Y), float(Dir.X)));
		DrawLabel(Out, Layer + 7, G, {Size.X * 0.5, Size.Y - 24}, TEXT("Drag to move, wheel to zoom, N or Escape to close"), 11, kInk * 0.8f);
		return Layer + 9;
	}
};

// ---- Subsystem ----------------------------------------------------------------------------------------------

UAshMapSubsystem* UAshMapSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UAshMapSubsystem>() : nullptr;
}

UWorld* UAshMapSubsystem::GetTickableGameObjectWorld() const { return GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr; }

void UAshMapSubsystem::Deinitialize()
{
	Close();
	if (Compass.IsValid() && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Compass.ToSharedRef());
	Compass.Reset();
	Super::Deinitialize();
}

bool UAshMapSubsystem::BuildPlaces()
{
	const ash::esm::WorldDatabase* D = MapDb(GetGameInstance());
	if (!D) return false;
	if (!Places.IsEmpty()) return true;
	// A town spread over several cells is one place, at their middle.
	TMap<FString, TPair<FVector2D, int32>> Sum;
	for (const auto& [Grid, Cell] : D->exteriors())
		if (!Cell.header.name.empty())
		{
			auto& S = Sum.FindOrAdd(TownName(FString(UTF8_TO_TCHAR(Cell.header.name.c_str()))), {FVector2D::ZeroVector, 0});
			S.Key += FVector2D((Grid.first + 0.5) * kMapCell, (Grid.second + 0.5) * kMapCell);
			++S.Value;
		}
	for (const auto& [Name, S] : Sum) Places.Add({Name, S.Key / S.Value});
	UE_LOG(LogAshMap, Display, TEXT("Map: %d named places"), Places.Num());
	return true;
}

void UAshMapSubsystem::BuildTexture()
{
	const ash::esm::WorldDatabase* D = MapDb(GetGameInstance());
	if (Texture || !D || D->lands().empty()) return;
	MinCell = FIntPoint(MAX_int32, MAX_int32);
	MaxCell = FIntPoint(MIN_int32, MIN_int32);
	for (const auto& [Grid, L] : D->lands())
	{
		if (!L.land.hasHeights) continue;
		MinCell = FIntPoint(FMath::Min(MinCell.X, Grid.first), FMath::Min(MinCell.Y, Grid.second));
		MaxCell = FIntPoint(FMath::Max(MaxCell.X, Grid.first), FMath::Max(MaxCell.Y, Grid.second));
	}
	const int32 W = (MaxCell.X - MinCell.X + 1) * kPixels, H = (MaxCell.Y - MinCell.Y + 1) * kPixels;
	if (W <= 0 || H <= 0 || W > 4096 || H > 4096) return;
	// Heights first (sea floor where there is no land), then colour by height with a light from the north-west.
	TArray<float> Height;
	Height.Init(-1024.f, W * H);
	for (const auto& [Grid, L] : D->lands())
	{
		if (!L.land.hasHeights) continue;
		const auto Raw = ash::esm::accumulateHeights(L.land);
		for (int32 J = 0; J < kPixels; ++J)
			for (int32 I = 0; I < kPixels; ++I)
			{
				const int32 X = (Grid.first - MinCell.X) * kPixels + I, Y = (MaxCell.Y - Grid.second) * kPixels + (kPixels - 1 - J);
				Height[Y * W + X] = Raw[(J * 4 + 2) * ash::esm::kLandVerts + I * 4 + 2] * ash::esm::kLandHeightScale;
			}
	}
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(W * H);
	for (int32 Y = 0; Y < H; ++Y)
		for (int32 X = 0; X < W; ++X)
		{
			const float Z = Height[Y * W + X];
			FLinearColor C;
			if (Z < 0.f) C = FMath::Lerp(FLinearColor(0.020f, 0.055f, 0.085f), FLinearColor(0.055f, 0.13f, 0.17f), FMath::Clamp(1.f + Z / 700.f, 0.f, 1.f));
			else
			{
				C = Z < 1500.f ? FMath::Lerp(FLinearColor(0.15f, 0.14f, 0.07f), FLinearColor(0.19f, 0.13f, 0.07f), Z / 1500.f)
							   : FMath::Lerp(FLinearColor(0.19f, 0.13f, 0.07f), FLinearColor(0.20f, 0.17f, 0.15f), FMath::Min(1.f, (Z - 1500.f) / 5000.f));
				const float Up = Height[FMath::Max(0, Y - 1) * W + FMath::Max(0, X - 1)];
				C *= FMath::Clamp(1.f + (Z - FMath::Max(Up, 0.f)) / 700.f, 0.6f, 1.55f);
			}
			C.A = 1.f;
			Pixels[Y * W + X] = C.ToFColor(true);
		}
	Texture = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, NAME_None,
		TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Pixels.GetData()), int64(Pixels.Num()) * sizeof(FColor)));
	if (!Texture) return;
	Texture->Filter = TF_Bilinear;
	Texture->UpdateResource();
	Brush = MakeShared<FSlateBrush>();
	Brush->SetResourceObject(Texture);
	Brush->ImageSize = FVector2D(W, H);
	UE_LOG(LogAshMap, Display, TEXT("Map: painted %d x %d (cells %d,%d to %d,%d)"), W, H, MinCell.X, MinCell.Y, MaxCell.X, MaxCell.Y);
}

bool UAshMapSubsystem::IsKnown(const FString& Name) const
{
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!State) return false;
	// ShowMap names the start of a cell's name, so "Balmora" covers every Balmora place.
	for (const FString& Mark : State->MapMarks)
		if (!Mark.IsEmpty() && !Mark.Contains(TEXT("@")) && Name.StartsWith(Mark, ESearchCase::IgnoreCase)) return true;
	return false;
}

TArray<FAshMapPlace> UAshMapSubsystem::KnownPlaces() const
{
	TArray<FAshMapPlace> Out;
	for (const FAshMapPlace& P : Places)
		if (IsKnown(P.Name)) Out.Add(P);
	if (const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>())
		for (const FString& Mark : State->MapMarks)
		{
			TArray<FString> Parts;
			if (Mark.ParseIntoArray(Parts, TEXT("@")) == 3) Out.Add({Parts[0], FVector2D(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]))});
		}
	return Out;
}

void UAshMapSubsystem::Note(const FString& Mark)
{
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!State || State->MapMarks.Contains(Mark)) return;
	State->MapMarks.Add(Mark);
	UE_LOG(LogAshMap, Display, TEXT("Map: noted %s"), *Mark);
}

void UAshMapSubsystem::Tick(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn || !W->HasBegunPlay() || !GEngine || !GEngine->GameViewport || !BuildPlaces()) return;
	if (!Compass.IsValid() || CompassWorld.Get() != W)
	{
		Close();
		if (Compass.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(Compass.ToSharedRef());
		Compass = SNew(SAshCompass);
		CompassWorld = W;
		GEngine->GameViewport->AddViewportWidgetContent(Compass.ToSharedRef(), 4);
	}

	const bool bOutside = !!TActorIterator<AAshWorldStreamer>(W);
	const FVector L = Pawn->GetActorLocation();
	const FVector2D Here(L.X / AshConvert::DefaultUnitScale, -L.Y / AshConvert::DefaultUnitScale);

	// Note where the player has been, a couple of times a second.
	SinceCheck += DeltaTime;
	if (SinceCheck > 0.5f)
	{
		SinceCheck = 0.f;
		UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		const FString Cell = Sc ? TownName(Sc->CurrentCellName()) : FString();
		if (bOutside)
		{
			const bool bNamed = Places.ContainsByPredicate([&](const FAshMapPlace& P) { return P.Name == Cell; });
			if (bNamed) Note(Cell);
			LastOutside = Here;
			bLastOutsideNamed = bNamed;
			bWasOutside = true;
		}
		else if (bWasOutside && !Cell.IsEmpty())
		{
			// Came in from the open country: the place is a cave, tomb or ruin worth a mark.
			bWasOutside = false;
			const FString& Name = Cell;
			const bool bHave = KnownPlaces().ContainsByPredicate([&](const FAshMapPlace& P) { return P.Name == Name; });
			if (!bLastOutsideNamed && !bHave) Note(FString::Printf(TEXT("%s@%d@%d"), *Name, FMath::RoundToInt32(LastOutside.X), FMath::RoundToInt32(LastOutside.Y)));
		}
	}

	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (SinceCheck == 0.f) UpdateQuest(!bOutside && Sc ? Sc->CurrentCellName().ToLower() : FString(), Here);
	// North is +Y in the original's space, which is -Y here; yaw runs clockwise from east.
	const float Heading = float(FRotator::ClampAxis(PC->GetControlRotation().Yaw + 90.f));
	const bool bShow = !IsOpen() && !(Sc && Sc->IsMenuMode()) && !(Ch && !Ch->Controls.bMapMenu && !Ch->Controls.bViewSwitch);
	Compass->SetVisibility(bShow ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
	Compass->Heading = Heading;
	Compass->Marks.Reset();
	if (bShow && bOutside)
		for (const FAshMapPlace& P : Places.Num() ? KnownPlaces() : Places)
		{
			const FVector2D To = P.At - Here;
			const float Distance = float(To.Size());
			if (Distance < kCompassRange && Distance > 600.f)
				Compass->Marks.Add({float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, To.Y)))), Distance, P.Name});
		}
	if (bShow && bOutside)
		for (const FAshMapPlace& P : Places)
		{
			const FVector2D To = P.At - Here;
			const float Distance = float(To.Size());
			if (Distance < kHintRange && Distance > 600.f && !IsKnown(P.Name))
				Compass->Marks.Add({float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, To.Y)))), Distance, FString()});
		}
	Compass->bQuest = bShow && Current.bValid;
	if (Compass->bQuest)
	{
		const FVector2D To = Current.At - Here;
		// Inside the area to search there is no one way to point.
		if (Current.bArea && To.Size() < kSearchRadius) Compass->bQuest = false;
		Compass->Quest = {float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, To.Y)))), float(To.Size()), Current.Label};
	}
	Compass->Invalidate(EInvalidateWidgetReason::Paint);
}

void UAshMapSubsystem::Toggle()
{
	if (IsOpen()) { Close(); return; }
	UWorld* W = GetGameInstance()->GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshCharacterSubsystem* Ch = GetGameInstance()->GetSubsystem<UAshCharacterSubsystem>();
	if (!Pawn || !GEngine || !GEngine->GameViewport || (Sc && Sc->IsMenuMode()) || !BuildPlaces()) return;
	if (Ch && !Ch->Controls.bMapMenu) return;  // not yet given
	BuildTexture();
	if (!Brush.IsValid()) return;
	auto Pixel = [this](FVector2D At) { return FVector2D((At.X / kMapCell - MinCell.X) * kPixels, (MaxCell.Y + 1 - At.Y / kMapCell) * kPixels); };
	Window = SNew(SAshMapWindow);
	Window->Map = Brush.Get();
	Window->MapSize = Brush->ImageSize;
	for (const FAshMapPlace& P : KnownPlaces()) Window->Marks.Add({Pixel(P.At), P.Name});
	const FVector L = Pawn->GetActorLocation();
	// Indoors the arrow stays at the way in.
	const bool bOutside = !!TActorIterator<AAshWorldStreamer>(W);
	Window->Player = Pixel(bOutside ? FVector2D(L.X / AshConvert::DefaultUnitScale, -L.Y / AshConvert::DefaultUnitScale) : LastOutside);
	Window->PlayerHeading = float(FRotator::ClampAxis(PC->GetControlRotation().Yaw + 90.f));
	Window->Centre = Window->Player;
	if (Current.bValid && Current.bHasOutside)
	{
		Window->bQuest = true;
		Window->bQuestArea = Current.bArea;
		Window->Quest = Pixel(Current.Outside);
		Window->QuestRadius = kSearchRadius / kMapCell * kPixels;
		Window->QuestLabel = Current.Label;
	}
	Window->OnClose = FSimpleDelegate::CreateUObject(this, &UAshMapSubsystem::Close);
	GEngine->GameViewport->AddViewportWidgetContent(Window.ToSharedRef(), 75);
	PC->SetShowMouseCursor(true);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Window);
	PC->SetInputMode(Mode);
	FSlateApplication::Get().SetKeyboardFocus(Window);
	UE_LOG(LogAshMap, Display, TEXT("Map opened with %d places"), Window->Marks.Num());
}

void UAshMapSubsystem::Close()
{
	if (!Window.IsValid()) return;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	Window.Reset();
	const UWorld* W = GetGameInstance()->GetWorld();
	if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr)
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
	}
}

static FAutoConsoleCommandWithWorldAndArgs GAshMapCmd(TEXT("Ash.Map"), TEXT("Ash.Map: open or close the world map (N)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W) {
		if (UAshMapSubsystem* M = UAshMapSubsystem::Get(W)) M->Toggle();
	}));

// ---- Quest markers ------------------------------------------------------------------------------------------

bool UAshMapSubsystem::QuestMarkers() const
{
	bool bOn = true;
	if (GConfig) GConfig->GetBool(TEXT("Ashlands"), TEXT("QuestMarkers"), bOn, GGameUserSettingsIni);
	return bOn;
}

void UAshMapSubsystem::SetQuestMarkers(bool bOn)
{
	if (!GConfig) return;
	GConfig->SetBool(TEXT("Ashlands"), TEXT("QuestMarkers"), bOn, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	SinceCheck = 1.f;
}

// The newest journal entry's quest that has somewhere to go.
void UAshMapSubsystem::UpdateQuest(const FString& Cell, const FVector2D& Here)
{
	const FString Was = Current.bValid ? Current.Quest + Current.Label : FString();
	Current = FAshQuestMark();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	const UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
	UAshInventorySubsystem* Inv = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>();
	const ash::esm::WorldDatabase* D = MapDb(GetGameInstance());
	if (!QuestMarkers() || !Sc || !Dl || !D || !Sc->DialogueData() || Dl->JournalEntries.IsEmpty()) return;
	if (!Targets.IsValid())
	{
		Targets = MakeShared<ash::quest::Targets>();
		Targets->build(*D, *Sc->DialogueData());
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("Ashlands/Data/quest-markers.txt"))))
			UE_LOG(LogAshMap, Display, TEXT("Quest markers: %d corrections"), Targets->addOverrides(TCHAR_TO_UTF8(*Text)));
	}
	const auto Have = [Inv](const std::string& Id) { return Inv && Inv->PlayerInventory().count(Id) > 0; };

	TSet<FString> Seen;
	for (int32 I = Dl->JournalEntries.Num() - 1; I >= 0 && !Current.bValid; --I)
	{
		const FString Quest = Dl->JournalEntries[I].Quest.ToLower();
		if (Seen.Contains(Quest)) continue;
		Seen.Add(Quest);
		const int32* Stage = Sc->Journal.Find(Quest);
		if (!Stage) continue;
		const std::string Id = TCHAR_TO_UTF8(*Quest);
		const ash::dialogue::Topic* Topic = Sc->DialogueData()->find(Id);
		if (const ash::dialogue::Response* E = Topic ? Topic->journalEntry(*Stage) : nullptr; E && E->questFinished) continue;
		const ash::quest::Target T = Targets->next(Id, *Stage, Have);
		if (T.kind == ash::quest::TargetKind::None) continue;
		if (const ash::dialogue::Response* N = Topic ? Topic->questNameEntry() : nullptr) Current.Quest = UTF8_TO_TCHAR(N->text.c_str());

		if (T.kind == ash::quest::TargetKind::Area)
		{
			const FString Name = UTF8_TO_TCHAR(T.id.c_str());
			const FAshMapPlace* P = Places.FindByPredicate([&](const FAshMapPlace& A) { return A.Name.Equals(Name, ESearchCase::IgnoreCase); });
			if (!P) continue;
			Current.bValid = Current.bArea = Current.bHasOutside = true;
			Current.At = Current.Outside = P->At;
			Current.Label = TEXT("Ask around in ") + P->Name;
			// Indoors the area is outdoors: point at the way out.
			if (!Cell.IsEmpty())
			{
				const ash::quest::Place Out{std::string(), {float(P->At.X), float(P->At.Y), 0.f}};
				if (const auto Step = Targets->route(TCHAR_TO_UTF8(*Cell), Out)) { Current.At = FVector2D(Step->pos[0], Step->pos[1]); Current.bArea = false; }
				else Current.bValid = false;
			}
			continue;
		}

		const ash::esm::BaseObject* B = D->findBase(T.id);
		Current.Label = B && !B->name.empty() ? FString(UTF8_TO_TCHAR(B->name.c_str())) : FString(UTF8_TO_TCHAR(T.id.c_str()));
		std::optional<ash::quest::Place> Place = Targets->locate(T.id);
		// Someone here may have walked: follow the live actor.
		const UWorld* W = GetGameInstance()->GetWorld();
		const FName BaseId(UTF8_TO_TCHAR(T.id.c_str()));
		bool bLive = false;
		for (TObjectIterator<UAshReferenceComponent> It; It && !bLive; ++It)
			if (It->GetWorld() == W && It->BaseId == BaseId && !It->IsDisabled() && It->GetOwner())
			{
				const FVector L = It->GetOwner()->GetActorLocation();
				Current.At = FVector2D(L.X / AshConvert::DefaultUnitScale, -L.Y / AshConvert::DefaultUnitScale);
				bLive = Current.bValid = true;
			}
		if (!Place) continue;
		const std::string From = TCHAR_TO_UTF8(*Cell);
		if (!bLive)
			if (const auto Step = Targets->route(From, *Place))
			{
				Current.At = FVector2D(Step->pos[0], Step->pos[1]);
				Current.bValid = true;
			}
		if (const auto Out = Targets->route(std::string(), *Place))
		{
			Current.Outside = FVector2D(Out->pos[0], Out->pos[1]);
			Current.bHasOutside = true;
		}
	}
	if (Current.bValid && Current.Quest + Current.Label != Was)
		UE_LOG(LogAshMap, Display, TEXT("Quest marker: %s -> %s at %.0f,%.0f%s"), *Current.Quest, *Current.Label, Current.At.X, Current.At.Y,
			Current.bArea ? TEXT(" (area)") : TEXT(""));
}

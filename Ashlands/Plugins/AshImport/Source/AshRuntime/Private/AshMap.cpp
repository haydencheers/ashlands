#include "AshMap.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshMagic.h"
#include "AshOptions.h"
#include "AshGamepad.h"
#include "AshCharacter.h"
#include "AshDialogue.h"
#include "AshJournalWindow.h"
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
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "Widgets/SLeafWidget.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/Targets.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMap, Log, All);

namespace
{
constexpr float kMapCell = 8192.f;
constexpr int32 kPixels = 32;               // map pixels per cell side
constexpr float kRise = 1.6f * kPixels / kMapCell;  // map pixels per unit of height, a little exaggerated (I)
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
	TArray<float> Sensed;  // bearings of what a Detect spell finds
	struct FEnemy { float Bearing = 0.f, Size = 0.f; };
	TArray<FEnemy> Enemies;
	bool bQuest = false;
	FString Objective;  // the marked quest and what to do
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
		for (const float Bearing : Sensed)
		{
			const float Off = FMath::FindDeltaAngleDegrees(Heading, Bearing);
			if (FMath::Abs(Off) < kSpan) DrawBox(Out, Layer + 3, G, {X(Bearing), Y - 4}, {6, 6}, FLinearColor(0.35f, 0.7f, 1.f), PI / 4);
		}
		static const FSlateRoundedBoxBrush Dot{FLinearColor::White};
		for (const FEnemy& E : Enemies)
		{
			if (!Seen(E.Bearing)) continue;
			for (const float Rim : {2.f, 0.f})
				FSlateDrawElement::MakeBox(Out, Layer + (Rim > 0.f ? 2 : 3), G.ToPaintGeometry(FVector2f(E.Size + Rim), FSlateLayoutTransform(FVector2f(FVector2D(X(E.Bearing), Y) - (E.Size + Rim) * 0.5))),
					&Dot, ESlateDrawEffect::None, Rim > 0.f ? FLinearColor(0, 0, 0, 0.8f) : FLinearColor(0.9f, 0.05f, 0.03f));
		}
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
		}
		if (!Objective.IsEmpty()) DrawLabel(Out, Layer + 5, G, {Mid, Y + 48}, Objective, 12, kQuest);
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
	const TArray<float>* Relief = nullptr;
	FIntPoint MapSize = FIntPoint(1, 1);  // pixels
	TArray<TPair<FVector2D, FString>> Marks;  // in map pixels
	FVector2D Player = FVector2D::ZeroVector;
	float PlayerHeading = 0.f;
	bool bQuest = false, bQuestArea = false;
	FVector2D Quest = FVector2D::ZeroVector;
	float QuestRadius = 0.f;  // map pixels
	FString QuestLabel;
	FSimpleDelegate OnClose;
	const FSlateBrush* Local = nullptr;  // the surroundings from above, north up
	bool bLocal = false;

	// The view: the map pixel looked at, how far off, which way (degrees clockwise from north) and how steeply.
	FVector2D Centre = FVector2D::ZeroVector;
	double Distance = 420.0;
	float Yaw = 0.f, Pitch = 52.f;

	void Construct(const FArguments&) {}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(800, 600); }
	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual void Tick(const FGeometry& G, const double, const float Delta) override
	{
		const FVector2D Move = AshPad::LeftStick(), Turn = AshPad::RightStick();
		const float Zoom = AshPad::Triggers();
		if (FMath::Abs(Zoom) > 0.1f) Distance = FMath::Clamp(Distance * FMath::Pow(0.3, double(Zoom * Delta)), 50.0, 3200.0);
		Yaw = FMath::UnwindDegrees(Yaw + float(Turn.X) * 90.f * Delta);
		Pitch = FMath::Clamp(Pitch + float(Turn.Y) * 60.f * Delta, 25.f, 89.f);
		const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), Sn = FMath::Sin(FMath::DegreesToRadians(Yaw));
		const double Rx = Move.X * Distance * 0.8 * Delta, Ry = -Move.Y * Distance * 0.8 * Delta;
		Centre.X = FMath::Clamp(Centre.X + Rx * C - Ry * Sn, 0.0, double(MapSize.X));
		Centre.Y = FMath::Clamp(Centre.Y + Rx * Sn + Ry * C, 0.0, double(MapSize.Y));
	}

	virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Key) override
	{
		if (Key.GetKey() == EKeys::Escape || Key.GetKey() == EKeys::N || Key.GetKey() == EKeys::Gamepad_FaceButton_Right) OnClose.ExecuteIfBound();
		else if (Key.GetKey() == EKeys::L || Key.GetKey() == EKeys::E) bLocal = !bLocal;  // X arrives as E
		return FReply::Handled();
	}
	virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent& E) override
	{
		Distance = FMath::Clamp(Distance * (E.GetWheelDelta() > 0 ? 0.8 : 1.25), 50.0, 3200.0);
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled().CaptureMouse(SharedThis(this)); }
	virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override { return FReply::Handled().ReleaseMouseCapture(); }
	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
	{
		if (!HasMouseCapture()) return FReply::Handled();
		const FVector2D Delta = E.GetCursorDelta() / G.Scale;
		if (E.IsMouseButtonDown(EKeys::RightMouseButton))
		{
			Yaw = FMath::UnwindDegrees(Yaw - float(Delta.X) * 0.35f);
			Pitch = FMath::Clamp(Pitch + float(Delta.Y) * 0.3f, 25.f, 89.f);
		}
		else
		{
			// Drag the ground with the cursor.
			const double PerUnit = Distance / Focal(G);
			const double Rx = -Delta.X * PerUnit, Ry = -Delta.Y * PerUnit / FMath::Sin(FMath::DegreesToRadians(Pitch));
			const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
			Centre += FVector2D(Rx * C - Ry * S, Rx * S + Ry * C);
			Centre.X = FMath::Clamp(Centre.X, 0.0, double(MapSize.X));
			Centre.Y = FMath::Clamp(Centre.Y, 0.0, double(MapSize.Y));
		}
		return FReply::Handled();
	}

	static double Focal(const FGeometry& G) { return G.GetLocalSize().Y * 1.2; }
	// The sea is flat at zero.
	double Rise(int32 X, int32 Y) const
	{
		if (!Relief || X < 0 || Y < 0 || X >= MapSize.X || Y >= MapSize.Y) return 0.0;
		return FMath::Max(0.f, (*Relief)[Y * MapSize.X + X]) * kRise;
	}

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		const FVector2D Size = G.GetLocalSize();
		if (bLocal && Local)
		{
			const double Side = FMath::Min(Size.X, Size.Y) * 0.9;
			const FVector2D Mid = Size * 0.5, Corner = Mid - FVector2D(Side, Side) * 0.5;
			FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.01f, 0.01f, 0.01f, 0.97f));
			FSlateDrawElement::MakeBox(Out, Layer + 1, G.ToPaintGeometry(FVector2D(Side, Side), FSlateLayoutTransform(Corner)), Local, ESlateDrawEffect::IgnoreTextureAlpha);
			// The arrow, the way the player faces.
			const double A = FMath::DegreesToRadians(PlayerHeading);
			const FVector2D Ahead(FMath::Sin(A), -FMath::Cos(A)), Right(-Ahead.Y, Ahead.X);
			const TArray<FVector2D> Arrow{Mid + Ahead * 14.0, Mid - Ahead * 8.0 + Right * 8.0, Mid - Ahead * 3.0, Mid - Ahead * 8.0 - Right * 8.0, Mid + Ahead * 14.0};
			FSlateDrawElement::MakeLines(Out, Layer + 2, G.ToPaintGeometry(), Arrow, ESlateDrawEffect::None, FLinearColor(1.f, 0.85f, 0.2f), true, 3.f);
			FSlateDrawElement::MakeText(Out, Layer + 2, G.ToPaintGeometry(FVector2D(400, 24), FSlateLayoutTransform(FVector2D(16, 12))), FString(TEXT("Surroundings   (L or X: world map)")), FCoreStyle::GetDefaultFontStyle("Regular", 14), ESlateDrawEffect::None, FLinearColor(0.9f, 0.85f, 0.7f));
			return Layer + 2;
		}
		const double F = Focal(G);
		const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
		const double Cp = FMath::Cos(FMath::DegreesToRadians(Pitch)), Sp = FMath::Sin(FMath::DegreesToRadians(Pitch));
		// Map pixel and height to screen. False behind or too close to the eye.
		auto Project = [&](FVector2D P, double Z, FVector2D& Screen)
		{
			const FVector2D D = P - Centre;
			const double Rx = D.X * C + D.Y * S, Ry = -D.X * S + D.Y * C;  // across, and towards the viewer
			const double Depth = Distance - Ry * Cp - Z * Sp;
			if (Depth < Distance * 0.12) return false;
			Screen = FVector2D(Size.X * 0.5 + F * Rx / Depth, Size.Y * 0.5 - F * (Z * Cp - Ry * Sp) / Depth);
			return true;
		};
		auto Ground = [&](FVector2D P, FVector2D& Screen) { return Project(P, Rise(FMath::RoundToInt32(P.X), FMath::RoundToInt32(P.Y)), Screen); };

		DrawBox(Out, Layer, G, Size * 0.5, Size, FLinearColor(0.020f, 0.055f, 0.085f));

		// The land: a grid over what can be seen, finer when close, drawn from the far side to the near one.
		if (Map)
		{
			const double Reach = Distance * 2.6;
			const int32 Step = FMath::Max(1, FMath::CeilToInt32(2.0 * Reach / 300.0));
			const int32 X0 = FMath::Max(0, FMath::FloorToInt32((Centre.X - Reach) / Step)), X1 = FMath::Min((MapSize.X - 1) / Step, FMath::CeilToInt32((Centre.X + Reach) / Step));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt32((Centre.Y - Reach) / Step)), Y1 = FMath::Min((MapSize.Y - 1) / Step, FMath::CeilToInt32((Centre.Y + Reach) / Step));
			const int32 Nx = X1 - X0 + 1, Ny = Y1 - Y0 + 1;
			if (Nx > 1 && Ny > 1)
			{
				const FSlateRenderTransform& Xf = G.GetAccumulatedRenderTransform();
				TArray<FSlateVertex> Verts;
				TArray<uint8> Seen;
				Verts.Reserve(Nx * Ny);
				Seen.Reserve(Nx * Ny);
				for (int32 J = 0; J < Ny; ++J)
					for (int32 I = 0; I < Nx; ++I)
					{
						const int32 Px = (X0 + I) * Step, Py = (Y0 + J) * Step;
						FVector2D At = FVector2D::ZeroVector;
						Seen.Add(Project(FVector2D(Px, Py), Rise(Px, Py), At) ? 1 : 0);
						Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, FVector2f(At),
							FVector2f((Px + 0.5f) / MapSize.X, (Py + 0.5f) / MapSize.Y), FColor::White));
					}
				// Painter's order: the direction towards the viewer is (-sin, cos) over the map.
				const bool bRowsFirst = FMath::Abs(C) >= FMath::Abs(S);
				const bool bXUp = -S > 0, bYUp = C > 0;
				TArray<SlateIndex> Indices;
				Indices.Reserve((Nx - 1) * (Ny - 1) * 6);
				const int32 Outer = bRowsFirst ? Ny - 1 : Nx - 1, Inner = bRowsFirst ? Nx - 1 : Ny - 1;
				for (int32 A = 0; A < Outer; ++A)
					for (int32 B = 0; B < Inner; ++B)
					{
						const int32 Ia = bRowsFirst ? B : A, Ja = bRowsFirst ? A : B;
						const int32 I = bXUp ? Ia : Nx - 2 - Ia, J = bYUp ? Ja : Ny - 2 - Ja;
						const SlateIndex V = J * Nx + I;
						if (!(Seen[V] && Seen[V + 1] && Seen[V + Nx] && Seen[V + Nx + 1])) continue;
						Indices.Append({V, V + 1, V + SlateIndex(Nx), V + 1, V + SlateIndex(Nx) + 1, V + SlateIndex(Nx)});
					}
				if (Indices.Num())
					FSlateDrawElement::MakeCustomVerts(Out, Layer + 1, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Map), Verts, Indices, nullptr, 0, 0);
			}
		}

		for (const auto& [At, Name] : Marks)
		{
			FVector2D P;
			if (!Ground(At, P)) continue;
			DrawBox(Out, Layer + 2, G, P, {10, 10}, FLinearColor(0.02f, 0.01f, 0.f), PI / 4);
			DrawBox(Out, Layer + 3, G, P, {6, 6}, FLinearColor(0.95f, 0.72f, 0.2f), PI / 4);
			DrawLabel(Out, Layer + 4, G, P + FVector2D(0, -14), Name, 11, kInk);
		}
		if (FVector2D Q; bQuest && Ground(Quest, Q))
		{
			if (bQuestArea)
			{
				TArray<FVector2f> Ring;
				for (int32 I = 0; I <= 48; ++I)
				{
					const float A = I * 2.f * PI / 48;
					FVector2D P;
					if (Ground(Quest + FVector2D(FMath::Cos(A), FMath::Sin(A)) * QuestRadius, P)) Ring.Add(FVector2f(P));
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
		const FVector2D Ahead(FMath::Sin(FMath::DegreesToRadians(PlayerHeading)), -FMath::Cos(FMath::DegreesToRadians(PlayerHeading)));
		if (FVector2D P, Tip; Ground(Player, P) && Ground(Player + Ahead * (Distance * 0.03), Tip))
		{
			const FVector2D Dir = (Tip - P).GetSafeNormal();
			DrawBox(Out, Layer + 6, G, P, {10, 10}, FLinearColor(0.85f, 0.08f, 0.05f), PI / 4);
			DrawBox(Out, Layer + 6, G, P + Dir * 10, {14, 4}, FLinearColor(0.85f, 0.08f, 0.05f), FMath::Atan2(float(Dir.Y), float(Dir.X)));
		}
		DrawLabel(Out, Layer + 8, G, {Size.X * 0.5, Size.Y - 24}, TEXT("Drag to move, right drag to turn and tilt, wheel to zoom, N or Escape to close"), 11, kInk * 0.8f);
		return Layer + 10;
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
	TArray<float>& Height = Relief;
	Height.Init(-1024.f, W * H);
	for (const auto& [Grid, L] : D->lands())
	{
		if (!L.land.hasHeights) continue;
		const auto Raw = ash::esm::accumulateHeights(L.land);
		for (int32 J = 0; J < kPixels; ++J)
			for (int32 I = 0; I < kPixels; ++I)
			{
				const int32 X = (Grid.first - MinCell.X) * kPixels + I, Y = (MaxCell.Y - Grid.second) * kPixels + (kPixels - 1 - J);
				Height[Y * W + X] = Raw[(J * 64 / kPixels + 1) * ash::esm::kLandVerts + I * 64 / kPixels + 1] * ash::esm::kLandHeightScale;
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
				const float Up = Height[FMath::Max(0, Y - 2) * W + FMath::Max(0, X - 2)];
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
	// Detect Animal, Enchantment and Key (MGEF 64-66): magnitude is the range in feet.
	Compass->Sensed.Reset();
	const UAshMagicSubsystem* Mg = GetGameInstance()->GetSubsystem<UAshMagicSubsystem>();
	const APawn* Me = PC->GetPawn();
	const float Animal = Mg ? Mg->Total(64) * 30.48f : 0.f, Charm = Mg ? Mg->Total(65) * 30.48f : 0.f, Key = Mg ? Mg->Total(66) * 30.48f : 0.f;
	if (bShow && Me && Sc && Sc->World() && (Animal > 0.f || Charm > 0.f || Key > 0.f))
		for (TObjectIterator<UAshReferenceComponent> It; It; ++It)
		{
			const AActor* A = It->GetOwner();
			if (!A || A->GetWorld() != PC->GetWorld() || A->IsHidden()) continue;
			const float Away = float(FVector::Dist(A->GetActorLocation(), Me->GetActorLocation()));
			if (Away > FMath::Max3(Animal, Charm, Key)) continue;
			const UAshCombatComponent* Cc = A->FindComponentByClass<UAshCombatComponent>();
			const std::string Id = TCHAR_TO_UTF8(*It->BaseId.ToString());
			const ash::esm::BaseObject* B = Sc->World()->findItem(Id);
			const bool bHit = (Cc && Cc->bCreature && !Cc->IsDead() && Away <= Animal) || (B && B->item && !B->item->enchantment.empty() && Away <= Charm)
				|| (B && Id.find("key") != std::string::npos && Away <= Key);
			if (!bHit) continue;
			const FVector To = A->GetActorLocation() - Me->GetActorLocation();
			Compass->Sensed.Add(float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, -To.Y)))));
		}
	// Enemies: a dot that grows from 40 m off to 4 m.
	Compass->Enemies.Reset();
	if (const UAshCombatSubsystem* Cb = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>(); Cb && bShow && Me && AshOptions::CompassEnemies())
		for (const FVector& At : Cb->Enemies(4000.f))
		{
			const FVector To = At - Me->GetActorLocation();
			Compass->Enemies.Add({float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, -To.Y)))),
				float(FMath::GetMappedRangeValueClamped(FVector2D(400.0, 4000.0), FVector2D(16.0, 5.0), To.Size()))});
		}
	Compass->bQuest = bShow && Current.bValid;
	Compass->Objective = Compass->bQuest ? Current.Objective : FString();
	if (Compass->bQuest)
	{
		const FVector2D To = Current.At - Here;
		// Inside the area to search there is no one way to point.
		if (Current.bArea && To.Size() < kSearchRadius) Compass->bQuest = false;
		Compass->Quest = {float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, To.Y)))), float(To.Size()), Current.Label};
	}
	Compass->Invalidate(EInvalidateWidgetReason::Paint);
}

TArray<FVector2f> UAshMapSubsystem::EnemyDots() const
{
	TArray<FVector2f> Out;
	if (Compass.IsValid())
		for (const SAshCompass::FEnemy& E : Compass->Enemies) Out.Add({FMath::FindDeltaAngleDegrees(Compass->Heading, E.Bearing), E.Size});
	return Out;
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
	Window->Relief = &Relief;
	Window->MapSize = FIntPoint(int32(Brush->ImageSize.X), int32(Brush->ImageSize.Y));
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
	CaptureLocal(Pawn);
	Window->Local = LocalBrush.Get();
	Window->bLocal = !bOutside;  // indoors the surroundings are the useful view
	Window->OnClose = FSimpleDelegate::CreateUObject(this, &UAshMapSubsystem::Close);
	GEngine->GameViewport->AddViewportWidgetContent(Window.ToSharedRef(), 75);
	AshPad::Menu(Window.ToSharedRef(), 75, TEXT("Left stick: move    Right stick: turn    LT / RT: zoom    X: surroundings or world    B: close"));
	PC->SetShowMouseCursor(true);
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Window);
	PC->SetInputMode(Mode);
	FSlateApplication::Get().SetKeyboardFocus(Window);
	UE_LOG(LogAshMap, Display, TEXT("Map opened with %d places"), Window->Marks.Num());
}

void UAshMapSubsystem::SetView(float Distance, float Yaw, float Pitch)
{
	if (!Window.IsValid()) return;
	Window->Distance = FMath::Clamp(Distance, 50.f, 3200.f);
	Window->Yaw = Yaw;
	Window->Pitch = FMath::Clamp(Pitch, 25.f, 89.f);
}

void UAshMapSubsystem::ToggleLocal()
{
	if (Window.IsValid()) Window->bLocal = !Window->bLocal;
}

void UAshMapSubsystem::CaptureLocal(APawn* Pawn)
{
	UWorld* W = Pawn->GetWorld();
	if (!LocalTarget)
	{
		LocalTarget = NewObject<UTextureRenderTarget2D>(this);
		LocalTarget->RenderTargetFormat = RTF_RGBA8;
		LocalTarget->InitAutoFormat(768, 768);
		LocalBrush = MakeShared<FSlateBrush>();
		LocalBrush->SetResourceObject(LocalTarget);
		LocalBrush->ImageSize = FVector2D(768, 768);
	}
	// From just above the head, straight down: what is higher is cut away, so rooms read as a plan.
	const FTransform From(FRotator(-90.f, -90.f, 0.f), Pawn->GetActorLocation() + FVector(0, 0, 180.f));
	ASceneCapture2D* Camera = W->SpawnActor<ASceneCapture2D>(ASceneCapture2D::StaticClass(), From);
	if (!Camera) return;
	USceneCaptureComponent2D* C = Camera->GetCaptureComponent2D();
	C->ProjectionType = ECameraProjectionMode::Orthographic;
	C->OrthoWidth = 5000.f;
	C->TextureTarget = LocalTarget;
	C->CaptureSource = ESceneCaptureSource::SCS_BaseColor;  // plain colours, however dark the place
	C->bCaptureEveryFrame = false;
	C->bCaptureOnMovement = false;
	C->HiddenActors.Add(Pawn);
	C->CaptureScene();
	Camera->Destroy();
}

void UAshMapSubsystem::Close()
{
	if (!Window.IsValid()) return;
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	Window.Reset();
	const UWorld* W = GetGameInstance()->GetWorld();
	if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr)
	{
		AshPad::Restore(PC->GetGameInstance());
	}
}

static FAutoConsoleCommandWithWorld GAshMapLocalCmd(TEXT("Ash.MapLocal"), TEXT("Switch the open map between surroundings and world"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) {
		if (UAshMapSubsystem* M = UAshMapSubsystem::Get(W)) M->ToggleLocal();
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshMapCmd(TEXT("Ash.Map"), TEXT("Ash.Map [distance yaw pitch]: open or close the world map (N), or set its view"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		UAshMapSubsystem* M = UAshMapSubsystem::Get(W);
		if (!M) return;
		if (A.Num() >= 3) M->SetView(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2]));
		else M->Toggle();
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

namespace
{
// The first person the text calls by name (a name only one NPC has) whom the player has yet to speak to.
std::string NamedPerson(const ash::esm::WorldDatabase& Db, const ash::quest::Targets& Targets, const FString& Text, const TSet<FString>& Met)
{
	static TMap<FString, TArray<std::string>> Found;  // text -> the people in it, in order of mention
	TArray<std::string>* Had = Found.Find(Text);
	if (!Had)
	{
		TMap<FString, TPair<int32, std::string>> Names;  // name -> how many have it, one of them
		for (const auto& [Key, B] : Db.baseObjects())
			if (B.type == ash::esm::BaseType::Npc && B.name.size() >= 4)
			{
				auto& N = Names.FindOrAdd(FString(UTF8_TO_TCHAR(B.name.c_str())));
				++N.Key;
				N.Value = B.id;
			}
		TArray<TPair<int32, std::string>> Mentioned;
		for (const auto& [Name, N] : Names)
		{
			if (N.Key != 1) continue;
			const int32 At = Text.Find(Name, ESearchCase::CaseSensitive);
			if (At == INDEX_NONE) continue;
			const int32 End = At + Name.Len();
			if ((At > 0 && FChar::IsAlpha(Text[At - 1])) || (End < Text.Len() && FChar::IsAlpha(Text[End]))) continue;
			if (Targets.locate(N.Value)) Mentioned.Emplace(At, N.Value);
		}
		Mentioned.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		Had = &Found.Add(Text);
		for (const auto& M : Mentioned) Had->Add(M.Value);
	}
	for (const std::string& Id : *Had)
		if (!Met.Contains(FString(UTF8_TO_TCHAR(Id.c_str())).ToLower())) return Id;
	return {};
}
}

// The newest journal entry's quest that has somewhere to go.
void UAshMapSubsystem::UpdateQuest(const FString& Cell, const FVector2D& Here)
{
	const FString Was = Current.bValid ? Current.Quest + Current.Label : FString();
	Current = FAshQuestMark();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	UAshDialogueSubsystem* Dl = GetGameInstance()->GetSubsystem<UAshDialogueSubsystem>();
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

	TArray<FString> Order;
	TSet<FString> Met;  // IDs of people already spoken to (keys end "#id")
	for (const FString& Key : Dl->TalkedTo)
	{
		int32 At = INDEX_NONE;
		if (Key.FindLastChar(TEXT('#'), At)) Met.Add(Key.Mid(At + 1).ToLower());
	}
	if (const FString Followed = Dl->FollowedQuest(); !Followed.IsEmpty()) Order.Add(Followed);
	const auto TitleOf = [Sc](const FString& Id)
	{
		const ash::dialogue::Topic* T = Sc->DialogueData()->find(TCHAR_TO_UTF8(*Id));
		const ash::dialogue::Response* N = T ? T->questNameEntry() : nullptr;
		return SAshJournalWindow::QuestTitle(N ? FString(UTF8_TO_TCHAR(N->text.c_str())) : FString(), T ? FString(UTF8_TO_TCHAR(T->id.c_str())) : Id);
	};
	if (!Order.IsEmpty())
	{
		const FString Heading = TitleOf(Order[0]);
		for (int32 J = Dl->JournalEntries.Num() - 1; J >= 0; --J)
			if (TitleOf(Dl->JournalEntries[J].Quest) == Heading) { Order[0] = Dl->JournalEntries[J].Quest.ToLower(); break; }
	}
	const TSet<FString> Ours = Dl->OverlayFinished();
	bool bOnlyFollowed = false;
	if (!Order.IsEmpty())
		if (const int32* Stage = Sc->Journal.Find(Order[0]))
		{
			const ash::dialogue::Topic* T = Sc->DialogueData()->find(TCHAR_TO_UTF8(*Order[0]));
			const ash::dialogue::Response* E = T ? T->journalEntry(*Stage) : nullptr;
			bOnlyFollowed = !(E && E->questFinished) && !Ours.Contains(Order[0]);
		}
	if (!bOnlyFollowed)
		for (int32 I = Dl->JournalEntries.Num() - 1; I >= 0; --I) Order.Add(Dl->JournalEntries[I].Quest.ToLower());
	TSet<FString> Seen;
	for (int32 I = 0; I < Order.Num() && !Current.bValid; ++I)
	{
		const FString Quest = Order[I];
		if (Seen.Contains(Quest)) continue;
		Seen.Add(Quest);
		const int32* Stage = Sc->Journal.Find(Quest);
		if (!Stage) continue;
		const std::string Id = TCHAR_TO_UTF8(*Quest);
		Current.QuestId = Quest;
		const ash::dialogue::Topic* Topic = Sc->DialogueData()->find(Id);
		if (const ash::dialogue::Response* E = Topic ? Topic->journalEntry(*Stage) : nullptr; (E && E->questFinished) || Ours.Contains(Quest)) continue;
		const UAshCombatSubsystem* Fights = GetGameInstance()->GetSubsystem<UAshCombatSubsystem>();
		ash::quest::Target T = Targets->next(Id, *Stage, Have,
			[Fights](const std::string& Who) { return Fights && Fights->DeadCount(UTF8_TO_TCHAR(Who.c_str())) > 0; });
		// No later step to work from (Caius's Blades, say): the person the newest entry names.
		if (T.kind == ash::quest::TargetKind::None)
			for (int32 J = Dl->JournalEntries.Num() - 1; J >= 0; --J)
				if (Dl->JournalEntries[J].Quest.Equals(Quest, ESearchCase::IgnoreCase))
				{
					if (const std::string Named = NamedPerson(*D, *Targets, Dl->JournalEntries[J].Text, Met); !Named.empty())
						T = {ash::quest::TargetKind::Actor, Named};
					break;
				}
		if (T.kind == ash::quest::TargetKind::None) continue;
		const ash::dialogue::Response* N = Topic ? Topic->questNameEntry() : nullptr;
		Current.Quest = SAshJournalWindow::QuestTitle(N ? FString(UTF8_TO_TCHAR(N->text.c_str())) : FString(), Topic ? FString(UTF8_TO_TCHAR(Topic->id.c_str())) : Quest);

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
	if (Current.bValid)
		Current.Objective = Current.Quest + (Current.Label.StartsWith(TEXT("Ask ")) ? TEXT(" - ") : TEXT(" - find ")) + Current.Label;
	if (Current.bValid && Current.Quest + Current.Label != Was)
		UE_LOG(LogAshMap, Display, TEXT("Quest marker: %s -> %s at %.0f,%.0f%s"), *Current.Quest, *Current.Label, Current.At.X, Current.At.Y,
			Current.bArea ? TEXT(" (area)") : TEXT(""));
}

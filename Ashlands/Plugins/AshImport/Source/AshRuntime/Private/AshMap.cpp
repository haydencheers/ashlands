#include "AshMap.h"
#include "AshRide.h"
#include "AshCells.h"
#include "ash/world/LandEdges.h"

#include "Async/ParallelFor.h"

#include "AshInventory.h"
#include "AshPerks.h"
#include "AshJournalWindow.h"
#include "AshSky.h"
#include "AshMapPaint.h"
#include "AshMapLocal.h"
#include "AshWrite.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshMagic.h"
#include "AshOptions.h"
#include "AshColours.h"
#include "AshHandy.h"
#include "AshGamepad.h"
#include "AshCharacter.h"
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
#include "UObject/UObjectIterator.h"
#include "Rendering/DrawElements.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "TextureResource.h"
#include "Widgets/SLeafWidget.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/map/Painter.h"
#include "AshMapTown.h"
#include "AshTravelMap.h"
#include "Misc/App.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshMap, Log, All);

namespace
{
constexpr float kMapCell = 8192.f;
constexpr int32 kPixels = FAshMapPaint::kPlain;  // map units per cell side
constexpr float kRise = 1.6f * kPixels / kMapCell;  // map pixels per unit of height, a little exaggerated (I)
constexpr float kCompassRange = 3.f * kMapCell;  // how far a known place shows on the compass (I)
constexpr float kHintRange = 1.25f * kMapCell;   // how far an unknown one does (I)
const FLinearColor kInk(0.93f, 0.86f, 0.68f);
const FLinearColor& kPlace = AshColours::Place;  // buildings, ways and towns: never the colour of a quest
const FLinearColor& kQuest = AshColours::Quest;
const FLinearColor kMount(1.f, 0.55f, 0.12f);  // one's own beasts
const FLinearColor kLitQuest(1.f, 0.82f, 0.25f);  // highlighted in the list
const FLinearColor kOtherQuest(0.78f, 0.78f, 0.76f);  // quests not followed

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
	FString SensedName;    // the nearest of them, for who has the practice
	struct FEnemy { float Bearing = 0.f, Size = 0.f; };
	TArray<FEnemy> Enemies;
	TArray<float> Mounts;   // bearings of one's own beasts near by
	FString Quested, Goal;  // the marked quest and what to do
	struct FAim { float Bearing = 0.f; FString Name; int32 Up = 0; };  // Up: 1 higher up, -1 further down
	TArray<FAim> Quest;  // its targets, or the doors on the way to them
	// What the mark ahead stands for: said where there are several, or it is on another height.
	FString QuestAhead() const
	{
		const FAim* Best = nullptr;
		const auto Off = [this](const FAim& A) { return FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, A.Bearing)); };
		for (const FAim& A : Quest) if (Off(A) < 15.f && (!Best || Off(A) < Off(*Best))) Best = &A;
		if (!Best || (Quest.Num() < 2 && !Best->Up)) return FString();
		TArray<FString> Names;
		for (const FAim& A : Quest) if (A.Up == Best->Up && FMath::Abs(FMath::FindDeltaAngleDegrees(A.Bearing, Best->Bearing)) < 3.f) Names.AddUnique(A.Name);
		return FString::Join(Names, TEXT(", ")) + (Best->Up > 0 ? TEXT(" (higher up)") : Best->Up < 0 ? TEXT(" (further down)") : TEXT(""));
	}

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
		for (const float Bearing : Mounts)
			if (Seen(Bearing))
			{
				DrawBox(Out, Layer + 3, G, {X(Bearing), Y}, {12, 12}, FLinearColor(0, 0, 0, 0.8f));
				DrawBox(Out, Layer + 4, G, {X(Bearing), Y}, {8, 8}, kMount);
			}
		static const FSlateRoundedBoxBrush Dot{FLinearColor::White};
		for (const FEnemy& E : Enemies)
		{
			if (!Seen(E.Bearing)) continue;
			for (const float Rim : {2.f, 0.f})
				FSlateDrawElement::MakeBox(Out, Layer + (Rim > 0.f ? 2 : 3), G.ToPaintGeometry(FVector2f(E.Size + Rim), FSlateLayoutTransform(FVector2f(FVector2D(X(E.Bearing), Y) - (E.Size + Rim) * 0.5))),
					&Dot, ESlateDrawEffect::None, Rim > 0.f ? FLinearColor(0, 0, 0, 0.8f) : AshColours::Enemy);
		}
		for (const FMark& M : Marks)
		{
			if (!Seen(M.Bearing)) continue;
			const bool bKnown = !M.Name.IsEmpty();
			DrawBox(Out, Layer + 3, G, {X(M.Bearing), Y + 11}, {8, 8}, bKnown ? kPlace : FLinearColor(0.55f, 0.55f, 0.55f, 0.8f), PI / 4);
			const float Off = FMath::Abs(FMath::FindDeltaAngleDegrees(Heading, M.Bearing));
			if (bKnown && Off < 8.f && (!Ahead || M.Distance < Ahead->Distance)) Ahead = &M;
		}
		if (const FString Aim = QuestAhead(); !Aim.IsEmpty()) DrawLabel(Out, Layer + 4, G, {Mid, Y + 30}, Aim, 11, kQuest);
		else if (Ahead) DrawLabel(Out, Layer + 4, G, {Mid, Y + 30}, Ahead->Name, 11, kInk);
		for (const auto& [Bearing, Name, Up] : Quest)
		{
			const float Turn = FMath::FindDeltaAngleDegrees(Heading, Bearing);
			const double At = Mid + FMath::Clamp(Turn, -kSpan, kSpan) / kSpan * Width * 0.5;
			DrawBox(Out, Layer + 4, G, {At, Y - 11}, {12, 12}, FLinearColor(0, 0, 0, 0.8f), PI / 4);
			DrawBox(Out, Layer + 5, G, {At, Y - 11}, {8, 8}, kQuest, PI / 4);
		}
		if (!SensedName.IsEmpty()) DrawLabel(Out, Layer + 5, G, {Mid, Y + 84}, SensedName, 11, FLinearColor(0.55f, 0.8f, 1.f));
		if (!Goal.IsEmpty())
		{
			DrawLabel(Out, Layer + 5, G, {Mid, Y + 47}, Quested, 10, kQuest * 0.75f);
			DrawLabel(Out, Layer + 5, G, {Mid, Y + 64}, Goal, 12, kQuest);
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

	const FAshMapPaint* Paint = nullptr;
	TFunction<float(FVector2D)> Explored;  // how far a point of the map has been explored, 0 to 1
	TFunction<FAshMapTown*()> Town;  // made when first looked at from close by
	FAshMapTown* Standing = nullptr;
	static constexpr double kNearest = 30.0;
	FIntPoint MinCell = FIntPoint::ZeroValue, MaxCell = FIntPoint::ZeroValue;
	mutable TArray<FAshMapWant> Wanted;  // cells worth a finer picture, the nearest first
	const TArray<float>* Relief = nullptr;
	FIntPoint MapSize = FIntPoint(1, 1);  // pixels
	// The land as it was last drawn, to be drawn again while nothing moves: working it out took a third of the time of a picture.
	struct FStill
	{
		FVector2D Centre, Size, At, To;
		double Distance = 0.0, Yaw = 0.0, Pitch = 0.0;
		int32 Close = 0, Clear = 0;
		bool operator==(const FStill& O) const = default;
	};
	struct FKept { const FSlateBrush* With; TArray<FSlateVertex> Verts; TArray<SlateIndex> Indices; };
	mutable FStill StillOf;
	mutable TArray<FKept> Kept;
	const int32* ClearRound = nullptr;
	TArray<TPair<FVector2D, FString>> Marks;  // in map pixels
	TArray<TPair<FVector2D, FString>> Doors;  // the ways into known towns' houses
	TArray<float> DoorsHigh;                  // and how high each is, original units
	float PlayerHigh = -1e9f;
	FVector2D Pointer = FVector2D(-1.0, -1.0);  // where the mouse last was
	FVector2D Player = FVector2D::ZeroVector;
	float PlayerHeading = 0.f;
	struct FDot
	{
		FVector2D At = FVector2D::ZeroVector;
		float Radius = 0.f;  // map pixels; 0 for a point
		FString Label, Title;  // Title: of its quest, as in the list
		bool bActive = false;
		float High = -1e9f;  // original units
	};
	TArray<FDot> Dots;  // the quests' targets, the active quest's last
	struct FPlanDot
	{
		FVector At = FVector::ZeroVector;  // original units: the target, or the door on the way to it
		float Radius = 0.f;                // outdoors, an area to search
		FString Label, Title;
		bool bActive = false;
	};
	TArray<FPlanDot> PlanDots;  // the same on the map of the surroundings
	// Where such a mark is drawn: what lies beyond the picture at its rim, on the way there.
	FVector2D PlanMark(FVector2D Size, const FPlanDot& D, bool* bBeyond = nullptr) const
	{
		const FVector2D P = PlanAt(Size, FVector2D(D.At)), Mid = PlanAt(Size, FVector2D(Stands));
		const FBox2D Rim(FVector2D(Rows.IsEmpty() ? 46.0 : 400.0, 106.0), Size - FVector2D(46, 76));  // clear of the heading and the list
		if (P.X >= 46.0 && P.Y >= 66.0 && P.X <= Rim.Max.X && P.Y <= Rim.Max.Y && !OnList(P, Size)) return P;
		if (bBeyond) *bBeyond = !Rim.IsInside(P);
		if (Rim.IsInside(P)) return P;
		// From where the player stands when that is in the picture, else from its middle.
		const FVector2D From = Rim.IsInside(Mid) ? Mid : Size * 0.5, Way = P - From;
		double Part = 1.0;
		if (Way.X > 0.0) Part = FMath::Min(Part, (Rim.Max.X - From.X) / Way.X);
		if (Way.X < 0.0) Part = FMath::Min(Part, (Rim.Min.X - From.X) / Way.X);
		if (Way.Y > 0.0) Part = FMath::Min(Part, (Rim.Max.Y - From.Y) / Way.Y);
		if (Way.Y < 0.0) Part = FMath::Min(Part, (Rim.Min.Y - From.Y) / Way.Y);
		return From + Way * Part;
	}
	bool PickOnPlan(FVector2D Size, FVector2D At)
	{
		// Several quests may go by one door: each click takes the next of them.
		TArray<FString> Titles;
		int32 Now = INDEX_NONE;
		for (const FPlanDot& D : PlanDots)
			if ((PlanMark(Size, D) - At).SizeSquared() <= 18.0 * 18.0)
			{
				if (D.bActive) Now = Titles.AddUnique(D.Title);
				else Titles.AddUnique(D.Title);
			}
		Titles.Sort();
		if (Titles.IsEmpty()) return false;
		for (const FPlanDot& D : PlanDots) if (D.bActive && Now != INDEX_NONE) Now = Titles.Find(D.Title);
		return PickTitle(Titles[Now == INDEX_NONE ? 0 : (Now + 1) % Titles.Num()], Size);
	}
	struct FRow { FString Quest, Title, Goal; bool bActive = false, bPlaced = false; };
	TArray<FRow> Rows;  // the quests to choose from
	int32 Chosen = 0, FirstRow = 0;
	DECLARE_DELEGATE_OneParam(FOnPick, const FString&);
	FOnPick OnPick;
	FSimpleDelegate OnClose;
	bool bLocal = false;

	// ---- The surroundings: the plan of the place, north up (AshMapLocal.h) ----
	const FAshPlan* Plan = nullptr;  // indoors; none outdoors, where Walked says what has been seen
	TFunction<float(FVector2D)> Walked;
	const FAshPlanPictures* Pictures = nullptr;
	FString When;                    // the date and the time of day
	FString Heading() const { return Place.IsEmpty() ? When : Place + TEXT("     ") + When; }
	FString Place;                   // where the player is: the room, the town or landmark, else the region
	FString Cell;                    // whose notes to show: an interior, or empty
	TArray<FAshPlanDoor> Ways;       // the doors seen
	const TArray<FAshMapNote>* Notes = nullptr;
	TArray<AshRide::FSpot> Mounts;  // one's own, wherever they wait
	FVector Stands = FVector::ZeroVector;        // the player's feet, original units
	FVector2D PlanCentre = FVector2D::ZeroVector;  // original units, as all of this
	double PlanWide = 3800.0;        // what fits in the shorter side
	FBox2D PlanReach = FBox2D(ForceInit);  // where the middle of the view may be: one could go on into the grey for ever (the owner, 30 December)
	void HoldPlan() { if (PlanReach.bIsValid) PlanCentre = PlanReach.GetClosestPointTo(PlanCentre); }
	int32 Storey = 0;                // the one looked at
	bool bFlicked = false;
	mutable TArray<FIntVector> PlanWanted;  // pictures to take
	DECLARE_DELEGATE_TwoParams(FOnNote, FVector, int32);
	FOnNote OnNote;                  // write there, or change that one

	static double PlanScale(FVector2D Size, double Wide) { return FMath::Min(Size.X, Size.Y) / Wide; }
	FVector2D PlanAt(FVector2D Size, FVector2D P) const { const FVector2D D = (P - PlanCentre) * PlanScale(Size, PlanWide); return Size * 0.5 + FVector2D(D.X, -D.Y); }
	FVector2D PlanPoint(FVector2D Size, FVector2D At) const { const FVector2D D = (At - Size * 0.5) / PlanScale(Size, PlanWide); return PlanCentre + FVector2D(D.X, -D.Y); }
	bool OtherStorey(double Z) const { return Plan && FMath::Abs(FAshPlan::StoreyOf(Z) - Storey) > 1; }
	void PlanZoom(FVector2D Size, FVector2D At, double By)
	{
		const FVector2D Held = PlanPoint(Size, At);
		PlanWide = FMath::Clamp(PlanWide * By, 800.0, 16000.0);
		PlanCentre += Held - PlanPoint(Size, At);
		HoldPlan();
	}
	void PlanClimb(int32 Way) { if (Plan) Storey = Plan->Next(Storey, Way); }
	int32 NoteAt(FVector2D Size, FVector2D At) const
	{
		int32 Best = INDEX_NONE;
		double Near = 16.0 * 16.0;
		for (int32 I = 0; Notes && I < Notes->Num(); ++I)
			if ((*Notes)[I].Cell == Cell)
				if (const double Off = (PlanAt(Size, FVector2D((*Notes)[I].At)) - At).SizeSquared(); Off < Near) { Near = Off; Best = I; }
		return Best;
	}
	void NoteHere(FVector2D Size, FVector2D At)
	{
		OnNote.ExecuteIfBound(FVector(PlanPoint(Size, At), Plan ? Storey * FAshPlan::kStorey : Stands.Z), NoteAt(Size, At));
	}
	// Where the controller points, or the mouse.
	FVector2D PlanCursor(FVector2D Size) const { return AshPad::Active() || Pointer.X < 0.0 ? Size * 0.5 : Pointer; }

	// The view: the map pixel looked at, how far off, which way (degrees clockwise from north) and how steeply.
	FVector2D Centre = FVector2D::ZeroVector;
	double Distance = 420.0;
	float Yaw = 0.f, Pitch = 52.f;

	void Construct(const FArguments&) {}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(800, 600); }
	virtual bool SupportsKeyboardFocus() const override { return true; }

	// Zooming keeps one point of the ground where it is on the screen: the one under the cursor, or the middle.
	double WantDistance = 420.0;
	FVector2D HoldScreen = FVector2D::ZeroVector, HoldPoint = FVector2D::ZeroVector;
	double HoldHeight = 0.0;

	// The map point at height Z that is seen at a place on the screen. False above the horizon.
	bool PointAt(FVector2D Size, FVector2D Screen, double Z, FVector2D& Out) const
	{
		const double F = Size.Y * 1.2, U = (Screen.X - Size.X * 0.5) / F, V = (Size.Y * 0.5 - Screen.Y) / F;
		const double Cp = FMath::Cos(FMath::DegreesToRadians(Pitch)), Sp = FMath::Sin(FMath::DegreesToRadians(Pitch));
		const double Under = Sp - V * Cp;
		if (Under < 0.01) return false;
		const double Ry = (Z * Cp - V * (Distance - Z * Sp)) / Under, Rx = U * (Distance - Ry * Cp - Z * Sp);
		const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
		Out = Centre + FVector2D(Rx * C - Ry * S, Rx * S + Ry * C);
		return true;
	}
	// The ground seen there: down the line of sight until it goes below the land.
	bool GroundAt(FVector2D Size, FVector2D Screen, FVector2D& Point, double& Z) const
	{
		constexpr double kTop = 160.0;  // above the highest peak
		constexpr int32 kSteps = 80;
		const FSurface Land(*this);
		for (int32 I = 0; I <= kSteps; ++I)
		{
			Z = kTop * (kSteps - I) / kSteps;
			if (!PointAt(Size, Screen, Z, Point)) return false;
			if (Land.At(Point) < Z) continue;
			double Low = Z, High = Z + kTop / kSteps;
			for (int32 J = 0; J < 8; ++J)
			{
				Z = (Low + High) * 0.5;
				PointAt(Size, Screen, Z, Point);
				(Land.At(Point) < Z ? High : Low) = Z;
			}
			return true;
		}
		Z = 0.0;
		return PointAt(Size, Screen, Z, Point);
	}
	void Hold(FVector2D Size, FVector2D Screen)
	{
		HoldScreen = Screen;
		if (GroundAt(Size, Screen, HoldPoint, HoldHeight)) return;
		HoldScreen = Size * 0.5;
		GroundAt(Size, HoldScreen, HoldPoint, HoldHeight);
	}
	void SetDistance(FVector2D Size, double To)
	{
		Distance = FMath::Clamp(To, kNearest, 3200.0);
		if (FVector2D Now; PointAt(Size, HoldScreen, HoldHeight, Now)) MoveCentre(HoldPoint - Now);
	}
	void MoveCentre(FVector2D By)
	{
		Centre.X = FMath::Clamp(Centre.X + By.X, 0.0, double(MapSize.X));
		Centre.Y = FMath::Clamp(Centre.Y + By.Y, 0.0, double(MapSize.Y));
	}
	void Wheel(FVector2D Size, FVector2D Screen, float Notches)
	{
		Hold(Size, Screen);
		WantDistance = FMath::Clamp(WantDistance * FMath::Pow(0.8, double(Notches)), kNearest, 3200.0);
	}

	virtual void Tick(const FGeometry& G, const double, const float Delta) override
	{
		const FVector2D Size = G.GetLocalSize();
		const FVector2D Move = AshPad::LeftStick(), Turn = AshPad::RightStick();
		const float Zoom = AshPad::Triggers();
		if (bLocal)
		{
			PlanCentre += Move * PlanWide * 0.8 * Delta;
			HoldPlan();
			if (FMath::Abs(Zoom) > 0.1f) PlanZoom(Size, Size * 0.5, FMath::Pow(0.3, double(Zoom * Delta)));
			if (const bool bFlick = FMath::Abs(Turn.Y) > 0.6; bFlick != bFlicked)
			{
				bFlicked = bFlick;
				if (bFlick) PlanClimb(Turn.Y > 0 ? 1 : -1);
			}
			return;
		}
		if (!Move.IsNearlyZero() || !Turn.IsNearlyZero()) WantDistance = Distance;  // moving ends a zoom under way
		if (FMath::Abs(Zoom) > 0.1f)
		{
			Hold(Size, Size * 0.5);
			SetDistance(Size, Distance * FMath::Pow(0.3, double(Zoom * Delta)));
			WantDistance = Distance;
		}
		else if (Distance != WantDistance)  // glide to where the wheel asked for
		{
			const double Left = WantDistance / Distance;
			SetDistance(Size, FMath::Abs(Left - 1.0) < 0.002 ? WantDistance : Distance * FMath::Pow(Left, 1.0 - FMath::Exp(-14.0 * Delta)));
		}
		Yaw = FMath::UnwindDegrees(Yaw + float(Turn.X) * 90.f * Delta);
		Pitch = FMath::Clamp(Pitch + float(Turn.Y) * 60.f * Delta, 25.f, 89.f);
		const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), Sn = FMath::Sin(FMath::DegreesToRadians(Yaw));
		const double Rx = Move.X * Distance * 0.8 * Delta, Ry = -Move.Y * Distance * 0.8 * Delta;
		MoveCentre(FVector2D(Rx * C - Ry * Sn, Rx * Sn + Ry * C));
		if (!Standing && Distance < FAshMapTown::kAhead && Town) Standing = Town();
		if (Standing) Standing->Tick({Centre, Size * G.Scale, Distance, Yaw, Pitch}, Delta);
	}
	// Hills are drawn higher than they are, but not from close by, where houses stand on them in their true size.
	double Steepness() const { return kRise * FMath::Lerp(1.0 / 1.6, 1.0, FMath::SmoothStep(FAshMapTown::kFull, FAshMapTown::kFrom, Distance)); }

	virtual FReply OnKeyDown(const FGeometry& G, const FKeyEvent& Event) override
	{
		const FKey Key = Event.GetKey();
		if (Key == EKeys::Escape || Key == EKeys::N || Key == EKeys::Gamepad_FaceButton_Right) OnClose.ExecuteIfBound();
		else if (Key == EKeys::L || Key == EKeys::E || Key == EKeys::Gamepad_FaceButton_Left) bLocal = !bLocal;  // (the pad sends its X as E)
		else if (Key == EKeys::R && bLocal)  // (and its Y as R)
		{
			const FVector2D Size = G.GetLocalSize().X > 1.0 ? FVector2D(G.GetLocalSize()) : FVector2D(1600, 900);  // nothing is laid out in a test
			NoteHere(Size, PlanCursor(Size));
		}
		else if ((Key == EKeys::Q || Key == EKeys::F) && bLocal) PlanClimb(Key == EKeys::F ? 1 : -1);
		else if (Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up) Choose(Chosen - 1, G.GetLocalSize());
		else if (Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down) Choose(Chosen + 1, G.GetLocalSize());
		else if ((Key == EKeys::Enter || Key == EKeys::Gamepad_FaceButton_Bottom) && Rows.IsValidIndex(Chosen)) Pick(Chosen);
		return FReply::Handled();
	}
	virtual FReply OnMouseWheel(const FGeometry& G, const FPointerEvent& E) override
	{
		const FVector2D At = G.AbsoluteToLocal(E.GetScreenSpacePosition()), Size = G.GetLocalSize();
		if (OnList(At, Size)) FirstRow = FMath::Clamp(FirstRow - FMath::Sign(E.GetWheelDelta()) * 2, 0, FMath::Max(0, Rows.Num() - RowsShown(Size)));
		else if (!bLocal) Wheel(Size, At, E.GetWheelDelta());
		else if (E.IsShiftDown()) PlanClimb(E.GetWheelDelta() > 0 ? 1 : -1);
		else PlanZoom(Size, At, FMath::Pow(0.8, double(E.GetWheelDelta())));
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& G, const FPointerEvent& E) override
	{
		const FVector2D At = G.AbsoluteToLocal(E.GetScreenSpacePosition());
		if (!bLocal || E.GetEffectingButton() != EKeys::LeftMouseButton || OnList(At, G.GetLocalSize())) return OnMouseButtonDown(G, E);
		NoteHere(G.GetLocalSize(), At);
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override
	{
		const FVector2D At = G.AbsoluteToLocal(E.GetScreenSpacePosition());
		Dragged = 0.0;
		if (!OnList(At, G.GetLocalSize())) return FReply::Handled().CaptureMouse(SharedThis(this));
		if (const int32 I = RowAt(At, G.GetLocalSize()); I != INDEX_NONE && E.GetEffectingButton() == EKeys::LeftMouseButton) Pick(I);
		return FReply::Handled();
	}
	virtual FReply OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E) override
	{
		// A click, not the end of a drag: on a quest's marker it chooses the quest (D115).
		if (HasMouseCapture() && Dragged < 6.0 && E.GetEffectingButton() == EKeys::LeftMouseButton)
		{
			const FVector2D Size = G.GetLocalSize(), At = G.AbsoluteToLocal(E.GetScreenSpacePosition());
			if (!bLocal) PickAt(Size, At);
			else if (NoteAt(Size, At) != INDEX_NONE)  // on a note: opens it
			{
				NoteHere(Size, At);
				return FReply::Handled().ReleaseMouseCapture();
			}
			else PickOnPlan(Size, At);
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	bool ScreenOf(FVector2D Size, FVector2D P, FVector2D& Out, float High = -1e9f) const { const FSurface Land(*this); return OnScreen(Size, P, MarkHeight(Land, P, High), Out); }
	double Dragged = 0.0;  // how far the mouse went since the button went down
	int32 DotAt(FVector2D Size, FVector2D At) const
	{
		int32 Best = INDEX_NONE;
		double Near = 20.0 * 20.0;
		for (int32 I = 0; I < Dots.Num(); ++I)  // the mark itself, or its name below
		{
			FVector2D P;
			if (!ScreenOf(Size, Dots[I].At, P, Dots[I].High)) continue;
			const double Off = FMath::Min((P - At).SizeSquared(), FMath::Abs(P.X - At.X) < 60 && FMath::Abs(P.Y + 18 - At.Y) < 8 ? 15.0 * 15.0 : 1e9);
			if (Off < Near) { Near = Off; Best = I; }
		}
		return Best;
	}
	bool PickAt(FVector2D Size, FVector2D At)
	{
		const int32 D = DotAt(Size, At);
		if (D == INDEX_NONE) return false;
		return PickTitle(Dots[D].Title, Size);
	}
	bool PickTitle(const FString& Title, FVector2D Size)
	{
		const int32 I = Rows.IndexOfByPredicate([&](const FRow& R) { return R.Title == Title; });
		if (I == INDEX_NONE) return false;
		Choose(I, Size);
		if (!Rows[I].bActive) Pick(I);
		return true;
	}

	// ---- The list of quests, on the left ----
	static constexpr double kListX = 16, kListY = 48, kListWide = 330, kListHead = 28, kRowHigh = 24;
	int32 RowsShown(FVector2D Size) const { return FMath::Clamp(int32((Size.Y - kListY - kListHead - 60) / kRowHigh), 1, FMath::Max(1, Rows.Num())); }
	bool OnList(FVector2D At, FVector2D Size) const
	{
		return Rows.Num() && At.X >= kListX && At.X < kListX + kListWide && At.Y >= kListY && At.Y < kListY + kListHead + RowsShown(Size) * kRowHigh;
	}
	int32 RowAt(FVector2D At, FVector2D Size) const
	{
		const int32 I = FirstRow + FMath::FloorToInt32((At.Y - kListY - kListHead) / kRowHigh);
		return OnList(At, Size) && At.Y >= kListY + kListHead && Rows.IsValidIndex(I) ? I : INDEX_NONE;
	}
	void Choose(int32 I, FVector2D Size)
	{
		Chosen = FMath::Clamp(I, 0, FMath::Max(0, Rows.Num() - 1));
		FirstRow = FMath::Clamp(FirstRow, FMath::Max(0, Chosen - RowsShown(Size) + 1), Chosen);
	}
	void Pick(int32 I)
	{
		Chosen = I;
		const FString Quest = Rows[I].Quest;  // the rows are made anew
		OnPick.ExecuteIfBound(Quest);
	}
	void PaintList(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G) const
	{
		if (Rows.IsEmpty()) return;
		const FVector2D Size = G.GetLocalSize();
		const int32 Shown = RowsShown(Size);
		const auto Box = [&](double Y, double High, FLinearColor C) { DrawBox(Out, Layer, G, {kListX + kListWide * 0.5, Y + High * 0.5}, {kListWide, High}, C); };
		const auto Write = [&](double X, double Y, const FString& Text, int32 Points, FLinearColor C)
		{
			FSlateDrawElement::MakeText(Out, Layer + 2, G.ToPaintGeometry(FVector2f(float(kListWide), float(kRowHigh)), FSlateLayoutTransform(FVector2f(float(X), float(Y)))), Text,
				FCoreStyle::GetDefaultFontStyle("Regular", Points), ESlateDrawEffect::None, C);
		};
		// What the chosen one asks for, along the top.
		if (Rows.IsValidIndex(Chosen))
			DrawLabel(Out, Layer + 1, G, {Size.X * 0.5, 46}, !Rows[Chosen].Goal.IsEmpty() ? Rows[Chosen].Goal : Rows[Chosen].Title + TEXT(": no place is known, see the journal"), 13, Rows[Chosen].bActive ? kQuest : kLitQuest);
		Box(kListY, kListHead + Shown * kRowHigh, FLinearColor(0.01f, 0.01f, 0.01f, 0.72f));
		Write(kListX + 8, kListY + 5, Rows.Num() > Shown ? FString::Printf(TEXT("Quests  %d-%d of %d"), FirstRow + 1, FMath::Min(FirstRow + Shown, Rows.Num()), Rows.Num()) : FString(TEXT("Quests")), 11, kInk * 0.8f);
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", 11);
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		for (int32 I = 0; I < Shown && Rows.IsValidIndex(FirstRow + I); ++I)
		{
			const FRow& Row = Rows[FirstRow + I];
			const double Y = kListY + kListHead + I * kRowHigh;
			if (FirstRow + I == Chosen) Box(Y, kRowHigh, FLinearColor(1.f, 1.f, 1.f, 0.10f));
			// Blue: shown by the compass. Yellow: highlighted. White: has a place to go. Grey: none is known.
			const FLinearColor C = Row.bActive ? kQuest : FirstRow + I == Chosen ? kLitQuest : Row.bPlaced ? FLinearColor(0.92f, 0.92f, 0.9f) : FLinearColor(0.5f, 0.5f, 0.48f);
			DrawBox(Out, Layer + 1, G, {kListX + 14, Y + kRowHigh * 0.5}, {7, 7}, C, PI / 4);
			FString Title = Row.Title;
			while (Title.Len() > 4 && Measure->Measure(Title, Font).X > kListWide - 36) Title = Title.LeftChop(4).TrimEnd() + TEXT("...");
			Write(kListX + 26, Y + 3, Title, 11, C);
		}
	}

	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
	{
		Pointer = G.AbsoluteToLocal(E.GetScreenSpacePosition());
		if (!HasMouseCapture()) return FReply::Handled();
		const FVector2D Delta = E.GetCursorDelta() / G.Scale;
		Dragged += Delta.Size();
		if (bLocal)
		{
			PlanCentre += FVector2D(-Delta.X, Delta.Y) / PlanScale(G.GetLocalSize(), PlanWide);
			HoldPlan();
		}
		else if (E.IsMouseButtonDown(EKeys::RightMouseButton))
		{
			WantDistance = Distance;
			Yaw = FMath::UnwindDegrees(Yaw - float(Delta.X) * 0.35f);
			Pitch = FMath::Clamp(Pitch + float(Delta.Y) * 0.3f, 25.f, 89.f);
		}
		else
		{
			// Drag the ground with the cursor.
			WantDistance = Distance;
			const double PerUnit = Distance / Focal(G);
			const double Rx = -Delta.X * PerUnit, Ry = -Delta.Y * PerUnit / FMath::Sin(FMath::DegreesToRadians(Pitch));
			const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
			MoveCentre(FVector2D(Rx * C - Ry * S, Rx * S + Ry * C));
		}
		return FReply::Handled();
	}

	static double Focal(const FGeometry& G) { return G.GetLocalSize().Y * 1.2; }
	// The sea is flat at zero.
	double Rise(int32 X, int32 Y) const
	{
		if (!Relief || X < 0 || Y < 0 || X >= MapSize.X || Y >= MapSize.Y) return 0.0;
		return FMath::Max(0.f, (*Relief)[Y * MapSize.X + X]) * Steepness();
	}

	// The land as it is drawn: a grid of every Step'th pixel, coarser from afar. The step only doubles or halves, and
	// before it does the points about to go have already sunk into the coarser grid, so zooming never makes the hills jump.
	struct FSurface
	{
		const SAshMapWindow& M;
		int32 Step = 1;
		double Blend = 0.0;  // 0 this grid, 1 the next coarser one
		explicit FSurface(const SAshMapWindow& InM) : M(InM)
		{
			const double Level = FMath::Log2(FMath::Max(1.0, 2.0 * M.Reach() / 360.0));
			const int32 Up = FMath::CeilToInt32(Level);
			Step = 1 << Up;
			Blend = Up ? FMath::SmoothStep(0.5, 1.0, Level - (Up - 1)) : 0.0;
		}
		double Vertex(int32 I, int32 J) const
		{
			const double Fine = M.Rise(I * Step, J * Step);
			const int32 Oi = I & 1, Oj = J & 1;
			if (Blend <= 0.0 || !(Oi || Oj)) return Fine;
			// Midway along an edge of the coarser grid, or along the diagonal its triangles share.
			const double Coarse = 0.5 * (M.Rise((I + Oi) * Step, (J - Oj) * Step) + M.Rise((I - Oi) * Step, (J + Oj) * Step));
			return FMath::Lerp(Fine, Coarse, Blend);
		}
		double At(FVector2D P) const
		{
			const double X = P.X / Step, Y = P.Y / Step;
			const int32 I = FMath::FloorToInt32(X), J = FMath::FloorToInt32(Y);
			const double U = X - I, V = Y - J, B = Vertex(I + 1, J), C = Vertex(I, J + 1);
			if (U + V <= 1.0) { const double A = Vertex(I, J); return A + (B - A) * U + (C - A) * V; }
			const double D = Vertex(I + 1, J + 1);
			return D + (C - D) * (1.0 - U) + (B - D) * (1.0 - V);
		}
	};
	// Where a mark goes that is so high up (original units): on the ground from afar, where the town is only painted on it, and as the houses rise up
	// to its own height: in Vivec all doors of a canton lay at the water before (the owner, 31 December).
	double MarkHeight(const FSurface& Land, FVector2D P, float High) const
	{
		const double Low = Land.At(P);
		return FMath::Lerp(FMath::Max(Low, double(High) * Steepness()), Low, FMath::SmoothStep(FAshMapTown::kFull, FAshMapTown::kFrom, Distance));
	}
	// For tests: how far above the ground the mark with this name is, in original units; less than nought: there is none.
	double Lifted(const FString& Name) const
	{
		const FSurface Land(*this);
		for (int32 I = 0; I < Doors.Num(); ++I) if (Doors[I].Value.Contains(Name)) return (MarkHeight(Land, Doors[I].Key, DoorsHigh[I]) - Land.At(Doors[I].Key)) / Steepness();
		for (const FDot& D : Dots) if (D.Label.Contains(Name)) return (MarkHeight(Land, D.At, D.High) - Land.At(D.At)) / Steepness();
		return -1.0;
	}
	double Reach() const { return Distance * 2.6; }

	// Map point and height to screen. False behind or too close to the eye.
	bool OnScreen(FVector2D Size, FVector2D P, double Z, FVector2D& Screen, double* DepthOut = nullptr) const
	{
		const double F = Size.Y * 1.2, C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
		const double Cp = FMath::Cos(FMath::DegreesToRadians(Pitch)), Sp = FMath::Sin(FMath::DegreesToRadians(Pitch));
		const FVector2D D = P - Centre;
		const double Rx = D.X * C + D.Y * S, Ry = -D.X * S + D.Y * C;  // across, and towards the viewer
		const double Depth = Distance - Ry * Cp - Z * Sp;
		if (DepthOut) *DepthOut = Depth;
		if (Depth < Distance * 0.12) return false;
		Screen = FVector2D(Size.X * 0.5 + F * Rx / Depth, Size.Y * 0.5 - F * (Z * Cp - Ry * Sp) / Depth);
		return true;
	}
	// How many dots of the screen a cell is wide where it is seen; 0 when it is not.
	double CellWide(FVector2D Size, const FSurface& Land, FIntPoint Block) const
	{
		const FVector2D Mid((Block.X + 0.5) * kPixels, (Block.Y + 0.5) * kPixels);
		FVector2D At;
		double Depth = 0.0;
		if (!OnScreen(Size, Mid, Land.At(Mid), At, &Depth)) return 0.0;
		const double Wide = Size.Y * 1.2 * kPixels / Depth;
		return At.X > -Wide && At.Y > -Wide && At.X < Size.X + Wide && At.Y < Size.Y + Wide ? Wide : 0.0;
	}
	// The cells worth a finer picture: the largest on the screen first.
	TArray<FAshMapWant> Wants(FVector2D Size, double Scale) const
	{
		TArray<TPair<double, FAshMapWant>> Close;
		const FSurface Land(*this);
		const double Far = FMath::Min(Reach(), 1500.0);
		for (int32 Y = FMath::Max(0, FMath::FloorToInt32((Centre.Y - Far) / kPixels)); Y < FMath::Min(MapSize.Y / kPixels, FMath::CeilToInt32((Centre.Y + Far) / kPixels)); ++Y)
			for (int32 X = FMath::Max(0, FMath::FloorToInt32((Centre.X - Far) / kPixels)); X < FMath::Min(MapSize.X / kPixels, FMath::CeilToInt32((Centre.X + Far) / kPixels)); ++X)
				if (const double Across = CellWide(Size, Land, {X, Y}) * Scale; Across > 90.0)
					Close.Emplace(-Across, FAshMapWant{FIntPoint(MinCell.X + X, MaxCell.Y - Y), Across > 340.0 ? 512 : 256});
		Close.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		TArray<FAshMapWant> Out;
		for (int32 I = 0; I < FMath::Min(Close.Num(), 60); ++I) Out.Add(Close[I].Value);
		return Out;
	}
	// The doors in view, nearest the cursor (or the middle, with a controller) first, and which of them have room for a name.
	struct FDoor { int32 Index; FVector2D At, Name; bool bNamed; };
	TArray<FDoor> DoorsSeen(FVector2D Size) const
	{
		TArray<FDoor> Out;
		if (Distance >= 190.0) return Out;
		const FSurface Land(*this);
		const FVector2D Eye = AshPad::Active() || Pointer.X < 0.0 ? Size * 0.5 : Pointer;
		for (int32 I = 0; I < Doors.Num(); ++I)
		{
			FVector2D At;
			if ((Doors[I].Key - Centre).SizeSquared() > FMath::Square(Reach()) || !OnScreen(Size, Doors[I].Key, MarkHeight(Land, Doors[I].Key, DoorsHigh[I]), At)) continue;
			if (At.X >= 0 && At.Y >= 0 && At.X <= Size.X && At.Y <= Size.Y) Out.Add({I, At, At + FVector2D(0, 13), false});
		}
		Out.Sort([Eye](const FDoor& A, const FDoor& B) { return FVector2D::DistSquared(A.At, Eye) < FVector2D::DistSquared(B.At, Eye); });
		TArray<FBox2D> Taken;
		TSet<FString> Named;
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", 10);
		for (FDoor& D : Out)
		{
			const FString& Name = Doors[D.Index].Value;
			if (Distance > kAllNames && FVector2D::Distance(D.At, Eye) > 90.0) break;
			if (Named.Contains(Name)) continue;
			const FVector2D Box = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Name, Font);
			const FBox2D Space(D.Name - Box * 0.5, D.Name + Box * 0.5);
			if (Taken.ContainsByPredicate([&](const FBox2D& B) { return B.Intersect(Space); })) continue;
			Taken.Add(Space);
			Named.Add(Name);
			D.bNamed = true;
		}
		return Out;
	}
	static constexpr double kAllNames = 110.0;  // nearer than this every house has its name

	// The pictures of the plan in view, square by square: what has not been seen is left dark, another storey is dimmer.
	int32 PaintPlan(const FGeometry& G, FSlateWindowElementList& Out, int32 Layer) const
	{
		constexpr int32 N = FAshPlan::kAcross;
		const FVector2D Size = G.GetLocalSize(), Low = PlanPoint(Size, FVector2D(0, Size.Y)), High = PlanPoint(Size, FVector2D(Size.X, 0));
		const FSlateRenderTransform& Xf = G.GetAccumulatedRenderTransform();
		TArray<TPair<double, FIntVector>> Wants;
		for (int32 Ty = FMath::FloorToInt32(Low.Y / FAshPlan::kTile); Ty <= FMath::FloorToInt32(High.Y / FAshPlan::kTile); ++Ty)
			for (int32 Tx = FMath::FloorToInt32(Low.X / FAshPlan::kTile); Tx <= FMath::FloorToInt32(High.X / FAshPlan::kTile); ++Tx)
			{
				// How well each square is known (with a rim of the neighbours', for soft edges), and from which storey to show it.
				float Known[N + 2][N + 2];
				int32 Level[N + 2][N + 2];
				TMap<int32, int32> Levels;
				for (int32 J = 0; J < N + 2; ++J)
					for (int32 I = 0; I < N + 2; ++I)
					{
						const FIntPoint Sq(Tx * N + I - 1, Ty * N + J - 1);
						int32 At = 0;
						Known[J][I] = Plan ? (Plan->Nearest(Sq, Storey, At) ? 1.f : 0.f) : Walked ? Walked((FVector2D(Sq) + 0.5) * FAshPlan::kSquare) : 1.f;
						Level[J][I] = At;
						if (Known[J][I] > 0.f && I && J && I <= N && J <= N) ++Levels.FindOrAdd(At);
					}
				const double Off = (FVector2D(Tx + 0.5, Ty + 0.5) * FAshPlan::kTile - PlanCentre).SizeSquared();
				for (const auto& [At, Count] : Levels)
				{
					const FIntVector Key(Tx, Ty, At);
					Wants.Emplace(Off, Key);
					const FSlateBrush* Picture = Pictures ? Pictures->Find(Key) : nullptr;
					if (!Picture) continue;
					const float Dim = Plan && FMath::Abs(At - Storey) > 1 ? 0.45f : 1.f;
					TArray<FSlateVertex> Verts;
					TArray<SlateIndex> Indices;
					for (int32 J = 1; J <= N; ++J)
						for (int32 I = 1; I <= N; ++I)
						{
							if (Known[J][I] <= 0.f || Level[J][I] != At) continue;
							const SlateIndex First = SlateIndex(Verts.Num());
							for (int32 C = 0; C < 4; ++C)
							{
								const int32 X = I + (C & 1), Y = J + (C >> 1);  // the corner between four squares
								const float Shade = 0.25f * (Known[Y][X] + Known[Y][X - 1] + Known[Y - 1][X] + Known[Y - 1][X - 1]);
								const FVector2D P((Tx * N + X - 1) * FAshPlan::kSquare, (Ty * N + Y - 1) * FAshPlan::kSquare);
								const uint8 V = uint8(255.f * Dim * FMath::Lerp(0.55f, 1.f, Shade));
								Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, FVector2f(PlanAt(Size, P)), FVector2f(float(X - 1) / N, 1.f - float(Y - 1) / N), FColor(V, V, V)));
							}
							Indices.Append({First, First + 1, First + 2, First + 1, First + 3, First + 2});
						}
					if (Indices.Num())
						FSlateDrawElement::MakeCustomVerts(Out, Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Picture), Verts, Indices, nullptr, 0, 0, ESlateDrawEffect::IgnoreTextureAlpha);
				}
			}
		Wants.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		PlanWanted.Reset();
		for (const auto& W : Wants) PlanWanted.Add(W.Value);
		return Layer + 1;
	}
	// Labels one below the other where they would meet; the nearest to the cursor first, and no more than fit.
	struct FLabels
	{
		TArray<FBox2D> Taken;
		bool Fits(const FVector2D& At, const FString& Text, int32 Points)
		{
			const FVector2D Half = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, FCoreStyle::GetDefaultFontStyle("Regular", Points)) * 0.5;
			const FBox2D Space(At - Half, At + Half);
			if (Taken.ContainsByPredicate([&](const FBox2D& B) { return B.Intersect(Space); })) return false;
			Taken.Add(Space);
			return true;
		}
		bool Place(FVector2D& At, const FString& Text, int32 Points)
		{
			const FVector2D Half = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, FCoreStyle::GetDefaultFontStyle("Regular", Points)) * 0.5;
			for (int32 Try = 0; Try < 3; ++Try, At.Y += Half.Y * 2.0)
			{
				const FBox2D Space(At - Half, At + Half);
				if (Taken.ContainsByPredicate([&](const FBox2D& B) { return B.Intersect(Space); })) continue;
				Taken.Add(Space);
				return true;
			}
			return false;
		}
	};
	void PaintLocal(const FGeometry& G, FSlateWindowElementList& Out, int32 Layer) const
	{
		const FVector2D Size = G.GetLocalSize(), Cursor = PlanCursor(Size);
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.012f, 0.012f, 0.012f));
		Layer = PaintPlan(G, Out, Layer + 1);
		const auto Inside = [&](FVector2D P) { return P.X >= 0 && P.Y >= 0 && P.X <= Size.X && P.Y <= Size.Y; };
		FLabels Labels;
		struct FLabel { FVector2D At; FString Text; FLinearColor Shade; };
		TArray<FLabel> Texts;
		const int32 Held = NoteAt(Size, Cursor);
		for (int32 I = 0; Notes && I < Notes->Num(); ++I)
		{
			const FAshMapNote& Note = (*Notes)[I];
			const FVector2D P = PlanAt(Size, FVector2D(Note.At));
			if (Note.Cell != Cell || !Inside(P)) continue;
			const FLinearColor Shade = FLinearColor(0.55f, 0.9f, 0.45f) * (OtherStorey(Note.At.Z) ? 0.5f : 1.f);
			DrawBox(Out, Layer + 1, G, P, {13, 13}, FLinearColor(0.f, 0.02f, 0.f));
			DrawBox(Out, Layer + 2, G, P, {9, 9}, I == Held ? FLinearColor::White : Shade);
			Texts.Add({P + FVector2D(0, -17), Note.Text.Len() > 34 && I != Held ? Note.Text.Left(32).TrimEnd() + TEXT("...") : Note.Text, Shade});
		}
		for (const AshRide::FSpot& B : Mounts)
		{
			const FVector2D P = PlanAt(Size, FVector2D(B.At));
			if (!Cell.IsEmpty() || !Inside(P)) continue;
			DrawBox(Out, Layer + 2, G, P, {14, 14}, FLinearColor(0.03f, 0.01f, 0.f));
			DrawBox(Out, Layer + 3, G, P, {10, 10}, kMount);
			Texts.Add({P + FVector2D(0, -17), B.Name, kMount});
		}
		for (const FAshPlanDoor& D : Ways)
		{
			const FVector2D P = PlanAt(Size, FVector2D(D.At));
			if (!Inside(P)) continue;
			const FLinearColor Shade = kPlace * (OtherStorey(D.At.Z) ? 0.5f : 1.f);
			DrawBox(Out, Layer + 1, G, P, {12, 12}, FLinearColor(0.02f, 0.01f, 0.f), PI / 4);
			DrawBox(Out, Layer + 2, G, P, {8, 8}, Shade, PI / 4);
			Texts.Add({P + FVector2D(0, 16), D.To, Shade});
		}
		// What the quests ask for: where it is in this place, or the door that leads there. Their names have the first word.
		for (int32 I = PlanDots.Num() - 1; I >= 0; --I)
		{
			const FPlanDot& D = PlanDots[I];
			bool bBeyond = false;
			const FVector2D P = PlanMark(Size, D, &bBeyond);
			const bool bLit = Rows.IsValidIndex(Chosen) && Rows[Chosen].Title == D.Title, bOther = OtherStorey(D.At.Z);
			const FLinearColor Shade = (D.bActive ? kQuest : bLit ? kLitQuest : kOtherQuest) * (bOther ? 0.8f : 1.f);
			const double Side = D.bActive || bLit ? 11 : 9;
			if (D.Radius > 0.f)
			{
				TArray<FVector2f> Ring;
				for (int32 K = 0; K <= 48; ++K) Ring.Add(FVector2f(PlanAt(Size, FVector2D(D.At) + FVector2D(FMath::Cos(K * 2.0 * PI / 48), FMath::Sin(K * 2.0 * PI / 48)) * D.Radius)));
				FSlateDrawElement::MakeLines(Out, Layer + 3, G.ToPaintGeometry(), Ring, ESlateDrawEffect::None, Shade, true, D.bActive || bLit ? 2.5f : 1.2f);
			}
			if (D.Radius <= 0.f || bBeyond)
			{
				DrawBox(Out, Layer + 3, G, P, {Side + 5, Side + 5}, FLinearColor(0.f, 0.02f, 0.05f), PI / 4);
				DrawBox(Out, Layer + 4, G, P, {Side, Side}, Shade, PI / 4);
			}
			if (bBeyond)  // and which way it is from there
			{
				const FVector2D Way = (PlanAt(Size, FVector2D(D.At)) - P).GetSafeNormal(), Across(-Way.Y, Way.X);
				FSlateDrawElement::MakeLines(Out, Layer + 4, G.ToPaintGeometry(), TArray<FVector2D>{P + Way * 14.0 + Across * 7.0, P + Way * 22.0, P + Way * 14.0 - Across * 7.0}, ESlateDrawEffect::None, Shade, true, 2.5f);
			}
			FVector2D Name = P + FVector2D(0, bBeyond && P.Y > Size.Y * 0.5 ? -22 : 20);
			const FString Text = !bOther ? D.Label : D.Label + (FAshPlan::StoreyOf(D.At.Z) > Storey ? TEXT(" (higher up)") : TEXT(" (further down)"));
			const int32 Points = D.bActive || bLit ? 12 : 10;
			if (Labels.Place(Name, Text, Points)) DrawLabel(Out, Layer + 5, G, Name, Text, Points, Shade);
		}
		Texts.StableSort([&](const FLabel& A, const FLabel& B) { return FVector2D::DistSquared(A.At, Cursor) < FVector2D::DistSquared(B.At, Cursor); });
		for (FLabel& L : Texts) if (Labels.Place(L.At, L.Text, 11)) DrawLabel(Out, Layer + 3, G, L.At, L.Text, 11, L.Shade);
		// The arrow, the way the player faces.
		const double A = FMath::DegreesToRadians(PlayerHeading);
		const FVector2D Mid = PlanAt(Size, FVector2D(Stands)), Ahead(FMath::Sin(A), -FMath::Cos(A)), Right(-Ahead.Y, Ahead.X);
		const TArray<FVector2D> Arrow{Mid + Ahead * 14.0, Mid - Ahead * 8.0 + Right * 8.0, Mid - Ahead * 3.0, Mid - Ahead * 8.0 - Right * 8.0, Mid + Ahead * 14.0};
		FSlateDrawElement::MakeLines(Out, Layer + 5, G.ToPaintGeometry(), Arrow, ESlateDrawEffect::None, FLinearColor(1.f, 0.85f, 0.2f), true, 3.f);
		if (AshPad::Active())
			for (const FVector2D Bar : {FVector2D(22, 2), FVector2D(2, 22)}) DrawBox(Out, Layer + 5, G, Size * 0.5, Bar, FLinearColor(1.f, 1.f, 1.f, 0.7f));
		else
			DrawLabel(Out, Layer + 5, G, {Size.X * 0.5, Size.Y - 24}, FString(TEXT("Drag to move, wheel to zoom, double click to write a note, click a note to change it, ")) + (Plan ? TEXT("Q and F for the storey below and above, ") : TEXT("")) + TEXT("L for the world, N or Escape to close"), 11, kInk * 0.8f);
		FSlateDrawElement::MakeText(Out, Layer + 5, G.ToPaintGeometry(FVector2D(400, 24), FSlateLayoutTransform(FVector2D(16, 12))),
			FString(TEXT("Surroundings")) + (Plan && FMath::Abs(Storey - FAshPlan::StoreyOf(Stands.Z)) > 1 ? (Storey > FAshPlan::StoreyOf(Stands.Z) ? TEXT(", higher up") : TEXT(", further down")) : TEXT("")),
			FCoreStyle::GetDefaultFontStyle("Regular", 14), ESlateDrawEffect::None, FLinearColor(0.9f, 0.85f, 0.7f));
		DrawLabel(Out, Layer + 5, G, {Size.X * 0.5, 20}, Heading(), 13, kInk);
		PaintList(Out, Layer + 7, G);
	}

	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
		const FWidgetStyle&, bool) const override
	{
		const FVector2D Size = G.GetLocalSize();
		if (bLocal)
		{
			PaintLocal(G, Out, Layer);
			return Layer + 12;
		}
		const double F = Focal(G);
		const double C = FMath::Cos(FMath::DegreesToRadians(Yaw)), S = FMath::Sin(FMath::DegreesToRadians(Yaw));
		const double Cp = FMath::Cos(FMath::DegreesToRadians(Pitch)), Sp = FMath::Sin(FMath::DegreesToRadians(Pitch));
		auto Project = [&](FVector2D P, double Z, FVector2D& Screen) { return OnScreen(Size, P, Z, Screen); };
		const FSurface Land(*this);
		auto Ground = [&](FVector2D P, FVector2D& Screen) { return Project(P, Land.At(P), Screen); };

		DrawBox(Out, Layer, G, Size * 0.5, Size, FLinearColor::FromSRGBColor(FColor(29, 64, 83)) * FLinearColor(AshMapShade(0.f)));  // the open sea beyond the world

		// The land: a grid over what can be seen, finer when close, drawn from the far side to the near one.
		const FSlateRenderTransform& Placed = G.GetAccumulatedRenderTransform();
		const FStill Now{Centre, Size, Placed.TransformPoint(FVector2D::ZeroVector), Placed.TransformPoint(FVector2D(1.0, 1.0)), Distance, Yaw, Pitch, Paint ? Paint->CloseRound : 0, ClearRound ? *ClearRound : 0};
		if (Paint && Paint->World() && Now == StillOf && Kept.Num())
		{
			for (const FKept& K : Kept) FSlateDrawElement::MakeCustomVerts(Out, ++Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*K.With), K.Verts, K.Indices, nullptr, 0, 0);
		}
		else if (Paint && Paint->World())
		{
			Wanted.Reset();
			Kept.Reset();
			StillOf = Now;
			const double Reach = this->Reach();
			const int32 Step = Land.Step;
			const auto Clearness = [this](const FVector2D& P) { return Explored ? Explored(P) : 1.f; };
			// In blocks of whole cells: each shows its own close-up when there is one, or its part of the world's picture.
			const int32 Block = FMath::Max(Step, kPixels), Per = Block / Step;
			const int32 X0 = FMath::Max(0, FMath::FloorToInt32((Centre.X - Reach) / Block)), X1 = FMath::Min(MapSize.X / Block, FMath::CeilToInt32((Centre.X + Reach) / Block)) - 1;
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt32((Centre.Y - Reach) / Block)), Y1 = FMath::Min(MapSize.Y / Block, FMath::CeilToInt32((Centre.Y + Reach) / Block)) - 1;
			const FSlateRenderTransform& Xf = G.GetAccumulatedRenderTransform();
			TArray<FSlateVertex> Verts;
			TArray<SlateIndex> Indices;
			TArray<uint8> Seen;
			TArray<float> Clear;  // of the vertices of a block
			const auto Flush = [&](const FSlateBrush* With)
			{
				if (Indices.Num()) FSlateDrawElement::MakeCustomVerts(Out, ++Layer, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*With), Verts, Indices, nullptr, 0, 0);
				if (Indices.Num()) Kept.Add({With, MoveTemp(Verts), MoveTemp(Indices)});
				Verts.Reset();
				Indices.Reset();
				Seen.Reset();
			};
			TRACE_CPUPROFILER_EVENT_SCOPE(AshMapLand);
			// The corners of all of it at once, on every core: there may be a hundred thousand, and while one zooms or turns they are new each frame.
			struct FCorner { FVector2f At = FVector2f::ZeroVector; float Clear = 0.f, Mid = 0.f; bool bSeen = false; };
			const int32 Wide = FMath::Max(0, X1 - X0 + 1) * Per + 1, High = FMath::Max(0, Y1 - Y0 + 1) * Per + 1;
			TArray<FCorner> Corners;
			Corners.SetNum(Wide * High);
			ParallelFor(High, [&](int32 J)
			{
				for (int32 I = 0; I < Wide; ++I)
				{
					const int32 Px = X0 * Block + I * Step, Py = Y0 * Block + J * Step;
					FCorner& V = Corners[J * Wide + I];
					FVector2D At = FVector2D::ZeroVector;
					V.bSeen = Project(FVector2D(Px, Py), Land.Vertex(Px / Step, Py / Step), At);
					V.At = FVector2f(At);
					V.Clear = Clearness(FVector2D(Px, Py));
					V.Mid = Clearness(FVector2D(Px + 0.5 * Step, Py + 0.5 * Step));
				}
			});
			const auto Corner = [&](int32 Bx, int32 By, int32 I, int32 J) -> const FCorner& { return Corners[((By - Y0) * Per + J) * Wide + (Bx - X0) * Per + I]; };
			// Painter's order: the direction towards the viewer is (-sin, cos) over the map.
			const bool bRowsFirst = FMath::Abs(C) >= FMath::Abs(S);
			const bool bXUp = -S > 0, bYUp = C > 0;
			const auto InOrder = [&](int32 Nx, int32 Ny, auto&& Do)
			{
				for (int32 A = 0; A < (bRowsFirst ? Ny : Nx); ++A)
					for (int32 B = 0; B < (bRowsFirst ? Nx : Ny); ++B)
					{
						const int32 I = bRowsFirst ? B : A, J = bRowsFirst ? A : B;
						Do(bXUp ? I : Nx - 1 - I, bYUp ? J : Ny - 1 - J);
					}
			};
			InOrder(X1 - X0 + 1, Y1 - Y0 + 1, [&](int32 Bx, int32 By)
			{
				Bx += X0;
				By += Y0;
				const FIntPoint Square(MinCell.X + Bx, MaxCell.Y - By);
				const FSlateBrush* Fine = nullptr;
				if (Block == kPixels && CellWide(Size, Land, {Bx, By}) > 0.0) Fine = Paint->Close(Square);
				if (Fine) Flush(Paint->World());
				const SlateIndex First = SlateIndex(Verts.Num());
				const int32 N = Per + 1;
				Clear.Reset();
				const auto UvAt = [&](double Px, double Py) { return Fine ? FVector2f(float((Px - Bx * Block) / Block), float((Py - By * Block) / Block)) : FVector2f(float(Px / MapSize.X), float(Py / MapSize.Y)); };
				for (int32 J = 0; J < N; ++J)
					for (int32 I = 0; I < N; ++I)
					{
						const int32 Px = Bx * Block + I * Step, Py = By * Block + J * Step;
						const FCorner& V = Corner(Bx, By, I, J);
						Seen.Add(V.bSeen ? 1 : 0);
						Clear.Add(V.Clear);
						Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, V.At, UvAt(Px, Py), AshMapShade(V.Clear)));
					}
				InOrder(Per, Per, [&](int32 I, int32 J)
				{
					const SlateIndex V = First + J * N + I;
					if (!(Seen[V] && Seen[V + 1] && Seen[V + N] && Seen[V + N + 1])) return;
					// Along the edge of what is known the triangles are cut small: shaded at their corners alone they made steps. The small ones lie in the
					// planes of the large, so nothing gapes between them.
					const int32 K = J * N + I;
					const float Mid = Corner(Bx, By, I, J).Mid;
					const float Least = FMath::Min(FMath::Min3(Clear[K], Clear[K + 1], Clear[K + N]), FMath::Min(Clear[K + N + 1], Mid)), Most = FMath::Max(FMath::Max3(Clear[K], Clear[K + 1], Clear[K + N]), FMath::Max(Clear[K + N + 1], Mid));
					const int32 Parts = Most - Least > 0.02f ? FMath::Clamp(Step / 2, 1, 8) : 1;
					if (Parts == 1) { Indices.Append({V, V + 1, V + SlateIndex(N), V + 1, V + SlateIndex(N) + 1, V + SlateIndex(N)}); return; }
					const int32 Px = Bx * Block + I * Step, Py = By * Block + J * Step;
					const double Z00 = Land.Vertex(Px / Step, Py / Step), Z10 = Land.Vertex(Px / Step + 1, Py / Step), Z01 = Land.Vertex(Px / Step, Py / Step + 1), Z11 = Land.Vertex(Px / Step + 1, Py / Step + 1);
					const SlateIndex From = SlateIndex(Verts.Num());
					for (int32 B = 0; B <= Parts; ++B)
						for (int32 A = 0; A <= Parts; ++A)
						{
							const double U = double(A) / Parts, W = double(B) / Parts;
							const FVector2D P(Px + U * Step, Py + W * Step);
							FVector2D At = FVector2D::ZeroVector;
							Seen.Add(Project(P, U + W <= 1.0 ? Z00 + U * (Z10 - Z00) + W * (Z01 - Z00) : Z11 + (1.0 - U) * (Z01 - Z11) + (1.0 - W) * (Z10 - Z11), At) ? 1 : 0);
							Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, FVector2f(At), UvAt(P.X, P.Y), AshMapShade(Clearness(P))));
						}
					InOrder(Parts, Parts, [&](int32 A, int32 B)
					{
						const SlateIndex Q = From + B * (Parts + 1) + A, R = Q + Parts + 1;
						if (Seen[Q] && Seen[Q + 1] && Seen[R] && Seen[R + 1]) Indices.Append({Q, Q + 1, R, Q + 1, R + 1, R});
					});
				});
				if (Fine) Flush(Fine);
			});
			Flush(Paint->World());
			Wanted = Wants(Size, G.Scale);
		}

		if (const FSlateBrush* Picture = Standing ? Standing->Picture() : nullptr)
			FSlateDrawElement::MakeBox(Out, ++Layer, G.ToPaintGeometry(), Picture);

		// Houses, from close by: a dot at each door, and the names nearest the cursor (or the middle, with a controller).
		for (const FDoor& D : DoorsSeen(Size))
		{
			DrawBox(Out, Layer + 1, G, D.At, {7, 7}, FLinearColor(0.02f, 0.01f, 0.f), PI / 4);
			DrawBox(Out, Layer + 2, G, D.At, {4, 4}, kPlace, PI / 4);
			if (D.bNamed) DrawLabel(Out, Layer + 3, G, D.Name, Doors[D.Index].Value, 10, FLinearColor(0.95f, 0.93f, 0.86f));
		}
		Layer += 4;

		// The player's own notes on the open land.
		for (const AshRide::FSpot& B : Mounts)  // from however far: it is what one looks for
		{
			FVector2D P;
			if (!Ground(FVector2D((B.At.X / kMapCell - MinCell.X) * kPixels, (MaxCell.Y + 1 - B.At.Y / kMapCell) * kPixels), P)) continue;
			DrawBox(Out, Layer + 5, G, P, {14, 14}, FLinearColor(0.03f, 0.01f, 0.f));
			DrawBox(Out, Layer + 6, G, P, {10, 10}, kMount);
			DrawLabel(Out, Layer + 7, G, P + FVector2D(0, -17), B.Name, 11, kMount);
		}
		for (int32 I = 0; Notes && Distance < 900.0 && I < Notes->Num(); ++I)
		{
			const FAshMapNote& Note = (*Notes)[I];
			FVector2D P;
			if (!Note.Cell.IsEmpty() || !Ground(FVector2D((Note.At.X / kMapCell - MinCell.X) * kPixels, (MaxCell.Y + 1 - Note.At.Y / kMapCell) * kPixels), P)) continue;
			DrawBox(Out, Layer + 2, G, P, {10, 10}, FLinearColor(0.f, 0.02f, 0.f));
			DrawBox(Out, Layer + 3, G, P, {6, 6}, FLinearColor(0.55f, 0.9f, 0.45f));
			DrawLabel(Out, Layer + 4, G, P + FVector2D(0, -14), Note.Text.Len() > 34 ? Note.Text.Left(32).TrimEnd() + TEXT("...") : Note.Text, 10, FLinearColor(0.55f, 0.9f, 0.45f));
		}
		FLabels Names;  // the quests have the first word
		TArray<FVector2D> Written;  // several targets behind one door: their names go below each other
		for (const FDot& Dot : Dots)
		{
			FVector2D Q;
			if (!Project(Dot.At, MarkHeight(Land, Dot.At, Dot.High), Q)) continue;
			// Blue: the one followed. Yellow: the one highlighted in the list.
			const bool bLit = Rows.IsValidIndex(Chosen) && Rows[Chosen].Title == Dot.Title;
			const FLinearColor Shade = Dot.bActive ? kQuest : bLit ? kLitQuest : kOtherQuest;
			if (Dot.Radius > 0.f)
			{
				TArray<FVector2f> Ring;
				for (int32 I = 0; I <= 48; ++I)
				{
					const float A = I * 2.f * PI / 48;
					FVector2D P;
					if (Ground(Dot.At + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Dot.Radius, P)) Ring.Add(FVector2f(P));
				}
				FSlateDrawElement::MakeLines(Out, Layer + 5, G.ToPaintGeometry(), Ring, ESlateDrawEffect::None, Shade, true, Dot.bActive || bLit ? 2.5f : 1.2f);
			}
			else
			{
				const double Side = Dot.bActive || bLit ? 9 : 7;
				DrawBox(Out, Layer + 5, G, Q, {Side + 5, Side + 5}, FLinearColor(0.f, 0.02f, 0.05f), PI / 4);
				DrawBox(Out, Layer + 6, G, Q, {Side, Side}, Shade, PI / 4);
			}
			FVector2D Name = Q + FVector2D(0, 18);
			while (Written.ContainsByPredicate([&](const FVector2D& W) { return FMath::Abs(W.X - Name.X) < 110 && FMath::Abs(W.Y - Name.Y) < 14; })) Name.Y += 14;
			Written.Add(Name);
			Names.Fits(Name, Dot.Label, Dot.bActive || bLit ? 11 : 9);
			DrawLabel(Out, Layer + 7, G, Name, Dot.Label, Dot.bActive || bLit ? 11 : 9, Shade);
		}
		// A name stands over its mark, else under it, else a line farther; where there is no room at all the mark is alone until one comes closer.
		for (const auto& [At, Name] : Marks)
		{
			FVector2D P;
			// Among the houses' names a town's own is in the way.
			if ((Distance < kAllNames && Doors.ContainsByPredicate([&](const auto& D) { return (D.Key - At).SizeSquared() < 400.0; })) || !Ground(At, P)) continue;
			DrawBox(Out, Layer + 2, G, P, {10, 10}, FLinearColor(0.02f, 0.01f, 0.f), PI / 4);
			DrawBox(Out, Layer + 3, G, P, {6, 6}, kPlace, PI / 4);
			for (const double Off : {-14.0, 18.0, -32.0, 36.0})
			{
				if (!Names.Fits(P + FVector2D(0, Off), Name, 11)) continue;
				DrawLabel(Out, Layer + 4, G, P + FVector2D(0, Off), Name, 11, kInk);
				break;
			}
		}
		// The player: a stroke pointing the way they face.
		const FVector2D Ahead(FMath::Sin(FMath::DegreesToRadians(PlayerHeading)), -FMath::Cos(FMath::DegreesToRadians(PlayerHeading)));
		if (FVector2D P, Tip; Project(Player, MarkHeight(Land, Player, PlayerHigh), P) && Project(Player + Ahead * (Distance * 0.03), MarkHeight(Land, Player, PlayerHigh), Tip))
		{
			const FVector2D Dir = (Tip - P).GetSafeNormal();
			DrawBox(Out, Layer + 6, G, P, {10, 10}, FLinearColor(0.85f, 0.08f, 0.05f), PI / 4);
			DrawBox(Out, Layer + 6, G, P + Dir * 10, {14, 4}, FLinearColor(0.85f, 0.08f, 0.05f), FMath::Atan2(float(Dir.Y), float(Dir.X)));
		}
		if (!AshPad::Active())  // the pad overlay has its own line there
			DrawLabel(Out, Layer + 8, G, {Size.X * 0.5, Size.Y - 24}, TEXT("Drag to move, right drag to turn and tilt, wheel to zoom, click a quest or its marker to follow it, L for the surroundings, N or Escape to close"), 11, kInk * 0.8f);
		DrawLabel(Out, Layer + 8, G, {Size.X * 0.5, 20}, Heading(), 13, kInk);
		PaintList(Out, Layer + 10, G);
		return Layer + 13;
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
	Raised.Reset();
	Paint.Reset();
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
	if (Paint || !D || D->lands().empty()) return;
	MinCell = FIntPoint(MAX_int32, MAX_int32);
	MaxCell = FIntPoint(MIN_int32, MIN_int32);
	for (const auto& [Grid, L] : D->lands())
	{
		if (!L.land.hasHeights) continue;
		MinCell = FIntPoint(FMath::Min(MinCell.X, Grid.first), FMath::Min(MinCell.Y, Grid.second));
		MaxCell = FIntPoint(FMath::Max(MaxCell.X, Grid.first), FMath::Max(MaxCell.Y, Grid.second));
	}
	// Beyond the cut land of a plugin the made-up country goes on, so that there is no cliff there; it lies in the dark, as nobody gets to see it.
	for (const auto& [Grid, L] : FAshCellBuilder::Made().all())
	{
		MinCell = FIntPoint(FMath::Min(MinCell.X, Grid.first), FMath::Min(MinCell.Y, Grid.second));
		MaxCell = FIntPoint(FMath::Max(MaxCell.X, Grid.first), FMath::Max(MaxCell.Y, Grid.second));
	}
	const int32 W = (MaxCell.X - MinCell.X + 1) * kPixels, H = (MaxCell.Y - MinCell.Y + 1) * kPixels;
	if (W <= 0 || H <= 0 || W > 8192 || H > 8192)
	{
		UE_LOG(LogAshMap, Warning, TEXT("No map: the land reaches from %d,%d to %d,%d"), MinCell.X, MinCell.Y, MaxCell.X, MaxCell.Y);
		return;
	}
	// Heights at each unit's north-west corner (sea floor where there is no land). Colour by height is only what the map
	// shows for the moment it takes to paint the land.
	TArray<float>& Height = Relief;
	Height.Init(-1024.f, W * H);
	const auto Put = [&](const std::pair<int32, int32>& Grid, const ash::esm::Land& Land)
	{
		if (!Land.hasHeights) return;
		const auto Raw = ash::esm::accumulateHeights(Land);
		for (int32 J = 0; J < kPixels; ++J)
			for (int32 I = 0; I < kPixels; ++I)
			{
				const int32 X = (Grid.first - MinCell.X) * kPixels + I, Y = (MaxCell.Y - Grid.second) * kPixels + (kPixels - 1 - J);
				Height[Y * W + X] = Raw[(J + 1) * 64 / kPixels * ash::esm::kLandVerts + I * 64 / kPixels] * ash::esm::kLandHeightScale;
			}
	};
	for (const auto& [Grid, L] : D->lands()) Put(Grid, L.land);
	for (const auto& [Grid, L] : FAshCellBuilder::Made().all()) Put(Grid, L.land);
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(W * H);
	for (int32 Y = 0; Y < H; ++Y)
		for (int32 X = 0; X < W; ++X)
		{
			const float Z = Height[Y * W + X];
			FLinearColor C;
			if (Z < 0.f) C = FMath::Lerp(FLinearColor(0.012f, 0.051f, 0.087f), FLinearColor(0.055f, 0.13f, 0.17f), FMath::Clamp(1.f + Z / 700.f, 0.f, 1.f));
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
	Paint = MakeShared<FAshMapPaint>();
	if (!Paint->Start(GetGameInstance(), MinCell, MaxCell, Pixels)) { Paint.Reset(); return; }
	UE_LOG(LogAshMap, Display, TEXT("Map: %d x %d (cells %d,%d to %d,%d)"), W, H, MinCell.X, MinCell.Y, MaxCell.X, MaxCell.Y);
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

constexpr float kSquare = float(kMapCell) / 4.f;     // a side of what is remembered as explored
constexpr float kSeenFrom = float(kMapCell) * 0.9f;  // how far around the player the land counts as seen

void UAshMapSubsystem::Explore(const FVector2D& At, float Radius)
{
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!State) return;
	const int32 N = FMath::CeilToInt32(Radius / kSquare);
	const FIntPoint Mid(FMath::FloorToInt32(At.X / kSquare), FMath::FloorToInt32(At.Y / kSquare));
	for (int32 Y = -N; Y <= N; ++Y)
		for (int32 X = -N; X <= N; ++X)
			if (X * X + Y * Y <= FMath::Square(Radius / kSquare)) State->Explored.Add(Mid + FIntPoint(X, Y));
}

void UAshMapSubsystem::ExploreAll()
{
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!Sc || !Sc->World()) return;
	for (const auto& [Grid, Land] : Sc->World()->lands()) Explore((FVector2D(Grid.first, Grid.second) + 0.5) * kMapCell, kMapCell * 0.75f);
}

void UAshMapSubsystem::BuildClear()
{
	const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const int32 W = (MaxCell.X - MinCell.X + 1) * 4, H = (MaxCell.Y - MinCell.Y + 1) * 4;
	Clear.Init(0.f, W * H);
	if (!State) return;
	// At the rim of the picture, where the sea itself is cut off, it goes into the dark.
	const auto Known = [&](int32 X, int32 Y) { return X >= 2 && Y >= 2 && X < W - 2 && Y < H - 2 && State->Explored.Contains(FIntPoint(MinCell.X * 4 + X, (MaxCell.Y + 1) * 4 - 1 - Y)); };
	// Each square with its neighbours, so that the edge is soft.
	for (int32 Y = 0; Y < H; ++Y)
		for (int32 X = 0; X < W; ++X)
		{
			float Sum = 0.f;
			for (int32 J = -1; J <= 1; ++J)
				for (int32 I = -1; I <= 1; ++I)
					Sum += Known(X + I, Y + J) ? 1.f : 0.f;
			Clear[Y * W + X] = Sum / 9.f;
		}
	// And wide: the map is shaded at the corners of its triangles, and an edge narrower than some of them came out in streaks (the owner,
	// 30 December). Along and across, four times, then drawn together again about the middle.
	TArray<float> Was;
	for (int32 Pass = 0; Pass < 4; ++Pass)
		for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(0, 1)})
		{
			Was = Clear;
			for (int32 Y = 0; Y < H; ++Y)
				for (int32 X = 0; X < W; ++X)
				{
					float Sum = 0.f;
					for (int32 K = -2; K <= 2; ++K) Sum += Was[FMath::Clamp(Y + K * Step.Y, 0, H - 1) * W + FMath::Clamp(X + K * Step.X, 0, W - 1)];
					Clear[Y * W + X] = Sum / 5.f;
				}
		}
	++ClearRound;
	for (float& C : Clear) C = FMath::SmoothStep(0.12f, 0.72f, C);
	Alike.Init(false, W * H);
	for (int32 Y = 0; Y < H; ++Y)
		for (int32 X = 0; X < W; ++X)
		{
			bool bSame = true;
			for (int32 J = -1; J <= 2 && bSame; ++J)
				for (int32 I = -1; I <= 2 && bSame; ++I) bSame = Clear[FMath::Clamp(Y + J, 0, H - 1) * W + FMath::Clamp(X + I, 0, W - 1)] == Clear[Y * W + X];
			Alike[Y * W + X] = bSame;
		}
}

bool UAshMapSubsystem::IsCellSeen(FIntPoint Cell) const
{
	const int32 W = (MaxCell.X - MinCell.X + 1) * 4, H = (MaxCell.Y - MinCell.Y + 1) * 4;
	if (Clear.Num() != W * H) return true;
	for (int32 Y = -2; Y <= 5; ++Y)
		for (int32 X = -2; X <= 5; ++X)
			if (Clear[FMath::Clamp((MaxCell.Y - Cell.Y) * 4 + Y, 0, H - 1) * W + FMath::Clamp((Cell.X - MinCell.X) * 4 + X, 0, W - 1)] > 0.f) return true;
	return false;
}

float UAshMapSubsystem::SeenAt(const FVector2D& At) const
{
	const int32 W = (MaxCell.X - MinCell.X + 1) * 4, H = (MaxCell.Y - MinCell.Y + 1) * 4;
	if (Clear.Num() != W * H) return 0.f;
	const FVector2D P(At.X / kSquare - MinCell.X * 4 - 0.5, (MaxCell.Y + 1) * 4 - At.Y / kSquare - 0.5);
	const auto V = [&](int32 X, int32 Y) { return Clear[FMath::Clamp(Y, 0, H - 1) * W + FMath::Clamp(X, 0, W - 1)]; };
	const int32 X = FMath::FloorToInt32(P.X), Y = FMath::FloorToInt32(P.Y);
	// Nearly everywhere all sixteen are alike, and this is asked a hundred thousand times for a picture.
	if (const int32 K = FMath::Clamp(Y, 0, H - 1) * W + FMath::Clamp(X, 0, W - 1); Alike.IsValidIndex(K) && Alike[K]) return Clear[K];
	// By a smooth curve over sixteen squares: straight lines between four showed as facets along the edge of the known (the owner, 30 December).
	const auto Curve = [](float T, float Out[4])
	{
		const float T2 = T * T, T3 = T2 * T;
		Out[0] = (1.f - 3.f * T + 3.f * T2 - T3) / 6.f;
		Out[1] = (4.f - 6.f * T2 + 3.f * T3) / 6.f;
		Out[2] = (1.f + 3.f * T + 3.f * T2 - 3.f * T3) / 6.f;
		Out[3] = T3 / 6.f;
	};
	float Wx[4], Wy[4], Sum = 0.f;
	Curve(float(P.X - X), Wx);
	Curve(float(P.Y - Y), Wy);
	for (int32 J = 0; J < 4; ++J) for (int32 I = 0; I < 4; ++I) Sum += Wx[I] * Wy[J] * V(X + I - 1, Y + J - 1);
	return Sum;
}

FString UAshMapSubsystem::MapWhen() const { return Window ? Window->Heading() : FString(); }
double UAshMapSubsystem::PlanAway() const { return Window ? FVector2D::Distance(Window->PlanCentre, FVector2D(Window->Stands)) : 0.0; }
bool UAshMapSubsystem::Has3D() const { return Raised && Raised->IsUp(); }

void UAshMapSubsystem::Tick(float DeltaTime)
{
	if (Paint) Paint->Tick(Window.IsValid() && !Window->bLocal ? Window->Wanted : TArray<FAshMapWant>(), Window.IsValid() || Travel.IsValid());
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
	if (Window.IsValid() && Window->bLocal && Pictures) Pictures->Tick(W, Pawn, Window->PlanWanted, bOutside);
	const FVector L = Pawn->GetActorLocation();
	const FVector2D Here(L.X / AshConvert::DefaultUnitScale, -L.Y / AshConvert::DefaultUnitScale);

	// Note where the player has been, a couple of times a second.
	SinceCheck += DeltaTime;
	if (SinceCheck > 0.5f)
	{
		SinceCheck = 0.f;
		UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
		const FString Cell = Sc ? TownName(Sc->CurrentCellName()) : FString();
		if (UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>(); State && Sc && !bOutside && !Sc->CurrentCellName().IsEmpty())
			AshPlan::Look(Pawn, State->Plans.FindOrAdd(Sc->CurrentCellName().ToLower()));
		if (bOutside)
		{
			const bool bNamed = Places.ContainsByPredicate([&](const FAshMapPlace& P) { return P.Name == Cell; });
			if (bNamed) Note(Cell);
			LastOutside = Here;
			// A game from before this was remembered: what is known of it are its places.
			if (const UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>(); State && State->Explored.IsEmpty())
				for (const FAshMapPlace& P : KnownPlaces()) Explore(P.At, kSeenFrom * 1.6f);
			Explore(Here, kSeenFrom);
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
	if (SinceCheck == 0.f)
	{
		QuestCell = !bOutside && Sc ? Sc->CurrentCellName().ToLower() : FString();
		QuestHere = Here;
		UpdateQuest();
	}
	// North is +Y in the original's space, which is -Y here; yaw runs clockwise from east.
	const float Heading = float(FRotator::ClampAxis(PC->GetControlRotation().Yaw + 90.f));
	const bool bShow = !AshHandy::DisplayHidden() && !IsOpen() && !(Sc && Sc->IsMenuMode()) && !(Ch && !Ch->Controls.bMapMenu && !Ch->Controls.bViewSwitch);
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
	Compass->SensedName.Reset();
	float SensedAt = MAX_flt;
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
			if (Away < SensedAt && AshPerks::Has(GetGameInstance(), AshPerks::Mysticism, 25))
				if (const UAshInventorySubsystem* Names = GetGameInstance()->GetSubsystem<UAshInventorySubsystem>())
				{
					SensedAt = Away;
					Compass->SensedName = FString::Printf(TEXT("%s, %d m"), *Names->DisplayName(It->BaseId.ToString()), FMath::RoundToInt(Away / 100.f));
				}
			const FVector To = A->GetActorLocation() - Me->GetActorLocation();
			Compass->Sensed.Add(float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, -To.Y)))));
		}
	Compass->Mounts.Reset();
	if (bShow && Me && FAshCellBuilder::IsExteriorUrl(PC->GetWorld()))
		for (const AshRide::FSpot& B : AshRide::Spots(this))
		{
			const FVector To = FVector(B.At.X, -B.At.Y, B.At.Z) * AshConvert::DefaultUnitScale - Me->GetActorLocation();
			if (To.Size2D() < 30000.0) Compass->Mounts.Add(float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, -To.Y)))));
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
	Compass->Quested = Current.Quest;
	Compass->Goal = bShow ? Current.Goal : FString();
	Compass->Quest.Reset();
	if (bShow)
		for (const FAshQuestSpot& S : Current.Spots)
		{
			const FVector2D To = S.At - Here;
			// Inside the area to search there is no one way to point.
			if (!S.bHere || (S.bAreaHere && To.Size() < S.Radius)) continue;
			const double Above = Me && !S.bAreaHere && To.Size() < 3000.0 ? S.AtHigh - (Me->GetActorLocation().Z - Me->GetDefaultHalfHeight()) / AshConvert::DefaultUnitScale : 0.0;
			Compass->Quest.Add({float(FRotator::ClampAxis(FMath::RadiansToDegrees(FMath::Atan2(To.X, To.Y)))), S.Label, Above > 170.0 ? 1 : Above < -170.0 ? -1 : 0});
		}
	Compass->Invalidate(EInvalidateWidgetReason::Paint);
}

FString UAshMapSubsystem::QuestAhead() const { return Compass.IsValid() ? Compass->QuestAhead() : FString(); }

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
	if (!Paint) return;
	BuildClear();
	Window = SNew(SAshMapWindow);
	Window->Paint = Paint.Get();
	Window->ClearRound = &ClearRound;
	Window->Explored = [this](FVector2D P) { return SeenAt(FVector2D((P.X / kPixels + MinCell.X) * kMapCell, (MaxCell.Y + 1 - P.Y / kPixels) * kMapCell)); };
	if (FApp::CanEverRender())
		Window->Town = [this]
		{
			if (!Raised) Raised = MakeShared<FAshMapTown>(GetGameInstance(), *Paint, MinCell, MaxCell);
			Raised->Seen = [this](FVector2D At) { return SeenAt(At); };
			Raised->Look();
			return Raised.Get();
		};
	Window->MinCell = MinCell;
	Window->MaxCell = MaxCell;
	Window->Relief = &Relief;
	Window->MapSize = FIntPoint((MaxCell.X - MinCell.X + 1) * kPixels, (MaxCell.Y - MinCell.Y + 1) * kPixels);
	for (const FAshMapPlace& P : KnownPlaces()) Window->Marks.Add({Pixel(P.At), P.Name});
	Window->Mounts = AshRide::Spots(this);
	const FVector L = Pawn->GetActorLocation();
	// Indoors the arrow stays at the way in.
	const bool bOutside = !!TActorIterator<AAshWorldStreamer>(W);
	Window->Player = Pixel(bOutside ? FVector2D(L.X / AshConvert::DefaultUnitScale, -L.Y / AshConvert::DefaultUnitScale) : LastOutside);
	if (bOutside) Window->PlayerHigh = float((L.Z - Pawn->GetDefaultHalfHeight()) / AshConvert::DefaultUnitScale);
	const int32 Before = Paint->Changes;
	Paint->Open(GetGameInstance(), FIntPoint(MinCell.X + FMath::FloorToInt32(Window->Player.X / kPixels), MaxCell.Y - FMath::FloorToInt32(Window->Player.Y / kPixels)), [this](FIntPoint Cell) { return IsCellSeen(Cell); });
	if (Paint->Changes != Before) Raised.Reset();  // something was built or taken away: the models with it
	// The houses of towns the player knows. Their names begin with the town's, which the map shows anyway.
	for (const ash::map::Doorway& Door : ash::map::doorways(*MapDb(GetGameInstance())))
	{
		const FString Place = UTF8_TO_TCHAR(Door.place.c_str()), Town = TownName(Place);
		if (Town.Len() == Place.Len() || !IsKnown(Town)) continue;
		Window->Doors.Add({Pixel(FVector2D(Door.x, Door.y)), Place.Mid(Town.Len() + 1).TrimStartAndEnd()});
		Window->DoorsHigh.Add(Door.z);
	}
	Window->PlayerHeading = float(FRotator::ClampAxis(PC->GetControlRotation().Yaw + 90.f));
	if (const UAshClockSubsystem* Clock = GetGameInstance()->GetSubsystem<UAshClockSubsystem>()) Window->When = SAshJournalWindow::WhenText(Clock->GetDay(), Clock->GetHour());
	Window->Place = FAshCellBuilder::InteriorName(GetGameInstance()->GetWorld());
	if (Window->Place.IsEmpty() && PC->GetPawn())
	{
		const ash::esm::WorldDatabase* Db = MapDb(GetGameInstance());
		const FVector At = PC->GetPawn()->GetActorLocation() / AshConvert::DefaultUnitScale;
		if (const ash::esm::MergedCell* Here = Db ? Db->findExterior(FMath::FloorToInt32(At.X / ash::esm::kCellSize), FMath::FloorToInt32(-At.Y / ash::esm::kCellSize)) : nullptr)
		{
			const ash::esm::Region* Region = Here->header.name.empty() ? Db->findRegion(Here->header.region) : nullptr;
			Window->Place = UTF8_TO_TCHAR((Region ? Region->name : Here->header.name).c_str());
		}
	}
	Window->Centre = Window->Player;
	UpdateQuest();
	FillQuests();
	Window->OnPick = SAshMapWindow::FOnPick::CreateUObject(this, &UAshMapSubsystem::PickQuest);
	OpenLocal(Pawn, bOutside);
	Window->bLocal = !bOutside;  // indoors the surroundings are the useful view
	Window->OnClose = FSimpleDelegate::CreateUObject(this, &UAshMapSubsystem::Close);
	GEngine->GameViewport->AddViewportWidgetContent(Window.ToSharedRef(), 75);
	AshPad::Menu(Window.ToSharedRef(), 75, TEXT("Left stick: move    Right stick: turn and tilt    LT / RT: zoom    D-pad, A: quest    X: surroundings or world    Y: note (surroundings)    B: close"));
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
	Window->Distance = Window->WantDistance = FMath::Clamp(Distance, float(SAshMapWindow::kNearest), 3200.f);
	Window->Yaw = Yaw;
	Window->Pitch = FMath::Clamp(Pitch, 25.f, 89.f);
	Window->Wanted = Window->Wants(FVector2D(1600, 900), 1.0);  // nothing is drawn in a test
}

FVector2D UAshMapSubsystem::Pixel(const FVector2D& At) const
{
	return FVector2D((At.X / kMapCell - MinCell.X) * kPixels, (MaxCell.Y + 1 - At.Y / kMapCell) * kPixels);
}

bool UAshMapSubsystem::ScreenPoint(FVector2D Part, FVector2D& Out) const
{
	double Z = 0.0;
	const FVector2D Size(1600, 900);
	return Window.IsValid() && Window->GroundAt(Size, Size * Part, Out, Z);
}

void UAshMapSubsystem::Zoom(FVector2D Part, float Notches)
{
	const FVector2D Size(1600, 900);
	if (!Window.IsValid()) return;
	Window->Wheel(Size, Size * Part, Notches);
	Window->SetDistance(Size, Window->WantDistance);
}

int32 UAshMapSubsystem::MapUnpainted() const { return Paint ? Paint->Left() : -1; }
int32 UAshMapSubsystem::MapThings() const { return Raised ? Raised->Things() : 0; }
int32 UAshMapSubsystem::MapCloseUps() const { return Paint ? Paint->CloseCount() : 0; }
int32 UAshMapSubsystem::MapDoorNames() const
{
	int32 N = 0;
	if (Window.IsValid())
		for (const SAshMapWindow::FDoor& D : Window->DoorsSeen(FVector2D(1600, 900))) N += D.bNamed ? 1 : 0;
	return N;
}
bool UAshMapSubsystem::ClickQuest(const FString& Quest)
{
	// As a click on its marker, wherever that is on the screen (tests).
	if (!Window.IsValid()) return false;
	const FVector2D Size(1600, 900);
	for (const SAshMapWindow::FRow& R : Window->Rows)
		if (R.Quest == Quest)
			for (const SAshMapWindow::FDot& D : Window->Dots)
				if (FVector2D P; D.Title == R.Title)
				{
					Window->Centre = D.At;
					return Window->ScreenOf(Size, D.At, P, D.High) && Window->PickAt(Size, P + FVector2D(3, 3));
				}
	return false;
}
int32 UAshMapSubsystem::MapQuests() const { return Window.IsValid() ? Window->Rows.Num() : 0; }
TArray<FString> UAshMapSubsystem::PlanQuests() const
{
	TArray<FString> Out;
	const FVector2D Size(1600, 900);
	if (Window.IsValid())
		for (const SAshMapWindow::FPlanDot& D : Window->PlanDots)
		{
			bool bBeyond = false;
			const FVector2D P = Window->PlanMark(Size, D, &bBeyond);
			Out.Add(FString::Printf(TEXT("%s%s%s at %.0f %.0f"), D.bActive ? TEXT("*") : TEXT(""), *D.Label, bBeyond ? TEXT(" (beyond)") : Window->OtherStorey(D.At.Z) ? TEXT(" (other storey)") : TEXT(""), P.X, P.Y));
		}
	return Out;
}
bool UAshMapSubsystem::ClickOnPlan(const FString& Label)
{
	const FVector2D Size(1600, 900);
	if (Window.IsValid())
		for (const SAshMapWindow::FPlanDot& D : Window->PlanDots)
			if (D.Label.Contains(Label)) return Window->PickOnPlan(Size, Window->PlanMark(Size, D) + FVector2D(2, 2));
	return false;
}
double UAshMapSubsystem::MapLifted(const FString& Name) const { return Window.IsValid() ? Window->Lifted(Name) : -1.0; }
FString UAshMapSubsystem::MapChosen() const { return Window.IsValid() && Window->Rows.IsValidIndex(Window->Chosen) ? Window->Rows[Window->Chosen].Quest : FString(); }

void UAshMapSubsystem::FillQuests()
{
	UAshQuestSubsystem* Quests = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>();
	if (!Window.IsValid() || !Quests) return;
	const FString Was = Window->Rows.IsValidIndex(Window->Chosen) ? Window->Rows[Window->Chosen].Title : FString();
	Window->Dots.Reset();
	Window->PlanDots.Reset();
	Window->Rows.Reset();
	const auto Add = [this](const FAshQuestMark& M)
	{
		const bool bActive = Current.IsSet() && M.Quest == Current.Quest;
		bool bPlaced = false;
		for (const FAshQuestSpot& S : M.Spots)
		{
			bPlaced = true;
			if (S.bHere) Window->PlanDots.Add({FVector(S.At, S.AtHigh), S.bAreaHere ? S.Radius : 0.f, S.Label, M.Quest, bActive});
			if (S.bOutside) Window->Dots.Add({Pixel(S.Outside), S.Radius / kMapCell * kPixels, S.Label, M.Quest, bActive, S.Radius > 0.f ? -1e9f : S.High});
		}
		// IDs that share a title are one quest in the list, as in the journal: the newest stands for them.
		if (SAshMapWindow::FRow* Row = Window->Rows.FindByPredicate([&](const SAshMapWindow::FRow& R) { return R.Title == M.Quest; }))
		{
			Row->bActive |= bActive;
			Row->bPlaced |= bPlaced;
		}
		else Window->Rows.Add({M.QuestId, M.Quest, M.Goal, bActive, bPlaced});
	};
	if (QuestMarkers())
	{
		// A finished quest is listed only while it is the one shown.
		if (Current.IsSet() && Current.bFinished) Add(Current);
		for (const FAshQuestMark& M : Quests->Open(QuestCell, QuestHere, LastOutside)) Add(M);
	}
	Window->PlanDots.StableSort([](const SAshMapWindow::FPlanDot& A, const SAshMapWindow::FPlanDot& B) { return !A.bActive && B.bActive; });
	Window->Dots.StableSort([](const SAshMapWindow::FDot& A, const SAshMapWindow::FDot& B) { return !A.bActive && B.bActive; });
	int32 At = Window->Rows.IndexOfByPredicate([&](const SAshMapWindow::FRow& R) { return Was.IsEmpty() ? R.bActive : R.Title == Was; });
	Window->Chosen = FMath::Max(0, At);
	UE_LOG(LogAshMap, Display, TEXT("Map: %d quests, %d targets"), Window->Rows.Num(), Window->Dots.Num());
}

void UAshMapSubsystem::PickQuest(const FString& Quest)
{
	UAshQuestSubsystem* Quests = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>();
	if (!Quests) return;
	Quests->Follow(Quests->Followed() == Quest ? FString() : Quest);  // again: back to the newest
	UpdateQuest();
	FillQuests();
}

TSharedPtr<SAshTravelMap> UAshMapSubsystem::TravelMap(TArray<FAshStop> Stops, FVector2D Size)
{
	BuildTexture();
	if (!Paint) return nullptr;
	const FBox2D World(FVector2D(MinCell) * kMapCell, FVector2D(MaxCell + FIntPoint(1, 1)) * kMapCell);
	Stops.RemoveAll([&](const FAshStop& S) { return !World.IsInside(S.At); });
	// In a house one is where its door is: who was brought there by a guide was last outdoors in another town.
	FVector2D Me = LastOutside;
	if (const UAshQuestSubsystem* Ways = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>(); Ways)
		if (const FString Room = FAshCellBuilder::InteriorName(GetGameInstance()->GetWorld()); !Room.IsEmpty()) Ways->DoorOf(Room, Me);  // (not what was noted last: that may be the place before)
	if (Stops.IsEmpty() || !World.IsInside(Me)) return nullptr;
	BuildClear();
	TSharedRef<SAshTravelMap> Map = SNew(SAshTravelMap);
	Map->Paint = Paint;
	Map->MinCell = MinCell;
	Map->MaxCell = MaxCell;
	Map->Seen = [this](FVector2D At) { return SeenAt(At); };
	Map->Here = Me;
	Map->Stops = MoveTemp(Stops);
	Map->Frame(Size);
	const FIntPoint Low(FMath::FloorToInt32(Map->Shown.Min.X / kMapCell), FMath::FloorToInt32(Map->Shown.Min.Y / kMapCell)), High(FMath::FloorToInt32(Map->Shown.Max.X / kMapCell), FMath::FloorToInt32(Map->Shown.Max.Y / kMapCell));
	Paint->Open(GetGameInstance(), FIntPoint(FMath::FloorToInt32(Me.X / kMapCell), FMath::FloorToInt32(Me.Y / kMapCell)),
		[&](FIntPoint C) { return (C.X >= Low.X && C.Y >= Low.Y && C.X <= High.X && C.Y <= High.Y) || IsCellSeen(C); });
	Travel = Map;
	return Map;
}

void UAshMapSubsystem::ToggleLocal()
{
	if (Window.IsValid()) Window->bLocal = !Window->bLocal;
}

void UAshMapSubsystem::OpenLocal(const APawn* Pawn, bool bOutside)
{
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	const UAshScriptSubsystem* Sc = GetGameInstance()->GetSubsystem<UAshScriptSubsystem>();
	if (!State || !Sc) return;
	SAshMapWindow& M = *Window;
	const FVector Feet = Pawn->GetActorLocation() - FVector(0, 0, Pawn->GetDefaultHalfHeight());
	M.Cell = bOutside ? FString() : Sc->CurrentCellName().ToLower();
	M.Stands = FVector(Feet.X, -Feet.Y, Feet.Z) / AshConvert::DefaultUnitScale;
	M.PlanCentre = FVector2D(M.Stands);
	M.PlanWide = bOutside ? 6000.0 : 3800.0;
	M.Storey = bOutside ? 0 : FAshPlan::StoreyOf(M.Stands.Z);
	if (!bOutside)
	{
		FAshPlan& Plan = State->Plans.FindOrAdd(M.Cell);
		AshPlan::Look(Pawn, Plan);
		M.Plan = &State->Plans[M.Cell];
		M.PlanWide = FMath::Clamp(AshPlan::Reach(Plan, M.PlanCentre) * 2.3, 1600.0, 4500.0);  // a small house fills the screen
	}
	else M.Walked = [this](FVector2D P) { return SeenAt(P); };
	// Indoors what has been seen, on any storey; outdoors the land that is built about the player, of which alone there are pictures.
	M.PlanReach = FBox2D(ForceInit);
	M.PlanReach += M.PlanCentre;
	if (bOutside) M.PlanReach = M.PlanReach.ExpandBy(2.0 * ash::esm::kCellSize);
	else
		for (const auto& [At, Tile] : M.Plan->Tiles)
			for (int32 Y = 0; Y < FAshPlan::kAcross; ++Y)
				for (int32 X = 0; X < FAshPlan::kAcross; ++X)
					if (Tile.Has(X, Y)) M.PlanReach += FVector2D(At.X * FAshPlan::kAcross + X + 0.5, At.Y * FAshPlan::kAcross + Y + 0.5) * FAshPlan::kSquare;
	const FString Town = bOutside ? TownName(Sc->CurrentCellName()) + TEXT(",") : FString();
	for (FAshPlanDoor& D : AshPlan::Doors(Pawn->GetWorld()))
	{
		if (Town.Len() > 1 && D.To.StartsWith(Town)) D.To = D.To.Mid(Town.Len()).TrimStart();  // in Balmora every door would say so
		if (M.Plan ? AshPlan::DoorSeen(*M.Plan, D.At) : SeenAt(FVector2D(D.At)) > 0.4f) M.Ways.Add(MoveTemp(D));
	}
	Pictures = MakeShared<FAshPlanPictures>();
	M.Pictures = Pictures.Get();
	M.Notes = &State->Notes;
	M.OnNote = SAshMapWindow::FOnNote::CreateUObject(this, &UAshMapSubsystem::WriteNote);
}

void UAshMapSubsystem::WriteNote(FVector At, int32 Of)
{
	UAshReferenceState* State = GetGameInstance()->GetSubsystem<UAshReferenceState>();
	if (!State || !Window.IsValid()) return;
	AshWrite::FQuestion Box;
	const FString Cell = Window->Cell;
	const bool bOld = State->Notes.IsValidIndex(Of);
	Box.Title = bOld ? TEXT("Your note") : TEXT("A note for this place");
	if (bOld) Box.Text = State->Notes[Of].Text;
	if (bOld) Box.Third = TEXT("Remove");
	Box.Done = [State, At, Of, bOld, Cell](const FString& Words)
	{
		if (bOld && State->Notes.IsValidIndex(Of)) State->Notes[Of].Text = Words;
		else State->Notes.Add({Cell, At, Words});
	};
	Box.OnThird = [State, Of]() { if (State->Notes.IsValidIndex(Of)) State->Notes.RemoveAt(Of); };
	AshWrite::Ask(GetGameInstance(), MoveTemp(Box));
}

bool UAshMapSubsystem::WriteAt(const FVector2D& At)
{
	if (!Window.IsValid() || !Window->bLocal) return false;
	const FVector2D Size(1600, 900);
	Window->NoteHere(Size, Window->PlanAt(Size, At));
	return true;
}

bool UAshMapSubsystem::ShowsPlan() const { return Window.IsValid() && Window->bLocal; }
int32 UAshMapSubsystem::PlanStorey() const { return Window.IsValid() ? Window->Storey : 0; }

TArray<FString> UAshMapSubsystem::PlanDoors() const
{
	TArray<FString> Out;
	if (Window.IsValid())
		for (const FAshPlanDoor& D : Window->Ways) Out.Add(D.To);
	return Out;
}

FString UAshMapSubsystem::MountsShown() const
{
	TArray<FString> Out;
	if (Window.IsValid()) for (const AshRide::FSpot& B : Window->Mounts) Out.Add(FString::Printf(TEXT("%s at %.0f %.0f"), *B.Name, B.At.X, B.At.Y));
	return FString::Printf(TEXT("%d on the compass; %s"), Compass.IsValid() ? Compass->Mounts.Num() : 0, *FString::Join(Out, TEXT("; ")));
}

TArray<FString> UAshMapSubsystem::PlanNotes() const
{
	TArray<FString> Out;
	if (Window.IsValid() && Window->Notes)
		for (const FAshMapNote& N : *Window->Notes)
			if (N.Cell == Window->Cell) Out.Add(N.Text);
	return Out;
}

void UAshMapSubsystem::Close()
{
	if (!Window.IsValid()) return;
	AshWrite::Close();
	if (GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	Window.Reset();
	Pictures.Reset();
	if (Raised && Raised->IsLarge()) Raised.Reset();  // else kept: opening the map again shows the buildings at once
	if (Paint) Paint->DropBare();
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

static FAutoConsoleCommandWithWorldAndArgs GAshMapNoteCmd(TEXT("Ash.MapNote"), TEXT("Ash.MapNote <x> <y>: as a double click there (original units) on the open map of the surroundings (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (UAshMapSubsystem* M = UAshMapSubsystem::Get(W); M && A.Num() == 2) M->WriteAt(FVector2D(FCString::Atod(*A[0]), FCString::Atod(*A[1])));
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshMapCmd(TEXT("Ash.Map"), TEXT("Ash.Map [distance yaw pitch]: open or close the world map (N), or set its view"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		UAshMapSubsystem* M = UAshMapSubsystem::Get(W);
		if (!M) return;
		if (A.Num() >= 3) M->SetView(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2]));
		else M->Toggle();
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshMapSeenCmd(TEXT("Ash.MapSeen"), TEXT("Ash.MapSeen <cells> | all: the land that far around the player, or all there is, counts as explored"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		UAshMapSubsystem* M = UAshMapSubsystem::Get(W);
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (M && A.Num() && A[0].Equals(TEXT("all"), ESearchCase::IgnoreCase)) { M->ExploreAll(); return; }
		if (M && PC && PC->GetPawn() && A.Num()) M->Explore(FVector2D(PC->GetPawn()->GetActorLocation().X, -PC->GetPawn()->GetActorLocation().Y) / AshConvert::DefaultUnitScale, FMath::Clamp(FCString::Atof(*A[0]), 0.f, 60.f) * kMapCell);
	}));

static FAutoConsoleCommandWithWorldAndArgs GAshMapZoomCmd(TEXT("Ash.MapZoom"), TEXT("Ash.MapZoom <x> <y> <notches>: turn the wheel with the cursor at that part (0-1) of the open map (tests)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
		if (UAshMapSubsystem* M = UAshMapSubsystem::Get(W); M && A.Num() == 3) M->Zoom(FVector2D(FCString::Atod(*A[0]), FCString::Atod(*A[1])), FCString::Atof(*A[2]));
	}));

// ---- Quest markers ------------------------------------------------------------------------------------------

bool UAshMapSubsystem::QuestMarkers() const
{
	return true;  // always (the owner, 30 December)
}

void UAshMapSubsystem::UpdateQuest()
{
	const FString Was = Current.QuestId + Current.Labels();
	Current = FAshQuestMark();
	UAshQuestSubsystem* Quests = GetGameInstance()->GetSubsystem<UAshQuestSubsystem>();
	if (!Quests) return;
	if (QuestMarkers()) Current = Quests->Active(QuestCell, QuestHere, LastOutside);
	else Quests->Finished();  // what the player does counts all the same
	if (Current.Spots.Num() && Current.QuestId + Current.Labels() != Was)
		UE_LOG(LogAshMap, Display, TEXT("Quest marker: %s -> %s at %.0f,%.0f%s"), *Current.Quest, *Current.Labels(), Current.Spots[0].At.X, Current.Spots[0].At.Y,
			Current.Spots[0].Radius > 0.f ? TEXT(" (area)") : TEXT(""));
}

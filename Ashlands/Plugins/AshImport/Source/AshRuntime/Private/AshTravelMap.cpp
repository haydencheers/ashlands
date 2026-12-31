#include "AshTravelMap.h"

#include "AshColours.h"
#include "AshMapPaint.h"
#include "AshMapTown.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
constexpr double kTravelCell = 8192.0;
constexpr FLinearColor kTravelInk(0.93f, 0.86f, 0.68f), kTravelDear(0.5f, 0.5f, 0.48f);
}  // namespace

void SAshTravelMap::Frame(FVector2D Size)
{
	FBox2D Box(ForceInit);
	Box += Here;
	for (const FAshStop& S : Stops) Box += S.At;
	const FVector2D Mid = Box.GetCenter();
	FVector2D Half = Box.GetExtent() + FVector2D(1.8 * kTravelCell, 1.5 * kTravelCell);  // room for the names
	Half = Half.ComponentMax(FVector2D(5.0 * kTravelCell, 5.0 * kTravelCell));
	const double Wide = Size.X / FMath::Max(1.0, Size.Y);
	if (Half.X < Half.Y * Wide) Half.X = Half.Y * Wide;
	else Half.Y = Half.X / Wide;
	Shown = FBox2D(Mid - Half, Mid + Half);
}

FVector2D SAshTravelMap::OnMap(FVector2D Size, FVector2D At) const
{
	const FVector2D Part = (At - Shown.Min) / Shown.GetSize();
	return FVector2D(Part.X * Size.X, (1.0 - Part.Y) * Size.Y);
}

int32 SAshTravelMap::StopAt(FVector2D Size, FVector2D P) const
{
	int32 Best = INDEX_NONE;
	double Near = 22.0 * 22.0;
	for (const FAshStop& S : Stops)
		if (const double Off = (OnMap(Size, S.At) - P).SizeSquared(); Off < Near) { Near = Off; Best = S.Row; }
	return Best;
}

FReply SAshTravelMap::OnMouseMove(const FGeometry& G, const FPointerEvent& Mouse)
{
	Under = StopAt(G.GetLocalSize(), G.AbsoluteToLocal(Mouse.GetScreenSpacePosition()));
	return FReply::Unhandled();
}

FReply SAshTravelMap::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& Mouse)
{
	const int32 Row = Mouse.GetEffectingButton() == EKeys::LeftMouseButton ? StopAt(G.GetLocalSize(), G.AbsoluteToLocal(Mouse.GetScreenSpacePosition())) : INDEX_NONE;
	if (Row == INDEX_NONE || !Choose) return FReply::Unhandled();
	const TFunction<void(int32)> Do = Choose;  // a copy: it may close the window
	Do(Row);
	return FReply::Handled();
}

int32 SAshTravelMap::OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	const FVector2D Size = G.GetLocalSize();
	const auto Box = [&](int32 On, FVector2D At, FVector2D Of, FLinearColor C, float Angle = 0.f)
	{
		const FPaintGeometry Pg = G.ToPaintGeometry(FVector2f(Of), FSlateLayoutTransform(FVector2f(At - Of * 0.5)));
		if (Angle == 0.f) FSlateDrawElement::MakeBox(Out, On, Pg, FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, C);
		else FSlateDrawElement::MakeRotatedBox(Out, On, Pg, FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Angle, TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, C);
	};
	Box(Layer, Size * 0.5, Size, FLinearColor::FromSRGBColor(FColor(20, 42, 55)));
	if (!Shown.bIsValid) return Layer;
	if (Paint && Paint->World())
	{
		// The part of the world's picture that is shown, in squares so that the unexplored can be darker; no further than the picture goes.
		const FBox2D World(FVector2D(MinCell) * kTravelCell, FVector2D(MaxCell + FIntPoint(1, 1)) * kTravelCell);
		const FVector2D Lo = Shown.Min.ComponentMax(World.Min), Hi = Shown.Max.ComponentMin(World.Max), Whole = World.GetSize();
		const int32 Nx = FMath::Clamp(FMath::CeilToInt32((Hi.X - Lo.X) / kTravelCell * 2.0), 1, 110), Ny = FMath::Clamp(FMath::CeilToInt32((Hi.Y - Lo.Y) / kTravelCell * 2.0), 1, 110);
		if (Hi.X > Lo.X && Hi.Y > Lo.Y)
		{
			TArray<FSlateVertex> Verts;
			TArray<SlateIndex> Indices;
			Verts.Reserve((Nx + 1) * (Ny + 1));
			Indices.Reserve(Nx * Ny * 6);
			const FSlateRenderTransform& Xf = G.GetAccumulatedRenderTransform();
			for (int32 Y = 0; Y <= Ny; ++Y)
				for (int32 X = 0; X <= Nx; ++X)
				{
					const FVector2D At(FMath::Lerp(Lo.X, Hi.X, double(X) / Nx), FMath::Lerp(Lo.Y, Hi.Y, double(Y) / Ny));
					const uint8 V = uint8(FMath::Lerp(208.f, 255.f, Seen ? FMath::Clamp(Seen(At), 0.f, 1.f) : 1.f));
					Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Xf, FVector2f(OnMap(Size, At)), FVector2f(float((At.X - World.Min.X) / Whole.X), float((World.Max.Y - At.Y) / Whole.Y)), FColor(V, V, V)));
				}
			for (int32 Y = 0; Y < Ny; ++Y)
				for (int32 X = 0; X < Nx; ++X)
				{
					const SlateIndex I = SlateIndex(Y * (Nx + 1) + X), Up = SlateIndex(Nx + 1);
					Indices.Append({I, SlateIndex(I + 1), SlateIndex(I + Up), SlateIndex(I + 1), SlateIndex(I + Up + 1), SlateIndex(I + Up)});
				}
			FSlateDrawElement::MakeCustomVerts(Out, Layer + 1, FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Paint->World()), Verts, Indices, nullptr, 0, 0);
		}
	}
	const int32 InHandNow = Marked();
	const FVector2D Me = OnMap(Size, Here);
	const auto Way = [&](int32 On, const FAshStop& S, FLinearColor C, float Thick)
	{
		FSlateDrawElement::MakeLines(Out, On, G.ToPaintGeometry(), TArray<FVector2f>{FVector2f(Me), FVector2f(OnMap(Size, S.At))}, ESlateDrawEffect::None, C, true, Thick);
	};
	for (const FAshStop& S : Stops) if (S.Row != InHandNow) Way(Layer + 2, S, FLinearColor(0.93f, 0.86f, 0.68f, S.bPaid ? 0.45f : 0.2f), 1.5f);
	for (const FAshStop& S : Stops) if (S.Row == InHandNow) { Way(Layer + 3, S, FLinearColor(0, 0, 0, 0.6f), 5.f); Way(Layer + 4, S, AshColours::Quest, 2.5f); }

	// The names below their marks, or above, wherever they are in nobody's way; the one in hand first.
	TArray<FBox2D> Taken;
	for (const FAshStop& S : Stops) Taken.Add(FBox2D(OnMap(Size, S.At) - FVector2D(8, 8), OnMap(Size, S.At) + FVector2D(8, 8)));
	const auto Name = [&](const FString& Text, FVector2D At, int32 Points, FLinearColor C, int32 On, bool bAlways)
	{
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", Points);
		const FVector2D Of = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
		for (const FVector2D& Way2 : {FVector2D(0, 18), FVector2D(0, -18), FVector2D(Of.X * 0.5 + 12, 0), FVector2D(-Of.X * 0.5 - 12, 0), FVector2D(0, 34), FVector2D(0, -34)})
		{
			FVector2D P = At + Way2 - Of * 0.5;
			P.X = FMath::Clamp(P.X, 4.0, FMath::Max(4.0, Size.X - Of.X - 4.0));
			P.Y = FMath::Clamp(P.Y, 2.0, FMath::Max(2.0, Size.Y - Of.Y - 2.0));
			const FBox2D Room(P - FVector2D(2, 0), P + Of + FVector2D(2, 0));
			if (!bAlways && Taken.ContainsByPredicate([&](const FBox2D& B) { return B.Intersect(Room); })) continue;
			Taken.Add(Room);
			FSlateDrawElement::MakeBox(Out, On, G.ToPaintGeometry(FVector2f(Of + FVector2D(8, 2)), FSlateLayoutTransform(FVector2f(P - FVector2D(4, 1)))), FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.5f));
			FSlateDrawElement::MakeText(Out, On + 1, G.ToPaintGeometry(FVector2f(Of), FSlateLayoutTransform(FVector2f(P))), Text, Font, ESlateDrawEffect::None, C);
			return;
		}
	};
	for (const bool bNow : {true, false})
		for (const FAshStop& S : Stops)
		{
			if ((S.Row == InHandNow) != bNow) continue;
			const FVector2D P = OnMap(Size, S.At);
			const double Big = bNow ? 14.0 : 10.0;
			Box(Layer + 5, P, FVector2D(Big + 4.0), FLinearColor(0, 0, 0, 0.85f), PI / 4);
			Box(Layer + 6, P, FVector2D(Big), bNow ? AshColours::Quest : S.bPaid ? AshColours::Place : kTravelDear, PI / 4);
			Name(S.Name, P, bNow ? 14 : 12, bNow ? AshColours::Quest : S.bPaid ? kTravelInk : kTravelDear, Layer + 7, bNow);
		}
	// Where one is.
	Box(Layer + 9, Me, FVector2D(14, 14), FLinearColor(0, 0, 0, 0.85f));
	Box(Layer + 10, Me, FVector2D(9, 9), FLinearColor(1.f, 0.85f, 0.2f));
	Name(TEXT("You are here"), Me, 12, FLinearColor(1.f, 0.85f, 0.2f), Layer + 9, false);
	return Layer + 11;
}

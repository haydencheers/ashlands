#include "AshScreenPage.h"

#include "AshGamepad.h"
#include "AshListWindow.h"
#include "AshOptions.h"
#include "Containers/Ticker.h"

namespace
{
constexpr float kScreenTrial = 15.f;  // s until an unconfirmed picture goes back

struct FScreen { bool bFull = false; FIntPoint Size = FIntPoint::ZeroValue; bool operator==(const FScreen& O) const { return bFull == O.bFull && Size == O.Size; } };
FScreen GChosen, GBefore;
bool GTrying = false;
float GLeft = 0.f;
FTSTicker::FDelegateHandle GScreenTick;
TWeakPtr<SAshListWindow> GScreenWindow;
TFunction<void()> GScreenBack;

FScreen Present() { return {AshOptions::FullScreen(), AshOptions::Resolution()}; }

FString Shape(const FIntPoint& S)
{
	const float R = float(S.X) / float(S.Y);
	const TPair<float, const TCHAR*> Known[] = {{1.25f, TEXT("5:4")}, {4.f / 3.f, TEXT("4:3")}, {1.6f, TEXT("16:10")}, {16.f / 9.f, TEXT("16:9")}, {21.f / 9.f, TEXT("21:9")}, {32.f / 9.f, TEXT("32:9")}};
	for (const auto& [Ratio, Name] : Known) if (FMath::Abs(R / Ratio - 1.f) < 0.035f) return Name;
	return FString();
}

FString Say(const FScreen& S) { return FString::Printf(TEXT("%s, %d x %d"), S.bFull ? TEXT("full screen") : TEXT("window"), S.Size.X, S.Size.Y); }

void EndTrial(bool bKeep)
{
	if (!GTrying) return;
	GTrying = false;
	FTSTicker::GetCoreTicker().RemoveTicker(GScreenTick);
	if (!bKeep) AshOptions::SetScreen(GBefore.bFull, GBefore.Size);
}

void Draw(const TSharedRef<SAshListWindow>& W, const FString& Status = FString())
{
	TArray<FAshRow> Rows;
	const TWeakPtr<SAshListWindow> Weak = W;
	const auto Again = [Weak](const FString& Said = FString()) { if (const TSharedPtr<SAshListWindow> Page = Weak.Pin()) Draw(Page.ToSharedRef(), Said); };
	if (GTrying)
	{
		Rows.Add({TEXT("Keep it"), 0, true, [Again]() { EndTrial(true); GChosen = Present(); Again(TEXT("Kept.")); }});
		Rows.Add({TEXT("Go back to ") + Say(GBefore), 0, true, [Again]() { EndTrial(false); GChosen = Present(); Again(TEXT("As it was.")); }});
		W->Set(TEXT("Screen"), FString::Printf(TEXT("Is the picture as you want it? It goes back by itself in %d s."), FMath::CeilToInt(GLeft)), {Say(Present()), FString()}, MoveTemp(Rows));
		return;
	}
	const FScreen Now = Present();
	for (const bool bFull : {true, false})
	{
		FAshRow Row{bFull ? TEXT("Full screen") : TEXT("Window"), 0, true, [bFull, Again]()
		{
			if (GChosen.bFull != bFull)
			{
				GChosen.bFull = bFull;
				const TArray<FIntPoint> Sizes = AshOptions::ScreenSizes(bFull);
				if (!Sizes.Contains(GChosen.Size)) GChosen.Size = Sizes.Last();
			}
			Again();
		}};
		if (GChosen.bFull == bFull) { Row.Note = TEXT("chosen"); Row.Tone = 1; }
		Rows.Add(MoveTemp(Row));
	}
	const bool bNew = !(GChosen == Now);
	Rows.Add({bNew ? TEXT("Apply: ") + Say(GChosen) : FString(TEXT("Apply")), 0, bNew, [Again]()
	{
		GBefore = Present();
		AshOptions::SetScreen(GChosen.bFull, GChosen.Size);
		GTrying = true;
		GLeft = kScreenTrial;
		GScreenTick = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float Delta)
		{
			const int32 Was = FMath::CeilToInt(GLeft);
			GLeft -= Delta;
			const TSharedPtr<SAshListWindow> Page = GScreenWindow.Pin();
			if (GLeft <= 0.f)
			{
				GTrying = false;
				AshOptions::SetScreen(GBefore.bFull, GBefore.Size);
				GChosen = Present();
				if (Page) Draw(Page.ToSharedRef(), TEXT("Nobody said to keep it, so it is as it was."));
				return false;
			}
			if (Page && FMath::CeilToInt(GLeft) != Was) Page->Say(FString::Printf(TEXT("Is the picture as you want it? It goes back by itself in %d s."), FMath::CeilToInt(GLeft)));
			return true;
		}), 0.f);
		Again();
	}});
	Rows.Add({TEXT("Back"), 0, true, []() { EndTrial(false); if (GScreenBack) { const TFunction<void()> Go = GScreenBack; Go(); } }});
	const FIntPoint Own = AshOptions::DesktopSize();
	for (const FIntPoint& S : AshOptions::ScreenSizes(GChosen.bFull))
	{
		FAshRow Row{FString::Printf(TEXT("%d x %d"), S.X, S.Y), 1, true, [S, Again]() { GChosen.Size = S; Again(); }};
		Row.Note = S == GChosen.Size ? FString(TEXT("chosen")) : S == Own ? FString(TEXT("your screen")) : Shape(S);
		Row.Tone = S == GChosen.Size ? 1 : 0;
		Rows.Add(MoveTemp(Row));
	}
	W->Set(TEXT("Screen"), !Status.IsEmpty() ? Status : TEXT("Now: ") + Say(Now) + TEXT(". Choose, then Apply."), {TEXT("How"), TEXT("Size")}, MoveTemp(Rows));
}
}  // namespace

FString AshScreenPage::Now() { return Say(Present()); }

void AshScreenPage::Cancel() { EndTrial(false); }

void AshScreenPage::Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back)
{
	GScreenWindow = Window;
	GScreenBack = MoveTemp(Back);
	GChosen = Present();
	Draw(Window);
}

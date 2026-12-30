#include "AshRules.h"

#include "AshGamepad.h"
#include "AshListWindow.h"
#include "AshOptions.h"

namespace
{
struct FRule { EAshRule Rule; const TCHAR* Name; const TCHAR* Title; const TCHAR* New; const TCHAR* Classic; };
// Only what is built stands here.
const FRule GRules[] = {
	{EAshRule::Dodge, TEXT("RuleDodge"), TEXT("Dodge"), TEXT("Jump while stepping back or aside with a weapon out: a quick step"), TEXT("A jump is a jump")},
	{EAshRule::Stealth, TEXT("RuleStealth"), TEXT("Stealth"), TEXT("Light shows you, noise brings them; an eye tells how well you are hidden"), TEXT("By your skill, how far off they are and which way they look")},
};

void Draw(const TSharedRef<SAshListWindow>& W, TFunction<void()> Back)
{
	TArray<FAshRow> Rows;
	const TWeakPtr<SAshListWindow> Weak = W;
	const auto Again = [Weak, Back]() { if (const TSharedPtr<SAshListWindow> Page = Weak.Pin()) Draw(Page.ToSharedRef(), Back); };
	bool bAllNew = true;
	for (const FRule& R : GRules)
	{
		const bool bNew = AshRules::IsNew(R.Rule);
		bAllNew &= bNew;
		FAshRow Row{FString::Printf(TEXT("%s: %s"), R.Title, bNew ? TEXT("new") : TEXT("classic")), 0, true, [Rule = R.Rule, bNew, Again]() { AshRules::Set(Rule, !bNew); Again(); }};
		Rows.Add(MoveTemp(Row));
		Rows.Add({bNew ? R.New : R.Classic, 1, false, []() {}});
	}
	Rows.Add({bAllNew ? TEXT("All of them classic") : TEXT("All of them new"), 0, true, [bAllNew, Again]() { for (const FRule& R : GRules) AshRules::Set(R.Rule, !bAllNew); Again(); }});
	Rows.Add({TEXT("Back"), 0, true, Back});
	W->Set(TEXT("Rules"), TEXT("New ways to play, or the original's. They can be changed at any time."), {FString(), FString()}, MoveTemp(Rows));
}
}

bool AshRules::IsNew(EAshRule Rule)
{
	for (const FRule& R : GRules) if (R.Rule == Rule) return AshOptions::Number(R.Name, 1.f) > 0.f;
	return false;  // not built yet: the way it was
}

void AshRules::Set(EAshRule Rule, bool bNew)
{
	for (const FRule& R : GRules) if (R.Rule == Rule) AshOptions::SetNumber(R.Name, bNew ? 1.f : 0.f);
}

void AshRules::AllNew() { for (const FRule& R : GRules) if (!IsNew(R.Rule)) Set(R.Rule, true); }

void AshRules::Fill(const TSharedRef<SAshListWindow>& Window, TFunction<void()> Back) { Draw(Window, Back); }

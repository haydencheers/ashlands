#include "AshColours.h"

namespace AshColours
{
FLinearColor Health(0.75f, 0.08f, 0.05f), Magicka(0.1f, 0.2f, 0.85f), Fatigue(0.1f, 0.6f, 0.15f), Enemy(0.9f, 0.05f, 0.03f),
	Quest(0.35f, 0.75f, 1.f), Place(0.62f, 0.27f, 0.10f), Good(0.332f, 0.597f, 0.147f), Bad(0.855f, 0.279f, 0.216f);
}

void AshColours::Choose(bool bPlain)
{
	if (!bPlain)
	{
		Health = FLinearColor(0.75f, 0.08f, 0.05f);
		Magicka = FLinearColor(0.1f, 0.2f, 0.85f);
		Fatigue = FLinearColor(0.1f, 0.6f, 0.15f);
		Enemy = FLinearColor(0.9f, 0.05f, 0.03f);
		Quest = FLinearColor(0.35f, 0.75f, 1.f);
		Place = FLinearColor(0.62f, 0.27f, 0.10f);
		Good = FLinearColor(0.332f, 0.597f, 0.147f);
		Bad = FLinearColor(0.855f, 0.279f, 0.216f);
		return;
	}
	// From the set of eight Okabe and Ito published for this: far apart in lightness as well as in hue.
	const auto Hex = [](const TCHAR* H) { return FLinearColor::FromSRGBColor(FColor::FromHex(H)); };
	Health = Enemy = Hex(TEXT("D55E00"));
	Magicka = Hex(TEXT("0072B2"));
	Fatigue = Hex(TEXT("F0E442"));
	Quest = Hex(TEXT("56B4E9"));
	Place = Hex(TEXT("CC79A7"));
	Good = Hex(TEXT("56B4E9"));
	Bad = Hex(TEXT("E69F00"));
}

#include "AshTone.h"
#include "AshScripts.h"
#include "AshSound.h"
#include "UObject/StrongObjectPtr.h"

#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"

#include "ash/combat/Combat.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/items/Items.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshTone, Log, All);

namespace
{
FString ToneNext, ToneLast;
bool bToneClick = false;
int32 ToneCount = 0;

const ash::esm::WorldDatabase* ToneDb(const UGameInstance* GI)
{
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	return Sc ? Sc->World() : nullptr;
}

// The records are named "Item <kind> Up" and "Item <kind> Down". Which kind an axe, a thrown weapon, an amulet or a
// torch counts as is ours to guess: they have no record of their own.
FString ToneKind(const ash::esm::WorldDatabase& D, const ash::esm::BaseObject& B)
{
	using ash::esm::BaseType;
	using ash::esm::WeaponType;
	if (ash::items::goldDenomination(B.id)) return TEXT("Gold");
	if (B.weapon)
		switch (WeaponType(B.weapon->type))
		{
		case WeaponType::ShortBlade: return TEXT("Weapon Shortblade");
		case WeaponType::LongBlade: case WeaponType::LongBladeTwoHand: return TEXT("Weapon Longblade");
		case WeaponType::SpearTwoWide: return TEXT("Weapon Spear");
		case WeaponType::Bow: return TEXT("Weapon Bow");
		case WeaponType::Crossbow: return TEXT("Weapon Crossbow");
		case WeaponType::Thrown: case WeaponType::Arrow: case WeaponType::Bolt: return TEXT("Ammo");
		default: return TEXT("Weapon Blunt");  // blunt ones and axes
		}
	if (B.wearable && B.wearable->armor)
	{
		const int32 Skill = ash::combat::armorSkill(D, B);  // 2 medium, 3 heavy, 21 light
		return Skill == 3 ? TEXT("Armor Heavy") : Skill == 2 ? TEXT("Armor Medium") : TEXT("Armor Light");
	}
	if (B.wearable) return B.wearable->type == 8 ? TEXT("Ring") : TEXT("Clothes");
	switch (B.type)
	{
	case BaseType::Book: return TEXT("Book");
	case BaseType::Potion: return TEXT("Potion");
	case BaseType::Ingredient: return TEXT("Ingredient");
	case BaseType::Apparatus: return TEXT("Apparatus");
	case BaseType::Lockpick: return TEXT("Lockpick");
	case BaseType::Probe: return TEXT("Probe");
	case BaseType::RepairItem: return TEXT("Repair");
	default: return TEXT("Misc");
	}
}
}  // namespace

void AshTone::Play(UGameInstance*, const FString& SoundId) { ToneNext = SoundId; }

void AshTone::PlayAlways(UGameInstance* GI, const FString& SoundId)
{
	const ash::esm::WorldDatabase* D = ToneDb(GI);
	const ash::esm::SoundData* S = D ? D->findSound(TCHAR_TO_UTF8(*SoundId)) : nullptr;
	UAshSoundWave* Wave = S ? AshSoundAsset(GI, UTF8_TO_TCHAR(S->file.c_str())) : nullptr;
	if (!Wave)
	{
		UE_LOG(LogAshTone, Verbose, TEXT("No sound %s"), *SoundId);
		return;
	}
	ToneLast = SoundId.ToLower();
	++ToneCount;
	const bool bButton = SoundId.StartsWith(TEXT("Menu"));  // a button stays the same button
	UGameplayStatics::PlaySound2D(GI, Wave, float(S->volume) / 255.f, bButton ? 1.f : AshTone::Varied());  // also heard while a menu holds the game
}

FString AshTone::ItemSound(UGameInstance* GI, const FString& ItemId, bool bUp)
{
	const ash::esm::WorldDatabase* D = ToneDb(GI);
	const ash::esm::BaseObject* B = D ? D->findItem(TCHAR_TO_UTF8(*ItemId)) : nullptr;
	return B ? FString::Printf(TEXT("Item %s %s"), *ToneKind(*D, *B), bUp ? TEXT("Up") : TEXT("Down")) : FString();
}

void AshTone::Item(UGameInstance* GI, const FString& ItemId, bool bUp)
{
	if (const FString Id = ItemSound(GI, ItemId, bUp); !Id.IsEmpty()) Play(GI, Id);
}

void AshTone::Whistle(UGameInstance* GI)
{
	static TStrongObjectPtr<UAshSoundWave> Made;
	if (!Made.IsValid())
	{
		// Up in one breath, and a second one that falls a little at its end: a tone with a trace of its octave, and the air beside it.
		const TSharedPtr<FAshPcm, ESPMode::ThreadSafe> Pcm = MakeShared<FAshPcm, ESPMode::ThreadSafe>();
		Pcm->Rate = 44100;
		struct FBreath { double From, For, Low, High, End; };
		static constexpr FBreath kBreaths[] = {{0.0, 0.24, 1350.0, 2350.0, 2300.0}, {0.31, 0.46, 1900.0, 2650.0, 1750.0}};
		FRandomStream Air(7);
		double Turn = 0.0, Soft = 0.0;
		for (int32 I = 0; I < int32(0.85 * Pcm->Rate); ++I)
		{
			const double T = double(I) / Pcm->Rate;
			double Sound = 0.0;
			Soft += (Air.FRandRange(-1.f, 1.f) - Soft) * 0.35;
			for (const FBreath& B : kBreaths)
			{
				const double At = (T - B.From) / B.For;
				if (At <= 0.0 || At >= 1.0) continue;
				const double Hz = (At < 0.55 ? FMath::Lerp(B.Low, B.High, FMath::SmoothStep(0.0, 0.55, At)) : FMath::Lerp(B.High, B.End, FMath::SmoothStep(0.55, 1.0, At))) + 14.0 * FMath::Sin(T * 2.0 * PI * 7.0);
				Turn += 2.0 * PI * Hz / Pcm->Rate;
				const double Loud = FMath::SmoothStep(0.0, 0.12, At) * (1.0 - FMath::SmoothStep(0.78, 1.0, At));
				Sound = Loud * (0.80 * FMath::Sin(Turn) + 0.06 * FMath::Sin(2.0 * Turn) + 0.10 * Soft);
			}
			Pcm->Samples.Add(int16(FMath::Clamp(Sound, -1.0, 1.0) * 30000.0));
		}
		Made.Reset(NewObject<UAshSoundWave>());
		Made->SetPcm(Pcm, false);
	}
	ToneLast = TEXT("whistle");
	++ToneCount;
	UGameplayStatics::PlaySound2D(GI, Made.Get(), 0.4f, FMath::FRandRange(0.97f, 1.03f));
}

void AshTone::Click() { bToneClick = true; }

void AshTone::Tick(UGameInstance* GI)
{
	if (ToneNext.IsEmpty() && !bToneClick) return;
	const FString Id = ToneNext.IsEmpty() ? FString(TEXT("Menu Click")) : ToneNext;
	ToneNext.Reset();
	bToneClick = false;
	PlayAlways(GI, Id);
}

FString AshTone::Last() { return ToneLast; }
int32 AshTone::Heard() { return ToneCount; }

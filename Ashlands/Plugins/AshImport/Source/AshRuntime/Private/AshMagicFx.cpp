// What casting and hitting sound like, by the data; how they look is AshSpellShow.cpp's.
#include "AshMagic.h"

#include "AshReference.h"
#include "AshSpellShow.h"
#include "AshVoice.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"

#include "ash/esm/WorldDatabase.h"

namespace
{
constexpr float kFxFootCm = 30.f;
const TCHAR* const kSchools[] = {TEXT("alteration"), TEXT("conjuration"), TEXT("destruction"), TEXT("illusion"), TEXT("mysticism"), TEXT("restoration")};
}

FString AshSpellSound(const ash::esm::MagicEffectData& Info, const std::string& Own, const TCHAR* Kind)
{
	if (!Own.empty()) return FString(UTF8_TO_TCHAR(Own.c_str()));
	return Info.school >= 0 && Info.school < 6 ? FString::Printf(TEXT("%s %s"), kSchools[Info.school], Kind) : FString();
}

void UAshMagicSubsystem::Flash(const FVector& At, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, bool bHit, UAshReferenceComponent* Where)
{
	const ash::esm::WorldDatabase* D = Db();
	if (!GetGameInstance()->GetWorld() || !D) return;
	const ash::esm::MagicEffectData* Info = nullptr;
	int32 Area = 0;
	for (const ash::esm::MagicEffect& E : Effects)
	{
		if (E.range != Range || E.effect < 0 || size_t(E.effect) >= D->magicEffects().size()) continue;
		if (!Info) Info = &D->magicEffects()[size_t(E.effect)];
		Area = FMath::Max(Area, int32(E.area));
	}
	if (!Info) return;
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>())
	{
		V->PlayEffect(Where, bHit ? AshSpellSound(*Info, Info->hitSound, TEXT("hit")) : AshSpellSound(*Info, Info->castSound, TEXT("cast")));
		if (bHit && Area > 0) V->PlayEffect(nullptr, AshSpellSound(*Info, Info->areaSound, TEXT("area")));
	}
	UAshSpellShowSubsystem* Looks = GetGameInstance()->GetSubsystem<UAshSpellShowSubsystem>();
	if (bHit && Looks && Range == ash::magic::kRangeTarget) Looks->Bursts(At, Effects, Range, Area * kFxFootCm);
}

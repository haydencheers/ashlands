// Logs every sound as it starts, whatever started it, so "what was that noise?" can be answered from a play log.
// Development builds only. Ash.SoundTrace 0 turns it off.
#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING
#include "ActiveSound.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshSoundTrace, Log, All);

namespace
{
TAutoConsoleVariable<int32> CVarAshSoundTrace(TEXT("Ash.SoundTrace"), 1, TEXT("Log each sound as it starts (development builds)"));

struct FAshSoundTracer
{
	uint32 LastOrder = 0;  // audio thread only
	FAshSoundTracer()
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FAshSoundTracer::Tick), 0.f);
	}

	bool Tick(float)
	{
		if (!GEngine || !CVarAshSoundTrace.GetValueOnGameThread()) return true;
		for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		{
			UWorld* W = Ctx.World();
			if (!W || !W->IsGameWorld()) continue;
			FAudioDeviceHandle Device = W->GetAudioDevice();
			if (!Device.IsValid()) continue;
			FAudioThread::RunCommandOnAudioThread([this, Device]() {
				uint32 Newest = LastOrder;
				for (const FActiveSound* S : Device->GetActiveSounds())
				{
					if (!S || S->GetPlayOrder() <= LastOrder) continue;
					Newest = FMath::Max(Newest, S->GetPlayOrder());
					const USoundBase* Sound = S->GetSound();
					const FVector At = S->Transform.GetLocation();
					UE_LOG(LogAshSoundTrace, Display, TEXT("%s (%s) at %.0f, %.0f, %.0f"), Sound ? *Sound->GetPathName() : TEXT("?"), *S->GetOwnerName(), At.X, At.Y, At.Z);
				}
				LastOrder = Newest;
			});
		}
		return true;
	}
} GAshSoundTracer;
}  // namespace
#endif

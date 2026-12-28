// What casting looks and sounds like: a burst of sparks and light in the effect's colour, and the school's sound.
// Stand-ins built from engine shapes until there are particle effects of our own.
#include "AshMagic.h"

#include "AshReference.h"
#include "AshVoice.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "ash/esm/WorldDatabase.h"

namespace
{
constexpr float kFlashLife = 0.45f;
constexpr int32 kSparks = 10;
constexpr float kFlashGlow = 8000.f;
const TCHAR* const kSchools[] = {TEXT("alteration"), TEXT("conjuration"), TEXT("destruction"), TEXT("illusion"), TEXT("mysticism"), TEXT("restoration")};
}

FString AshSpellSound(const ash::esm::MagicEffectData& Info, const std::string& Own, const TCHAR* Kind)
{
	if (!Own.empty()) return FString(UTF8_TO_TCHAR(Own.c_str()));
	return Info.school >= 0 && Info.school < 6 ? FString::Printf(TEXT("%s %s"), kSchools[Info.school], Kind) : FString();
}

void UAshMagicSubsystem::Flash(const FVector& At, const std::vector<ash::esm::MagicEffect>& Effects, int32 Range, bool bHit, UAshReferenceComponent* Where)
{
	UWorld* W = GetGameInstance()->GetWorld();
	const ash::esm::WorldDatabase* D = Db();
	if (!W || !D) return;
	const ash::esm::MagicEffectData* Info = nullptr;
	for (const ash::esm::MagicEffect& E : Effects)
		if (E.range == Range && E.effect >= 0 && size_t(E.effect) < D->magicEffects().size())
		{
			Info = &D->magicEffects()[size_t(E.effect)];
			break;
		}
	if (!Info) return;
	const FLinearColor Colour = FLinearColor::FromSRGBColor(FColor(uint8(Info->red), uint8(Info->green), uint8(Info->blue)));
	if (UAshVoiceSubsystem* V = GetGameInstance()->GetSubsystem<UAshVoiceSubsystem>())
	{
		V->PlayEffect(Where, bHit ? AshSpellSound(*Info, Info->hitSound, TEXT("hit")) : AshSpellSound(*Info, Info->castSound, TEXT("cast")));
		for (const ash::esm::MagicEffect& E : Effects)
			if (bHit && E.range == Range && E.area > 0) { V->PlayEffect(nullptr, AshSpellSound(*Info, Info->areaSound, TEXT("area"))); break; }
	}

	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* Unlit = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/LevelColorationUnlitMaterial.LevelColorationUnlitMaterial"));
	for (int32 I = 0; I <= kSparks; ++I)  // the first is the light, the rest are sparks
	{
		FAshSpark Spark;
		AActor* A = W->SpawnActor<AActor>();
		if (!A) return;
		if (I == 0)
		{
			UPointLightComponent* Glow = NewObject<UPointLightComponent>(A);
			A->SetRootComponent(Glow);
			Glow->SetMobility(EComponentMobility::Movable);
			Glow->SetLightColor(Colour);
			Glow->SetIntensity(kFlashGlow);
			Glow->SetAttenuationRadius(600.f);
			Glow->SetCastShadows(false);
			Glow->RegisterComponent();
		}
		else
		{
			UStaticMeshComponent* Ball = NewObject<UStaticMeshComponent>(A);
			A->SetRootComponent(Ball);
			Ball->SetStaticMesh(Sphere);
			Ball->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Ball->SetCastShadow(false);
			Ball->RegisterComponent();
			if (Unlit) Ball->SetMaterial(0, Unlit);
			if (UMaterialInstanceDynamic* Mid = Ball->CreateAndSetMaterialInstanceDynamic(0)) Mid->SetVectorParameterValue(TEXT("Color"), Colour * 0.45f);
			A->SetActorScale3D(FVector(0.035f));
			Spark.Velocity = FMath::VRand() * FMath::FRandRange(60.f, 160.f);
		}
		A->SetActorLocation(At);
		Spark.Actor = A;
		Sparks.Add(Spark);
	}
}

void UAshMagicSubsystem::TickSparks(float DeltaTime)
{
	UWorld* W = GetGameInstance()->GetWorld();
	for (int32 I = Sparks.Num() - 1; I >= 0; --I)
	{
		FAshSpark& S = Sparks[I];
		S.Age += DeltaTime;
		const float Left = 1.f - S.Age / kFlashLife;
		if (!IsValid(S.Actor) || S.Actor->GetWorld() != W || Left <= 0.f)
		{
			if (IsValid(S.Actor)) S.Actor->Destroy();
			Sparks.RemoveAtSwap(I);
			continue;
		}
		if (UPointLightComponent* Glow = ::Cast<UPointLightComponent>(S.Actor->GetRootComponent())) Glow->SetIntensity(kFlashGlow * Left);
		else
		{
			S.Actor->SetActorLocation(S.Actor->GetActorLocation() + S.Velocity * DeltaTime);
			S.Actor->SetActorScale3D(FVector(0.035f * Left));
		}
	}
}

#include "AshStealth.h"

#include "AshCells.h"
#include "AshCombatComponent.h"
#include "AshSky.h"
#include "Components/PointLightComponent.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"
#include "ash/esm/WorldDatabase.h"

namespace
{
bool Stands(UWorld* W, const FVector& From, const FVector& To, const AActor* A, const AActor* B)
{
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshStealth), false, A);
	if (B) Q.AddIgnoredActor(B);
	return W->LineTraceTestByChannel(From, To, ECC_Visibility, Q);
}
}

float AshStealth::LightAt(UWorld* World, const FVector& At, const AActor* Of)
{
	if (!World) return 1.f;
	float Sum = 0.f;
	if (FAshCellBuilder::IsUnderSky(World))
	{
		for (TActorIterator<AAshSky> It(World); It; ++It)
		{
			const UAshClockSubsystem* Clock = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UAshClockSubsystem>() : nullptr;
			const float Hour = Clock ? Clock->GetHour() : 12.f;
			const float Day = FMath::Min(FMath::SmoothStep(5.f, 7.f, Hour), 1.f - FMath::SmoothStep(17.5f, 19.5f, Hour));
			const int32 Weather = It->GetWeather();
			const float Cloud = Weather == 0 ? 1.f : Weather == 1 ? 0.9f : Weather == 5 || Weather == 6 || Weather == 7 || Weather == 9 ? 0.55f : 0.7f;
			Sum = 0.1f + 0.85f * Day * Cloud;
			// In the shade of a house or a rock, by day.
			if (Day > 0.2f)
			{
				const float Turn = (Hour - 6.f) / 12.f * PI;  // up in the east, down in the west
				const FVector Sun(FMath::Cos(Turn), 0.25, FMath::Max(0.25f, FMath::Sin(Turn)));
				if (Stands(World, At, At + Sun.GetSafeNormal() * 3000.0, Of, nullptr)) Sum *= 0.65f;
			}
			break;
		}
	}
	else if (const ash::esm::WorldDatabase* Db = FAshCellBuilder::Records())
		if (const ash::esm::MergedCell* Cell = Db->findInterior(TCHAR_TO_UTF8(*FAshCellBuilder::InteriorName(World))); Cell && Cell->header.ambient)
		{
			const uint32 C = Cell->header.ambient->ambient;
			Sum = (0.3f * float(C & 255) + 0.59f * float((C >> 8) & 255) + 0.11f * float((C >> 16) & 255)) / 255.f;
		}
	for (TObjectIterator<UPointLightComponent> It; It; ++It)
	{
		const UPointLightComponent* L = *It;
		if (L->GetWorld() != World || !L->IsRegistered() || !L->IsVisible() || (L->GetOwner() && L->GetOwner()->IsHidden())) continue;
		const FVector From = L->GetComponentLocation();
		const double Far = FVector::Dist(From, At), Reach = L->AttenuationRadius;
		if (Reach < 30.0 || Far >= Reach) continue;
		const FLinearColor C = L->GetLightColor();
		const float Share = float(1.0 - Far / Reach) * FMath::Clamp(C.GetLuminance() * 1.6f, 0.15f, 1.f);
		if (Share < 0.04f) continue;
		// The lamp itself is not in its own way: the look ends a hand's breadth before it.
		if (L->GetOwner() != Of && Far > 80.0 && Stands(World, At, From + (At - From).GetSafeNormal() * 45.0, Of, L->GetOwner())) continue;
		Sum += Share;
	}
	return FMath::Clamp(Sum, 0.f, 1.f);
}

int32 AshStealth::Noise(UWorld* World, const FVector& At, float Reach)
{
	int32 Heard = 0;
	for (UAshCombatComponent* C : UAshCombatComponent::All(World))
	{
		const AActor* Who = C->GetOwner();
		const double Far = Who ? FVector::Dist(Who->GetActorLocation(), At) : 1e9;
		if (Far > Reach || C->IsDead()) continue;
		if (Far > Reach * 0.5 && Stands(World, At, Who->GetActorLocation() + FVector(0, 0, 60), Who, nullptr)) continue;
		if (C->Hear(At)) ++Heard;
	}
	return Heard;
}

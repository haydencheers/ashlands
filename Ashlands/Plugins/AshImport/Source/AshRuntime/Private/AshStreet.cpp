#include "AshStreet.h"

#include "AshActors.h"
#include "AshCells.h"
#include "AshCombat.h"
#include "AshCombatComponent.h"
#include "AshInventory.h"
#include "AshLook.h"
#include "AshReference.h"
#include "AshScripts.h"
#include "AshSky.h"
#include "AshUnits.h"
#include "AshWanderComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

#include "ash/esm/WorldDatabase.h"
#include "ash/nav/PathGrid.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshStreet, Log, All);

namespace
{
struct FBody
{
	const AActor* Who = nullptr;
	FVector At = FVector::ZeroVector, Goes = FVector::ZeroVector;
	float Wide = 35.f;
};
struct FCrowd
{
	const UWorld* World = nullptr;
	uint64 Frame = 0;
	double When = 0.0;
	TArray<FBody> Bodies;
	TMap<const AActor*, FVector> Was;
} GCrowd;

// Everyone who stands or walks, once a frame, with how fast they go.
const TArray<FBody>& StreetCrowd(const AActor& Self)
{
	const UWorld* W = Self.GetWorld();
	if (GCrowd.World == W && GCrowd.Frame == GFrameCounter) return GCrowd.Bodies;
	const double Now = W->GetTimeSeconds();
	const double Gone = GCrowd.World == W ? FMath::Max(1e-3, Now - GCrowd.When) : 0.0;
	TMap<const AActor*, FVector> Was = MoveTemp(GCrowd.Was);
	if (GCrowd.World != W) Was.Reset();
	GCrowd.World = W;
	GCrowd.Frame = GFrameCounter;
	GCrowd.When = Now;
	GCrowd.Bodies.Reset();
	GCrowd.Was.Reset();
	for (const UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		const AActor* A = C->GetOwner();
		if (!A || C->IsDead() || A->IsHidden()) continue;
		FBody B;
		B.Who = A;
		B.At = A->GetActorLocation();
		if (const UCapsuleComponent* Cap = A->FindComponentByClass<UCapsuleComponent>()) B.Wide = FMath::Clamp(Cap->GetScaledCapsuleRadius(), 20.f, 120.f);
		if (const FVector* Before = Was.Find(A); Before && Gone > 0.0 && Gone < 0.5) B.Goes = (B.At - *Before) / Gone;
		GCrowd.Was.Add(A, B.At);
		GCrowd.Bodies.Add(B);
	}
	if (const APlayerController* PC = W->GetFirstPlayerController())
		if (const APawn* P = PC->GetPawn()) GCrowd.Bodies.Add({P, P->GetActorLocation(), P->GetVelocity(), 34.f});
	return GCrowd.Bodies;
}
const FBody* StreetSelf(const TArray<FBody>& All, const AActor& Self) { return All.FindByPredicate([&Self](const FBody& B) { return B.Who == &Self; }); }
bool StreetLevel(const FBody& A, const FBody& B) { return FMath::Abs(float(A.At.Z - B.At.Z)) < 150.f; }

const TCHAR* const kTorchName = TEXT("StreetTorch");
}  // namespace

FVector AshStreet::Round(const AActor& Self, const FVector& Way, const AActor* Not, float& Slow)
{
	Slow = 1.f;
	const TArray<FBody>& All = StreetCrowd(Self);
	const FBody* Me = StreetSelf(All, Self);
	if (!Me) return Way;
	const FVector Right(-Way.Y, Way.X, 0.f);
	FVector Out = Way;
	for (const FBody& B : All)
	{
		if (B.Who == &Self || B.Who == Not || !StreetLevel(*Me, B)) continue;
		const FVector To(B.At.X - Me->At.X, B.At.Y - Me->At.Y, 0.f);
		const double Ahead = To | Way, Side = To | Right;
		const double Room = Me->Wide + B.Wide + 12.f, Look = Room + 140.0;
		if (Ahead <= 0.0 || Ahead > Look || FMath::Abs(Side) > Room) continue;
		// Two who meet each keep to their right; one who stands or goes the same way is passed on the nearer side.
		const bool bMeets = (B.Goes | Way) < -30.0;
		const double Turn = bMeets && FMath::Abs(Side) < Room * 0.6 ? 1.0 : Side > 0.0 ? -1.0 : 1.0;
		Out += Right * Turn * (1.0 - Ahead / Look) * 1.6;
		if (To.Size2D() < Room) Slow = FMath::Min(Slow, 0.45f);
	}
	return Out.GetSafeNormal2D();
}

bool AshStreet::Pressed(const AActor& Self, FVector& Aside)
{
	const TArray<FBody>& All = StreetCrowd(Self);
	const FBody* Me = StreetSelf(All, Self);
	if (!Me) return false;
	for (const FBody& B : All)
	{
		if (B.Who == &Self || !StreetLevel(*Me, B)) continue;
		const FVector To(Me->At.X - B.At.X, Me->At.Y - B.At.Y, 0.f);
		if (To.Size2D() > Me->Wide + B.Wide + 30.f) continue;
		// The player's own push counts too, though they get nowhere by it.
		FVector Goes(B.Goes.X, B.Goes.Y, 0.f);
		if (const ACharacter* P = Cast<ACharacter>(B.Who)) Goes = P->GetCharacterMovement()->GetCurrentAcceleration();
		if (Goes.Size2D() < 40.f || (Goes.GetSafeNormal2D() | To.GetSafeNormal2D()) < 0.6) continue;
		const FVector Way = Goes.GetSafeNormal2D(), Right(-Way.Y, Way.X, 0.f);
		const double Side = (To | Right) >= 0.0 ? 1.0 : -1.0;
		Aside = Me->At + Right * Side * (Me->Wide + B.Wide + 25.f);
		return true;
	}
	return false;
}

TArray<FVector> AshStreet::Stops(const AActor& Self, const FVector& About, float Reach)
{
	TArray<FVector> Out;
	const UGameInstance* GI = Self.GetWorld()->GetGameInstance();
	const UAshScriptSubsystem* S = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = S ? S->World() : nullptr;
	if (!D) return Out;
	const float U = AshConvert::DefaultUnitScale;
	const ash::nav::Point At{float(About.X / U), float(-About.Y / U), float(About.Z / U)};
	for (const ash::nav::Point& P : ash::nav::graphFor(*D, TCHAR_TO_UTF8(*FAshCellBuilder::InteriorName(Self.GetWorld())), At, At).points)
	{
		const FVector V = FVector(P[0], -P[1], P[2]) * U;
		if (FVector::Dist2D(V, About) <= Reach && FMath::Abs(V.Z - About.Z) < 400.0) Out.Add(V);
	}
	Out.Sort([&About](const FVector& A, const FVector& B) { return FVector::DistSquared(A, About) < FVector::DistSquared(B, About); });
	if (Out.Num() > 30) Out.SetNum(30);
	return Out;
}

// ---- Torches ---------------------------------------------------------------------------------------------------

bool AshStreet::HasTorch(const AActor* Who)
{
	for (const UActorComponent* C : Who ? Who->GetComponents() : TSet<UActorComponent*>()) if (C && C->GetFName() == kTorchName) return true;
	return false;
}

void AshStreet::Tick(UGameInstance* GI, float DeltaTime)
{
	static float In = 0.f;
	if ((In -= DeltaTime) > 0.f) return;
	In = 1.f;
	UWorld* W = GI ? GI->GetWorld() : nullptr;
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	const UAshScriptSubsystem* Sc = GI ? GI->GetSubsystem<UAshScriptSubsystem>() : nullptr;
	const ash::esm::WorldDatabase* D = Sc ? Sc->World() : nullptr;
	const UAshClockSubsystem* Clock = GI ? GI->GetSubsystem<UAshClockSubsystem>() : nullptr;
	const UAshCombatSubsystem* Cb = GI ? GI->GetSubsystem<UAshCombatSubsystem>() : nullptr;
	const UAshInventorySubsystem* Inv = GI ? GI->GetSubsystem<UAshInventorySubsystem>() : nullptr;
	if (!Player || !D || !Clock || !Cb || !Inv) return;
	const ash::esm::BaseObject* Torch = D->findItem("torch");
	if (!Torch || !Torch->light) return;
	const bool bDark = FAshCellBuilder::IsUnderSky(W) && (Clock->GetHour() >= 20.f || Clock->GetHour() < 6.f);

	struct FWants { UAshCombatComponent* Who; double Far; };
	TArray<FWants> Wants;
	TArray<UAshCombatComponent*> Not;
	for (UAshCombatComponent* C : UAshCombatComponent::All(W))
	{
		const AActor* A = C->GetOwner();
		if (!A || C->bCreature) continue;
		const UAshReferenceComponent* R = A->FindComponentByClass<UAshReferenceComponent>();
		const UAshWanderComponent* Wc = A->FindComponentByClass<UAshWanderComponent>();
		bool bWants = bDark && R && !R->IsDisabled() && !C->IsDead() && !C->IsFighting();
		if (bWants)
		{
			const ash::items::Inventory* Has = Inv->InventoryIfBuilt(R->Key());
			const ash::esm::BaseObject* B = D->findBase(TCHAR_TO_UTF8(*R->BaseId.ToString()));
			bool bOwn = Has && Has->count("torch") > 0;
			if (!bOwn && B && B->actor) for (const auto& [N, Id] : B->actor->inventory) bOwn = bOwn || ash::esm::toLowerAscii(Id).rfind("torch", 0) == 0;
			// Whoever has one of their own, as every guard of a town has, and one in three of those who walk about.
			bWants = bOwn || (Wc && Wc->WanderDistance > 0.f && R->RefNum % 3 == 0);
			if (bWants && !bOwn)
				for (const FString& Piece : Cb->ActorArmor(C))
					if (const ash::esm::BaseObject* P = D->findItem(TCHAR_TO_UTF8(*Piece)); P && P->wearable && P->wearable->type == 8) bWants = false;  // that hand holds a shield
		}
		if (bWants) Wants.Add({C, FVector::DistSquared(A->GetActorLocation(), Player->GetActorLocation())});
		else if (HasTorch(A)) Not.Add(C);
	}
	Wants.Sort([](const FWants& A, const FWants& B) { return A.Far < B.Far; });
	for (int32 I = 0; I < Wants.Num(); ++I) if (I >= 16 && HasTorch(Wants[I].Who->GetOwner())) Not.Add(Wants[I].Who);  // only so many lights
	for (const UAshCombatComponent* C : Not)
	{
		TArray<UActorComponent*> Old;
		for (UActorComponent* K : C->GetOwner()->GetComponents())
			if (const USceneComponent* S = Cast<USceneComponent>(K); K->GetFName() == kTorchName || (S && S->GetAttachParent() && S->GetAttachParent()->GetFName() == kTorchName)) Old.Add(K);
		for (UActorComponent* K : Old) K->DestroyComponent();
		if (UAshPoseComponent* Pose = C->GetOwner()->FindComponentByClass<UAshPoseComponent>()) Pose->Holding = nullptr;
		AshDress(C->GetOwner());  // the shield again
	}
	for (int32 I = 0; I < FMath::Min(16, Wants.Num()); ++I)
	{
		AActor* A = Wants[I].Who->GetOwner();
		UAshPoseComponent* Pose = A->FindComponentByClass<UAshPoseComponent>();
		if (HasTorch(A) || !Pose) continue;
		const FName Hand(TEXT("Shield Bone"));
		if (Pose->GetBoneIndex(Hand) == INDEX_NONE) continue;
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(A, kTorchName);
		if (UStaticMesh* Mesh = UAshCombatSubsystem::ItemMesh(A, UTF8_TO_TCHAR(Torch->model.c_str()))) M->SetStaticMesh(Mesh);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetupAttachment(Pose, Hand);
		M->RegisterComponent();
		A->AddInstanceComponent(M);
		UPointLightComponent* L = NewObject<UPointLightComponent>(A);
		L->bUseInverseSquaredFalloff = false;
		L->SetLightFalloffExponent(2.f);
		L->SetIntensityUnits(ELightUnits::Unitless);
		L->SetLightColor(FLinearColor::FromSRGBColor(FColor(Torch->light->r, Torch->light->g, Torch->light->b)));
		L->SetAttenuationRadius(FMath::Clamp(float(Torch->light->radius) * 2.f, 400.f, 900.f));
		L->SetupAttachment(M);
		L->SetRelativeLocation(FVector(0.f, 0.f, M->GetStaticMesh() ? M->GetStaticMesh()->GetBoundingBox().Max.Z : 20.f));
		L->RegisterComponent();
		AshLook::DressLamp(L, 1.5f, true);
		L->SetCastShadows(false);  // a town full of them
		Pose->Holding = Wants[I].Who->TorchClip;
		M->SetRelativeRotation(Pose->Upright(Pose->Holding, TEXT("Shield Bone")));
		AshDress(A);  // the torch takes the place of a shield
		UE_LOG(LogAshStreet, Verbose, TEXT("%s takes a torch"), *A->GetActorNameOrLabel());
	}
}

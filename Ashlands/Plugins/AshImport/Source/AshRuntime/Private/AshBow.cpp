#include "AshBow.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshCombat.h"
#include "AshMoving.h"
#include "AshUnits.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "ash/esm/WorldDatabase.h"

namespace
{
	bool Shoots(const ash::esm::BaseObject* W) { return W && W->weapon && (W->weapon->type == 9 || W->weapon->type == 10); }

	const FAshMovingModel* BendingBow(const UObject* Context, const ash::esm::BaseObject& W)
	{
		UAshAssetSubsystem* Assets = Shoots(&W) ? UAshAssetSubsystem::Get(Context) : nullptr;
		const FAshMovingModel* M = Assets ? Assets->HeldBow(W.model) : nullptr;
		return M && M->Bend && M->Pieces.Num() ? M : nullptr;
	}
}

UStaticMesh* AshBow::Mesh(const UObject* Context, const ash::esm::BaseObject& Weapon)
{
	if (const FAshMovingModel* M = BendingBow(Context, Weapon)) return M->Pieces[0].Seen;
	return UAshCombatSubsystem::ItemMesh(Context, UTF8_TO_TCHAR(Weapon.model.c_str()));
}

void FAshNocked::Update(UStaticMeshComponent* Bow, const ash::esm::BaseObject* Weapon, const ash::esm::BaseObject* Ammo, const UAshPoseComponent* Pose)
{
	const FString Wanted = Bow && Shoots(Weapon) && Ammo ? FString(UTF8_TO_TCHAR(Ammo->model.c_str())) : FString();
	if (On.Get() != Bow || Wanted != Model)
	{
		if (Arrow.IsValid()) Arrow->DestroyComponent();
		Arrow = nullptr;
		if (On.Get() != Bow) Told = -1.f;
		On = Bow;
		Model = Wanted;
		if (UStaticMesh* M = Wanted.IsEmpty() ? nullptr : UAshCombatSubsystem::ItemMesh(Bow, Wanted))
		{
			UStaticMeshComponent* A = NewObject<UStaticMeshComponent>(Bow->GetOwner());
			A->SetStaticMesh(M);
			A->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			A->SetCastShadow(Bow->CastShadow);
			A->SetupAttachment(Bow);
			A->SetVisibility(false);
			A->RegisterComponent();
			Arrow = A;
		}
	}
	Bent = 0.f;
	if (!Bow || !Shoots(Weapon) || !Pose) return;

	// The bow's time line begins where its bearer takes it up. In any other movement a bow is slack and a crossbow drawn and loaded.
	const UAshClip* Clip = Pose->Playing();
	const bool bAtIt = Clip && Clip->Loaded.Num() > 0, bCrossbow = Weapon->weapon->type == 10;
	const float Time = bAtIt ? Clip->Since + Pose->GetTime() : 0.f;
	bool bLies = !bAtIt && bCrossbow;
	if (bAtIt) for (const FVector2f& L : Clip->Loaded) bLies |= Time >= L.X && Time < L.Y - 0.001f;
	if (const FAshMovingModel* M = BendingBow(Bow, *Weapon))
	{
		const ash::nif::Bending& B = *M->Bend;
		// Two of them have a longer time line, with the same movement at its end.
		const float Late = FMath::Max(0.f, B.length - (bCrossbow ? 1.6f : 2.2f));
		const float Share = FMath::Clamp((Time + Late) / B.length, 0.f, 1.f);
		if (Share != Told) Bow->SetCustomPrimitiveDataVector4(0, FVector4(0.0, Share, 0.0, 0.0));
		Told = Share;
		Bent = B.furthest(Share * B.length) * AshConvert::DefaultUnitScale;
		if (Arrow.IsValid() && B.perch.size() == size_t(B.frames))
		{
			const float Row = Share * float(B.frames - 1);
			const int32 Before = FMath::Clamp(FMath::FloorToInt(Row), 0, B.frames - 1), After = FMath::Min(Before + 1, B.frames - 1);
			const auto At = [&B](int32 I) { const ash::nif::Transform& T = B.perch[size_t(I)]; return FTransform(AshConvert::Rotation(T.rotation), AshConvert::Position(T.translation, AshConvert::DefaultUnitScale)); };
			FTransform Lies;
			Lies.Blend(At(Before), At(After), Row - float(Before));
			Arrow->SetRelativeTransform(Lies);
		}
	}
	if (const bool bSeen = bLies && Bow->IsVisible(); Arrow.IsValid() && Arrow->IsVisible() != bSeen) Arrow->SetVisibility(bSeen);
}

bool FAshNocked::Shown() const { return Arrow.IsValid() && Arrow->IsVisible(); }

FVector FAshNocked::Place() const { return Arrow.IsValid() ? Arrow->GetRelativeTransform().TransformPosition(Arrow->GetStaticMesh()->GetBoundingBox().GetCenter()) : FVector::ZeroVector; }

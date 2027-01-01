#include "AshBehind.h"
#include "AshRide.h"
#include "AshWerewolf.h"

#include "AshActors.h"
#include "AshAssets.h"
#include "AshCharacter.h"
#include "AshCombat.h"
#include "AshFirstPerson.h"
#include "AshInventory.h"
#include "AshPlayer.h"
#include "AshPortrait.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

#include "ash/character/Character.h"
#include "ash/esm/Actors.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshBehind, Log, All);

namespace
{
const AAshPlayerCharacter* BehindPlayer(const UWorld* W)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC ? Cast<AAshPlayerCharacter>(PC->GetPawn()) : nullptr;
}
}

bool AshView::IsBehind(const UWorld* World)
{
	const AAshPlayerCharacter* P = BehindPlayer(World);
	return P && P->SeenFromBehind();
}

void AshView::Aim(const APlayerController* PC, FVector& OutEye, FRotator& OutWay)
{
	OutEye = FVector::ZeroVector;
	OutWay = FRotator::ZeroRotator;
	if (!PC) return;
	PC->GetPlayerViewPoint(OutEye, OutWay);
	const AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(PC->GetPawn());
	if (!P || !P->IsBehind()) return;
	const FVector From = OutEye, Way = OutWay.Vector(), Eye = P->OwnEye();
	// From the camera, but only past the player: what stands between the two is not aimed at.
	const double Past = FMath::Max(0.0, (Eye - From) | Way);
	const FVector End = From + Way * (Past + 6000.0);
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(AshAimBehind), false, P);
	const bool bHit = P->GetWorld()->LineTraceSingleByChannel(Hit, From + Way * Past, End, ECC_Pawn, Q);
	const FVector At = bHit ? Hit.ImpactPoint : End;
	OutEye = Eye;
	OutWay = FVector::DistSquared(At, Eye) > 40.0 * 40.0 ? (At - Eye).Rotation() : OutWay;
}

UAshClip* UAshBehindComponent::Find(const FString& Group, const FString& Range, float* Speed)
{
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	return Assets ? Assets->Clip(TCHAR_TO_UTF8(*Skeleton), TCHAR_TO_UTF8(*Group), false, Range.IsEmpty() ? nullptr : TCHAR_TO_UTF8(*Range), Speed) : nullptr;
}

bool UAshBehindComponent::Go(const FString& Group, bool bLoop, float Rate)
{
	UAshClip* Clip = Find(Group);
	if (!Clip) return false;
	Doing = Group;
	if (Clip != Playing) { Playing = Clip; Body->Play(Clip, bLoop); }
	Body->Rate = Rate;
	return true;
}

bool UAshBehindComponent::Build(const ash::esm::BaseObject* Weapon, bool bWeaponOut)
{
	AAshPlayerCharacter* P = Cast<AAshPlayerCharacter>(GetOwner());
	UGameInstance* GI = P ? P->GetGameInstance() : nullptr;
	UAshAssetSubsystem* Assets = UAshAssetSubsystem::Get(this);
	const ash::esm::WorldDatabase* Db = Assets ? Assets->Records() : nullptr;
	if (!Db) return false;
	ash::esm::BaseObject Me;
	FString Wanted;
	if (!AshPlayerRecord(GI, *Db, Me, Wanted)) return false;
	const ash::esm::BaseObject* Beast = AshWerewolf::Is(GI) ? Db->findBase("bm_werewolf_default") : nullptr;
	if (Beast) Wanted = TEXT("werewolf");
	if (Wanted != Look || !Body)
	{
		Look = Wanted;
		const FAshActorAsset& Asset = Assets->Actor(Beast ? *Beast : Me, TEXT("#behind/") + Wanted);
		if (!Asset.Mesh) return false;
		Skeleton = UTF8_TO_TCHAR(Asset.Skeleton.c_str());
		if (!Body)
		{
			Body = NewObject<UAshPoseComponent>(P, TEXT("OwnBody"));
			Body->bSilent = true;  // the player's own steps and swishes are played elsewhere
			Body->bPerson = true;
			Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Body->SetupAttachment(P->GetCapsuleComponent());
			Body->SetSkinnedAssetAndUpdate(Asset.Mesh);
			Body->RegisterComponent();
		}
		else Body->SetSkinnedAssetAndUpdate(Asset.Mesh);
		Body->SetUsingAbsoluteRotation(true);
		Body->SetRelativeScale3D(Asset.Scale);
		Sole = Body->Stand(Find(TEXT("Idle"))) * float(Asset.Scale.Z);
		Playing = nullptr;
		HeldModel.Reset();
		TorchModel.Reset();
		if (Held) { Held->DestroyComponent(); Held = nullptr; }
		if (Torch) { Torch->DestroyComponent(); Torch = nullptr; }
	}
	const FString Model = Weapon && bWeaponOut ? FString(UTF8_TO_TCHAR(Weapon->model.c_str())) : FString();
	if (Model != HeldModel)
	{
		if (Held) Held->DestroyComponent();
		Held = nullptr;
		HeldModel = Model;
		if (UStaticMesh* Mesh = !Model.IsEmpty() ? AshBow::Mesh(P, *Weapon) : nullptr)
		{
			Held = NewObject<UStaticMeshComponent>(P);
			Held->SetStaticMesh(Mesh);
			Held->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Held->SetupAttachment(Body, TEXT("Weapon Bone"));
			Held->RegisterComponent();
		}
	}
	Carry();
	return true;
}

// A lit torch or lantern in the left hand; its light is the player's (AshPlayer.cpp).
void UAshBehindComponent::Carry()
{
	const UAshInventorySubsystem* Inv = UAshInventorySubsystem::Get(this);
	const ash::esm::BaseObject* Lit = Inv && !Inv->LitLight().IsEmpty() ? Inv->ItemRecord(Inv->LitLight()) : nullptr;
	const FString Model = Lit ? FString(UTF8_TO_TCHAR(Lit->model.c_str())) : FString();
	if (Model != TorchModel)
	{
		TorchModel = Model;
		if (Torch) Torch->DestroyComponent();
		Torch = nullptr;
		if (UStaticMesh* Mesh = Lit ? UAshCombatSubsystem::ItemMesh(this, Model) : nullptr; Mesh && Body->GetBoneIndex(TEXT("Left Hand")) != INDEX_NONE)
		{
			Torch = NewObject<UStaticMeshComponent>(GetOwner());
			Torch->SetStaticMesh(Mesh);
			Torch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Torch->SetupAttachment(Body, TEXT("Left Hand"));
			Torch->RegisterComponent();
		}
	}
	Body->Holding = Lit ? Find(TEXT("Torch")) : nullptr;
	if (Torch && Body->Holding) Body->InLeftHand(Torch, Body->Holding);
}

// On the floor under the capsule, and turned: along with the eye when they walk, fight or cast, else only when one looks far round.
void UAshBehindComponent::Place(float DeltaTime, bool bTurnsAlong)
{
	const AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
	const float Looks = float(P->GetControlRotation().Yaw);
	if (!bPlaced) { Yaw = Looks; bPlaced = true; }
	const float Off = FMath::FindDeltaAngleDegrees(Yaw, Looks);
	if (bTurnsAlong) Yaw += FMath::Clamp(Off, -720.f * DeltaTime, 720.f * DeltaTime);
	Yaw = FRotator::NormalizeAxis(Yaw);
	Body->SetWorldRotation(FRotator(0.f, Yaw + 90.f, 0.f));
	Body->SetRelativeLocation(FVector(0.f, 0.f, -P->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() - Sole - 1.5f));
}

void UAshBehindComponent::Update(const FAshArmsState& State, bool bShown, bool bDead, bool bDown, float DeltaTime)
{
	if (!bShown)
	{
		if (Body && Body->IsVisible()) { Body->SetVisibility(false, true); Body->SetComponentTickEnabled(false); }
		bPlaced = bWasOut = false;
		return;
	}
	const bool bOut = State.bReady && State.Cast < 0.f;
	if (!Build(State.Weapon, State.bReady)) return;
	if (!Body->IsVisible()) { Body->SetVisibility(true, true); Body->SetComponentTickEnabled(true); Playing = nullptr; }
	const AAshPlayerCharacter* P = CastChecked<AAshPlayerCharacter>(GetOwner());
	const UCharacterMovementComponent* M = P->GetCharacterMovement();
	const FVector V = P->GetVelocity();
	const bool bMoves = V.Size2D() > 20.0;
	if (P->IsRiding())
	{
		// Who sits is put where they belong by the mount (AshRide.h).
		Yaw = P->Ride->Heading();
		Body->Gait = nullptr;
		Go(TEXT("Idle"), true);
		bWasOut = false;
		return;
	}
	Body->Seat.Reset();
	Arrow.Update(Held, State.Weapon, bDead ? nullptr : State.Ammo, Body);
	Place(DeltaTime, bMoves || State.bReady || State.Cast >= 0.f || State.Swing >= 0.f);
	if (bDead) { if (Doing != TEXT("Death1")) Go(TEXT("Death1"), false); return; }
	if (bDown) { if (Doing != TEXT("Knockdown")) Go(TEXT("Knockdown"), false); return; }

	FString Suffix, Group;
	AshWeaponClips(State.Weapon, Suffix, Group);
	const FString Armed = bOut ? Suffix : FString();
	const auto Scrub = [this](const FString& What, const FString& Range, float U)
	{
		UAshClip* Clip = Find(What, Range);
		if (!Clip) return false;
		Doing = What;
		if (Clip != Playing) { Playing = Clip; Body->Play(Clip, false); }
		Body->Rate = 0.f;
		Body->Seek(FMath::Clamp(U, 0.f, 1.f) * Clip->Length);
		return true;
	};
	// The legs walk on under a blow.
	Body->Gait = bMoves ? Find(TEXT("RunForward") + Armed) : nullptr;

	if (State.Cast >= 0.f)
	{
		if (Scrub(TEXT("SpellCast"), FString::Printf(TEXT("%s Start|%s Stop"), State.CastWay, State.CastWay), State.Cast)) { bWasOut = false; return; }
	}
	if (State.Tool && !bMoves && Scrub(TEXT("PickProbe"), TEXT("Start|Stop"), State.Work)) return;
	if (bOut && !bWasOut)
	{
		if (UAshClip* Draw = Find(Group, TEXT("Equip Start|Equip Stop")))
		{
			Playing = Draw;
			Body->Play(Draw, false);
			Body->Rate = 1.f;
			EquipLeft = Draw->Length;
			Doing = Group;
		}
	}
	bWasOut = bOut;
	const bool bShoots = State.Weapon && State.Weapon->weapon && State.Weapon->weapon->type >= 9;
	const TCHAR* Sub = bShoots ? TEXT("Shoot") : State.Attack == 1 ? TEXT("Slash") : State.Attack == 2 ? TEXT("Thrust") : TEXT("Chop");
	const auto Range = [Sub](const TCHAR* From, const TCHAR* To) { return FString::Printf(TEXT("%s %s|%s %s"), Sub, From, Sub, To); };
	if (bOut && State.WindUp >= 0.f) { EquipLeft = 0.f; if (Scrub(Group, Range(TEXT("Start"), TEXT("Max Attack")), State.WindUp)) return; }
	if (bOut && State.Swing >= 0.f)
	{
		EquipLeft = 0.f;
		const float After = (State.Swing - State.HitAt) / FMath::Max(0.01f, State.SwingEnd - State.HitAt);
		if (State.Swing < State.HitAt ? Scrub(Group, Range(TEXT("Max Attack"), bShoots ? TEXT("Release") : TEXT("Hit")), State.Swing / State.HitAt)
				: Scrub(Group, bShoots ? Range(TEXT("Follow Start"), TEXT("Follow Stop")) : Range(TEXT("Small Follow Start"), TEXT("Small Follow Stop")), After)) return;
	}
	if (bOut && State.bBlocking && !bMoves && Scrub(TEXT("Shield"), TEXT("Block Start|Block Hit"), 1.f)) return;
	if ((EquipLeft -= DeltaTime) > 0.f) return;

	// Standing, walking, running, creeping, swimming or in the air, by how they go relative to where they face.
	const FVector Own = FRotator(0.f, Yaw, 0.f).UnrotateVector(V);
	const TCHAR* Way = FMath::Abs(Own.X) >= FMath::Abs(Own.Y) * 0.9 ? (Own.X >= 0.0 ? TEXT("Forward") : TEXT("Back")) : (Own.Y >= 0.0 ? TEXT("Right") : TEXT("Left"));
	const float Speed = float(V.Size2D());
	if (P->IsSwimming())
	{
		if (bMoves && (Go(FString(TEXT("Swim")) + (Speed > 230.f ? TEXT("Run") : TEXT("Walk")) + Way, true) || Go(TEXT("SwimWalkForward"), true))) return;
		if (Go(TEXT("IdleSwim"), true)) return;
	}
	if (M->IsFalling() && P->SinceLeft() > 0.12f && Go(TEXT("Jump") + Armed, true)) return;
	if (bMoves)
	{
		const TCHAR* Gait = P->bIsCrouched ? TEXT("Sneak") : Speed > 320.f ? TEXT("Run") : TEXT("Walk");
		for (const FString& Name : {FString(Gait) + Way + Armed, FString(Gait) + Way, FString(Gait) + TEXT("Forward") + Armed, FString(Gait) + TEXT("Forward"), FString(TEXT("WalkForward"))})
		{
			float Made = 0.f;
			if (!Find(Name, FString(), &Made)) continue;
			const float Scale = float(Body->GetComponentScale().Z);
			Go(Name, true, Made > 1.f ? FMath::Clamp(Speed / (Made * Scale), 0.5f, 1.8f) : 1.f);
			return;
		}
	}
	if (P->bIsCrouched && Go(TEXT("IdleSneak"), true)) return;
	if (!Armed.IsEmpty() && Go(TEXT("Idle") + Armed, true)) return;
	Go(TEXT("Idle"), true);
}

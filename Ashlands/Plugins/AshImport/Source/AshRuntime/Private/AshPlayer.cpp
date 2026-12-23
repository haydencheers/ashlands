#include "AshPlayer.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "EngineUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshPlayer, Log, All);

AAshPlayerCharacter::AAshPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	// About 1.8 m tall; eyes at about 1.65 m (I: a remaster choice, close to an average NPC at scale 1).
	GetCapsuleComponent()->InitCapsuleSize(34.f, 90.f);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.f, 0.f, 75.f));
	Camera->bUsePawnControlRotation = true;
	bUseControllerRotationYaw = true;
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->MaxWalkSpeed = WalkSpeed;
	M->MaxFlySpeed = FlySpeed;
	M->JumpZVelocity = 450.f;
	M->AirControl = 0.3f;
	M->MaxStepHeight = 45.f;  // the wander component's step limit too
	M->SetWalkableFloorAngle(50.f);
	M->BrakingDecelerationFlying = 4000.f;
}

void AAshPlayerCharacter::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	Input->BindAxisKey(EKeys::MouseX, this, &AAshPlayerCharacter::LookYaw);
	Input->BindAxisKey(EKeys::MouseY, this, &AAshPlayerCharacter::LookPitch);
	Input->BindKey(EKeys::LeftShift, IE_Pressed, this, &AAshPlayerCharacter::RunPressed);
	Input->BindKey(EKeys::LeftShift, IE_Released, this, &AAshPlayerCharacter::RunReleased);
	Input->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ACharacter::Jump);
	Input->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);
	Input->BindKey(EKeys::F, IE_Pressed, this, &AAshPlayerCharacter::ToggleFly);
}

bool AAshPlayerCharacter::IsFlying() const
{
	return GetCharacterMovement()->MovementMode == MOVE_Flying;
}

void AAshPlayerCharacter::ToggleFly()
{
	const bool bFly = !IsFlying();
	GetCharacterMovement()->SetMovementMode(bFly ? MOVE_Flying : MOVE_Falling);
	SetActorEnableCollision(!bFly);  // flying passes through everything, as the old spectator did
	UE_LOG(LogAshPlayer, Display, TEXT("Flying %s"), bFly ? TEXT("on") : TEXT("off"));
}

void AAshPlayerCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// Keys read directly: W/S forward, D/A right, E/Q up when flying (E also activates doors).
	FVector2D In(0.f, 0.f);
	float InUp = 0.f;
	if (const APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		In.X = float(PC->IsInputKeyDown(EKeys::W)) - float(PC->IsInputKeyDown(EKeys::S));
		In.Y = float(PC->IsInputKeyDown(EKeys::D)) - float(PC->IsInputKeyDown(EKeys::A));
		InUp = float(PC->IsInputKeyDown(EKeys::E)) - float(PC->IsInputKeyDown(EKeys::Q));
	}
	if (ScriptedTime > 0.f)
	{
		In = ScriptedAxes;
		ScriptedTime -= DeltaTime;
	}
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->MaxWalkSpeed = bRun ? RunSpeed : WalkSpeed;
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	if (IsFlying())
	{
		// Fly where the camera points.
		const FRotator View = GetControlRotation();
		AddMovementInput(View.Vector(), In.X);
		AddMovementInput(FRotationMatrix(View).GetUnitAxis(EAxis::Y), In.Y);
		AddMovementInput(FVector::UpVector, InUp);
	}
	else
	{
		AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::X), In.X);
		AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y), In.Y);
	}
}

AAshGameMode::AAshGameMode()
{
	DefaultPawnClass = AAshPlayerCharacter::StaticClass();
}

static AAshPlayerCharacter* AshPlayerCharacter()
{
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		if (UWorld* W = Ctx.World(); W && W->IsGameWorld())
			if (APlayerController* PC = W->GetFirstPlayerController())
				return Cast<AAshPlayerCharacter>(PC->GetPawn());
	return nullptr;
}

static FAutoConsoleCommand GAshMoveCommand(
	TEXT("Ash.Move"), TEXT("Ash.Move forward right seconds: drive the player for tests"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		if (AAshPlayerCharacter* P = AshPlayerCharacter(); P && A.Num() >= 3)
			P->SetScriptedMove(FVector2D(FCString::Atof(*A[0]), FCString::Atof(*A[1])), FCString::Atof(*A[2]));
	}));

static FAutoConsoleCommand GAshFlyCommand(
	TEXT("Ash.Fly"), TEXT("Ash.Fly: toggle flying (no collision)"),
	FConsoleCommandDelegate::CreateLambda([]() {
		if (AAshPlayerCharacter* P = AshPlayerCharacter()) P->ToggleFly();
	}));

static TWeakObjectPtr<AActor> GAshNearTarget;
static FAutoConsoleCommand GAshWhereCommand(
	TEXT("Ash.Where"), TEXT("Ash.Where: log the player's location and movement mode"),
	FConsoleCommandDelegate::CreateLambda([]() {
		if (AAshPlayerCharacter* P = AshPlayerCharacter())
			UE_LOG(LogAshPlayer, Display, TEXT("Player at %s, %s, speed %.0f"), *P->GetActorLocation().ToString(),
				P->IsFlying() ? TEXT("flying") : (P->GetCharacterMovement()->IsMovingOnGround() ? TEXT("on ground") : TEXT("falling")),
				P->GetVelocity().Size());
		if (AAshPlayerCharacter* P = AshPlayerCharacter(); P && GAshNearTarget.IsValid())
			UE_LOG(LogAshPlayer, Display, TEXT("  %.0f cm (horizontal) from %s"), FVector::Dist2D(P->GetActorLocation(), GAshNearTarget->GetActorLocation()), *GAshNearTarget->GetActorNameOrLabel());
	}));

// Ash.Near <actor label substring>: stand 3 m in front of the first matching actor, facing it. Ash.Where then
// also reports the distance to it (collision tests).
static FAutoConsoleCommand GAshNearCommand(
	TEXT("Ash.Near"), TEXT("Ash.Near <label>: stand 3 m in front of an actor, facing it"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		AAshPlayerCharacter* P = AshPlayerCharacter();
		if (!P || A.Num() < 1) return;
		for (TActorIterator<AActor> It(P->GetWorld()); It; ++It)
		{
			if (*It == P || !It->GetActorNameOrLabel().Contains(A[0])) continue;
			if (!It->FindComponentByClass<USkeletalMeshComponent>()) continue;
			FVector T = It->GetActorLocation();
			if (const UCapsuleComponent* Cap = It->FindComponentByClass<UCapsuleComponent>()) { T.X = Cap->GetComponentLocation().X; T.Y = Cap->GetComponentLocation().Y; }
			const FVector From = T + FVector(300.f, 0.f, 0.f) + FVector(0.f, 0.f, 120.f);
			P->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
			if (AController* C = P->GetController()) C->SetControlRotation(FRotator(0.f, 180.f, 0.f));
			// Stop it wandering off during the test.

			for (UActorComponent* Comp : It->GetComponents())
				if (Comp->GetClass()->GetName() == TEXT("AshWanderComponent")) Comp->SetComponentTickEnabled(false);
			GAshNearTarget = *It;
			UE_LOG(LogAshPlayer, Display, TEXT("Near %s at %s"), *It->GetActorNameOrLabel(), *T.ToString());
			for (UActorComponent* Comp : It->GetComponents())
				if (const UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp))
					UE_LOG(LogAshPlayer, Display, TEXT("  %s %s collision %d object %d pawn response %d bounds %s at %s registered %d"), *Prim->GetClass()->GetName(), *Prim->GetName(),
						int32(Prim->GetCollisionEnabled()), int32(Prim->GetCollisionObjectType()), int32(Prim->GetCollisionResponseToChannel(ECC_Pawn)), *Prim->Bounds.BoxExtent.ToString(), *Prim->Bounds.Origin.ToString(), int32(Prim->IsRegistered()));
			{
				FHitResult Hit;
				const bool bHit = P->GetWorld()->SweepSingleByChannel(Hit, From, T + FVector(0, 0, 120.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(30.f), FCollisionQueryParams(NAME_None, false, P));
				UE_LOG(LogAshPlayer, Display, TEXT("  pawn sweep: hit %d %s %s"), int32(bHit), bHit ? *Hit.GetComponent()->GetName() : TEXT(""), bHit ? *GetNameSafe(Hit.GetActor()) : TEXT(""));
			}
			return;
		}
		UE_LOG(LogAshPlayer, Display, TEXT("No actor matching '%s'"), *A[0]);
	}));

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

static FAutoConsoleCommand GAshWhereCommand(
	TEXT("Ash.Where"), TEXT("Ash.Where: log the player's location and movement mode"),
	FConsoleCommandDelegate::CreateLambda([]() {
		if (AAshPlayerCharacter* P = AshPlayerCharacter())
			UE_LOG(LogAshPlayer, Display, TEXT("Player at %s, %s, speed %.0f"), *P->GetActorLocation().ToString(),
				P->IsFlying() ? TEXT("flying") : (P->GetCharacterMovement()->IsMovingOnGround() ? TEXT("on ground") : TEXT("falling")),
				P->GetVelocity().Size());
	}));

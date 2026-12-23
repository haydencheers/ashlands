// Development console commands.
//   Ash.Shot <delaySeconds> <file.png> [quit|ui]
//     "ui" includes the user interface (message boxes, menus).
//     Waits (so textures stream in and lighting settles), saves a screenshot, optionally exits.
//     Used for automated visual checks: UnrealEditor.exe <project> <map> -game -ExecCmds="Ash.Shot 20 C:/x.png quit"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "UnrealClient.h"

static FAutoConsoleCommand GAshShotCommand(
	TEXT("Ash.Shot"),
	TEXT("Ash.Shot <delaySeconds> <file.png> [quit]: delayed screenshot for automated visual checks"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
		const float Delay = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 5.f;
		const FString File = Args.Num() > 1 ? Args[1] : FString(TEXT("AshShot.png"));
		const bool bQuit = Args.Num() > 2 && Args[2].Equals(TEXT("quit"), ESearchCase::IgnoreCase);
		const bool bUI = Args.Num() > 2 && Args[2].Equals(TEXT("ui"), ESearchCase::IgnoreCase);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([File, bQuit, bUI](float) {
			FScreenshotRequest::RequestScreenshot(File, bUI, /*bAddFilenameSuffix*/ false);
			if (bQuit)
			{
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) {
					FPlatformMisc::RequestExit(false, TEXT("Ash.Shot"));
					return false;
				}), 3.f);
			}
			return false;
		}), Delay);
	}));

// Ash.Goto x y z pitch yaw : moves the player pawn and view (Unreal units/degrees).
// Ash.Probe               : logs the actor and mesh under the screen centre.
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

static APlayerController* AshFirstPlayer()
{
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
		if (Ctx.World() && Ctx.World()->IsGameWorld())
			if (APlayerController* PC = Ctx.World()->GetFirstPlayerController()) return PC;
	return nullptr;
}

static FAutoConsoleCommand GAshGotoCommand(
	TEXT("Ash.Goto"), TEXT("Ash.Goto x y z pitch yaw"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		APlayerController* PC = AshFirstPlayer();
		if (!PC || A.Num() < 5) return;
		const FVector Loc(FCString::Atof(*A[0]), FCString::Atof(*A[1]), FCString::Atof(*A[2]));
		const FRotator Rot(FCString::Atof(*A[3]), FCString::Atof(*A[4]), 0.f);
		if (APawn* P = PC->GetPawn()) P->SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation(Rot);
	}));

static FAutoConsoleCommand GAshProbeCommand(
	TEXT("Ash.Probe"), TEXT("Logs the actor under the screen centre"),
	FConsoleCommandDelegate::CreateLambda([]() {
		APlayerController* PC = AshFirstPlayer();
		if (!PC) return;
		FVector Eye;
		FRotator Rot;
		PC->GetPlayerViewPoint(Eye, Rot);
		FHitResult Hit;
		FCollisionQueryParams Params;
		if (PC->GetPawn()) Params.AddIgnoredActor(PC->GetPawn());
		if (PC->GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Rot.Vector() * 1e6, ECC_Visibility, Params) && Hit.GetActor())
		{
			const UStaticMeshComponent* C = Cast<UStaticMeshComponent>(Hit.GetComponent());
			UE_LOG(LogTemp, Display, TEXT("Ash.Probe: %s mesh=%s at %s"), *Hit.GetActor()->GetActorNameOrLabel(),
				C && C->GetStaticMesh() ? *C->GetStaticMesh()->GetPathName() : TEXT("-"), *Hit.ImpactPoint.ToString());
			if (C)
				for (int32 I = 0; I < C->GetNumMaterials(); ++I)
					UE_LOG(LogTemp, Display, TEXT("Ash.Probe:   material %d = %s"), I, C->GetMaterial(I) ? *C->GetMaterial(I)->GetPathName() : TEXT("-"));
		}
		else
			UE_LOG(LogTemp, Display, TEXT("Ash.Probe: nothing"));
	}));

// Ash.Delay <seconds> <command...> : runs a console command later (for -ExecCmds scripts).
static FAutoConsoleCommand GAshDelayCommand(
	TEXT("Ash.Delay"), TEXT("Ash.Delay <seconds> <command...>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
		if (A.Num() < 2) return;
		const float Delay = FCString::Atof(*A[0]);
		TArray<FString> Rest(A);
		Rest.RemoveAt(0);
		const FString Cmd = FString::Join(Rest, TEXT(" "));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Cmd](float) {
			if (APlayerController* PC = AshFirstPlayer()) PC->ConsoleCommand(Cmd);
			else GEngine->Exec(nullptr, *Cmd);
			return false;
		}), Delay);
	}));

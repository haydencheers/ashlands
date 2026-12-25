// Script functions that change the world: moving and placing references, diseases, weather, facing, fades and the
// like (spec/script-runtime.md).
#pragma once

#include "CoreMinimal.h"

#include <span>

#include "ash/script/Host.h"

class UAshReferenceComponent;
class UAshScriptSubsystem;
namespace ash::esm { class WorldDatabase; }

// Handles the function if it is one of these. Self is null for the player (bPlayer) or an unknown reference.
bool AshWorldFunction(UAshScriptSubsystem& Scripts, const FString& Name, UAshReferenceComponent* Self, bool bPlayer,
	std::span<const ash::script::Value> Args, double& Out);
// The rest of the script functions: ones the masters barely use.
bool AshMoreFunction(UAshScriptSubsystem& Scripts, const FString& Name, UAshReferenceComponent* Self, bool bPlayer,
	std::span<const ash::script::Value> Args, double& Out);
// Applies (or takes back) an AddToLev... / RemoveFromLev... edit.
void AshListEdit(const ash::esm::WorldDatabase& Db, const FString& Edit, bool bUndo);

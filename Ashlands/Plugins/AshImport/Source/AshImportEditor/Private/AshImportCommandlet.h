#pragma once

#include "Commandlets/Commandlet.h"

#include "AshImportCommandlet.generated.h"

// Headless import. Examples (run from the engine's Win64 folder):
//   UnrealEditor-Cmd.exe <project> -run=AshImport -Exterior=-3,-10,-1,-8
//   UnrealEditor-Cmd.exe <project> -run=AshImport -Interior="Seyda Neen, Census and Excise Office"
//   UnrealEditor-Cmd.exe <project> -run=AshImport -Mesh="x\ex_common_house_01.nif"
// Options: -Data="<Data Files folder>" -Scale=<cm per unit> -Root=/Game/Morrowind
UCLASS()
class UAshImportCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UAshImportCommandlet();
	virtual int32 Main(const FString& Params) override;
};

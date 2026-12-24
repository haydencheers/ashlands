// Writes our own master materials (no original data) into /Game/Ashlands/Materials, which is committed:
//   UnrealEditor-Cmd.exe Ashlands.uproject -run=AshImport -Masters
#pragma once

#include "Commandlets/Commandlet.h"

#include "AshImportCommandlet.generated.h"

UCLASS()
class UAshImportCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UAshImportCommandlet();
	virtual int32 Main(const FString& Params) override;
};

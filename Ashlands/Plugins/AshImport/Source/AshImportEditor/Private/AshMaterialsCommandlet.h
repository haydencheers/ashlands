// Writes our own master materials (no original data) into /Game/Ashlands/Materials, which is committed:
//   UnrealEditor-Cmd.exe Ashlands.uproject -run=AshMaterials
#pragma once

#include "Commandlets/Commandlet.h"

#include "AshMaterialsCommandlet.generated.h"

UCLASS()
class UAshMaterialsCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UAshMaterialsCommandlet();
	virtual int32 Main(const FString& Params) override;
};

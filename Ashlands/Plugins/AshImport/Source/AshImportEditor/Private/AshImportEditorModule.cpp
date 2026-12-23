// Editor module: console commands for interactive import (same code path as the commandlet).
//   Ash.ImportExterior minX minY maxX maxY
//   Ash.ImportInterior <cell name>
//   Ash.ImportMesh <path relative to meshes\>
#include "AshImporter.h"

#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"

namespace
{
bool RunImport(TFunctionRef<void(FAshImporter&)> Body)
{
	FAshImporter Importer;
	FString Error;
	if (!Importer.Initialize(FAshImportSettings::FromCommandLine(FCommandLine::Get()), Error))
	{
		UE_LOG(LogTemp, Error, TEXT("Ash import: %s"), *Error);
		return false;
	}
	Body(Importer);
	const bool bOk = Importer.SaveAll();
	UE_LOG(LogTemp, Display, TEXT("Ash import done: %s"), *Importer.GetStats().ToString());
	return bOk;
}
}  // namespace

class FAshImportEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		Commands.Add(IConsoleManager::Get().RegisterConsoleCommand(TEXT("Ash.ImportExterior"),
			TEXT("Import exterior cells: Ash.ImportExterior minX minY maxX maxY"),
			FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
				if (Args.Num() != 4) return;
				RunImport([&](FAshImporter& I) {
					I.ImportExterior(FCString::Atoi(*Args[0]), FCString::Atoi(*Args[1]), FCString::Atoi(*Args[2]), FCString::Atoi(*Args[3]));
				});
			})));
		Commands.Add(IConsoleManager::Get().RegisterConsoleCommand(TEXT("Ash.ImportInterior"),
			TEXT("Import an interior cell: Ash.ImportInterior <name>"),
			FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
				const FString Name = FString::Join(Args, TEXT(" "));
				RunImport([&](FAshImporter& I) { I.ImportInterior(Name); });
			})));
		Commands.Add(IConsoleManager::Get().RegisterConsoleCommand(TEXT("Ash.ImportMesh"),
			TEXT("Import one mesh: Ash.ImportMesh <path relative to meshes\\>"),
			FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args) {
				if (Args.Num() < 1) return;
				RunImport([&](FAshImporter& I) { I.ImportStaticMesh(TCHAR_TO_UTF8(*Args[0])); });
			})));
	}

	virtual void ShutdownModule() override
	{
		for (IConsoleObject* C : Commands) IConsoleManager::Get().UnregisterConsoleObject(C);
		Commands.Reset();
	}

private:
	TArray<IConsoleObject*> Commands;
};

IMPLEMENT_MODULE(FAshImportEditorModule, AshImportEditor)

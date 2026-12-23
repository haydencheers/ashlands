#include "AshImportCommandlet.h"

#include "AshImporter.h"

DEFINE_LOG_CATEGORY_STATIC(LogAshImportCommandlet, Log, All);

UAshImportCommandlet::UAshImportCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UAshImportCommandlet::Main(const FString& Params)
{
	FAshImporter Importer;
	FString Error;
	if (!Importer.Initialize(FAshImportSettings::FromCommandLine(*Params), Error))
	{
		UE_LOG(LogAshImportCommandlet, Error, TEXT("%s"), *Error);
		return 1;
	}

	bool bDidSomething = false;
	FString Value;
	if (FParse::Value(*Params, TEXT("Mesh="), Value))
	{
		bDidSomething = true;
		if (!Importer.ImportStaticMesh(TCHAR_TO_UTF8(*Value)))
			UE_LOG(LogAshImportCommandlet, Warning, TEXT("Mesh %s produced no static mesh"), *Value);
	}
	if (FParse::Value(*Params, TEXT("Interior="), Value, /*bShouldStopOnSeparator*/ false))
	{
		bDidSomething = true;
		Importer.ImportInterior(Value);
	}
	if (FParse::Value(*Params, TEXT("Exterior="), Value, /*bShouldStopOnSeparator*/ false))
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() != 4)
		{
			UE_LOG(LogAshImportCommandlet, Error, TEXT("-Exterior=minX,minY,maxX,maxY"));
			return 1;
		}
		bDidSomething = true;
		Importer.ImportExterior(FCString::Atoi(*Parts[0]), FCString::Atoi(*Parts[1]), FCString::Atoi(*Parts[2]), FCString::Atoi(*Parts[3]));
	}
	if (!bDidSomething)
	{
		UE_LOG(LogAshImportCommandlet, Error, TEXT("Nothing to do: pass -Exterior=, -Interior= or -Mesh="));
		return 1;
	}
	const bool bSaved = Importer.SaveAll();
	UE_LOG(LogAshImportCommandlet, Display, TEXT("Done: %s"), *Importer.GetStats().ToString());
	return bSaved ? 0 : 1;
}

// The importer's helpers on top of the shared unit conversion (AshUnits.h, spec/units.md).
#pragma once

#include "AshUnits.h"

#include <string>

namespace AshConvert
{
	// Original strings are Windows-1252.
	FString ToF(const std::string& S);
	// Asset-safe name from an archive path or id: lower case, [a-z0-9_] only, '\' -> '/'.
	FString SafePath(const FString& In);
}

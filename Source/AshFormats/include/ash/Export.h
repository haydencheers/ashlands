// Symbol export for the AshFormats library. In the plain CMake build this is empty. Inside Unreal,
// the library is its own module (DLL in editor builds), so ASHFORMATS_API (defined by Unreal Build
// Tool for the AshFormats module) marks what other modules may use.
#pragma once

#if defined(ASH_FORMATS_IN_UNREAL) && defined(ASHFORMATS_API)
#include "HAL/Platform.h"  // defines DLLEXPORT / DLLIMPORT used by ASHFORMATS_API
#define ASH_API ASHFORMATS_API
#else
#define ASH_API
#endif

// Editor module. It holds what has to run in the editor: the commandlet that writes our own master materials
// (AshMaterialsCommandlet.h). The game reads the original data itself; nothing converts it ahead of time.
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, AshImportEditor)

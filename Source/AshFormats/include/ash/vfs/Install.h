// Where the player's own copy of the game may lie. Looks only at what the shops themselves write down; reads nothing of the game.
#pragma once

#include "ash/Export.h"

#include <string>
#include <vector>

namespace ash::vfs {

// The library folders named in Steam's libraryfolders.vdf.
ASH_API std::vector<std::string> steamLibraries(const std::string& vdfText);

// The "Data Files" folder a person means by `folder`: itself, or the one inside when they chose the game's folder. Empty if it holds
// no Morrowind.esm.
ASH_API std::string dataFilesOf(const std::string& folder);

// Every "Data Files" of the game in the libraries of the Steam installed at `steamRoot`.
ASH_API std::vector<std::string> findInSteam(const std::string& steamRoot);

// Steam's usual places on this system, and what is found in them.
ASH_API std::vector<std::string> findInUsualPlaces();

}  // namespace ash::vfs

// Plugins somebody made for the game: finding them, what they need, and in which order they are laid over it (spec/plugins.md).
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ash::esm {

struct PluginFile {
    std::string name;      // "Some Mod.esp"
    std::string path;      // of the file
    std::string folder;    // whose Meshes, Textures and archives come with it
    std::string author, description;
    std::vector<std::string> masters;
    uint64_t size = 0;
    bool isMaster = false;  // an .esm
    std::string error;     // it cannot be read, and why
};

// The .esm, .esp and .omwaddon files of a folder: of itself or, if there are none, of the folders up to two levels below (as mods are packed).
// The game's own files are left out.
ASH_API std::vector<PluginFile> findPlugins(const std::string& folder, int below = 2);
// Only the first record is read.
ASH_API bool readPluginHeader(const std::string& path, PluginFile& out);

// What the player has chosen, kept in a small text file: one line for each plugin in their order, "<slot> on|off <name>".
struct PluginChoice {
    std::string name;
    int slot = 0;          // 1 to 126, for good: things in saves are numbered by it
    bool on = false;
};
ASH_API std::vector<PluginChoice> parseChoices(const std::string& text);
ASH_API std::string writeChoices(const std::vector<PluginChoice>& choices);
// Adds what was found and is not in the list, switched off, behind the rest and with free slots. What is no longer there stays, for its slot.
ASH_API void addFound(std::vector<PluginChoice>& choices, const std::vector<PluginFile>& found);

struct PluginOrder {
    std::vector<size_t> load;                  // indices into `found`, in the order to load
    std::vector<std::pair<size_t, std::string>> left;  // switched on but not loaded, and why
};
// The player's order, except that whatever a plugin needs comes before it and .esm files before the others.
ASH_API PluginOrder orderPlugins(const std::vector<PluginChoice>& choices, const std::vector<PluginFile>& found, const std::vector<std::string>& ownMasters);

}  // namespace ash::esm

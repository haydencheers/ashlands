// Mods written for OpenMW's Lua (docs/plan-lua.md, 4; docs/lua.md): which scripts there are, and the layer that runs them. The game answers
// its questions (State::onAsk) and calls what it serves: "begin", "frame", "here", "gone", "key", "activate", "save" and so on.
#pragma once

#include "ash/Export.h"
#include "ash/lua/State.h"

#include <string>
#include <string_view>
#include <vector>

namespace ash::lua {

struct OmwScript {
    std::vector<std::string> flags;  // GLOBAL, PLAYER, NPC ... in capitals
    std::string path;                // through the layers of files, with /
};
// The lines of an .omwscripts file. What makes no sense is named in `notes` and left out.
ASH_API std::vector<OmwScript> parseOmwScripts(std::string_view text, std::vector<std::string>& notes);
// Puts the layer into a state and gives it the scripts. onAsk must be set before.
ASH_API Result openOpenMw(State& state, const std::vector<OmwScript>& scripts);
// Calls something it serves; whoever goes over the limit is switched off.
ASH_API Result callOpenMw(State& state, const std::string& name, const Values& in = {}, Values* out = nullptr);

}  // namespace ash::lua

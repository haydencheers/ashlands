// One line that says what a quest asks for now, made from its target file (docs/quest-targets.md): "Take the skull to
// Sharn gra-Muzgob in Balmora, Guild of Mages". Used where the file has no wording of its own ("goal").
#pragma once

#include "ash/Export.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/TargetFile.h"
#include "ash/quest/Targets.h"

#include <string>
#include <vector>

namespace ash::quest {

// open: the step's targets that are not done yet. cell: where the player is (lower case, empty outdoors); what is
// there needs no address. quest, stage: where the journal stands, to say what somebody has to be asked about. UTF-8; empty when there is nothing to do.
ASH_API std::string goalLine(const Entry& entry, const Step& step, const std::vector<const Goal*>& open, const esm::WorldDatabase& db,
                             const Targets& places, const std::string& cell, const std::string& quest = {}, int stage = 0);

}  // namespace ash::quest

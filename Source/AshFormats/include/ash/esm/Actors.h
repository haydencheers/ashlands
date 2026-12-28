// What an actor looks like: skeleton, body parts per equipment slot, and creature resolution through leveled
// lists. Engine-independent; the importer turns the result into meshes. Spec: spec/esm.md §4.1-§4.5 and
// spec/nif.md §11.
#pragma once

#include "ash/Export.h"

#include <string>
#include <vector>

#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"

namespace ash::esm {

// Equipment slots (INDX in CLOT/ARMO, spec §4.4). Body skin parts fill the same slots.
constexpr int kSlotCount = 27;
enum Slot : uint8_t {
    SlotHead, SlotHair, SlotNeck, SlotChest, SlotGroin, SlotSkirt, SlotRightHand, SlotLeftHand, SlotRightWrist,
    SlotLeftWrist, SlotShield, SlotRightForearm, SlotLeftForearm, SlotRightUpperArm, SlotLeftUpperArm, SlotRightFoot,
    SlotLeftFoot, SlotRightAnkle, SlotLeftAnkle, SlotRightKnee, SlotLeftKnee, SlotRightUpperLeg, SlotLeftUpperLeg,
    SlotRightPauldron, SlotLeftPauldron, SlotWeapon, SlotTail
};
// Skeleton node a slot's mesh attaches to ("Left Forearm", ...), from the node names in base_anim.nif.
ASH_API const char* slotAttachNode(uint8_t slot);
ASH_API bool slotIsLeft(uint8_t slot);
// BODY part index (BYDT[0], spec §4.3) that meshes for this slot carry; 255 for the weapon slot. Shield meshes
// are tagged as wrist parts (6, O).
ASH_API uint8_t slotBodyPart(uint8_t slot);

struct ActorPart {
    uint8_t slot = 0;
    std::string bodyPart;  // BODY ID
    std::string model;     // relative to meshes\ (BODY MODL)
    std::string node;      // attach node in the skeleton
    bool left = false;     // mirror rigid meshes (spec/nif.md §11.1)
    bool skin = false;     // body skin rather than clothing or armour
};

struct NpcLook {
    std::string skeleton;  // relative to meshes\ .
    bool female = false, beast = false;
    float height = 1, weight = 1;  // race scale (I): height along z, weight along x and y
    std::vector<ActorPart> parts;  // one per filled slot, slot order
};

// Picks skeleton, body skin parts (head and hair from the NPC record) and worn clothing/armour from the
// inventory (spec/nif.md §11.3). Warnings name missing records.
ASH_API NpcLook resolveNpc(const WorldDatabase& db, const BaseObject& npc, std::vector<std::string>* warnings = nullptr);

// The same actor as seen through their own eyes: only the arms and hands, on the first-person skeleton, with the
// ".1st" body part wherever there is one.
ASH_API NpcLook resolveFirstPerson(const WorldDatabase& db, const BaseObject& npc);

// Footstep sounds of an NPC (spec/esm.md §4.11, I): armour boots (AODT type 5) in the inventory give their weight
// class from GMST iBootsWeight × fLightMaxMod / fMedMaxMod; otherwise bare feet. Returns SOUN IDs.
enum class FootstepClass { Bare, Light, Medium, Heavy };
ASH_API FootstepClass bootsFootstepClass(const WorldDatabase& db, const BaseObject* boots);  // null: bare
ASH_API FootstepClass npcFootstepClass(const WorldDatabase& db, const BaseObject& npc);
ASH_API const char* footstepSound(FootstepClass c, bool left);

// Follows leveled creature lists (nested lists included) to a creature. Deterministic: the entry with the lowest
// level, the first such entry on ties; "chance none" is ignored (I: shows what the list can hold, as for a
// level 1 player). Returns null when nothing resolves.
ASH_API const BaseObject* resolveLeveledCreature(const WorldDatabase& db, const BaseObject& list);
// The same for a placed leveled item list: the lowest-level entry, followed through nested lists.
ASH_API const BaseObject* resolveLeveledItem(const WorldDatabase& db, const BaseObject& list);

}  // namespace ash::esm

#include "ash/esm/Actors.h"

#include <array>
#include <map>

namespace ash::esm {

namespace {
struct SlotInfo {
    const char* node;
    bool left;
    uint8_t bodyPart;
};
// Node names: base_anim.nif (spec/nif.md §11). Body part indices: spec §4.3. Slot order: spec §4.4.
constexpr std::array<SlotInfo, kSlotCount> kSlots = {{
    {"Head", false, 0},           {"Head", false, 1},            {"Neck", false, 2},
    {"Chest", false, 3},          {"Groin", false, 4},           {"Groin", false, 4},
    {"Right Hand", false, 5},     {"Left Hand", true, 5},        {"Right Wrist", false, 6},
    {"Left Wrist", true, 6},      {"Shield Bone", false, 6} /* O: tagged as wrist parts; no right-side counterpart, so not mirrored (I). Not the "Shield"
        marker under it, which is turned a quarter: a shield on that faces forward through the body (O) */, {"Right Forearm", false, 7},
    {"Left Forearm", true, 7},    {"Right Upper Arm", false, 8}, {"Left Upper Arm", true, 8},
    {"Right Foot", false, 9},     {"Left Foot", true, 9},        {"Right Ankle", false, 10},
    {"Left Ankle", true, 10},     {"Right Knee", false, 11},     {"Left Knee", true, 11},
    {"Right Upper Leg", false, 12}, {"Left Upper Leg", true, 12}, {"Right Clavicle", false, 13},
    {"Left Clavicle", true, 13},  {"Weapon", false, 255},        {"Tail", false, 14},
}};

bool endsWith(const std::string& s, const char* suffix) {
    const std::string x(suffix);
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}
}  // namespace

const char* slotAttachNode(uint8_t slot) { return slot < kSlotCount ? kSlots[slot].node : ""; }
bool slotIsLeft(uint8_t slot) { return slot < kSlotCount && kSlots[slot].left; }
uint8_t slotBodyPart(uint8_t slot) { return slot < kSlotCount ? kSlots[slot].bodyPart : uint8_t(255); }

NpcLook resolveNpc(const WorldDatabase& db, const BaseObject& npc, std::vector<std::string>* warnings) {
    NpcLook look;
    auto warn = [&](const std::string& w) { if (warnings) warnings->push_back(npc.id + ": " + w); };
    if (!npc.actor) return look;
    const ActorData& a = *npc.actor;
    look.female = (a.flags & kNpcFemale) != 0;
    const RaceData* race = db.findRace(a.race);
    if (!race) warn("race not found: " + a.race);
    look.beast = race && (race->flags & kRaceBeast);
    if (race) {
        look.height = race->height[look.female ? 1 : 0];
        look.weight = race->weight[look.female ? 1 : 0];
    }
    // NPCs with their own model use it as the skeleton (I); otherwise the shared skeleton for the body type.
    look.skeleton = !npc.model.empty() ? npc.model : look.beast ? "base_animkna.nif" : "base_anim.nif";

    // Body skin: per body part index, this race's skin part for the NPC's sex, falling back to the other sex (I).
    std::array<const BaseObject*, 15> skin[2] = {};  // [female][part]
    const std::string raceLower = toLowerAscii(a.race);
    for (const auto& [key, b] : db.baseObjects()) {
        if (!b.body || b.body->type != 0 || b.body->vampire || b.body->part >= 15) continue;
        if (toLowerAscii(b.body->race) != raceLower || endsWith(key, ".1st")) continue;  // .1st: first-person
        if (b.body->part <= 1) continue;  // head and hair come from the NPC record
        auto& slot = skin[(b.body->flags & 1) ? 1 : 0][b.body->part];
        if (!slot || key < toLowerAscii(slot->id)) slot = &b;  // deterministic: lowest ID
    }
    std::array<std::string, kSlotCount> filled;  // slot → BODY ID ("" = empty)
    std::array<bool, kSlotCount> isSkin{};
    for (uint8_t s = 0; s < kSlotCount; ++s) {
        const uint8_t p = kSlots[s].bodyPart;
        if (p == 255 || s == SlotSkirt || s == SlotShield) continue;  // worn-only slots
        std::string id;
        if (p == 0) id = a.head;
        else if (p == 1) id = a.hair;
        else if (p < 15) {
            const BaseObject* b = skin[look.female ? 1 : 0][p] ? skin[look.female ? 1 : 0][p] : skin[look.female ? 0 : 1][p];
            if (b) id = b->id;
        }
        filled[s] = id;
        isSkin[s] = !id.empty();
    }

    // Worn items: the first inventory item per clothing/armour type, applied in layering order (I): clothing
    // under armour, robes and skirts over shirts and trousers. An empty BNAM/CNAM hides the slot.
    std::map<std::pair<bool, int32_t>, const WearableData*> worn;
    for (const auto& [count, itemId] : a.inventory) {
        const BaseObject* item = db.findBase(itemId);
        if (!item || !item->wearable || count <= 0) continue;
        worn.try_emplace({item->wearable->armor, item->wearable->type}, &*item->wearable);
    }
    const std::pair<bool, int32_t> order[] = {
        {false, 2}, {false, 0}, {false, 1}, {false, 5}, {false, 6}, {false, 7}, {false, 3}, {false, 4},
        {false, 9}, {false, 8}, {true, 4},  {true, 5},  {true, 1},  {true, 2},  {true, 3},  {true, 9},
        {true, 10}, {true, 6},  {true, 7},  {true, 0},  {true, 8}};
    for (const auto& key : order) {
        auto it = worn.find(key);
        if (it == worn.end()) continue;
        // A robe's sleeves cover the upper arms, though the record does not list them (armour put on over it
        // still shows).
        if (!key.first && key.second == 4)
            for (const uint8_t s : {SlotRightUpperArm, SlotLeftUpperArm}) filled[s].clear();
        bool closed = false, ownHair = false;
        for (const WearablePart& wp : it->second->parts) {
            if (wp.slot >= kSlotCount) continue;
            filled[wp.slot] = look.female && !wp.female.empty() ? wp.female : wp.male;
            isSkin[wp.slot] = false;
            closed |= wp.slot == SlotHead;
            ownHair |= wp.slot == SlotHair;
        }
        // A helmet that takes the head's place leaves no hair to poke through it.
        if (key.first && key.second == 0 && closed && !ownHair) filled[SlotHair].clear();
    }

    for (uint8_t s = 0; s < kSlotCount; ++s) {
        if (filled[s].empty()) continue;
        const BaseObject* b = db.findBase(filled[s]);
        if (!b || b->model.empty()) {
            warn("body part not found: " + filled[s]);
            continue;
        }
        ActorPart part;
        part.slot = s;
        part.bodyPart = b->id;
        part.model = b->model;
        part.node = kSlots[s].node;
        part.left = kSlots[s].left;
        part.skin = isSkin[s];
        look.parts.push_back(std::move(part));
    }
    return look;
}

NpcLook resolveFirstPerson(const WorldDatabase& db, const BaseObject& npc) {
    NpcLook look = resolveNpc(db, npc);
    look.skeleton = look.beast ? "base_animkna.1st.nif" : "base_anim.1st.nif";
    std::vector<ActorPart> arms;
    for (ActorPart& part : look.parts) {
        const bool arm = part.slot == SlotRightHand || part.slot == SlotLeftHand || part.slot == SlotRightWrist ||
                         part.slot == SlotLeftWrist || (part.slot >= SlotRightForearm && part.slot <= SlotLeftUpperArm);
        if (part.slot == SlotShield) {  // as it is: it hangs on a bone these arms have as well
            arms.push_back(std::move(part));
            continue;
        }
        if (!arm) continue;
        // Hands are named "..._hands.1st" where the body part is "..._hand" or "..._hands".
        std::string base = toLowerAscii(part.bodyPart);
        const BaseObject* own = db.findBase(base + ".1st");
        if (!own) own = db.findBase(base + "s.1st");
        if (own && !own->model.empty()) {
            part.bodyPart = own->id;
            part.model = own->model;
        }
        arms.push_back(std::move(part));
    }
    look.parts = std::move(arms);
    return look;
}

const BaseObject* resolveLeveledCreature(const WorldDatabase& db, const BaseObject& list) {
    const BaseObject* cur = &list;
    for (int depth = 0; depth < 16 && cur; ++depth) {
        if (cur->type != BaseType::LeveledCreature) return cur->type == BaseType::Creature || cur->type == BaseType::Npc ? cur : nullptr;
        if (!cur->leveled || cur->leveled->entries.empty()) return nullptr;
        const LeveledEntry* best = &cur->leveled->entries.front();
        for (const auto& e : cur->leveled->entries)
            if (e.level < best->level) best = &e;
        cur = db.findBase(best->id);
    }
    return nullptr;
}

const BaseObject* resolveLeveledItem(const WorldDatabase& db, const BaseObject& list) {
    const BaseObject* cur = &list;
    for (int depth = 0; depth < 16 && cur; ++depth) {
        if (cur->type != BaseType::LeveledItem) return cur->item ? cur : nullptr;
        if (!cur->leveled || cur->leveled->entries.empty()) return nullptr;
        const LeveledEntry* best = &cur->leveled->entries.front();
        for (const auto& e : cur->leveled->entries)
            if (e.level < best->level) best = &e;
        cur = db.findBase(best->id);
    }
    return nullptr;
}

}  // namespace ash::esm

namespace ash::esm {

FootstepClass bootsFootstepClass(const WorldDatabase& db, const BaseObject* b) {
    if (!b || !b->wearable || !b->wearable->armor || b->wearable->type != 5) return FootstepClass::Bare;
    const float base = float(db.gameInt("iBootsWeight", 20));
    const float w = b->wearable->weight;
    if (w <= base * db.gameFloat("fLightMaxMod", 0.6f)) return FootstepClass::Light;
    if (w <= base * db.gameFloat("fMedMaxMod", 0.9f)) return FootstepClass::Medium;
    return FootstepClass::Heavy;
}

FootstepClass npcFootstepClass(const WorldDatabase& db, const BaseObject& npc) {
    if (!npc.actor) return FootstepClass::Bare;
    for (const auto& [count, id] : npc.actor->inventory) {
        const BaseObject* b = db.findBase(id);
        if (b && b->wearable && b->wearable->armor && b->wearable->type == 5) return bootsFootstepClass(db, b);
    }
    return FootstepClass::Bare;
}

const char* footstepSound(FootstepClass c, bool left) {
    switch (c) {
        case FootstepClass::Light: return left ? "FootLightLeft" : "FootLightRight";
        case FootstepClass::Medium: return left ? "FootMedLeft" : "FootMedRight";
        case FootstepClass::Heavy: return left ? "FootHeavyLeft" : "FootHeavyRight";
        default: return left ? "FootBareLeft" : "FootBareRight";
    }
}

}  // namespace ash::esm

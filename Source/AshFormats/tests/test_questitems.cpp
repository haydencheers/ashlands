#include "test.h"

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/quest/QuestItems.h"

using namespace ash;

// What a quest may still want: the first quest's parcel, an ingredient a quest asks for; not everyday goods.
TEST(quest_items_from_the_game_data) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    dialogue::DialogueDatabase dlg;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));
    CHECK(dlg.addFile(*db.files()[0], 0, err));
    const auto wanted = quest::questItems(db, dlg);
    CHECK(wanted.count("bk_a1_1_caiuspackage") == 1);
    CHECK(wanted.count("ingred_moon_sugar_01") == 1);
    CHECK(wanted.count("gold_001") == 0);
    CHECK(wanted.count("iron longsword") == 0);
    CHECK(wanted.count("iron dagger") == 0);
    CHECK(wanted.count("iron arrow") == 0);
}

// The two spells the option hands out are in the data, and the data marks both as ones a new character may start with.
TEST(starting_spells_are_the_datas_own) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));
    for (const auto& [id, effect] : {std::pair<const char*, int>{"hearth heal", 75}, {"fire bite", 14}}) {
        const esm::SpellData* s = db.findSpell(id);
        CHECK(s && s->type == 0 && (s->flags & 0x2) && s->effects.size() == 1 && s->effects[0].effect == effect);
    }
}

#include "test.h"

#include "ash/quest/Targets.h"

#include <cmath>

using namespace ash;

TEST(quest_journal_calls) {
    const auto c = quest::journalCalls("; Journal nope 5\r\nif ( x == 1 )\r\n\tJournal, \"A1_2_AntabolisInformant\", 10\r\nendif\r\n"
                                       "Journal a1_1_findspymaster 14 ; done\r\nGetJournalIndex x\r\nPlayer->Journal Q2 90\r\n");
    CHECK(c.size() == 3);
    CHECK(c[2].first == "q2" && c[2].second == 90);  // called through a reference
    CHECK(c[0].first == "a1_2_antabolisinformant" && c[0].second == 10);
    CHECK(c[1].first == "a1_1_findspymaster" && c[1].second == 14);
}

TEST(quest_targets_from_the_game_data) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dir + "/Morrowind.esm", err));
    dialogue::DialogueDatabase dlg;
    CHECK(dlg.addFile(*db.files()[0], 0, err));
    quest::Targets t;
    t.build(db, dlg);
    const auto no = [](const std::string&) { return false; };
    CHECK(t.next("A1_2_AntabolisInformant", 1, no).id == "hasphat antabolis");
    const auto box = t.next("A1_2_AntabolisInformant", 5, no);
    CHECK(box.id == "misc_dwrv_ark_cube00");
    const auto back = t.next("A1_2_AntabolisInformant", 7, [](const std::string&) { return true; });
    CHECK(back.kind == quest::TargetKind::Actor && back.id == "hasphat antabolis");
    const auto where = t.locate("hasphat antabolis");
    CHECK(where && where->cell == "balmora, guild of fighters");
    if (where) {
        const auto door = t.route("", *where);
        CHECK(door && door->cell.empty());
        const auto out = t.route("balmora, caius cosades' house", *where);
        CHECK(out && out->cell == "balmora, caius cosades' house");
    }
    // The library has five doors in the hall: all of them are told. From the High Fane the short way is a locked door: round by the outdoors.
    const auto library = t.locate("mehra milo");
    CHECK(library && library->cell == "vivec, library of vivec");
    if (library) {
        CHECK(t.starts("vivec, hall of wisdom", *library).size() == 5);
        const auto round = t.starts("vivec, high fane", *library);
        CHECK(!round.empty());
        for (const auto& d : round) CHECK(std::hypot(d.pos[0] + 1472.f, d.pos[1] - 768.f) > 200.f);
    }
}

// Places no door leads to: a person or a thing takes the player there.
TEST(quest_routes_without_doors) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    dialogue::DialogueDatabase dlg;
    std::string err;
    uint16_t n = 0;
    for (const char* f : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) {
        if (!db.addFile(dir + f, err)) { ashtest::g_skipped = true; return; }
        CHECK(dlg.addFile(*db.files().back(), n++, err));
    }
    quest::Targets t;
    t.build(db, dlg);
    const auto at = [&](const char* who) { const auto p = t.locate(who); CHECK(p.has_value()); return p.value_or(quest::Place{}); };
    const auto leadsTo = [&](const std::string& from, const char* cell, const quest::Place& who) {
        const auto r = t.route(from, quest::Place{cell, {}});
        CHECK(r && r->cell == from && r->pos == who.pos);
    };
    const quest::Place mage = at("asciene rane"), back = at("effe_tei"), goddess = at("almalexia");
    CHECK(!mage.cell.empty() && mage.ref != 0 && !mage.home.empty());
    leadsTo(mage.cell, "mournhold, royal palace: reception area", mage);
    leadsTo(back.cell, "ebonheart, grand council chambers", back);
    leadsTo(goddess.cell, "sotha sil, outer flooded halls", goddess);
    // From outdoors the first step is a door, on the way to them.
    for (const char* cell : {"mournhold, godsreach", "sotha sil, outer flooded halls", "solstheim, mortrag glacier: entry"}) {
        const auto r = t.route("", quest::Place{cell, {}});
        CHECK(r && r->cell.empty());
    }
    // Doors come first where there are any.
    CHECK(t.route("", quest::Place{"balmora, guild of mages", {}}).has_value());
}

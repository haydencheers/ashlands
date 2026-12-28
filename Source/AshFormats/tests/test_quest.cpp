#include "test.h"

#include "ash/quest/Targets.h"

using namespace ash;

TEST(quest_journal_calls) {
    const auto c = quest::journalCalls("; Journal nope 5\r\nif ( x == 1 )\r\n\tJournal, \"A1_2_AntabolisInformant\", 10\r\nendif\r\n"
                                       "Journal a1_1_findspymaster 14 ; done\r\nGetJournalIndex x\r\nPlayer->Journal Q2 90\r\n");
    CHECK(c.size() == 3);
    CHECK(c[2].first == "q2" && c[2].second == 90);  // called through a reference
    CHECK(c[0].first == "a1_2_antabolisinformant" && c[0].second == 10);
    CHECK(c[1].first == "a1_1_findspymaster" && c[1].second == 14);
}

TEST(quest_overrides) {
    quest::Targets t;
    CHECK(t.addOverrides("# c\nq 1 area \"Balmora\"\nq 5 none\nq 7 actor Caius Cosades\nbad\n") == 3);
    const auto no = [](const std::string&) { return false; };
    CHECK(t.next("Q", 1, no).kind == quest::TargetKind::Area);
    CHECK(t.next("Q", 1, no).id == "Balmora");
    CHECK(t.next("q", 5, no).kind == quest::TargetKind::None);
    CHECK(t.next("q", 9, no).kind == quest::TargetKind::None);
}

TEST(quest_overrides_skip_the_dead) {
    quest::Targets t;
    CHECK(t.addOverrides("q 1 actor \"a b\"\nq 1 actor c\n") == 2);
    const auto no = [](const std::string&) { return false; };
    CHECK(t.next("q", 1, no).id == "a b");
    CHECK(t.next("q", 1, no, [](const std::string& id) { return id == "a b"; }).id == "c");
    CHECK(t.next("q", 1, no, [](const std::string&) { return true; }).kind == quest::TargetKind::None);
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
}

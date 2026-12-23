// Tests for spec/scripts.md: SCPT decoding, the lexer, the parser and its tolerance rules.
// Synthetic tests always run; data-driven tests parse every script and dialogue result in the masters.
#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/script/Functions.h"
#include "ash/script/Parser.h"
#include "ash/script/Script.h"
#include "test.h"

using namespace ash::script;
using ash::esm::EsmFile;
using ash::esm::fourcc;
using ash::esm::Record;
using ash::esm::Subrecord;
using ash::esm::toLowerAscii;

namespace {

size_t countRule(const ParseResult& r, Tolerance t) {
    return size_t(std::count_if(r.notes.begin(), r.notes.end(), [&](const Note& n) { return n.rule == t; }));
}

// Parses a fragment and returns its S-expression ("FAIL: ..." on error).
std::string frag(std::string_view src) {
    ParseResult r = parseFragment(src);
    if (!r.ok) return "FAIL: " + r.error;
    return toSExpr(r.script.body);
}

#define CHECK_STR(a, b)                                                                              \
    do {                                                                                             \
        std::string _a = (a), _b = (b);                                                              \
        if (_a != _b) {                                                                              \
            ++ashtest::g_failures;                                                                   \
            std::printf("    FAIL %s:%d:\n      got  %s\n      want %s\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); \
        }                                                                                            \
    } while (0)

}  // namespace

// ---- Lexer ------------------------------------------------------------------------------------

TEST(script_lexer_basics) {
    std::vector<Note> notes;
    auto t = lex("set x to 1.5 ; comment \"not a string\"\r\n\"a b\"->Disable", notes);
    // set x to 1.5 NL "a b" -> Disable NL END
    CHECK_EQ(t.size(), size_t(10));
    CHECK(t[0].kind == TokKind::Name && t[0].text == "set");
    CHECK(t[3].kind == TokKind::Number && !t[3].isInteger && t[3].number == 1.5);
    CHECK(t[4].kind == TokKind::Newline);
    CHECK(t[5].kind == TokKind::String && t[5].text == "a b" && t[5].line == 2);
    CHECK(t[6].kind == TokKind::Op && t[6].op == Op::Arrow);
    CHECK(t[9].kind == TokKind::End);
    CHECK(notes.empty());
}

TEST(script_lexer_tolerances) {
    std::vector<Note> notes;
    auto t = lex("ShowMap Ald-ruhn\nx - > y\nif ( a <== 5 ]\nshort fir`stdream\n\"open", notes);
    CHECK(t[1].kind == TokKind::Name && t[1].text == "Ald-ruhn");
    CHECK(t[4].op == Op::Arrow);
    std::set<Tolerance> rules;
    for (const Note& n : notes) rules.insert(n.rule);
    for (Tolerance r : {Tolerance::HyphenInName, Tolerance::SpacedArrow, Tolerance::ExtraEquals, Tolerance::BracketAsParen,
                        Tolerance::StrayCharacter, Tolerance::UnterminatedString})
        CHECK(rules.count(r) == 1);
    // A number glued to letters is a name; ".5" is a number.
    notes.clear();
    t = lex("1st_floor .5 5", notes);
    CHECK(t[0].kind == TokKind::Name && t[0].text == "1st_floor");
    CHECK(t[1].kind == TokKind::Number && t[1].number == 0.5);
    CHECK(t[2].kind == TokKind::Number && t[2].isInteger);
}

// ---- Parser: the language ----------------------------------------------------------------------

TEST(script_parse_full_script) {
    const char* src =
        "; header comment\r\n"
        "Begin TestScript\r\n"
        "short doOnce\r\n"
        "float timer\r\n"
        "long count\r\n"
        "if ( GetJournalIndex A1_1 >= 10 )\r\n"
        "\tset timer to ( timer + GetSecondsPassed )\r\n"
        "elseif ( OnActivate == 1 )\r\n"
        "\t\"seen-rei\"->StartCombat Player\r\n"
        "else\r\n"
        "\treturn\r\n"
        "endif\r\n"
        "while ( count < 3 )\r\n"
        "\tset count to count + 1\r\n"
        "endwhile\r\n"
        "End TestScript\r\n";
    ParseResult r = parseScript(src);
    CHECK(r.ok);
    CHECK(r.notes.empty());
    CHECK_STR(r.script.name, "TestScript");
    CHECK_EQ(r.script.beginLine, 2);
    CHECK_EQ(r.script.endLine, 16);
    CHECK_EQ(r.script.locals.size(), size_t(3));
    CHECK(r.script.locals[2].type == VarType::Long && r.script.locals[2].name == "count");
    CHECK_STR(toSExpr(r.script.body),
              "[(short doOnce) (float timer) (long count) "
              "(if (>= (call GetJournalIndex A1_1) 10) [(set timer (+ timer (call GetSecondsPassed)))] "
              "(== (call OnActivate) 1) [(call \"seen-rei\"->StartCombat Player)] else [(return)]) "
              "(while (< count 3) [(set count (+ count 1))])]");
    CHECK_EQ(r.script.body[3].line, 6);
    CHECK_EQ(r.script.body[3].branches[1].line, 8);
}

TEST(script_parse_expressions) {
    CHECK_STR(frag("set x to -a * 2 + 3 / -4"), "[(set x (+ (* (neg a) 2) (/ 3 -4)))]");
    CHECK_STR(frag("set x to ( 1 - ( 2 - 3 ) )"), "[(set x (- 1 (- 2 3)))]");
    CHECK_STR(frag("if ( menumode )\nendif"), "[(if (call menumode) [])]");
    CHECK_STR(frag("if ( GetItemCount \"gold_001\" > 5 )\nendif"), "[(if (> (call GetItemCount \"gold_001\") 5) [])]");
    CHECK_STR(frag("if ( player->GetItemCount gold_001 < 1 )\nendif"), "[(if (< (call player->GetItemCount gold_001) 1) [])]");
    CHECK_STR(frag("if ( GetPCRank > 3 )\nendif"), "[(if (> (call GetPCRank) 3) [])]");
    CHECK_STR(frag("if ( GetPCRank \"Fighters Guild\" > 3 )\nendif"), "[(if (> (call GetPCRank \"Fighters Guild\") 3) [])]");
    CHECK_STR(frag("set z to ( GetPos z ) - 10"), "[(set z (- (call GetPos z) 10))]");
    CHECK_STR(frag("if ( \"Torasa Aram\".state != 2 )\nendif"), "[(if (!= \"Torasa Aram\".state 2) [])]");
    CHECK_STR(frag("set \"x\".state to 1\nset Gindrala.state to 1"), "[(set \"x\".state 1) (set Gindrala.state 1)]");
    CHECK_STR(frag("set a to Random 100"), "[(set a (call Random 100))]");
    // A local shadows a function name.
    ParseResult r = parseScript("Begin t\nshort random\nset random to random + 1\nEnd");
    CHECK(r.ok);
    CHECK_STR(toSExpr(r.script.body), "[(short random) (set random (+ random 1))]");
}

TEST(script_parse_commands) {
    CHECK_STR(frag("MessageBox \"You have %g gold and %.0f days\" gold days \"Yes\" \"No\""),
              "[(call MessageBox \"You have %g gold and %.0f days\" gold days \"Yes\" \"No\")]");
    CHECK_STR(frag("PositionCell -18.5 -1280 300 270 \"Vivec, Arena\""),
              "[(call PositionCell -18.5 -1280 300 270 \"Vivec, Arena\")]");
    CHECK_STR(frag("\"dro'zah\"->AddItem \"gold_001\" 100"), "[(call \"dro'zah\"->AddItem \"gold_001\" 100)]");
    CHECK_STR(frag("Player -> Position 1 2 3 4"), "[(call Player->Position 1 2 3 4)]");
    CHECK_STR(frag("Choice \"Yes\" 1 \"No\" 2"), "[(call Choice \"Yes\" 1 \"No\" 2)]");
    CHECK_STR(frag("Goodbye\nJournal A1_1 10"), "[(call Goodbye) (call Journal A1_1 10)]");
    // Function names are case-insensitive.
    ParseResult r = parseFragment("player->additem gold_001 1\nif ( getjournalindex x >= 1 )\nendif");
    CHECK(r.ok);
    CHECK_EQ(countRule(r, Tolerance::UnknownFunction), size_t(0));
}

// ---- Parser: tolerance rules (spec/scripts.md §3) ----------------------------------------------

TEST(script_tolerance_rules) {
    struct Case {
        const char* src;
        Tolerance rule;
        const char* want;
    };
    const Case cases[] = {
        {"if ( GetDistance, Player < 800 )\nendif", Tolerance::CommaSeparator, "[(if (< (call GetDistance Player) 800) [])]"},
        {"Player->PositionCell, 1, 2, 3, 4, \"x\"", Tolerance::CommaSeparator, "[(call Player->PositionCell 1 2 3 4 \"x\")]"},
        {"Choice: \"a\" 1", Tolerance::ColonAfterName, "[(call Choice \"a\" 1)]"},
        {"if ( x = 1 )\nendif", Tolerance::SingleEquals, "[(if (== x 1) [])]"},
        {"if [ CellChanged == 0]\nendif", Tolerance::BracketAsParen, "[(if (== (call CellChanged) 0) [])]"},
        {"if ( x == 1\nendif", Tolerance::UnclosedParen, "[(if (== x 1) [])]"},
        {"if ( x == 1 ) )\nendif", Tolerance::ExtraCloseParen, "[(if (== x 1) [])]"},
        {"if ( GetDistance Player <== 512 )\nendif", Tolerance::ExtraEquals, "[(if (<= (call GetDistance Player) 512) [])]"},
        {"if x == 1\nendif", Tolerance::Count, "[(if (== x 1) [])]"},
        {"if ( GetDisabled \"Cimber\" == 0 )\nendif", Tolerance::ExtraArgument, "[(if (== (call GetDisabled) 0) [])]"},
        {"Disable \"reeh_jah\"", Tolerance::ExtraArgument, "[(call Disable)]"},
        {"Choice", Tolerance::MissingArgument, "[(call Choice)]"},
        {"ShowMap Dren Plantation", Tolerance::UnquotedSpaces, "[(call ShowMap \"Dren Plantation\")]"},
        {"SetAngle, x, GetStartingAngle, x", Tolerance::CallAsArgument, "[(call SetAngle x (call GetStartingAngle x))]"},
        {"set level to player->GetStat Level", Tolerance::UnknownFunction, "[(set level (call player->GetStat Level))]"},
        {"if ( Player->fakeiswere == 0 )\nendif", Tolerance::ArrowAsMember, "[(if (== Player.fakeiswere 0) [])]"},
        {"if player->(GetItemCount \"x\") == 1\nendif", Tolerance::ArrowParen, "[(if (== (call player->GetItemCount \"x\") 1) [])]"},
        {"if \"g\"->( OnDeath == 1 )\nendif", Tolerance::ArrowParen, "[(if (== (call \"g\"->OnDeath) 1) [])]"},
        {"if (\"Torasa Aram\". == 2)\nendif", Tolerance::MissingMemberName, "[(if (== \"Torasa Aram\". 2) [])]"},
        {"if ( a == 1 )\nelse set b to 8\nendif", Tolerance::ElseJunk, "[(if (== a 1) [] else [])]"},
        {"( GetDisabled == 1 )\nEnable", Tolerance::JunkLine, "[(call Enable)]"},
        {"set x 5\nset y = 6", Tolerance::MissingTo, "[(set x 5) (set y 6)]"},
        {"Enable\nendif", Tolerance::UnmatchedTerminator, "[(call Enable)]"},
        {"if ( a == 1 )\nEnable", Tolerance::MissingEndif, "[(if (== a 1) [(call Enable)])]"},
        {"if ( a == 7 )\nset a to 8\nendif\nendif\nelseif ( a == 8 )\nset a to 9\nendif", Tolerance::ReopenedIf,
         "[(if (== a 7) [(set a 8)] (== a 8) [(set a 9)])]"},
        {"Player->AddItem key_arvs-drelen_cell 1", Tolerance::HyphenInName, "[(call Player->AddItem key_arvs-drelen_cell 1)]"},
        {"Choice \"Give' 1 \"Keep\" 2", Tolerance::UnterminatedString, "[(call Choice \"Give' 1 \" Keep \" 2\")]"},
    };
    for (const Case& c : cases) {
        ParseResult r = parseFragment(c.src);
        CHECK(r.ok);
        if (!r.ok) std::printf("      %s: %s\n", c.src, r.error.c_str());
        CHECK_STR(toSExpr(r.script.body), c.want);
        if (c.rule != Tolerance::Count && countRule(r, c.rule) == 0) {
            ++ashtest::g_failures;
            std::printf("    FAIL no %s note for: %s\n", toleranceName(c.rule), c.src);
        }
    }
}

TEST(script_tolerance_whole_script) {
    // Junk after Begin and after a declaration is ignored (SCVR of MockChangeScript lists "fir").
    ParseResult r = parseScript("Begin Museum RobeLich\nbegin\nshort fir`stdream\nshort Fir\nEnd\nEnd\n");
    CHECK(r.ok);
    CHECK_STR(r.script.name, "Museum");
    CHECK_EQ(r.script.locals.size(), size_t(2));  // a duplicate still gets a slot
    CHECK_STR(r.script.locals[0].name, "fir");
    CHECK_EQ(countRule(r, Tolerance::TrailingTokens), size_t(2));
    CHECK_EQ(countRule(r, Tolerance::DuplicateBegin), size_t(1));
    CHECK_EQ(countRule(r, Tolerance::DuplicateLocal), size_t(1));
    CHECK_EQ(countRule(r, Tolerance::TextAfterEnd), size_t(1));
    // Hard errors.
    CHECK(!parseScript("short x\nEnd").ok);           // no Begin
    CHECK(!parseScript("Begin x\nset y to 1\n").ok);  // no End
    CHECK(!parseScript("Begin x\nwhile ( a )\nEnd").ok);  // no endwhile
    CHECK(!parseFragment("set to").ok);
    ParseResult bad = parseFragment("Enable\nset x to )");
    CHECK(!bad.ok);
    CHECK_EQ(bad.errorLine, 2);
}

TEST(script_function_table) {
    std::set<std::string> names;
    for (const FunctionSig& f : functionTable()) {
        CHECK(names.insert(toLowerAscii(f.name)).second);  // no duplicates
        std::string_view a = f.args;
        size_t bar = a.find('|');
        size_t required = bar == std::string_view::npos ? a.size() : bar;
        CHECK_EQ(size_t(f.minArgs), required);
        if (a.find('*') == std::string_view::npos) CHECK_EQ(size_t(f.maxArgs), a.size() - (bar == std::string_view::npos ? 0 : 1));
        else CHECK_EQ(f.maxArgs, kVariadic);
    }
    CHECK(findFunction("getjournalindex") && findFunction("GETJOURNALINDEX")->returnsValue);
    CHECK(findFunction("AddItem") && !findFunction("additem")->returnsValue);
    CHECK(findFunction("NoSuchFunction") == nullptr);
}

// ---- Data-driven -------------------------------------------------------------------------------

namespace {

struct Corpus {
    struct Item {
        std::string file;
        std::string label;
        std::string source;
        bool fragment = false;
        ScriptRecord rec;  // scripts only
    };
    std::vector<Item> items;
    std::set<std::string> globals;
    std::unique_ptr<ash::esm::WorldDatabase> db;
};

const Corpus& corpus() {
    static Corpus c = [] {
        Corpus out;
        out.db = std::make_unique<ash::esm::WorldDatabase>();
        for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
            std::string err;
            out.db->addFile(ashtest::dataDir() + "/" + n, err);
            const EsmFile& f = *out.db->files().back();
            std::string topic;
            for (const Record& r : f.records()) {
                if (r.tag == fourcc("SCPT")) {
                    Corpus::Item it;
                    it.file = n;
                    if (decodeScript(r, it.rec)) {
                        it.label = it.rec.id;
                        it.source = it.rec.source;
                        out.items.push_back(std::move(it));
                    }
                } else if (r.tag == fourcc("DIAL")) {
                    topic = std::string(r.id());
                } else if (r.tag == fourcc("GLOB")) {
                    out.globals.insert(toLowerAscii(r.id()));
                } else if (r.tag == fourcc("INFO")) {
                    std::string inam;
                    for (const Subrecord& s : r.subrecords()) {
                        if (s.tag == fourcc("INAM")) inam = std::string(s.str());
                        if (s.tag == fourcc("BNAM")) {
                            Corpus::Item it;
                            it.file = n;
                            it.label = topic + "/" + inam;
                            it.source.assign(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                            while (!it.source.empty() && it.source.back() == '\0') it.source.pop_back();
                            it.fragment = true;
                            out.items.push_back(std::move(it));
                        }
                    }
                }
            }
        }
        return out;
    }();
    return c;
}

}  // namespace

TEST(script_data_schd_layout) {
    REQUIRE_DATA();
    std::map<std::string, size_t> perFile;
    size_t checked = 0, nameMismatch = 0;
    for (const auto& it : corpus().items) {
        if (it.fragment) continue;
        const ScriptRecord& s = it.rec;
        perFile[it.file]++;
        ++checked;
        // SCHD +44 is the SCDT size and +48 the SCVR size; the three counts add up to the SCVR names.
        CHECK_EQ(s.dataSize, s.bytecodeSize);
        size_t vt = 0;
        for (const std::string& v : s.varNames) vt += v.size() + 1;
        CHECK_EQ(size_t(s.varTableSize), vt);
        CHECK_EQ(size_t(s.numShorts + s.numLongs + s.numFloats), s.varNames.size());
        ParseResult r = parseScript(s.source);
        if (r.ok && toLowerAscii(r.script.name) != toLowerAscii(s.id)) {
            // One known case: Bloodmoon's "Begin Pub_RavenRock" followed by a bare "begin" line has SCHD name "begin".
            CHECK_STR(s.id + "/" + r.script.name, "begin/Pub_RavenRock");
            ++nameMismatch;
        }
    }
    CHECK_EQ(perFile["Morrowind.esm"], size_t(632));
    CHECK_EQ(perFile["Tribunal.esm"], size_t(263));
    CHECK_EQ(perFile["Bloodmoon.esm"], size_t(336));
    CHECK_EQ(nameMismatch, size_t(1));
    std::printf("    %zu SCPT records checked\n", checked);
}

TEST(script_data_merged_set) {
    REQUIRE_DATA();
    const auto& db = *corpus().db;
    size_t ok = 0, fromTribunal = 0, fromBloodmoon = 0;
    for (const auto& [key, s] : db.scripts()) {
        CHECK_STR(key, toLowerAscii(s.id));
        ParseResult r = parseScript(s.source);
        if (!r.ok) std::printf("    FAIL %s:%d %s\n", s.id.c_str(), r.errorLine, r.error.c_str());
        ok += r.ok;
        fromTribunal += s.sourceFile == 1;
        fromBloodmoon += s.sourceFile == 2;
    }
    CHECK_EQ(ok, db.scripts().size());
    // Later files win: lucan_ostorius is defined in Morrowind.esm and again in Tribunal.esm.
    const ScriptRecord* lucan = db.findScript("LUCAN_OSTORIUS");
    CHECK(lucan && lucan->sourceFile == 1);
    std::printf("    merged scripts %zu (Tribunal %zu, Bloodmoon %zu), parsed %zu\n", db.scripts().size(), fromTribunal,
                fromBloodmoon, ok);
}

TEST(script_data_parse_everything) {
    REQUIRE_DATA();
    size_t scripts = 0, fragments = 0, failures = 0;
    std::map<Tolerance, size_t> rules;
    std::map<std::string, size_t> unknown;
    for (const auto& it : corpus().items) {
        ParseResult r = it.fragment ? parseFragment(it.source) : parseScript(it.source);
        (it.fragment ? fragments : scripts)++;
        if (!r.ok) {
            ++failures;
            std::printf("    FAIL %s %s:%d %s\n", it.file.c_str(), it.label.c_str(), r.errorLine, r.error.c_str());
            continue;
        }
        for (const Note& n : r.notes) {
            rules[n.rule]++;
            if (n.rule == Tolerance::UnknownFunction) unknown[toLowerAscii(n.detail)]++;
        }
    }
    CHECK_EQ(scripts, size_t(1231));
    CHECK_EQ(fragments, size_t(17144));
    CHECK_EQ(failures, size_t(0));
    // The only call not in the function table is GetStat (Plague_Gedna), which the engine does not document.
    CHECK_EQ(unknown.size(), size_t(1));
    CHECK_EQ(unknown["getstat"], size_t(1));
    // Tolerance counts across all three masters (spec/scripts.md §3).
    const std::map<Tolerance, size_t> want = {
        {Tolerance::UnterminatedString, 1}, {Tolerance::BracketAsParen, 4},  {Tolerance::StrayCharacter, 1},
        {Tolerance::HyphenInName, 14},      {Tolerance::SingleEquals, 79},   {Tolerance::ExtraEquals, 1},
        {Tolerance::CommaSeparator, 2307},  {Tolerance::ColonAfterName, 162}, {Tolerance::ExtraArgument, 9},
        {Tolerance::MissingArgument, 1},    {Tolerance::UnquotedSpaces, 4},  {Tolerance::CallAsArgument, 5},
        {Tolerance::UnknownFunction, 1},    {Tolerance::ArrowAsMember, 1},   {Tolerance::ArrowParen, 33},
        {Tolerance::MissingMemberName, 1},  {Tolerance::ReopenedIf, 4},      {Tolerance::UnmatchedTerminator, 30},
        {Tolerance::ElseJunk, 8},           {Tolerance::JunkLine, 2},        {Tolerance::DuplicateBegin, 1},
        {Tolerance::DuplicateLocal, 1},     {Tolerance::TextAfterEnd, 3},    {Tolerance::TrailingTokens, 2},
    };
    for (size_t i = 0; i < size_t(Tolerance::Count); ++i) {
        Tolerance t = Tolerance(i);
        auto w = want.find(t);
        size_t expect = w == want.end() ? 0 : w->second;
        if (rules[t] != expect) {
            ++ashtest::g_failures;
            std::printf("    FAIL %s: %zu notes, spec says %zu\n", toleranceName(t), rules[t], expect);
        }
    }
    std::printf("    parsed %zu scripts and %zu result fragments, %zu failures\n", scripts, fragments, failures);
}

// SCVR lists the locals as the original compiler saw them: shorts, then longs, then floats, each in
// declaration order. The parser's declarations must reproduce it exactly.
TEST(script_data_scvr_matches_declarations) {
    REQUIRE_DATA();
    size_t checked = 0, mismatched = 0;
    for (const auto& it : corpus().items) {
        if (it.fragment) continue;
        ParseResult r = parseScript(it.source);
        if (!r.ok) continue;
        std::vector<std::string> mine;
        size_t counts[3] = {};
        for (VarType t : {VarType::Short, VarType::Long, VarType::Float})
            for (const LocalVar& v : r.script.locals)
                if (v.type == t) {
                    mine.push_back(toLowerAscii(v.name));
                    counts[size_t(t)]++;
                }
        std::vector<std::string> theirs;
        for (const std::string& v : it.rec.varNames) theirs.push_back(toLowerAscii(v));
        ++checked;
        bool same = mine == theirs && counts[0] == it.rec.numShorts && counts[1] == it.rec.numLongs &&
                    counts[2] == it.rec.numFloats;
        if (!same) {
            ++mismatched;
            std::printf("    FAIL %s %s: %zu declared vs %zu in SCVR\n", it.file.c_str(), it.label.c_str(), mine.size(), theirs.size());
        }
    }
    CHECK_EQ(mismatched, size_t(0));
    std::printf("    %zu scripts: declarations match SCVR\n", checked);
}

// Every bare name read in a script expression is a local, a global, or a function; the exceptions
// are bugs in the shipped data (spec/scripts.md §7).
TEST(script_data_names_resolve) {
    REQUIRE_DATA();
    std::set<std::string> unresolved;
    std::function<void(const Expr&, const std::set<std::string>&, const std::string&)> walkExpr =
        [&](const Expr& e, const std::set<std::string>& locals, const std::string& who) {
            if (e.kind == ExprKind::Name) {
                std::string l = toLowerAscii(e.text);
                if (!locals.count(l) && !corpus().globals.count(l) && !findFunction(l)) unresolved.insert(who + ":" + l);
            }
            if (e.kind == ExprKind::Call) return;  // arguments are IDs
            for (const Expr& c : e.children) walkExpr(c, locals, who);
        };
    std::function<void(const std::vector<Stmt>&, const std::set<std::string>&, const std::string&)> walk =
        [&](const std::vector<Stmt>& body, const std::set<std::string>& locals, const std::string& who) {
            for (const Stmt& s : body) {
                if (s.kind == StmtKind::Set) {
                    if (s.object.empty()) {
                        std::string l = toLowerAscii(s.name);
                        if (!locals.count(l) && !corpus().globals.count(l)) unresolved.insert(who + ":" + l);
                    }
                    walkExpr(s.value, locals, who);
                }
                for (const Branch& b : s.branches) {
                    if (b.hasCondition) walkExpr(b.condition, locals, who);
                    walk(b.body, locals, who);
                }
            }
        };
    for (const auto& it : corpus().items) {
        if (it.fragment) continue;  // fragments read the speaker's locals
        ParseResult r = parseScript(it.source);
        std::set<std::string> locals;
        for (const LocalVar& v : r.script.locals) locals.insert(toLowerAscii(v.name));
        walk(r.script.body, locals, toLowerAscii(it.label));
    }
    const std::set<std::string> known = {
        // Data bugs: undeclared variables or IDs used as variables.
        "werechange2script:bm_bearhunt1", "werechange2script:bm_frostgiant1", "weredreamscript2:bm_bearhunt1",
        "weredreamscript3:bm_frostgiant1", "avslavehunter:counter", "ahnianote:done", "bardoor3script:done",
        "mockchangescript:firstdream", "colonyfalco:timer",
    };
    for (const std::string& u : unresolved) {
        if (u.size() > 5 && u.substr(u.size() - 5) == ":xbox") continue;  // Xbox build flag, no GLOB on PC
        if (!known.count(u)) {
            ++ashtest::g_failures;
            std::printf("    FAIL unresolved name %s\n", u.c_str());
        }
    }
}

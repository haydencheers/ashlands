// Tests for spec/script-runtime.md: compiler, VM, format strings, FakeHost.
// Synthetic tests always run; data-driven tests compile and smoke-run every script and result fragment.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <set>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/script/Compiler.h"
#include "ash/script/FakeHost.h"
#include "ash/script/Format.h"
#include "ash/script/Functions.h"
#include "ash/script/Parser.h"
#include "ash/script/Script.h"
#include "ash/script/Vm.h"
#include "test.h"

using namespace ash::script;
using ash::esm::EsmFile;
using ash::esm::fourcc;
using ash::esm::Record;
using ash::esm::Subrecord;
using ash::esm::toLowerAscii;

namespace {

#define CHECK_STR(a, b)                                                                              \
    do {                                                                                             \
        std::string _a = (a), _b = (b);                                                              \
        if (_a != _b) {                                                                              \
            ++ashtest::g_failures;                                                                   \
            std::printf("    FAIL %s:%d:\n      got  %s\n      want %s\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); \
        }                                                                                            \
    } while (0)

#define CHECK_NEAR(a, b)                                                                             \
    do {                                                                                             \
        double _a = (a), _b = (b);                                                                   \
        if (std::fabs(_a - _b) > 1e-6) {                                                             \
            ++ashtest::g_failures;                                                                   \
            std::printf("    FAIL %s:%d: %s = %g, want %g\n", __FILE__, __LINE__, #a, _a, _b);       \
        }                                                                                            \
    } while (0)

// A small world: a library, a fake host and a VM, with helpers to run one script as an object.
struct World {
    ScriptLibrary lib;
    FakeHost host{&lib};
    Vm vm{host, lib};

    RefHandle object(const char* refId, const char* scriptId, std::string source) {
        lib.addSource(scriptId, std::move(source));
        RefHandle r = host.addRef(refId, scriptId);
        if (!lib.find(scriptId)) {
            ++ashtest::g_failures;
            std::printf("    FAIL compile %s: %s\n", scriptId, lib.errors().empty() ? "?" : lib.errors().back().c_str());
        }
        return r;
    }
    RunStatus frame(RefHandle r, float dt = 0.1f) {
        vm.beginFrame(dt);
        vm.runGlobalScripts();
        Locals* l = host.localsOf(r);
        return l ? vm.runObject(r, *l) : RunStatus::Error;
    }
    double var(const char* refId, const char* name) {
        Locals* l = host.locals(refId);
        LocalSlot s;
        if (!l || !l->find(name, s)) return -999999;
        return l->get(s);
    }
    std::vector<std::string> callTexts() const {
        std::vector<std::string> v;
        for (const auto& c : host.calls) v.push_back(c.text());
        return v;
    }
};

std::string joined(const std::vector<std::string>& v) {
    std::string s;
    for (const auto& x : v) s += (s.empty() ? "" : " | ") + x;
    return s;
}

}  // namespace

// ---- Compiler --------------------------------------------------------------------------------

TEST(script_compile_slots_and_ops) {
    CompileResult r = compileScript(
        "Begin t\nfloat f\nshort a\nlong l\nshort b\nshort a\nset b to a + 1\nset f to l * 2.5\n"
        "if ( GetItemCount \"gold_001\" > 5 )\n player->AddItem gold_001 1\nendif\nEnd\n");
    CHECK(r.ok);
    if (!r.ok) return;
    const Program& p = *r.program;
    // SCVR order: shorts (a, b, a), long l, float f.
    CHECK_EQ(p.locals.size(), size_t(5));
    CHECK_STR(p.locals[0].name + p.locals[1].name + p.locals[2].name + p.locals[3].name + p.locals[4].name, "abalf");
    CHECK_EQ(int(p.numShorts), 3);
    CHECK_EQ(int(p.numLongs), 1);
    CHECK_EQ(int(p.numFloats), 1);
    LocalSlot s;
    CHECK(p.findLocal("A", s) && s.type == VarType::Short && s.index == 0);  // first declaration wins
    CHECK(p.findLocal("f", s) && s.type == VarType::Float && s.index == 0);
    std::string d = disassemble(p);
    CHECK(d.find("Call GetItemCount argc=1") != std::string::npos);
    CHECK(d.find("CallVoid AddItem argc=2 ref=player") != std::string::npos);
    CHECK(d.find("PushStr \"gold_001\"") != std::string::npos);
    CHECK(d.find("StoreLocal short[1]") != std::string::npos);
    CHECK(d.find("StoreLocal float[0]") != std::string::npos);
    CHECK_EQ(p.code.size(), p.lines.size());
}

TEST(script_compile_name_resolution) {
    CompileOptions o;
    o.isGlobal = [](std::string_view n) { return toLowerAscii(n) == "gamehour"; };
    CompileResult r = compileScript("Begin t\nshort x\nset x to GameHour + typo\nset typo2 to 1\nGetNothing Level\nEnd\n", o);
    CHECK(r.ok);
    if (!r.ok) return;
    std::string d = disassemble(*r.program);
    CHECK(d.find("LoadGlobal GameHour") != std::string::npos);
    CHECK(d.find("LoadName typo") != std::string::npos);
    CHECK(d.find("StoreName typo2") != std::string::npos);
    CHECK(d.find("CallUnknown GetNothing") != std::string::npos);
    size_t unresolved = 0, unknownFn = 0;
    for (const CompileNote& n : r.notes) {
        unresolved += n.kind == CompileNoteKind::UnresolvedName;
        unknownFn += n.kind == CompileNoteKind::UnknownFunction;
    }
    CHECK_EQ(unresolved, size_t(2));
    CHECK_EQ(unknownFn, size_t(1));
    // A fragment compiled against an owner layout resolves the owner's locals to slots.
    CompileResult owner = compileScript("Begin npc\nshort state\nfloat timer\nEnd\n");
    CompileOptions fo;
    fo.owner = owner.program.get();
    CompileResult f = compileFragment("set state to 2\nset timer to timer + 1\nset other to 3", fo);
    CHECK(f.ok);
    if (f.ok) {
        std::string fd = disassemble(*f.program);
        CHECK(fd.find("StoreLocal short[0]") != std::string::npos);
        CHECK(fd.find("LoadLocal float[0]") != std::string::npos);
        CHECK(fd.find("StoreName other") != std::string::npos);
    }
}

// ---- Values -----------------------------------------------------------------------------------

TEST(script_vm_truncation_and_wrapping) {
    CHECK_EQ(int(toShort(3.9)), 3);
    CHECK_EQ(int(toShort(-3.9)), -3);
    CHECK_EQ(int(toShort(32767)), 32767);
    CHECK_EQ(int(toShort(32768)), -32768);
    CHECK_EQ(int(toShort(40000)), -25536);
    CHECK_EQ(int(toShort(-32769)), 32767);
    CHECK_EQ(toLong(2147483648.0), int32_t(-2147483647 - 1));
    CHECK_EQ(toLong(-2.5), int32_t(-2));
    CHECK_EQ(toLong(1e300), int32_t(0));
    CHECK_EQ(int(toShort(NAN)), 0);

    World w;
    RefHandle r = w.object("obj", "t",
                           "Begin t\nshort s\nlong l\nfloat f\nshort neg\nshort big\nfloat q\n"
                           "set s to 7 / 2\nset neg to -7 / 2\nset l to 100000 * 3\nset f to 7 / 2\n"
                           "set big to 30000 + 30000\nset q to 1 / 0\nEnd\n");
    CHECK(w.frame(r) == RunStatus::Ok);
    CHECK_NEAR(w.var("obj", "s"), 3);
    CHECK_NEAR(w.var("obj", "neg"), -3);
    CHECK_NEAR(w.var("obj", "l"), 300000);
    CHECK_NEAR(w.var("obj", "f"), 3.5);
    CHECK_NEAR(w.var("obj", "big"), 60000 - 65536);
    CHECK_NEAR(w.var("obj", "q"), 0);  // division by zero reads 0 with a warning
    CHECK_EQ(w.host.diagnostics.size(), size_t(1));
}

// ---- Control flow -----------------------------------------------------------------------------

TEST(script_vm_control_flow) {
    World w;
    RefHandle r = w.object("obj", "t",
                           "Begin t\nshort i\nshort sum\nshort branch\nshort n\nlong frames\n"
                           "set frames to frames + 1\n"
                           "set i to 0\nset sum to 0\n"
                           "while ( i < 10 )\n set i to i + 1\n if ( i == 5 )\n  set sum to sum + 100\n"
                           " elseif ( i > 7 )\n  set sum to sum + 10\n else\n  set sum to sum + 1\n endif\nendwhile\n"
                           "if ( n == 0 )\n set branch to 1\nelseif ( n == 1 )\n set branch to 2\n"
                           "elseif ( n == 2 )\n set branch to 3\nelse\n set branch to 4\nendif\n"
                           "set n to n + 1\n"
                           "if ( frames >= 3 )\n return\nendif\nset sum to sum + 1000\nEnd\n");
    // i = 1..10: 1,2,3,4,6,7 -> +1 each (6); 5 -> +100; 8,9,10 -> +10 each (30). Then +1000.
    CHECK(w.frame(r) == RunStatus::Ok);
    CHECK_NEAR(w.var("obj", "sum"), 1136);
    CHECK_NEAR(w.var("obj", "branch"), 1);
    w.frame(r);
    CHECK_NEAR(w.var("obj", "branch"), 2);
    w.frame(r);  // frames == 3: returns before the +1000
    CHECK_NEAR(w.var("obj", "branch"), 3);
    CHECK_NEAR(w.var("obj", "sum"), 136);
    w.frame(r);
    CHECK_NEAR(w.var("obj", "branch"), 4);
    w.frame(r);
    CHECK_NEAR(w.var("obj", "branch"), 4);
}

TEST(script_vm_while_cap) {
    World w;
    RefHandle r = w.object("obj", "loopy",
                           "Begin loopy\nshort i\nshort after\nwhile ( 1 )\n set i to i + 1\nendwhile\nset after to 1\nEnd\n");
    w.vm.setWhileCap(500);
    CHECK(w.frame(r) == RunStatus::CapHit);
    CHECK_EQ(w.vm.capHits(), uint64_t(1));
    CHECK_NEAR(w.var("obj", "i"), 501);    // the body ran cap+1 times before the cap stopped it
    CHECK_NEAR(w.var("obj", "after"), 0);  // the rest of the run was abandoned
    CHECK(!w.host.diagnostics.empty() && w.host.diagnostics.back().severity == Severity::Error);
    // A nested pair of bounded loops under the cap is fine.
    RefHandle r2 = w.object("obj2", "nested",
                            "Begin nested\nshort i\nshort j\nlong n\nwhile ( i < 20 )\n set i to i + 1\n set j to 0\n"
                            " while ( j < 20 )\n  set j to j + 1\n  set n to n + 1\n endwhile\nendwhile\nEnd\n");
    CHECK(w.frame(r2) == RunStatus::Ok);
    CHECK_NEAR(w.var("obj2", "n"), 400);
}

// ---- Variables of other objects and globals ----------------------------------------------------

TEST(script_vm_ref_var_and_globals) {
    World w;
    w.host.defineGlobal("GameHour", 13.5);
    w.host.defineGlobal("MyFlag", 0);
    w.lib.addGlobalName("GameHour");
    w.lib.addGlobalName("MyFlag");
    w.object("other_npc", "npcScript", "Begin npcScript\nshort state\nfloat f\nEnd\n");
    RefHandle r = w.object("obj", "t",
                           "Begin t\nshort seen\nfloat h\n"
                           "set \"other_npc\".state to 7\nset seen to other_npc.state + 1\n"
                           "set other_npc.f to 2.5\nset h to GameHour\nset MyFlag to 3.9\n"
                           "set seen to seen + nobody.state + typo + typo\nset typo to 5\nEnd\n");
    CHECK(w.frame(r) == RunStatus::Ok);
    CHECK_NEAR(w.var("other_npc", "state"), 7);
    CHECK_NEAR(w.var("other_npc", "f"), 2.5);
    CHECK_NEAR(w.var("obj", "seen"), 8);
    CHECK_NEAR(w.var("obj", "h"), 13.5);
    CHECK_NEAR(w.host.global("MyFlag"), 3.9);  // the host applies the global's type
    // Warnings: nobody.state (no such script variable), typo read (once), typo write.
    std::vector<std::string> msgs;
    for (const auto& d : w.host.diagnostics) msgs.push_back(d.message);
    CHECK_EQ(msgs.size(), size_t(3));
    w.frame(r);  // once per script: no new warnings
    CHECK_EQ(w.host.diagnostics.size(), size_t(3));
}

// ---- Calls ------------------------------------------------------------------------------------

TEST(script_vm_calls_and_references) {
    World w;
    RefHandle r = w.object("obj", "t",
                           "Begin t\nshort c\nset c to ( player->GetItemCount, \"Gold_001\" ) + GetHealth\n"
                           "player->AddItem gold_001 c\nDisable\n\"j'dato\"->StartCombat player\n"
                           "PositionCell 10 20 30 0 \"Seyda Neen\"\nEnd\n");
    w.host.handler = [](const CallInfo& c, std::span<const Value> args, double& out) {
        if (c.fn == functionId("GetItemCount")) {
            out = args.size() == 1 && args[0].isString && args[0].text == "Gold_001" && c.explicitRef ? 40 : -1;
            return true;
        }
        if (c.fn == functionId("GetHealth")) {
            out = 2;
            return true;
        }
        return false;
    };
    CHECK(w.frame(r) == RunStatus::Ok);
    CHECK_NEAR(w.var("obj", "c"), 42);
    CHECK_STR(joined(w.callTexts()),
              "player->GetItemCount Gold_001 | GetHealth | player->AddItem gold_001 42 | Disable | "
              "j'dato->StartCombat player | PositionCell 10 20 30 0 Seyda Neen");
    // Implicit reference: the running object; explicit: the named one.
    CHECK_EQ(w.host.calls[1].self, r.id);
    CHECK_EQ(w.host.calls[3].self, r.id);
    CHECK(w.host.calls[2].self != r.id && w.host.refId(RefHandle{w.host.calls[2].self}) == "player");
}

TEST(script_vm_core_functions) {
    World w;
    RefHandle r = w.object("obj", "t",
                           "Begin t\nfloat t\nfloat root\nshort rmin\nshort rmax\nshort i\nshort v\n"
                           "set t to t + GetSecondsPassed\nset root to GetSquareRoot 16\n"
                           "set rmin to 100\nset rmax to -1\nset i to 0\n"
                           "while ( i < 1000 )\n set v to Random 10\n if ( v < rmin )\n  set rmin to v\n endif\n"
                           " if ( v > rmax )\n  set rmax to v\n endif\n set i to i + 1\nendwhile\nEnd\n");
    w.frame(r, 0.25f);
    w.frame(r, 0.5f);
    CHECK_NEAR(w.var("obj", "t"), 0.75);
    CHECK_NEAR(w.var("obj", "root"), 4);
    CHECK_NEAR(w.var("obj", "rmin"), 0);
    CHECK_NEAR(w.var("obj", "rmax"), 9);
    CHECK(w.host.calls.empty());  // none of these reach the host
}

TEST(script_vm_start_stop_script) {
    World w;
    w.lib.addSource("counterScript", "Begin counterScript\nshort n\nset n to n + 1\nif ( n >= 3 )\n StopScript counterScript\nendif\nEnd\n");
    w.lib.addSource("targeted", "Begin targeted\nDisable\nStopScript targeted\nEnd\n");
    RefHandle r = w.object("obj", "starter",
                           "Begin starter\nshort done\nshort running\nif ( done == 0 )\n StartScript counterScript\n"
                           " \"guard\"->StartScript targeted\n set done to 1\nendif\nset running to ScriptRunning counterScript\nEnd\n");
    // Frame 1: globals run first (none yet), then the object starts both.
    w.frame(r);
    CHECK(w.vm.scriptRunning("COUNTERSCRIPT"));
    CHECK_NEAR(w.var("obj", "running"), 1);
    CHECK(w.host.calls.empty());
    // Frame 2: counter n=1; targeted disables the guard (implicit ref = target) and stops itself.
    w.frame(r);
    CHECK_EQ(w.host.calls.size(), size_t(1));
    if (!w.host.calls.empty()) CHECK_STR(w.host.refId(RefHandle{w.host.calls[0].self}), "guard");
    CHECK(!w.vm.scriptRunning("targeted"));
    w.frame(r);  // n=2
    w.frame(r);  // n=3: stops itself
    CHECK(!w.vm.scriptRunning("counterScript"));
    CHECK_NEAR(w.var("obj", "running"), 0);
    const GlobalInstance* g = w.vm.globalScript("counterscript");
    CHECK(g && g->locals.shorts.size() == 1 && g->locals.shorts[0] == 3);
    // A global script's variables are reachable by script name.
    RefHandle r2 = w.object("obj2", "peek", "Begin peek\nshort seen\nset seen to counterScript.n\nEnd\n");
    w.frame(r2);
    CHECK_NEAR(w.var("obj2", "seen"), 3);
    CHECK(!w.vm.startScript("no_such_script"));
}

// Nobody named: the started script is about whoever's script (or talk) starts it.
TEST(script_vm_started_script_is_about_its_starter) {
    World w;
    w.lib.addSource("goesAway", "Begin goesAway\nDisable\nStopScript goesAway\nEnd\n");
    RefHandle r = w.object("pilgrim", "leaves", "Begin leaves\nshort done\nif ( done == 0 )\n StartScript goesAway\n set done to 1\nendif\nEnd\n");
    w.frame(r);
    w.frame(r);
    CHECK_EQ(w.host.calls.size(), size_t(1));
    if (!w.host.calls.empty()) CHECK_STR(w.host.refId(RefHandle{w.host.calls[0].self}), "pilgrim");
}

// ---- Format strings ---------------------------------------------------------------------------

TEST(script_format_strings) {
    Value v[] = {Value::num(3.14159), Value::num(42), Value::num(-2.5), Value::str("abc")};
    CHECK_STR(formatText("pi %.2f", v), "pi 3.14");
    CHECK_STR(formatText("%.0f gold", std::span<const Value>(v + 1, 1)), "42 gold");
    CHECK_STR(formatText("%g and %G", std::span<const Value>(v + 1, 2)), "42 and -2.5");
    CHECK_STR(formatText("%f", v), "3.141590");
    CHECK_STR(formatText("%d/%i", std::span<const Value>(v + 1, 2)), "42/-2");
    CHECK_STR(formatText("[%5.1f]", v), "[  3.1]");
    CHECK_STR(formatText("%s!", std::span<const Value>(v + 3, 1)), "abc!");
    CHECK_STR(formatText("%S", std::span<const Value>(v + 1, 1)), "42");
    CHECK_STR(formatText("100%% sure, %g", std::span<const Value>(v + 1, 1)), "100% sure, 42");
    CHECK_STR(formatText("missing %g %g", std::span<const Value>(v + 1, 1)), "missing 42 0");
    // Not conversions: dialogue variables and a lone percent.
    CHECK_STR(formatText("Hello %PCName, 50% off", {}), "Hello %PCName, 50% off");
    CHECK_STR(formatText("%Name the %Class", {}), "%Name the %Class");
    CHECK_EQ(formatArgCount("%.0f of %g, %% %PCName %s"), size_t(3));
    CHECK_EQ(formatArgCount("%PCRank %Gold %Faction %faction %class %name %rank"), size_t(0));
    CHECK_STR(formatText("%.0fgold", std::span<const Value>(v + 1, 1)), "42gold");
}

// ---- Behaviour of typical scripts with a scripted fake host -------------------------------------

TEST(script_vm_doonce_pattern) {
    World w;
    RefHandle r = w.object("obj", "doOnceScript",
                           "Begin doOnceScript\nshort doOnce\nif ( doOnce == 0 )\n"
                           " MessageBox \"You feel a chill. (%g)\" doOnce\n Player->AddItem \"gold_001\" 10\n"
                           " set doOnce to 1\nendif\nEnd\n");
    for (int i = 0; i < 4; ++i) w.frame(r);
    CHECK_STR(joined(w.callTexts()), "MessageBox You feel a chill. (0) | Player->AddItem gold_001 10");
}

TEST(script_vm_onactivate_door) {
    // The pattern of the locked-door scripts: OnActivate consumes the activation; the script decides.
    World w;
    w.host.defineGlobal("DoorUnlocked", 0);
    w.lib.addGlobalName("DoorUnlocked");
    RefHandle door = w.object("ex_door", "doorScript",
                              "Begin doorScript\nif ( OnActivate == 1 )\n if ( DoorUnlocked == 1 )\n  Activate\n"
                              " else\n  MessageBox \"The door is barred from the other side.\"\n endif\nendif\nEnd\n");
    CHECK(w.lib.find("doorScript")->usesOnActivate);
    bool activated = false;
    w.host.handler = [&](const CallInfo& c, std::span<const Value>, double& out) {
        if (c.fn == functionId("OnActivate")) {
            out = activated ? 1 : 0;
            return true;
        }
        return false;
    };
    w.frame(door);
    activated = true;
    w.frame(door);
    activated = false;
    w.frame(door);
    w.host.defineGlobal("DoorUnlocked", 1);
    activated = true;
    w.frame(door);
    std::vector<std::string> cmds;
    for (const auto& c : w.host.calls)
        if (c.function != "OnActivate") cmds.push_back(c.text());
    CHECK_STR(joined(cmds), "MessageBox The door is barred from the other side. | Activate");
}

TEST(script_vm_messagebox_menu_loop) {
    // A MessageBox with buttons, polled with GetButtonPressed over several frames (not a coroutine).
    World w;
    RefHandle r = w.object("obj", "menuScript",
                           "Begin menuScript\nshort state\nshort button\nlong price\n"
                           "if ( state == 0 )\n set price to 250\n"
                           " MessageBox \"Buy the boat for %.0f gold?\" price \"Yes\" \"No\"\n set state to 1\n"
                           "elseif ( state == 1 )\n set button to GetButtonPressed\n"
                           " if ( button == -1 )\n  return\n elseif ( button == 0 )\n"
                           "  Player->RemoveItem gold_001 price\n  set state to 2\n else\n  set state to 3\n endif\nendif\nEnd\n");
    int frame = 0;
    w.host.handler = [&](const CallInfo& c, std::span<const Value>, double& out) {
        if (c.fn == functionId("GetButtonPressed")) {
            out = frame < 3 ? -1 : 0;  // the player clicks "Yes" on the third frame
            return true;
        }
        return false;
    };
    for (frame = 0; frame < 6; ++frame) w.frame(r);
    std::vector<std::string> cmds;
    size_t polls = 0;
    for (const auto& c : w.host.calls) {
        if (c.function == "GetButtonPressed") ++polls;
        else cmds.push_back(c.text());
    }
    CHECK_STR(joined(cmds), "MessageBox Buy the boat for 250 gold? Yes No | Player->RemoveItem gold_001 250");
    CHECK_EQ(polls, size_t(3));  // frames 1, 2 (still -1) and 3 (Yes)
    CHECK_NEAR(w.var("obj", "state"), 2);
}

TEST(script_vm_result_fragments) {
    World w;
    w.host.defineGlobal("Rumour", 0);
    w.lib.addGlobalName("Rumour");
    RefHandle npc = w.object("fargoth", "fargothScript", "Begin fargothScript\nshort state\nfloat timer\nEnd\n");
    // Against the speaker's script layout: slots.
    CHECK(w.vm.runFragment("set state to 2\nset Rumour to 1\nJournal \"MS_Lookout\" 10\nGoodbye", npc) == RunStatus::Ok);
    CHECK_NEAR(w.var("fargoth", "state"), 2);
    CHECK_NEAR(w.host.global("Rumour"), 1);
    CHECK_STR(joined(w.callTexts()), "Journal MS_Lookout 10 | Goodbye");
    // A speaker without a script: names that are not globals warn (once for the read, once for the write).
    RefHandle plain = w.host.addRef("plain_npc");
    CHECK(w.vm.runFragment("set state to state + 1\nModDisposition 5", plain) == RunStatus::Ok);
    CHECK_EQ(w.host.diagnostics.size(), size_t(2));
}

// ---- Data -------------------------------------------------------------------------------------

namespace {

struct VmCorpus {
    std::unique_ptr<ash::esm::WorldDatabase> db;
    std::vector<std::pair<std::string, std::string>> scripts;   // every SCPT record (id, source), all files
    std::vector<std::pair<std::string, std::string>> fragments; // (label, BNAM)
    std::vector<std::string> fragmentActors;                    // ONAM of each fragment's INFO ("" = any)
    std::vector<std::string> texts;                             // INFO NAME (response / journal text)
};

const VmCorpus& vmCorpus() {
    static VmCorpus c = [] {
        VmCorpus out;
        out.db = std::make_unique<ash::esm::WorldDatabase>();
        for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
            std::string err;
            out.db->addFile(ashtest::dataDir() + "/" + n, err);
            const EsmFile& f = *out.db->files().back();
            std::string topic;
            for (const Record& r : f.records()) {
                if (r.tag == fourcc("SCPT")) {
                    ScriptRecord rec;
                    if (decodeScript(r, rec)) out.scripts.push_back({rec.id, rec.source});
                } else if (r.tag == fourcc("DIAL")) {
                    topic = std::string(r.id());
                } else if (r.tag == fourcc("INFO")) {
                    std::string actor;
                    for (const Subrecord& s : r.subrecords()) {
                        if (s.tag == fourcc("ONAM")) actor = std::string(s.str());
                        if (s.tag == fourcc("NAME")) {
                            std::string t(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                            while (!t.empty() && t.back() == '\0') t.pop_back();
                            if (t.find('%') != std::string::npos) out.texts.push_back(std::move(t));
                        }
                        if (s.tag != fourcc("BNAM")) continue;
                        std::string src(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                        while (!src.empty() && src.back() == '\0') src.pop_back();
                        out.fragments.push_back({topic, src});
                        out.fragmentActors.push_back(actor);
                    }
                }
            }
        }
        return out;
    }();
    return c;
}

}  // namespace

TEST(script_vm_data_compile_everything) {
    REQUIRE_DATA();
    const VmCorpus& c = vmCorpus();
    ScriptLibrary lib;
    lib.addDatabase(*c.db);
    CompileOptions o;
    o.isGlobal = [&](std::string_view n) { return lib.isGlobal(n); };
    size_t scripts = 0, failed = 0, instrs = 0;
    std::map<std::string, size_t> unresolved;
    for (const auto& [id, src] : c.scripts) {
        CompileResult r = compileScript(src, o);
        ++scripts;
        if (!r.ok) {
            ++failed;
            std::printf("    FAIL %s: %s\n", id.c_str(), r.error.c_str());
            continue;
        }
        instrs += r.program->code.size();
        for (const CompileNote& n : r.notes)
            if (n.kind == CompileNoteKind::UnresolvedName) unresolved[toLowerAscii(n.detail)]++;
    }
    CHECK_EQ(scripts, size_t(1231));
    CHECK_EQ(failed, size_t(0));
    // The unresolved names are exactly the data bugs of spec/scripts.md §7.
    std::string names;
    for (const auto& [n, k] : unresolved) names += n + " ";
    CHECK_STR(names, "bm_bearhunt1 bm_frostgiant1 counter done firstdream timer xbox ");
    size_t frags = 0, fragFailed = 0, fragInstrs = 0;
    for (const auto& [label, src] : c.fragments) {
        CompileResult r = compileFragment(src, o);
        ++frags;
        if (!r.ok) {
            ++fragFailed;
            std::printf("    FAIL fragment %s: %s\n", label.c_str(), r.error.c_str());
            continue;
        }
        fragInstrs += r.program->code.size();
    }
    CHECK_EQ(frags, size_t(17144));
    CHECK_EQ(fragFailed, size_t(0));
    std::printf("    compiled %zu scripts (%zu instructions) and %zu fragments (%zu instructions)\n", scripts, instrs,
                frags, fragInstrs);
}

// MessageBox: the values after the format string are exactly as many as its conversions; the rest
// are button labels (strings).
TEST(script_vm_data_messagebox_formats) {
    REQUIRE_DATA();
    const VmCorpus& c = vmCorpus();
    std::map<std::string, size_t> specs;
    size_t boxes = 0, mismatched = 0;
    auto scan = [&](const ScriptAst& ast, const std::string& who) {
        forEachCall(ast.body, [&](const Expr& e, bool) {
            if (toLowerAscii(e.text) != "messagebox" && toLowerAscii(e.text) != "say") return;
            size_t fi = toLowerAscii(e.text) == "say" ? 1 : 0;
            if (e.children.size() <= fi || e.children[fi].kind != ExprKind::String) return;
            const std::string& fmt = e.children[fi].text;
            for (size_t i = 0; i + 1 < fmt.size(); ++i) {
                if (fmt[i] != '%') continue;
                size_t j = i + 1;
                while (j < fmt.size() && (std::isdigit((unsigned char)fmt[j]) || fmt[j] == '.' || fmt[j] == '-')) ++j;
                if (j < fmt.size()) specs[fmt.substr(i, j - i + 1)]++;
            }
            if (fi != 0) return;
            ++boxes;
            size_t values = 0;
            for (size_t i = 1; i < e.children.size() && e.children[i].kind != ExprKind::String; ++i) ++values;
            if (values != formatArgCount(fmt)) {
                ++mismatched;
                std::printf("    MessageBox %s: %zu values for \"%s\"\n", who.c_str(), values, fmt.c_str());
            }
        });
    };
    for (const auto& [id, src] : c.scripts) {
        ParseResult r = parseScript(src);
        if (r.ok) scan(r.script, id);
    }
    for (const auto& [label, src] : c.fragments) {
        ParseResult r = parseFragment(src);
        if (r.ok) scan(r.script, label);
    }
    std::string list;
    for (const auto& [s, n] : specs) list += s + "x" + std::to_string(n) + " ";
    std::printf("    %zu MessageBoxes, %% sequences: %s\n", boxes, list.c_str());
    CHECK_EQ(mismatched, size_t(0));
    // Dialogue and journal text: its %words are dialogue variables for the host, never conversions.
    std::map<std::string, size_t> vars;
    size_t conversions = 0;
    for (const std::string& t : c.texts) {
        for (size_t i = 0; i < t.size(); ++i) {
            if (t[i] != '%') continue;
            size_t j = i + 1;
            while (j < t.size() && std::isalnum((unsigned char)t[j])) ++j;
            vars[t.substr(i, j - i)]++;
        }
        if (formatArgCount(t)) {
            ++conversions;
            if (conversions <= 5) std::printf("    conversion in text: %s\n", t.c_str());
        }
    }
    std::string vlist;
    for (const auto& [s, n] : vars) vlist += s + "x" + std::to_string(n) + " ";
    std::printf("    %zu texts with %%: %s\n", c.texts.size(), vlist.c_str());
    CHECK_EQ(conversions, size_t(0));
}

// Every merged script runs 3 frames as an object script against a host that answers 0, then every
// fragment runs once: no crash, no cap hit, no VM error.
TEST(script_vm_data_smoke_run) {
    REQUIRE_DATA();
    const VmCorpus& c = vmCorpus();
    ScriptLibrary lib;
    lib.addDatabase(*c.db);
    FakeHost host(&lib);
    host.recordCalls = false;
    for (const auto& [name, value] : c.db->globals()) host.defineGlobal(name, value);
    host.scriptForId = [&](std::string_view id) {
        const ash::esm::BaseObject* b = c.db->findBase(id);
        return b ? b->script : std::string();
    };
    for (const auto& [key, rec] : c.db->scripts()) (void)key, host.addRef(std::string("ref_") + rec.id, rec.id);
    Vm vm(host, lib);
    vm.setRandomSeed(1);
    size_t runs = 0, errors = 0;
    std::vector<std::string> capped;
    for (const auto& [key, rec] : c.db->scripts()) {
        RefHandle r = host.findRef(std::string("ref_") + rec.id);
        Locals* l = host.localsOf(r);
        if (!l) {
            ++errors;
            std::printf("    FAIL no program for %s\n", rec.id.c_str());
            continue;
        }
        for (int f = 0; f < 3; ++f) {
            vm.beginFrame(1.0f / 30);
            vm.runGlobalScripts();
            RunStatus s = vm.runObject(r, *l);
            ++runs;
            if (s == RunStatus::CapHit) capped.push_back(rec.id);
            if (s == RunStatus::Error) ++errors;
        }
    }
    size_t frags = 0;
    // Each fragment runs for its INFO's speaker (ONAM, with the base record's script) if it names
    // one, else for a script-less stand-in.
    RefHandle anyone = host.addRef("speaker");
    size_t withLayout = 0;
    for (size_t i = 0; i < c.fragments.size(); ++i) {
        const auto& [label, src] = c.fragments[i];
        RefHandle speaker = c.fragmentActors[i].empty() ? anyone : host.findRef(c.fragmentActors[i]);
        withLayout += host.localsOf(speaker) != nullptr;
        RunStatus s = vm.runFragment(src, speaker);
        ++frags;
        if (s == RunStatus::CapHit) capped.push_back("fragment " + label);
        if (s == RunStatus::Error) ++errors;
    }
    CHECK_EQ(errors, size_t(0));
    CHECK(lib.errors().empty());
    std::string cappedList;
    for (const auto& s : capped) cappedList += s + " ";
    std::printf("    %zu object runs, %zu fragment runs (%zu with a speaker script), %zu global scripts started, %llu host calls\n", runs, frags, withLayout,
                vm.globalScripts().size(), (unsigned long long)vm.hostCalls());
    std::printf("    cap hits: %zu %s\n", capped.size(), cappedList.c_str());
    std::vector<std::pair<size_t, std::string>> top;
    for (const auto& [n, k] : host.callCounts) top.push_back({k, n});
    std::sort(top.rbegin(), top.rend());
    std::string tops;
    for (size_t i = 0; i < top.size() && i < 25; ++i) tops += top[i].second + "=" + std::to_string(top[i].first) + " ";
    std::printf("    %zu distinct host functions called; top: %s\n", top.size(), tops.c_str());
    std::map<Severity, size_t> sev;
    for (const auto& d : host.diagnostics) sev[d.severity]++;
    std::printf("    diagnostics: %zu warnings, %zu errors\n", sev[Severity::Warning], sev[Severity::Error]);
    // Warnings by kind (the text before the first quote) and the script-side ones in full.
    std::map<std::string, size_t> kinds;
    for (const auto& d : host.diagnostics) {
        kinds[d.message.substr(0, d.message.find('\''))]++;
        std::printf("      %s:%d %s\n", d.script.c_str(), d.line, d.message.c_str());
    }
    for (const auto& [k, n] : kinds) std::printf("    %5zu x %s\n", n, k.c_str());
    CHECK_EQ(sev[Severity::Error], size_t(0));
    CHECK(capped.empty());
}

// The end of the main quest hangs on this one (DagothDoorDetector): a comma after the function's name, and a script without
// variables of its own.
TEST(script_vm_comma_and_no_locals) {
    World w;
    w.lib.addSource("ending", "Begin ending\nJournal Q 20\nStopScript ending\nEnd\n");
    w.host.defineGlobal("Done", 1);
    w.host.defineGlobal("Blight", 0);
    RefHandle r = w.object("bucket", "detector",
                           "begin detector\nif ( Done == 1 )\n\tif ( GetDistance, Player < 1200 )\n\t\tif ( Blight == 0 )\n\t\t\tStartScript ending\n\t\tendif\n\tendif\nendif\nEnd\n");
    w.host.handler = [](const CallInfo& c, std::span<const Value>, double& out) {
        if (c.fn != functionId("GetDistance")) return false;
        out = 243;
        return true;
    };
    w.frame(r);
    w.frame(r);
    CHECK(w.vm.scriptRunning("ending") || joined(w.callTexts()).find("Journal") != std::string::npos);
}

// The same with the real scripts and the real counters, which must be whole numbers for it (D106).
TEST(script_vm_the_ending_starts) {
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* f : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"})
        if (!db.addFile(ashtest::dataDir() + "/" + f, err)) return;
    for (const auto& [name, v] : db.globals())
        if (db.wholeGlobal(name)) CHECK(v == std::trunc(v) && std::fabs(v) < 1e9);
    World w;
    for (const auto& [name, v] : db.globals()) w.host.defineGlobal(name, v);
    w.lib.addSource("EndGame", db.findScript("EndGame")->source);
    w.host.defineGlobal("HeartDestroyed", 1);
    w.host.handler = [](const CallInfo& c, std::span<const Value>, double& out) {
        if (c.fn != functionId("GetDistance")) return false;
        out = 243;
        return true;
    };
    w.frame(w.object("bucket", "DagothDoorDetector", db.findScript("DagothDoorDetector")->source));
    CHECK(w.vm.scriptRunning("EndGame"));
}

// Ways of writing met in Tamriel Rebuilt, Project Cyrodiil and Stormrider Expanded.
TEST(script_writing_of_plugins) {
    World w;
    const RefHandle r = w.object("thing", "s", R"(begin s
short "State"
short a
short b
float turn
float root
float more
set "State" to 3
set a to ( "State" + 1 )
set turn to 5
if ( a == 9 )
    set b to 1
else
    set b to 2
elseif ( a == 4 )
    set b to 3
endif
set root to ( 6 / GetSquareRoot ( ( a * 2 ) + 1 ) )
set more to ( GetAngle z + a )
SetDisposition a * 2
Rotate, z, -turn
end s
)");
    CHECK(w.frame(r) == RunStatus::Ok);
    CHECK_NEAR(w.var("thing", "State"), 3);
    CHECK_NEAR(w.var("thing", "a"), 4);
    CHECK_NEAR(w.var("thing", "b"), 2);  // the else was taken; what comes after it is never reached
    bool disposed = false, rotated = false, asked = false;
    for (const std::string& c : w.callTexts()) {
        disposed |= c.find("SetDisposition") != std::string::npos && c.find("8") != std::string::npos;
        asked |= c.find("GetAngle") != std::string::npos && c.find('4') == std::string::npos;  // the axis alone, not "z + a"
        rotated |= c.find("otate") != std::string::npos && c.find("-5") != std::string::npos;
    }
    CHECK(disposed && rotated && asked);
}

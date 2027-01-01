// The layer for mods made for OpenMW (docs/lua.md), against a false game. The scripts here are ours, written from the public documentation.
#include "ash/lua/OpenMw.h"
#include "test.h"

#include <map>

using namespace ash::lua;

namespace {
struct Game {
    State state;
    std::map<std::string, std::string> files;
    std::map<std::string, std::string> kept;
    std::map<std::string, double> numbers{{"player magicka", 10}, {"rat health", 5}};
    std::string log, off, did;
    double time = 1000;
    bool opened = false;

    explicit Game(std::map<std::string, std::string> f, double seconds = 0.25) : state(Limits{seconds}), files(std::move(f)) {
        state.onAsk = [this](std::string_view w, const Values& in, Values& out) { answer(std::string(w), in, out); };
        std::vector<std::string> notes;
        const Result r = openOpenMw(state, parseOmwScripts(files["mod.omwscripts"], notes));
        opened = r.ok;
        if (!r.ok) log += "NOT OPENED: " + r.error;
    }
    void answer(const std::string& w, const Values& in, Values& out) {
        const auto t = [&](size_t i) { return i < in.size() ? in[i].text : std::string(); };
        if (w == "read") { if (const auto f = files.find(t(0)); f != files.end()) out.push_back(f->second); }
        else if (w == "log") log += t(1) + "\n";
        else if (w == "off") off += t(0) + ": " + t(1) + "\n";
        else if (w == "kept") out.push_back(kept[t(0)]);
        else if (w == "keep") kept[t(0)] = t(1);
        else if (w == "gametime") out.push_back(time);
        else if (w == "stat") { out.push_back(100.0); out.push_back(numbers[t(0) + " " + t(1)]); }
        else if (w == "setstat") numbers[t(0) + " " + t(1)] = in[3].number;
        else if (w == "bag") out.push_back("torch_01\nshield#3\nshield");
        else if (w == "count") out.push_back(t(1) == "torch_01" ? 2 : t(1).rfind("shield", 0) == 0 ? 1 : 0);
        else if (w == "kind") out.push_back(t(0) == "torch_01" ? "Light" : "Armor");
        else if (w == "kindof") out.push_back(t(0) == "player" ? "Player" : t(0) == "rat" ? "Creature" : "Door");
        else if (w == "record") out.push_back(t(0));
        else if (w == "worn") { if (in[1].number == 17) out.push_back("shield#3"); }
        else if (w == "fields") { if (t(1) == "torch_01") for (const Value& v : Values{"name", "Torch", "isCarriable", true, "duration", 60, "colorR", 1, "colorG", 0.5, "colorB", 0}) out.push_back(v); }
        else if (w == "position") { out.push_back(1); out.push_back(2); out.push_back(3); }
        else if (w == "valid") out.push_back(true);
        else if (w == "message") log += "says " + t(0) + "\n";
        else if (w == "do") { for (const Value& v : in) did += (v.isText() ? v.text : v.isNumber() ? std::to_string(int(v.number)) : v.yes ? "yes" : "no") + " "; did += "\n"; }
    }
    Values call(const std::string& name, const Values& in = {}) {
        Values out;
        const Result r = callOpenMw(state, name, in, &out);
        if (!r.ok) log += "WENT WRONG in " + name + ": " + r.error + "\n";
        return out;
    }
    void begin(const std::string& saved = "", bool isNew = true) { call("begin", {saved, isNew}); }
    void frames(int n, double dt = 0.1, bool paused = false) { for (int i = 0; i < n; ++i) call("frame", {dt, dt, paused}); }
    bool says(const std::string& s) { const bool r = log.find(s) != std::string::npos; if (!r) std::printf("      log: %s\n      off: %s\n", log.c_str(), off.c_str()); return r; }
};
#define NEEDS_LUA if (!available()) { ashtest::g_skipped = true; return; }
}  // namespace

TEST(omw_scripts_are_listed) {
    std::vector<std::string> notes;
    const auto l = parseOmwScripts("\xEF\xBB\xBF# a remark\nGLOBAL: scripts/a/g.lua\r\nPLAYER, npc : scripts\\a\\p.lua # more\nNONSENSE: x.lua\nPLAYER: ../evil.lua\nno colon\n\n", notes);
    CHECK_EQ(l.size(), size_t(2));
    CHECK(l[0].flags[0] == "GLOBAL" && l[0].path == "scripts/a/g.lua");
    CHECK(l[1].flags.size() == 2 && l[1].flags[1] == "NPC" && l[1].path == "scripts/a/p.lua");
    CHECK_EQ(notes.size(), size_t(3));
}

TEST(omw_numbers_and_vectors) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "GLOBAL: m.lua"}, {"m.lua", R"(
        local util = require('openmw.util')
        local v = util.vector3(1, 2, 3)
        print('sum', v + util.vector3(1, 1, 1), v * 2, v * v, (v ^ util.vector3(0, 0, 1)))
        print('parts', v.xy, v:length2(), v == util.vector3(1, 2, 3))
        local t = util.transform.move(10, 0, 0) * util.transform.rotateZ(math.pi / 2)
        local p = t * util.vector3(0, 1, 0)
        print(('east %.2f %.2f'):format(p.x, p.y))
        local r = t:inverse() * p
        print(('back %.2f %.2f'):format(r.x, r.y))
        local a = util.transform.rotateZ(0.5) * util.transform.rotateX(0.2)
        local pitch, yaw = a:getAnglesXZ()
        print(('angles %.2f %.2f'):format(pitch, yaw))
        local z, y, x = (util.transform.rotateZ(0.3) * util.transform.rotateY(0.2) * util.transform.rotateX(0.1)):getAnglesZYX()
        print(('zyx %.2f %.2f %.2f'):format(z, y, x))
        print('other', util.round(2.5), util.clamp(9, 0, 5), util.remap(3, 0, 10, 0, 100), util.bitOr(1, 2, 8), util.color.hex('ff8000'):asHex())
        print('fixed', pcall(function() v.x = 1 end))
        print(pcall(function() util.makeReadOnly({}).a = 1 end))
    )"}});
    CHECK(g.opened);
    g.begin();
    CHECK(g.says("sum\t(2, 3, 4)\t(2, 4, 6)\t14\t(2, -1, 0)"));
    CHECK(g.says("parts\t(1, 2)\t14\ttrue"));
    CHECK(g.says("east 11.00 0.00") || g.says("east 11.00 -0.00"));
    CHECK(g.says("back 0.00 1.00") || g.says("back -0.00 1.00"));
    CHECK(g.says("angles 0.20 0.50"));
    CHECK(g.says("zyx 0.30 0.20 0.10"));
    CHECK(g.says("other\t3\t5\t30\t11\tff8000"));
    CHECK(g.says("fixed\tfalse"));
}

TEST(omw_scripts_speak_by_events) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "GLOBAL: g.lua\nPLAYER: p.lua\nPLAYER: q.lua\nCREATURE: c.lua"},
        {"g.lua", R"(return {eventHandlers = {Hello = function(d) print('global heard', d.from.recordId, d.n[2], d.at) d.from:sendEvent('Back', {n = 1}) end},
            engineHandlers = {onNewGame = function() print('new game') end, onActorActive = function(a) print('here', a.recordId, a.type == require('openmw.types').Creature) end}})"},
        {"p.lua", R"(local core, self, util = require('openmw.core'), require('openmw.self'), require('openmw.util')
            return {engineHandlers = {onInit = function() core.sendGlobalEvent('Hello', {from = self.object, n = {1, 7}, at = util.vector2(1, 2)}) end},
                eventHandlers = {Back = function(d) print('first', d.n) end}, interfaceName = 'Mine', interface = {version = 3}})"},
        {"q.lua", R"(local I = require('openmw.interfaces') print('face', I.Mine.version, I.Nobody)
            return {eventHandlers = {Back = function(d) print('second', d.n) return false end}})"},
        {"c.lua", R"(local types, self = require('openmw.types'), require('openmw.self')
            return {engineHandlers = {onUpdate = function(dt) if dt > 0 then types.Actor.stats.dynamic.health(self).current = 7 end end, onInactive = function() print('asleep') end}})"}});
    g.begin();
    CHECK(g.says("new game") && g.says("face\t3\tnil"));
    g.frames(1);
    CHECK(g.says("global heard\tplayer\t7\t(1, 2)"));
    g.frames(1);
    CHECK(g.says("second\t1"));
    CHECK(g.log.find("first") == std::string::npos);  // the later one has ended it
    g.call("here", {"rat", "Creature"});
    CHECK(g.says("here\trat\ttrue"));
    g.frames(1, 0.1, true);
    CHECK(g.numbers["rat health"] == 5);
    g.frames(1);
    CHECK(g.numbers["rat health"] == 7);
    g.call("gone", {"rat"});
    CHECK(g.says("asleep"));
    g.numbers["rat health"] = 1;
    g.frames(1);
    CHECK(g.numbers["rat health"] == 1);
}

TEST(omw_bags_and_what_is_worn) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "PLAYER: p.lua"}, {"p.lua", R"(
        local types, self, input = require('openmw.types'), require('openmw.self'), require('openmw.input')
        local Actor = types.Actor
        return {engineHandlers = {onKeyPress = function(k)
            print('key', k.symbol, k.code == input.KEY.T, k.withShift)
            local worn = Actor.getEquipment(self)
            local left = worn[Actor.EQUIPMENT_SLOT.CarriedLeft]
            print('left', left.recordId, left.type == types.Armor, types.Item.objectIsInstance(left), types.Light.objectIsInstance(left))
            local lights = Actor.inventory(self):getAll(types.Light)
            for i, l in ipairs(lights) do local r = types.Light.record(l) print('light', i, #lights, r.name, r.isCarriable, r.duration, r.color, l.count) end
            print('same', Actor.inventory(self):find('shield#3') == left, types.Light.record('nothing'))
            worn[Actor.EQUIPMENT_SLOT.CarriedLeft] = lights[1]
            Actor.setEquipment(self, worn)
            print(pcall(function() self.object:moveInto(self) end))
        end}})"}});
    g.begin();
    g.call("key", {true, 225, ""});
    g.frames(1);
    g.log.clear();
    g.did.clear();
    g.call("key", {true, 23, "T"});
    CHECK(g.says("key\tT\ttrue\ttrue"));
    CHECK(g.says("left\tshield\ttrue\ttrue\tfalse"));
    CHECK(g.says("light\t1\t1\tTorch\ttrue\t60\t(1, 0.5, 0, 1)\t2"));
    CHECK(g.says("same\ttrue\tnil"));
    CHECK(g.says("is for global scripts"));
    CHECK(g.did.empty());
    g.frames(1);
    if (g.did != "wear player 17 torch_01 \n") std::printf("      did: %s\n      log: %s\n", g.did.c_str(), g.log.c_str());
    CHECK(g.did == "wear player 17 torch_01 \n");
}

TEST(omw_timers_and_saves) {
    NEEDS_LUA
    const std::map<std::string, std::string> files{{"mod.omwscripts", "GLOBAL: g.lua\nPLAYER: p.lua"},
        {"g.lua", R"(local async, storage = require('openmw.async'), require('openmw.storage')
            local n = 0
            local later = async:registerTimerCallback('later', function(x) print('later', x.what, n) end)
            storage.globalSection('Of this game'):setLifeTime(storage.LIFE_TIME.GameSession)
            return {engineHandlers = {onInit = function() n = 5 async:newSimulationTimer(1, later, {what = 'bread'}) async:newUnsavableSimulationTimer(0.3, function() print('soon') end)
                    storage.globalSection('Of this game'):set('a', {1, 2}) storage.globalSection('For ever'):set('b', 'kept') end,
                onSave = function() return {n = n} end, onLoad = function(d) n = d.n + 1 print('loaded', n, storage.globalSection('Of this game'):get('a')[2]) end}})"},
        {"p.lua", R"(local storage, async = require('openmw.storage'), require('openmw.async')
            local s = storage.globalSection('For ever')
            s:subscribe(async:callback(function(name, key) print('changed', name, key, s:get(key)) end))
            print(pcall(function() s:set('b', 1) end))
            local time = require('openmw_aux.time')
            local stop stop = time.runRepeatedly(function() print('again') stop() end, 0.1, {initialDelay = 0})
            return {})"}};
    Game g(files);
    g.begin();
    CHECK(g.says("only read it"));
    g.frames(5);
    CHECK(g.says("soon") && g.says("again"));
    CHECK(g.log.find("again") == g.log.rfind("again"));
    CHECK(g.log.find("later") == std::string::npos);
    const Values saved = g.call("save");
    CHECK(saved.size() == 1 && saved[0].isText());
    g.frames(8);
    CHECK(g.says("later\tbread\t5"));
    CHECK(g.kept["global"].find("kept") != std::string::npos && g.kept["global"].find("Of this game") == std::string::npos);
    // Another day.
    Game h(files);
    h.begin(saved.at(0).text, false);
    CHECK(h.says("loaded\t6\t2"));
    h.frames(8);
    CHECK(h.says("later\tbread\t6"));
    // Loaded once more in the same sitting: nothing of the game before is left.
    h.log.clear();
    h.begin(saved.at(0).text, false);
    CHECK(h.says("loaded\t6\t2"));
}

TEST(omw_settings_have_rows) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "PLAYER: p.lua"}, {"l10n/Mod/en.yaml", "# texts\nPage: \"My Mod\"\nSpeed: 'How fast'\nGreet: \"Hello {name}\"\n"},
        {"p.lua", R"(local I, storage, core = require('openmw.interfaces'), require('openmw.storage'), require('openmw.core')
            I.Settings.registerPage{key = 'Mod', l10n = 'Mod', name = 'Page'}
            I.Settings.registerGroup{key = 'SettingsMod', page = 'Mod', l10n = 'Mod', name = 'General', permanentStorage = true, settings = {
                {key = 'on', renderer = 'checkbox', name = 'On', default = true}, {key = 'speed', renderer = 'number', name = 'Speed', default = 2, argument = {integer = true, max = 9}},
                {key = 'way', renderer = 'select', name = 'Way', default = 'b', argument = {l10n = 'Mod', items = {'a', 'b'}}}, {key = 'hot', renderer = 'inputBinding', name = 'Key', default = 'T', argument = {type = 'trigger', key = 'ModGo'}}}}
            local input = require('openmw.input')
            input.registerTrigger{key = 'ModGo', l10n = 'Mod', name = 'x', description = 'y'}
            input.registerTriggerHandler('ModGo', function() print('go', storage.playerSection('SettingsMod'):get('speed')) end)
            print(core.l10n('Mod')('Greet', {name = 'you'})) return {})"}});
    g.begin();
    CHECK(g.says("Hello you"));
    Values rows = g.call("settings");
    CHECK(rows.at(0).text.find("player|SettingsMod\tspeed\tnumber\tMy Mod\tGeneral\tHow fast\t2\t") != std::string::npos);
    g.call("set", {"player|SettingsMod", "speed", "30"});
    g.call("set", {"player|SettingsMod", "on"});
    g.call("set", {"player|SettingsMod", "way"});
    rows = g.call("settings");
    CHECK(rows.at(0).text.find("How fast\t9\t") != std::string::npos);
    CHECK(rows.at(0).text.find("\tOn\tNo\t") != std::string::npos && rows.at(0).text.find("\tWay\ta\t") != std::string::npos);
    g.call("key", {true, 23, "t"});
    CHECK(g.says("go\t9"));
    // Another key, and a button of the controller: kept as OpenMW keeps them.
    g.call("set", {"player|SettingsMod", "hot", "F5"});
    CHECK(g.call("settings").at(0).text.find("\tKey\tF5\t") != std::string::npos);
    g.log.clear();
    g.call("key", {true, 23, "t"});
    CHECK(g.log.empty());
    g.call("key", {true, 62, ""});
    CHECK(g.says("go\t9"));
    g.call("set", {"player|SettingsMod", "hot", "Pad LeftShoulder"});
    g.log.clear();
    g.call("key", {true, "pad9", ""});
    CHECK(g.says("go\t9"));
    g.frames(1);
    CHECK(g.kept["player"].find("speed") != std::string::npos);
}

// As a mod made by others does it: the setting holds the name of a binding, the binding its key, and the light is put on by the built-in event.
TEST(omw_built_in_events_and_bindings) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "MENU: m.lua\nPLAYER: p.lua"},
        {"m.lua", R"(local I, input, storage = require('openmw.interfaces'), require('openmw.input'), require('openmw.storage')
            input.registerTrigger{key = 'Light', l10n = 'x', name = 'x', description = 'x'}
            storage.playerSection('OMWInputBindings'):set('the binding', {device = 'keyboard', button = input.KEY.V, type = 'trigger', key = 'the binding'})
            I.Settings.registerPage{key = 'M', l10n = 'x', name = 'M'}
            I.Settings.registerGroup{key = 'G', page = 'M', l10n = 'x', name = 'G', permanentStorage = true, settings = {{key = 'hot', renderer = 'inputBinding', name = 'Hot', default = 'the binding', argument = {type = 'trigger', key = 'Light'}}}})"},
        {"p.lua", R"(local self, core, types, input, I = require('openmw.self'), require('openmw.core'), require('openmw.types'), require('openmw.input'), require('openmw.interfaces')
            input.registerTriggerHandler('Light', function()
                local light = types.Actor.inventory(self):find('torch_01')
                print('light', I.UI.getMode(), I.UI.isWindowVisible('Inventory'), types.Actor.equipment == types.Actor.getEquipment, I.Combat.getArmorSkill(nil))
                core.sendGlobalEvent('UseItem', {object = light, actor = self, force = true})
                self:sendEvent('ShowMessage', {message = 'lit'})
                self:sendEvent('ModifyStat', {stat = 'magicka', amount = -4})
                core.sendGlobalEvent('NobodyKnows', {})
            end)
            return {})"}});
    g.begin();
    CHECK(g.call("settings").at(0).text.find("\tHot\tV\t") != std::string::npos);
    g.call("key", {true, 25, "v"});
    CHECK(g.says("light\tnil\tfalse\ttrue\tunarmored"));
    g.frames(1);
    CHECK(g.did == "use item|player|torch_01 player yes \n");
    CHECK(g.says("says lit") && g.says("NobodyKnows"));
    CHECK(g.numbers["player magicka"] == 6);
}

TEST(omw_a_bad_mod_harms_nobody) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "PLAYER: bad.lua\nPLAYER: broken.lua\nPLAYER: slow.lua\nPLAYER: good.lua\nPLAYER: gone.lua\nGLOBAL: menu.lua"},
        {"bad.lua", "return {engineHandlers = {onUpdate = function() local a = nil a.b = 1 end}}"}, {"broken.lua", "this is no Lua"},
        {"slow.lua", "return {engineHandlers = {onFrame = function() while true do end end}}"}, {"good.lua", "local n = 0 return {engineHandlers = {onFrame = function() n = n + 1 print('good', n) end}}"},
        {"menu.lua", "print(pcall(require, 'openmw.ui')) print(io, load, debug, getfenv, _G.os.execute) string.upper = nil print(('x'):upper()) return {}"}}, 0.05);
    g.begin();
    CHECK(g.says("nil\tnil\tnil\tnil\tnil") && g.says("menu.lua: X"));
    CHECK(g.off.find("broken.lua") != std::string::npos && g.off.find("gone.lua") != std::string::npos);
    g.frames(8);
    CHECK(g.off.find("bad.lua: ") != std::string::npos && g.off.find("slow.lua: stopped") != std::string::npos);
    CHECK(g.off.find("good.lua") == std::string::npos);
    CHECK(g.says("good\t5"));
}

TEST(omw_a_thing_may_be_kept_from_being_used) {
    NEEDS_LUA
    Game g({{"mod.omwscripts", "GLOBAL: g.lua"}, {"g.lua", R"(local I, types = require('openmw.interfaces'), require('openmw.types')
        I.Activation.addHandlerForType(types.Door, function(o, who) print('door', o.recordId, who == require('openmw.world').players[1]) return o.recordId ~= 'locked' end) return {})"}});
    g.begin();
    CHECK(g.call("activate", {"open", "player"}).at(0).yes);
    CHECK(!g.call("activate", {"locked", "player"}).at(0).yes);
    CHECK(g.says("door\tlocked\ttrue"));
}

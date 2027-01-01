// makemods <folder>: writes the small plugins the game's own tests are played with (tests/cases/plugins.txt). They hold nothing of the
// original but the ids of a few of its things. Written anew each time, for plugin files are never committed.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Mod {
    std::vector<uint8_t> out;
    size_t start = 0;
    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); }
    void tag(const char* t) { out.insert(out.end(), t, t + 4); }
    void begin(const char* t) { start = out.size(); tag(t); u32(0); u32(0); u32(0); }
    void end() { const uint32_t n = uint32_t(out.size() - start - 16); std::memcpy(&out[start + 4], &n, 4); }
    void raw(const char* t, const std::vector<uint8_t>& b) { tag(t); u32(uint32_t(b.size())); out.insert(out.end(), b.begin(), b.end()); }
    void str(const char* t, const std::string& s, bool ends = true) { std::vector<uint8_t> b(s.begin(), s.end()); if (ends) b.push_back(0); raw(t, b); }
    void num(const char* t, std::initializer_list<uint32_t> v) { std::vector<uint8_t> b; for (uint32_t x : v) for (int i = 0; i < 4; ++i) b.push_back(uint8_t(x >> (8 * i))); raw(t, b); }
    static uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }
    void at(float x, float y, float z) { num("DATA", {bits(x), bits(y), bits(z), 0, 0, 0}); }

    Mod(const char* about, const std::vector<std::string>& masters) {
        begin("TES3");
        std::vector<uint8_t> h(300, 0);
        const float ver = 1.3f;
        std::memcpy(&h[0], &ver, 4);
        std::memcpy(&h[8], "Ashlands", 8);
        std::memcpy(&h[40], about, std::strlen(about));
        raw("HEDR", h);
        for (const std::string& m : masters) { str("MAST", m); raw("DATA", std::vector<uint8_t>(8, 0)); }
        end();
    }
    void room(const char* name) { begin("CELL"); str("NAME", name); num("DATA", {1, 0, 0}); }
    void light() { num("AMBI", {0x00808080, 0x00808080, 0x00000000, 0}); }
    void ref(uint32_t n, const char* id, float x, float y, float z) { num("FRMR", {n}); str("NAME", id); at(x, y, z); }
    void gone(uint32_t n, const char* id) { num("FRMR", {n}); str("NAME", id); num("DELE", {0}); at(0, 0, 0); }
    void line(const char* id, uint32_t type, uint32_t index, const char* actor, const char* text, const char* result) {
        begin("INFO");
        str("INAM", id); str("PNAM", ""); str("NNAM", "");
        num("DATA", {type, index, 0xffffffu});
        if (*actor) str("ONAM", actor);
        str("NAME", text, false);
        if (*result) str("BNAM", result, false);
        end();
    }
    void topic(const char* id, uint8_t type) { begin("DIAL"); str("NAME", id); raw("DATA", {type}); end(); }
    // Rolling hills, all above the sea.
    void hills(int x, int y) {
        begin("LAND");
        num("INTV", {uint32_t(x), uint32_t(y)});
        num("DATA", {9});
        constexpr int kSide = 65;
        const auto height = [&](int i, int j) {  // in steps of eight units, the same on both sides of a border
            const double u = (x * 64 + i) * 0.05, v = (y * 64 + j) * 0.043;
            return int(std::lround(60 + 22 * std::sin(u) * std::cos(v) + 9 * std::sin(u * 0.31 + v * 0.7)));
        };
        std::vector<uint8_t> n, h(4);
        for (int i = 0; i < kSide * kSide; ++i) { n.push_back(0); n.push_back(0); n.push_back(127); }
        raw("VNML", n);
        const float base = float(height(0, 0));
        std::memcpy(h.data(), &base, 4);
        int row = height(0, 0);
        for (int j = 0; j < kSide; ++j) {
            int now = row;
            for (int i = 0; i < kSide; ++i) {
                const int to = height(i, j);
                h.push_back(uint8_t(int8_t(to - now)));
                now = to;
                if (i == 0) row = to;
            }
        }
        h.insert(h.end(), 3, 0);
        raw("VHGT", h);
        end();
    }
    void write(const fs::path& p) const {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
        std::printf("%s\n", p.generic_string().c_str());
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: makemods <folder>\n");
        return 2;
    }
    const fs::path to = argv[1];
    constexpr uint32_t kOriginal = 0x01000000;  // a thing of the first master
    const char* pit = "Vivec, Arena Pit";

    Mod land("A room, a coin and an errand, for the tests.", {"Morrowind.esm"});
    land.begin("MISC");
    land.str("NAME", "ash_test_coin");
    land.str("MODL", "m\\Misc_Com_Bottle_01.NIF");
    land.str("FNAM", "Test Coin");
    land.num("MCDT", {Mod::bits(1.5f), 7, 0});
    land.end();
    land.room("Ashlands Test Room");
    land.light();
    land.ref(1, "in_v_arena_01", 14, 0, 707);
    land.ref(2, "ash_test_coin", 300, 0, -80);
    land.end();
    land.room("Ashlands Test Cellar");
    land.light();
    land.ref(4, "in_v_arena_01", 14, 0, 707);
    land.ref(5, "rat", 300, 0, -80);
    land.end();
    land.room(pit);
    land.light();
    land.num("MVRF", {kOriginal | 466185}); land.str("CNAM", "Ashlands Test Room"); land.ref(kOriginal | 466185, "snat gro-ushug", 200, 200, -80);
    land.gone(kOriginal | 466186, "vilyn rervam");
    land.ref(kOriginal | 466188, "tanusea veloth", 900, 900, -80);
    land.ref(1, "ash_test_coin", 1700, 200, -40);
    land.end();
    land.topic("ash_test_errand", 4);
    land.line("ashtest1", 4, 10, "", "Snat gro-Ushug has told me of a coin.", "");
    land.topic("test coin", 0);
    land.line("ashtest2", 0, 0, "snat gro-ushug", "There is a coin in this room. Take it.", "Journal ash_test_errand 10");
    land.write(to / "Test Land" / "00 Core" / "Test Land.esm");

    Mod more("Adds to what the first one adds.", {"Morrowind.esm", "Test Land.esm"});
    more.begin("MISC");
    more.str("NAME", "ash_test_ring");
    more.str("MODL", "m\\Misc_Com_Bottle_01.NIF");
    more.str("FNAM", "Test Ring");
    more.num("MCDT", {Mod::bits(1.f), 3, 0});
    more.end();
    more.room(pit);
    more.light();
    more.ref(1, "ash_test_ring", 1700, 100, -40);
    more.end();
    more.room("Ashlands Test Room");
    more.light();
    more.ref(1, "ash_test_ring", 300, 100, -80);
    more.end();
    more.write(to / "Test More.esp");

    // A country as large as the original's, far to the west of it: what a large mod asks of the map, the far view and the memory.
    Mod far("Four hundred cells of hills in the west.", {"Morrowind.esm"});
    for (int y = -10; y < 10; ++y)
        for (int x = -80; x < -60; ++x) {
            far.begin("CELL");
            far.str("NAME", x == -70 && y == 0 ? "Far Hills" : "");
            far.num("DATA", {0, uint32_t(x), uint32_t(y)});
            far.str("RGNN", "Grazelands Region");
            if (x == -70 && y == 0) far.ref(1, "ash_far_stone", (x + 0.5f) * 8192, (y + 0.5f) * 8192, 900);
            far.end();
            far.hills(x, y);
        }
    far.begin("MISC");
    far.str("NAME", "ash_far_stone");
    far.str("MODL", "m\\Misc_Com_Bottle_01.NIF");
    far.str("FNAM", "Far Stone");
    far.num("MCDT", {Mod::bits(1.f), 1, 0});
    far.end();
    far.write(to / "Test Far" / "Test Far.esp");

    Mod lost("Needs what nobody has.", {"Morrowind.esm", "Test Gone.esm"});
    lost.write(to / "Test Lost.esp");

    // A mod without a plugin: a second of quiet to hear on a walk, and a picture nobody uses.
    std::vector<uint8_t> wav;
    const auto four = [&](const char* t) { wav.insert(wav.end(), t, t + 4); };
    const auto num = [&](uint32_t v, int n) { for (int i = 0; i < n; ++i) wav.push_back(uint8_t(v >> (8 * i))); };
    const uint32_t samples = 22050;
    four("RIFF"); num(36 + samples * 2, 4); four("WAVE"); four("fmt "); num(16, 4); num(1, 2); num(1, 2); num(samples, 4); num(samples * 2, 4); num(2, 2); num(16, 2);
    four("data"); num(samples * 2, 4); wav.resize(wav.size() + samples * 2, 0);
    // A mod in Lua, made the way those for OpenMW are (docs/lua.md): ours, for tests/cases/lua.txt.
    const auto text = [&](const char* name, const char* what) {
        const fs::path at = to / "Test Lua" / name;
        fs::create_directories(at.parent_path());
        std::ofstream(at, std::ios::binary) << what;
    };
    text("test.omwscripts", "# of our own\nGLOBAL: scripts/ashtest/global.lua\nPLAYER: scripts/ashtest/player.lua\nNPC, CREATURE: scripts/ashtest/people.lua\nPLAYER: scripts/ashtest/broken.lua\n");
    text("l10n/AshTest/en.yaml", "Page: \"Test of Lua\"\nHow: \"How much comes back\"\nKey: \"The light\"\n");
    text("scripts/ashtest/broken.lua", "local t = nil\nprint(t.x)\n");
    text("scripts/ashtest/global.lua", R"(
local world, types, core, I = require('openmw.world'), require('openmw.types'), require('openmw.core'), require('openmw.interfaces')
local doors = 0
I.Activation.addHandlerForType(types.Door, function(door, who)
    doors = doors + 1
    print('door', doors, types.Player.objectIsInstance(who))
    return doors > 1                                     -- the first time it stays shut
end)
return {
    engineHandlers = {
        onSave = function() return {doors = doors} end,
        onLoad = function(d) doors = d and d.doors or 0 print('doors kept', doors) end,
    },
    eventHandlers = {
        AshGive = function(d)
            local item = world.createObject(d.id, d.count)
            item:moveInto(types.Player.inventory(d.to))
            d.to:sendEvent('AshGiven', {id = d.id})
        end,
    },
}
)");
    text("scripts/ashtest/player.lua", R"(
local self, types, input, core, ui, storage, async = require('openmw.self'), require('openmw.types'), require('openmw.input'), require('openmw.core'), require('openmw.ui'), require('openmw.storage'), require('openmw.async')
local I = require('openmw.interfaces')
local Actor, SLOT = types.Actor, types.Actor.EQUIPMENT_SLOT
I.Settings.registerPage{key = 'AshTest', l10n = 'AshTest', name = 'Page'}
I.Settings.registerGroup{key = 'SettingsAshTest', page = 'AshTest', l10n = 'AshTest', name = 'Page', permanentStorage = true, settings = {
    {key = 'much', renderer = 'number', name = 'How', default = 2, argument = {min = 0, max = 50}},
    {key = 'light', renderer = 'inputBinding', name = 'Key', default = 'U', argument = {type = 'trigger', key = 'AshTestLight'}}}}
local settings = storage.playerSection('SettingsAshTest')
-- A key for the torch, and the shield again after it.
input.registerTrigger{key = 'AshTestLight', l10n = 'AshTest', name = 'Key', description = 'Key'}
local shield
input.registerTriggerHandler('AshTestLight', async:callback(function()
    local worn = Actor.getEquipment(self)
    local left = worn[SLOT.CarriedLeft]
    if left and types.Light.objectIsInstance(left) then
        worn[SLOT.CarriedLeft] = shield
    else
        shield = left and left.recordId or nil
        worn[SLOT.CarriedLeft] = Actor.inventory(self):getAll(types.Light)[1]
    end
    Actor.setEquipment(self, worn)
end))
-- Magicka comes back.
local magicka = Actor.stats.dynamic.magicka(self)
return {
    engineHandlers = {
        onUpdate = function(dt)
            if dt > 0 and magicka.current < magicka.base then magicka.current = math.min(magicka.base, magicka.current + settings:get('much') * dt) end
        end,
        onKeyPress = function(k)
            if k.symbol == 'o' then core.sendGlobalEvent('AshGive', {id = 'torch', count = 2, to = self.object}) end
            if k.symbol == 'p' then
                local w = Actor.getEquipment(self, SLOT.CarriedRight)
                print('in hand', w and types.Weapon.record(w).name, w and types.Weapon.record(w).type == types.Weapon.TYPE.LongBladeOneHand, Actor.getStance(self) == Actor.STANCE.Weapon)
                print('here', self.cell.name, #require('openmw.nearby').actors > 1, core.getGMST('fJumpAcrobaticsBase'))
            end
        end,
    },
    eventHandlers = {AshGiven = function(d) ui.showMessage('Given: ' .. d.id) print('given', Actor.inventory(self):countOf(d.id)) end},
}
)");
    text("scripts/ashtest/people.lua", R"(
local self, types, core = require('openmw.self'), require('openmw.types'), require('openmw.core')
local heard = 0
return {engineHandlers = {
    onActive = function() print('active', self.recordId, types.NPC.objectIsInstance(self)) end,
    onSave = function() return {heard = heard} end, onLoad = function(d) heard = d.heard print('heard kept', self.recordId, heard) end,
    onUpdate = function(dt) if dt > 0 and heard == 0 then heard = 1 print('health', self.recordId, types.Actor.stats.dynamic.health(self).current > 0) end end}}
)");
    fs::create_directories(to / "Test Look" / "music" / "Special");
    std::ofstream(to / "Test Look" / "music" / "Special" / "ash_test_quiet.wav", std::ios::binary).write(reinterpret_cast<const char*>(wav.data()), std::streamsize(wav.size()));
    return 0;
}

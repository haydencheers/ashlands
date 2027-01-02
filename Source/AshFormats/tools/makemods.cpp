// makemods <folder>: writes the small plugins the game's own tests are played with (tests/cases/plugins.txt). They hold nothing of the
// original but the ids of a few of its things. Written anew each time, for plugin files are never committed.
#include <algorithm>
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
    // Letters of other languages, in the files' own encoding (Windows-1252).
    land.begin("MISC");
    land.str("NAME", "ash_\xe9p\xe9" "e");
    land.str("MODL", "m\\Misc_Com_Bottle_01.NIF");
    land.str("FNAM", "\xc9p\xe9" "e d'or");
    land.num("MCDT", {Mod::bits(1.f), 9, 0});
    land.end();
    land.room("Ashlands Test Room");
    land.light();
    land.ref(1, "in_v_arena_01", 14, 0, 707);
    land.ref(2, "ash_test_coin", 300, 0, -80);
    land.ref(3, "ash_\xe9p\xe9" "e", 300, 200, -80);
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
    text("test.omwscripts", "# of our own\nGLOBAL: scripts/ashtest/global.lua\nPLAYER: scripts/ashtest/player.lua\nNPC, CREATURE: scripts/ashtest/people.lua\nPLAYER: scripts/ashtest/broken.lua\nPLAYER: scripts/ashtest/checks_player.lua\nGLOBAL: scripts/ashtest/checks_world.lua\nCUSTOM: scripts/ashtest/custom.lua\n");
    text("scripts/ashtest/custom.lua", "local self, n = require('openmw.self'), 0\nreturn {engineHandlers = {onInit = function(d) n = d.n print('custom', self.recordId, n) end, onSave = function() return n end, onLoad = function(k) n = k print('custom kept', self.recordId, n) end}}\n");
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
local I, halves = require('openmw.interfaces'), false
I.Combat.addOnHitHandler(function(a) if halves then a.damage.health = a.damage.health / 2 print('halved', self.recordId, a.damage.health, a.sourceType, a.attacker and a.attacker.recordId) end end)
local heard = 0
return {engineHandlers = {
    onActive = function() print('active', self.recordId, types.NPC.objectIsInstance(self)) end,
    onSave = function() return {heard = heard} end, onLoad = function(d) heard = d.heard print('heard kept', self.recordId, heard) end,
    onUpdate = function(dt) if dt > 0 and heard == 0 then heard = 1 print('health', self.recordId, types.Actor.stats.dynamic.health(self).current > 0) end end},
    eventHandlers = {AshOrders = function(d) local p = I.AI.getActivePackage() d.from:sendEvent('AshOrdered', {kind = p and p.type, whom = p and p.target}) end, AshHalve = function() halves = true end, AshPing = function(d) d.from:sendEvent('AshPong', {n = d.n + 1}) end}}
)");
    // A mod that checks itself in the real game: `Ash.LuaEvent AshCheck <what>` runs one of its checks, which prints "<what>: all right" or what was
    // wanted and what was found (tests/cases/lua.txt, cell: Seyda Neen, Arrille's Tradehouse).
    text("scripts/ashtest/checklib.lua", R"(
local async = require('openmw.async')
local function same(a, b)
    if type(a) == 'number' and type(b) == 'number' then return math.abs(a - b) <= 0.01 + math.abs(b) * 0.0001 end
    return a == b
end
-- checks[name] = function(t): t.is(what, found, wanted), t.yes(what, found), t.fails(what, f), t.after(seconds, f)
return function(checks)
    return function(name)
        local f = checks[name]
        if not f then return end
        local t, n, faults, open = {}, 0, {}, 1
        local function done()
            open = open - 1
            if open > 0 then return end
            if #faults == 0 then print(name .. ': all right, ' .. n) else print(name .. ': FAULT ' .. table.concat(faults, '; ')) end
        end
        local function run(g)
            local ok, why = pcall(g)
            if not ok then faults[#faults + 1] = tostring(why) end
            done()
        end
        function t.is(what, found, wanted) n = n + 1 if not same(found, wanted) then faults[#faults + 1] = what .. ' is ' .. tostring(found) .. ', wanted ' .. tostring(wanted) end end
        function t.yes(what, found) n = n + 1 if not found then faults[#faults + 1] = what .. ' is ' .. tostring(found) end end
        function t.fails(what, g) n = n + 1 if pcall(g) then faults[#faults + 1] = what .. ' was let through' end end
        function t.after(s, g) open = open + 1 async:newUnsavableSimulationTimer(s, function() run(g) end) end
        run(function() f(t) end)
    end
end
)");
    text("scripts/ashtest/checks_player.lua", R"(
local self, types, core, nearby, storage, async = require('openmw.self'), require('openmw.types'), require('openmw.core'), require('openmw.nearby'), require('openmw.storage'), require('openmw.async')
local util, input, camera, vfs, I = require('openmw.util'), require('openmw.input'), require('openmw.camera'), require('openmw.vfs'), require('openmw.interfaces')
local Actor, NPC, Player = types.Actor, types.NPC, types.Player
local heard = {}
local function near(kind, id) for _, o in ipairs(nearby[kind]) do if o.recordId == id then return o end end end
local checks = {}
function checks.numbers(t)
    local health, strength, blade = Actor.stats.dynamic.health(self), Actor.stats.attributes.strength(self), NPC.stats.skills.longblade(self)
    t.yes('health', health.base > 0 and health.current > 0 and health.current <= health.base)
    local was = health.current
    health.current = was - 3
    t.is('health after', health.current, was - 3)
    strength.base = 61
    t.is('strength', strength.modified, 61)
    blade.base = 44
    t.is('long blade', blade.modified, 44)
    t.is('level', Actor.stats.level(self).current, 1)
    t.fails('health of somebody else', function() Actor.stats.dynamic.health(near('actors', 'arrille')).current = 1 end)
end
function checks.records(t)
    local sword = types.Weapon.record('Iron Longsword')
    t.is('name', sword.name, 'Iron Longsword')
    t.is('type', sword.type, types.Weapon.TYPE.LongBladeOneHand)
    t.yes('weight', sword.weight > 0 and sword.value > 0 and sword.health > 0 and sword.chopMaxDamage > 0)
    t.yes('model', sword.model:find('^meshes/.*%.nif$') and sword.icon:find('^icons/'))
    t.is('no such thing', types.Weapon.record('there is none'), nil)
    t.is('not a weapon', types.Weapon.record('torch'), nil)
    t.yes('how many', #types.Weapon.records > 100 and #types.Book.records > 100 and #types.NPC.records > 1000)
    local torch = types.Light.record('torch')
    t.yes('torch', torch.isCarriable and torch.duration > 0 and torch.radius > 0)
    t.is('shield', types.Armor.record('iron_shield').type, types.Armor.TYPE.Shield)
    local spell = core.magic.spells.records['fireball']
    t.yes('spell', spell and spell.cost > 0 and #spell.effects > 0)
    t.is('effect', spell.effects[1].id, 'firedamage')
    t.is('range', spell.effects[1].range, core.magic.RANGE.Target)
    t.fails('writing a record', function() sword.weight = 0 end)
end
function checks.places(t)
    local cell = self.cell
    t.is('cell', cell.name, "Seyda Neen, Arrille's Tradehouse")
    t.is('outdoors', cell.isExterior, false)
    local out
    for _, d in ipairs(nearby.doors) do if types.Door.isTeleport(d) then out = types.Door.destCell(d) t.yes('where it leads', types.Door.destPosition(d)) end end
    t.yes('a door that leads somewhere', out)
    t.is('leads outdoors', out.isExterior, true)
    t.is('x', out.gridX, -2)
    t.is('y', out.gridY, -9)
    local at = self.position
    local down = nearby.castRay(at + util.vector3(0, 0, 60), at - util.vector3(0, 0, 200))
    t.yes('the floor', down.hit and math.abs(down.hitPos.z - at.z) < 15 and down.hitNormal.z > 0.7)
    t.is('into the sky of the room', nearby.castRay(at + util.vector3(0, 0, 60), at + util.vector3(0, 0, 61)).hit, false)
    local eye = camera.getPosition()
    t.yes('the eye', (eye - at):length() > 60 and (eye - at):length() < 160)
    t.is('mode', camera.getMode(), camera.MODE.FirstPerson)
end
function checks.people(t)
    local a = near('actors', 'arrille')
    t.yes('arrille', a)
    t.is('npc', NPC.objectIsInstance(a), true)
    t.is('creature', types.Creature.objectIsInstance(a), false)
    t.is('player', Player.objectIsInstance(self), true)
    t.is('race', NPC.record(a).race, 'high elf')
    t.is('man', NPC.record(a).isMale, true)
    t.is('dead', Actor.isDead(a), false)
    t.yes('likes', NPC.getDisposition(a, self) > 0)
    t.yes('near', (a.position - self.position):length() < 2000)
    t.yes('health', Actor.stats.dynamic.health(a).current > 0)
    t.yes('wears something', next(Actor.getEquipment(a)))
    t.is('wolf', NPC.isWerewolf(self), false)
    t.is('same thing twice', near('actors', 'arrille') == a, true)
    heard.pong = nil
    a:sendEvent('AshPing', {from = self.object, n = 7})
    t.after(0.5, function() t.is('an answer from Arrille', heard.pong, 8) end)
end
function checks.bag(t)
    local bag = Actor.inventory(self)
    local before, load = bag:countOf('iron longsword'), Actor.getEncumbrance(self)
    t.is('most', Actor.getCapacity(self), 5 * Actor.stats.attributes.strength(self).modified)
    core.sendGlobalEvent('AshGive', {id = 'iron longsword', count = 2, to = self.object})
    t.after(0.5, function()
        t.is('swords', bag:countOf('iron longsword'), before + 2)
        t.is('load', Actor.getEncumbrance(self), load + 2 * types.Weapon.record('iron longsword').weight)
        local sword = bag:find('iron longsword')
        t.yes('found', sword and sword:isValid() and sword.count >= 2)
        t.is('kind', types.Weapon.objectIsInstance(sword), true)
        t.is('condition', types.Item.itemData(sword).condition, types.Weapon.record(sword).health)
        t.is('whose', sword.parentContainer, self.object)
        Actor.setEquipment(self, {[Actor.EQUIPMENT_SLOT.CarriedRight] = 'iron longsword'})
        core.sendGlobalEvent('AshTake', {what = bag:find('iron longsword'), n = 1})
    end)
    t.after(1.2, function()
        t.is('one taken', bag:countOf('iron longsword'), before + 1)
        local held = Actor.getEquipment(self, Actor.EQUIPMENT_SLOT.CarriedRight)
        t.is('in hand', held and held.recordId, 'iron longsword')
        t.is('equipped', held and Actor.hasEquipped(self, held), true)
    end)
end
)" R"(
function checks.magic(t)
    local mine = Actor.spells(self)
    t.is('before', mine['fireball'], nil)
    mine:add('fireball')
    t.after(0.5, function()
        t.is('learned', Actor.spells(self)['fireball'] and Actor.spells(self)['fireball'].name, 'Fireball')
        Actor.spells(self):remove('fireball')
    end)
    t.after(1.2, function() t.is('forgotten', Actor.spells(self)['fireball'], nil) end)
    t.is('no effect', Actor.activeEffects(self):getEffect('levitate').magnitude, 0)
end
function checks.quests(t)
    t.is('before', Player.quests(self)['a1_1_findspymaster'].stage, 0)
    Player.quests(self)['a1_1_findspymaster']:addJournalEntry(1)
    t.after(0.5, function() t.is('stage', Player.quests(self)['a1_1_findspymaster'].stage, 1) t.is('begun', Player.quests(self)['a1_1_findspymaster'].started, true) end)
    t.is('member', #NPC.getFactions(self), 0)
    t.is('rank', NPC.getFactionRank(self, 'Mages Guild'), 0)
    t.is('expelled', NPC.isExpelled(self, 'mages guild'), false)
end
function checks.keeping(t)
    local s = storage.playerSection('AshChecks')
    local told = 0
    s:subscribe(async:callback(function(_, key) if key == 'a' then told = told + 1 end end))
    s:set('a', {1, {deep = 'x'}, util.vector2(3, 4)})
    t.is('told', told, 1)
    t.is('deep', s:get('a')[2].deep, 'x')
    t.is('a vector', s:get('a')[3].y, 4)
    t.fails('writing what is kept', function() s:get('a')[1] = 5 end)
    local copy = s:getCopy('a')
    copy[1] = 5
    t.is('a copy is one', s:get('a')[1], 1)
    t.fails("writing into the world's", function() storage.globalSection('AshChecks'):set('a', 1) end)
    t.is("the world's", storage.globalSection('AshChecks'):get('of the world'), 12)
end
function checks.times(t)
    local game, sim, times = core.getGameTime(), core.getSimulationTime(), 0
    local stop = require('openmw_aux.time').runRepeatedly(function() times = times + 1 end, 0.3, {initialDelay = 0})
    local late = false
    async:newUnsavableGameTimer(20, function() late = true end)
    t.after(2, function()
        stop()
        local passed = core.getSimulationTime() - sim
        t.yes('time', passed >= 2 and passed < 4)
        t.yes('the clock', math.abs((core.getGameTime() - game) / (passed * core.getGameTimeScale()) - 1) < 0.2)
        t.yes('by the clock', late)
        t.yes('again and again', times >= 3)
        local then_ = times
        t.after(1, function() t.is('stopped', times, then_) end)
    end)
end
function checks.bounds(t)
    t.is('files', io, nil)
    t.is('programs', os.execute, nil)
    t.is('loading code', loadstring, nil)
    t.fails("the world's package", function() require('openmw.world') end)
    t.fails('nobody has it', function() require('openmw.nonsense') end)
    t.fails('a file above', function() local f = vfs.open('../../Ashlands.uproject') f:read('*all') end)
    t.yes('a file of ours', vfs.fileExists('scripts/ashtest/checks_player.lua'))
    t.is('a text', core.l10n('AshTest')('Key'), 'The light')
    t.is('a setting of the game', core.getGMST('fEncumbranceStrMult'), 5)
    t.is('a name of a key', input.getKeyName(input.KEY.F5), 'F5')
    t.yes('the game file', core.contentFiles.has('morrowind.esm'))
    t.fails('changing a cell', function() self.cell.name = 'x' end)
    t.fails('making things', function() self.object:remove() end)
end
function checks.lore(t)
    local guild = core.factions.records['mages guild']
    t.is('guild', guild.name, 'Mages Guild')
    t.is('ranks', #guild.ranks, 10)
    t.is('first', guild.ranks[1].name, 'Associate')
    t.yes('its arts', #guild.attributes == 2 and #guild.skills > 3)
    t.yes('grows harder', guild.ranks[10].factionReputation > guild.ranks[2].factionReputation)
    t.yes('feels for others', guild.reactions['telvanni'])
    local skill = core.stats.Skill.record('longblade')
    t.is('skill', skill.name, 'Long Blade')
    t.is('of', skill.attribute, 'strength')
    t.is('kind', skill.specialization, 'combat')
    t.yes('gain', skill.skillGain[1] > 0)
    t.is('how many', #core.stats.Skill.records, 27)
    t.is('attribute', core.stats.Attribute.record('luck').name, 'Luck')
    local elf = NPC.races.record('high elf')
    t.yes('race', elf.name == 'High Elf' and elf.isPlayable and elf.skills.destruction > 0)
    t.yes('class', #NPC.classes.record('knight').majorSkills == 5 and NPC.classes.record('knight').isPlayable)
    local sum = 0
    for _, n in pairs(core.regions.records['bitter coast region'].weatherProbabilities) do sum = sum + n end
    t.is('weather of a region', sum, 100)
    t.yes('weather', core.weather.getCurrent().name)
end
function checks.practice(t)
    local P, blade, axe = I.SkillProgression, NPC.stats.skills.longblade(self), NPC.stats.skills.axe(self)
    local was, axeWas = blade.base, axe.base
    heard.used, heard.risen = {}, {}
    local need = P.getSkillProgressRequirement('longblade')
    t.yes('need', need > 0)
    heard.stop = 'axe'
    P.skillUsed('longblade', {skillGain = need + 1})
    P.skillUsed('longblade', {useType = P.SKILL_USE_TYPES.Weapon_SuccessfulHit})
    core.sendGlobalEvent('AshPractise', {})
    t.after(0.6, function()
        t.is('longer blade', blade.base, was + 1)
        P.skillLevelUp('axe', P.SKILL_INCREASE_SOURCES.Trainer)
    end)
    t.after(1.3, function() t.is('axe', axe.base, axeWas + 1) end)
end
function checks.joining(t)
    NPC.joinFaction(self, 'Mages Guild')
    t.after(0.5, function()
        t.is('rank', NPC.getFactionRank(self, 'mages guild'), 1)
        t.is('of', NPC.getFactions(self)[1], 'mages guild')
        NPC.modifyFactionRank(self, 'mages guild', 2)
        NPC.setFactionReputation(self, 'mages guild', 12)
        NPC.expel(self, 'mages guild')
    end)
    t.after(1.2, function()
        t.is('higher', NPC.getFactionRank(self, 'mages guild'), 3)
        t.is('name', NPC.getFactionReputation(self, 'mages guild'), 12)
        t.is('out', NPC.isExpelled(self, 'mages guild'), true)
        NPC.clearExpelled(self, 'mages guild')
    end)
    t.after(1.9, function() t.is('in', NPC.isExpelled(self, 'mages guild'), false) end)
end
function checks.drinking(t)
    heard.consumed = nil
    core.sendGlobalEvent('AshGive', {id = 'p_restore_health_s', count = 1, to = self.object})
    t.after(0.5, function() core.sendGlobalEvent('UseItem', {object = Actor.inventory(self):find('p_restore_health_s'), actor = self.object}) end)
    t.after(1.3, function() t.is('drunk', heard.consumed, 'p_restore_health_s') t.is('none left', Actor.inventory(self):countOf('p_restore_health_s'), 0) end)
end
function checks.wear(t)
    core.sendGlobalEvent('AshGive', {id = 'iron dagger', count = 1, to = self.object})
    t.after(0.5, function() types.Item.itemData(Actor.inventory(self):find('iron dagger')).condition = 50 end)
    t.after(1.2, function() t.is('condition', types.Item.itemData(Actor.inventory(self):find('iron dagger')).condition, 50) end)
end
function checks.orders(t)
    local a = near('actors', 'arrille')
    a:sendEvent('StartAIPackage', {type = 'Follow', target = self.object})
    t.after(0.5, function() a:sendEvent('AshOrders', {from = self.object}) end)
    t.after(1.0, function() t.is('goes', heard.kind, 'Follow') t.is('whom', heard.whom, self.object) a:sendEvent('RemoveAIPackages', 'Follow') end)
    t.after(1.6, function() a:sendEvent('AshOrders', {from = self.object}) end)
    t.after(2.1, function() t.is('stays', heard.kind, 'Wander') end)
end
function checks.hits(t)
    local a = near('actors', 'elone')
    local health = Actor.stats.dynamic.health(a)
    a:sendEvent('AshHalve', {})
    local was
    t.after(0.5, function() was = health.current a:sendEvent('Hit', {attacker = nil, damage = {health = 8}, successful = true, sourceType = I.Combat.ATTACK_SOURCE_TYPES.Unspecified}) end)
    t.after(1.2, function() t.yes('hurt', health.current < was and health.current >= was - 4.01) was = health.current a:sendEvent('Hit', {damage = {health = 8}, successful = false}) end)
    t.after(1.9, function() t.is('missed', health.current, was) end)
end
local shielded = false
I.Combat.addOnHitHandler(function(a) if shielded then print('shielded', a.attacker and a.attacker.recordId, a.damage.health > 0) return false end end)
I.SkillProgression.addSkillLevelUpHandler(function(skill, by) print('risen', skill, by) end)
local run = require('scripts.ashtest.checklib')(checks)
return {
    engineHandlers = {
        onConsume = function(item) heard.consumed = item.recordId end,
        onTeleported = function() print('teleported', self.cell.name) end,
        onQuestUpdate = function(id, stage) print('quest', id, stage) end,
    },
    eventHandlers = {AshCheck = run, AshPong = function(d) heard.pong = d.n end, AshOrdered = function(d) heard.kind, heard.whom = d.kind, d.whom end, AshShield = function() shielded = true end},
}
)");
    text("scripts/ashtest/checks_world.lua", R"(
local world, types, core, storage = require('openmw.world'), require('openmw.types'), require('openmw.core'), require('openmw.storage')
local kept = storage.globalSection('AshChecks')
kept:set('of the world', 12)
local checks = {}
local function here(kind, which) for _, o in ipairs(world.players[1].cell:getAll(kind)) do if not which or which(o) then return o end end end
checks['world-locks'] = function(t)
    local door = here(types.Door)
    local chest = here(types.Container)
    t.yes('a door and a container', door and chest)
    types.Lockable.lock(door, 40)
    types.Lockable.lock(chest, 25)
    t.after(0.5, function()
        t.is('the door', types.Lockable.getLockLevel(door), 40)
        t.is('the container', types.Lockable.getLockLevel(chest), 25)
        t.is('locked', types.Lockable.isLocked(chest), true)
        types.Lockable.unlock(door)
        types.Lockable.unlock(chest)
    end)
    t.after(1.2, function() t.is('open', types.Lockable.isLocked(door), false) t.is('open too', types.Lockable.isLocked(chest), false) end)
end
checks['world-bags'] = function(t)
    local player, chest = world.players[1], here(types.Container)
    local into, mine = types.Container.content(chest), types.Actor.inventory(player)
    local had, have = into:countOf('misc_com_bottle_01'), mine:countOf('misc_com_bottle_01')
    world.createObject('misc_com_bottle_01', 5):moveInto(into)
    t.after(0.5, function()
        t.is('put in', into:countOf('misc_com_bottle_01'), had + 5)
        into:find('misc_com_bottle_01'):split(2):moveInto(mine)
    end)
    t.after(1.2, function()
        t.is('left', into:countOf('misc_com_bottle_01'), had + 3)
        t.is('taken out', mine:countOf('misc_com_bottle_01'), have + 2)
    end)
end
checks['world-things'] = function(t)
    local player = world.players[1]
    local thing = here(types.Miscellaneous, function(o) return o.enabled end)
    t.yes('a thing', thing)
    local function seen() for _, o in ipairs(player.cell:getAll(types.Miscellaneous)) do if o == thing then return o.enabled end end return false end
    t.is('there', seen(), true)
    thing:setScale(2)
    t.after(0.5, function() t.is('size', thing.scale, 2) thing:setScale(1) thing.enabled = false end)
    t.after(1.2, function() t.is('gone', thing.enabled, false) thing.enabled = true end)
    t.after(1.9, function() t.is('back', seen(), true) end)
    t.is('no such cell', world.getCellByName('there is no such cell'), nil)
    t.is('a cell far off', world.getCellByName('Balmora, Caius Cosades\' House').isExterior, false)
end
checks['world-values'] = function(t)
    local player, vars = world.players[1], world.mwscript.getGlobalVariables()
    t.is('a variable nobody has', vars.ash_there_is_none, nil)
    vars.random100 = 42
    types.Player.setCrimeLevel(player, 75)
    world.setGameTimeScale(60)
    t.after(0.5, function()
        t.is('a bounty', types.Player.getCrimeLevel(player), 75)
        t.is('speed of time', world.getGameTimeScale(), 60)
        types.Player.setCrimeLevel(player, 0)
        world.setGameTimeScale(30)
    end)
    t.after(1.2, function() t.is('no bounty', types.Player.getCrimeLevel(player), 0) t.is('time as before', world.getGameTimeScale(), 30) end)
end
checks['world-moves'] = function(t)
    local player, util = world.players[1], require('openmw.util')
    local who = here(types.NPC, function(o) return o.recordId == 'arrille' end)
    local to = player.position + util.vector3(0, 60, 0)
    who:teleport(player.cell, to)
    world.createObject('misc_com_bottle_01'):teleport(player.cell.id, player.position + util.vector3(30, 0, 10))
    local function bottles() local n = 0 for _, o in ipairs(player.cell:getAll(types.Miscellaneous)) do if o.recordId == 'misc_com_bottle_01' and (o.position - player.position):length() < 90 then n = n + 1 end end return n end
    local had = bottles()
    t.after(0.5, function() t.yes('he is here', (who.position - to):length() < 80) t.is('a bottle', bottles(), had + 1) end)
    who:addScript('scripts/ashtest/custom.lua', {n = 5})
    t.is('a script', who:hasScript('scripts/ashtest/custom.lua'), true)
    t.fails('a script not listed', function() who:addScript('scripts/ashtest/global.lua') end)
end
return {eventHandlers = {AshTravel = function() world.players[1]:teleport("Balmora, Caius Cosades' House", require('openmw.util').vector3(0, 0, 0)) end, AshCheck = require('scripts.ashtest.checklib')(checks), AshTake = function(d) d.what:remove(d.n) end}}
)");
    fs::create_directories(to / "Test Look" / "music" / "Special");
    std::ofstream(to / "Test Look" / "music" / "Special" / "ash_test_quiet.wav", std::ios::binary).write(reinterpret_cast<const char*>(wav.data()), std::streamsize(wav.size()));
    // A picture of sixteen by sixteen in each: one of a land, one of a mod that only brings pictures.
    std::vector<uint8_t> tga(18 + 16 * 16 * 4, 120);
    std::fill(tga.begin(), tga.begin() + 18, uint8_t(0));
    tga[2] = 2; tga[12] = tga[14] = 16; tga[16] = 32; tga[17] = 8;
    for (const fs::path& p : {to / "Test Land" / "00 Core" / "textures" / "ash_test_land.tga", to / "Test Look" / "textures" / "ash_test_look.tga"}) {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(tga.data()), std::streamsize(tga.size()));
    }
    return 0;
}

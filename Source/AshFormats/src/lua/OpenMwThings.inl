// Things, bags, records and numbers of people, as OpenMW's public documentation describes them, by questions to the game (`ask`).
R"lua(
local missing = {}
local function notThere(what)
    if not missing[what] then missing[what] = true ask("log", "warn", "asked for " .. what .. ", which is not there yet") end
    return nil
end
-- A package: what is in it can be read; what is not is told of once and is nothing, so that a mod may ask whether it is there.
local function package_(name, t)
    return setmetatable({}, {__index = function(_, k) local v = t[k] if v == nil then return notThere(name .. "." .. tostring(k)) end return v end,
        __newindex = function() error(name .. " can only be read", 2) end, __pairs = function() return next, t, nil end, __metatable = false})
end
local function split(s) local r = {} if s then for l in s:gmatch("[^\n]+") do r[#r + 1] = l end end return r end

-- What changes the world waits until all scripts of this frame have run.
local later = {}
local function put(...) later[#later + 1] = {n = select("#", ...), ...} end

-- ---- Things. Who holds the same key holds the same table. ----
local things = setmetatable({}, {__mode = "v"})
local keys = setmetatable({}, {__mode = "k"})
local Thing = {}
local context  -- of the script that runs now: "global", "player", "local", "menu"
local myKey    -- whose script it is
keyOf = function(t) return keys[t] end
objectOf = function(key)
    if key == nil or key == "" then return nil end
    local t = things[key]
    if not t then
        t = setmetatable({}, Thing)
        things[key] = t
        keys[t] = key
    end
    return t
end
local function need(o, what) local k = keys[o] if not k then error((what or "this") .. " needs an object, and got " .. tostring(o), 3) end return k end
local function list(l)
    local t = setmetatable({}, {__index = l, __len = function() return #l end, __pairs = function() return ipairs(l) end, __ipairs = function() return ipairs(l) end,
        __newindex = function() error("this list can only be read", 2) end, __metatable = false})
    return t
end
local function objects(s) local r = split(s) for i = 1, #r do r[i] = objectOf(r[i]) end return list(r) end
local function global_(what) if context ~= "global" then error(what .. " is for global scripts", 3) end end
local function mine(o, what) local k = need(o, what) if context ~= "global" and k ~= myKey then error(what .. " is for global scripts, or for one's own", 3) end return k end

-- Places
local cells, cellFacts = {}, {}  -- what is known of each is kept apart, so that nobody writes into it
local Cell = {}
local function cellOf(name)
    if not name then return nil end
    local c = cells[name]
    if not c then
        local out, x, y, sky, water, region, level = ask("cell", name)
        c = setmetatable({}, Cell)
        cellFacts[c] = {id = name, name = ask("cellname", name) or (out ~= true and name or ""), isExterior = out == true, gridX = x or 0, gridY = y or 0, hasSky = sky == true,
            hasWater = water == true, region = region, waterLevel = level, worldSpaceId = out == true and "sys::default" or name}
        cells[name] = c
    end
    return c
end
local typeOf, types
Cell.__index = function(c, k)
    local fact = cellFacts[c][k]
    if fact ~= nil then return fact end
    if k == "displayName" then return c.name ~= "" and c.name or c.region or "" end
    if k == "isQuasiExterior" then return c.hasSky and not c.isExterior end
    if k == "hasTag" then return function(_, tag) return tag == "QuasiExterior" and c.hasSky and not c.isExterior or tag == "NoSleep" and ask("nosleep", c.id) == true end end
    if k == "isInSameSpace" then return function(_, o) local other = o.cell return other ~= nil and (other == c or (other.isExterior and c.isExterior)) end end
    if k == "getAll" then return function(_, kind) global_("cell:getAll") return objects(ask("here", c.id, kind and types.__name(kind) or nil)) end end
    return nil
end
Cell.__newindex = function() error("a cell can only be read", 2) end
Cell.__tostring = function(c) return "Cell(" .. c.displayName .. ")" end
Cell.__metatable = false

-- Bags
local Bag = {}
local bagMeta = {__index = Bag, __metatable = false, __tostring = function() return "Inventory" end}
local function bagOf(key) return setmetatable({key = key}, bagMeta) end
function Bag:getAll(kind)
    local want = kind and types.__name(kind)
    local r = {}
    for _, id in ipairs(split(ask("bag", self.key))) do
        if not want or want == "Item" or ask("kind", id) == want then r[#r + 1] = objectOf("item|" .. self.key .. "|" .. id) end
    end
    return list(r)
end
function Bag:findAll(id)
    local r = {}
    id = id:lower()
    for _, have in ipairs(split(ask("bag", self.key))) do if have == id or have:match("^(.-)#") == id then r[#r + 1] = objectOf("item|" .. self.key .. "|" .. have) end end
    return list(r)
end
function Bag:find(id) return self:findAll(id)[1] end
function Bag:countOf(id) return ask("count", self.key, id:lower()) or 0 end
function Bag:isResolved() return true end
function Bag:resolve() end

local function itemKey(key) return key:match("^item|(.-)|(.*)$") end
local function turning(x, y, z) return transform.rotateZ(z or 0) * transform.rotateY(y or 0) * transform.rotateX(x or 0) end
local owner = {__index = function(t, k)
        local who, faction, rank = ask("owner", rawget(t, 1))
        return k == "recordId" and who or k == "factionId" and faction or k == "factionRank" and rank or nil
    end, __newindex = function() error("owners cannot be changed yet", 2) end, __metatable = false}
local fields = {
    id = function(k) return k end,
    recordId = function(k) local _, id = itemKey(k) if id then return id:match("^(.-)#") or id end return ask("record", k) end,
    type = function(k) return typeOf(k) end,
    count = function(k) local holder, id = itemKey(k) if holder then return ask("count", holder, id) or 0 end return ask("amount", k) or 1 end,
    position = function(k) if itemKey(k) then return nil end return vec3(ask("position", k)) end,
    rotation = function(k) if itemKey(k) then return transform.identity end return turning(ask("rotation", k)) end,
    scale = function(k) return ask("scale", k) or 1 end,
    cell = function(k) if itemKey(k) then return nil end return cellOf(ask("cellof", k)) end,
    enabled = function(k) return ask("enabled", k) ~= false end,
    parentContainer = function(k) return objectOf((itemKey(k))) end,
    contentFile = function(k) return ask("file", k) end,
    startingPosition = function(k) return vec3(ask("started", k)) end,
    owner = function(k) return setmetatable({k}, owner) end,
}
local methods = {}
function methods:isValid() local k = need(self) local holder, id = itemKey(k) if holder then return (ask("count", holder, id) or 0) > 0 end return ask("valid", k) == true end
function methods:setScale(s) global_("setScale") put("setscale", need(self), s) end
function methods:activateBy(who) put("activate", need(self), need(who)) end
function methods:remove(n) global_("remove") put("remove", need(self), n or self.count) end
function methods:split(n) global_("split") return objectOf("part|" .. n .. "|" .. need(self)) end
function methods:moveInto(dest)
    global_("moveInto")
    put("moveinto", need(self), keys[dest] or dest.key)
end
function methods:teleport(where, position, options)
    global_("teleport")
    local z = 0
    if options then
        local r = options.rotation or (options.__trans == nil and getmetatable(options) == Trans and options)
        if r then z = r.getYaw and r:getYaw() or r.z or 0 end
    end
    local cell = type(where) == "string" and where or where.isExterior and "" or where.id
    put("teleport", need(self), cell:lower(), position.x, position.y, position.z, options and z or nil, options ~= nil and options.onGround == true)
end
local addScript, scriptsOf  -- with the scripts
function methods:addScript(path, data) global_("addScript") addScript(need(self), path, data) end
function methods:hasScript(path) global_("hasScript") return scriptsOf(need(self), path) ~= nil end
function methods:removeScript(path) global_("removeScript") scriptsOf(need(self), path, true) end
Thing.__index = function(t, k)
    local f = fields[k]
    if f then return f(keys[t]) end
    if methods[k] then return methods[k] end
    return notThere("object." .. tostring(k))
end
Thing.__newindex = function(t, k, v)
    if k == "enabled" then global_("enabled") put("enable", keys[t], v == true) return end
    error("'" .. tostring(k) .. "' of an object cannot be set", 2)
end
Thing.__tostring = function(t) return "object " .. tostring(keys[t]) end
Thing.__metatable = false
)lua"
R"lua(
-- ---- Records ----
local records = {}
local Record = {}
local function withEffects(r)
    for k, v in pairs(r) do  -- lists come as lines, maps as lines of name|number
        if type(k) == "string" and k:sub(1, 1) == "@" then r[k] = nil r[k:sub(2)] = readOnly(split(v)) return withEffects(r) end
        if type(k) == "string" and k:sub(1, 1) == "#" then
            local m = {}
            for _, l in ipairs(split(v)) do local n, x = l:match("^(.*)|(.-)$") m[tonumber(n) or n] = tonumber(x) end
            r[k] = nil r[k:sub(2)] = readOnly(m)
            return withEffects(r)
        end
    end
    if type(r.ranks) == "string" then
        local l = {}
        for i, line in ipairs(split(r.ranks)) do
            local n, a, b, first, other, rep = line:match("^(.-)|(.-)|(.-)|(.-)|(.-)|(.*)$")
            l[i] = readOnly{name = n, attributeValues = readOnly{tonumber(a), tonumber(b)}, primarySkillValue = tonumber(first), favouredSkillValue = tonumber(other), factionReputation = tonumber(rep), factionReaction = tonumber(rep)}
        end
        r.ranks = list(l)
    end
    if type(r.effects) == "string" then
        local l = {}
        for i, line in ipairs(split(r.effects)) do
            local id, attribute, skill, range, area, duration, low, high = line:match("^(.-)|(.-)|(.-)|(.-)|(.-)|(.-)|(.-)|(.*)$")
            l[i] = readOnly{id = id, affectedAttribute = attribute ~= "" and attribute or nil, affectedSkill = skill ~= "" and skill or nil, range = tonumber(range), area = tonumber(area),
                duration = tonumber(duration), magnitudeMin = tonumber(low), magnitudeMax = tonumber(high), index = i - 1}
        end
        r.effects = list(l)
    end
    return r
end
local function recordOf(kind, id)
    if type(id) == "table" then
        if not keys[id] then return id end  -- a record already
        id = id.recordId
    end
    if not id then return nil end
    id = id:lower()
    local key = kind .. "|" .. id
    local r = records[key]
    if r == nil then
        local a = {ask("fields", kind, id)}
        r = false
        if #a > 0 then
            r = {id = id}
            for i = 1, #a, 2 do r[a[i]] = a[i + 1] end
            if r.colorR then r.color = color.rgb(r.colorR, r.colorG, r.colorB) end
            r = readOnly(withEffects(r))
        end
        records[key] = r
    end
    return r or nil
end
local function recordsOf(kind)
    local ids
    local function all() ids = ids or split(ask("ids", kind)) return ids end
    return setmetatable({}, {__len = function() return #all() end, __metatable = false,
        __index = function(_, k) if type(k) == "number" then return recordOf(kind, all()[k]) end return recordOf(kind, k) end,
        __pairs = function() local i = 0 return function() i = i + 1 local id = all()[i] if id then return i, recordOf(kind, id) end end end,
        __ipairs = function() local i = 0 return function() i = i + 1 local id = all()[i] if id then return i, recordOf(kind, id) end end end})
end

-- ---- Numbers of people ----
local function stat(name, settable)
    return function(o)
        local k = need(o, name)
        return setmetatable({}, {__metatable = false,
            __index = function(_, f)
                local base, modified, modifier, damage, progress = ask("stat", k, name)
                if f == "base" then return base elseif f == "current" or f == "modified" then return modified elseif f == "modifier" then return modifier or 0
                elseif f == "damage" then return damage or 0 elseif f == "progress" then return progress or 0 end
                return notThere("stat." .. tostring(f))
            end,
            __newindex = function(_, f, v)
                if context ~= "global" and k ~= myKey then error("a local script changes only its own numbers", 2) end
                if type(v) ~= "number" then error("a number is needed", 2) end
                if f == "modified" then error("'modified' follows from the others", 2) end
                ask("setstat", k, name, f, v)
            end})
    end
end
local function stats(names) local t = {} for _, n in ipairs(names) do t[n] = stat(n) end return readOnly(t) end
local attributes = stats{"strength", "intelligence", "willpower", "agility", "speed", "endurance", "personality", "luck"}
local skills = stats{"acrobatics", "alchemy", "alteration", "armorer", "athletics", "axe", "block", "bluntweapon", "conjuration", "destruction", "enchant", "handtohand", "heavyarmor", "illusion",
    "lightarmor", "longblade", "marksman", "mediumarmor", "mercantile", "mysticism", "restoration", "security", "shortblade", "sneak", "spear", "speechcraft", "unarmored"}
local dynamic = stats{"health", "magicka", "fatigue"}
local ai = stats{"alarm", "fight", "flee", "hello"}
local actorStats = readOnly{attributes = attributes, skills = skills, dynamic = dynamic, ai = ai, level = stat("level"), reputation = stat("reputation")}

-- ---- Kinds ----
local SLOT = readOnly{Helmet = 0, Cuirass = 1, Greaves = 2, LeftPauldron = 3, RightPauldron = 4, LeftGauntlet = 5, RightGauntlet = 6, Boots = 7, Shirt = 8, Pants = 9, Skirt = 10, Robe = 11,
    LeftRing = 12, RightRing = 13, Amulet = 14, Belt = 15, CarriedRight = 16, CarriedLeft = 17, Ammunition = 18}
local kindNames = setmetatable({}, {__mode = "k"})
local people = {NPC = true, Creature = true, Player = true}
local ofItem = {Weapon = true, Armor = true, Clothing = true, Light = true, Book = true, Potion = true, Ingredient = true, Apparatus = true, Lockpick = true, Probe = true, Repair = true, Miscellaneous = true}
types = {}
types.__name = function(kind) return kindNames[kind] or error("this is no type", 3) end
local function kindOf(key) local _, id = itemKey(key) if id then return ask("kind", id) end return ask("kindof", key) end
local function define(name, base, t)
    t.objectIsInstance = function(o)
        local k = keys[o]
        if not k then return false end
        local is = kindOf(k)
        return is == name or (name == "Actor" and people[is]) or (name == "Item" and ofItem[is]) or (name == "NPC" and is == "Player") or (name == "Lockable" and (is == "Door" or is == "Container")) or false
    end
    t.baseType = base
    local p = package_("types." .. name, t)
    kindNames[p] = name
    types[name] = p
    return p
end
local function recorded(name, t)
    local kind = name == "Player" and "NPC" or name
    t.record = function(o) return recordOf(kind, o) end
    t.records = recordsOf(kind)
    t.createRecordDraft = function() error("records cannot be made yet", 2) end
    return t
end
local actor = {
    EQUIPMENT_SLOT = SLOT, STANCE = readOnly{Nothing = 0, Weapon = 1, Spell = 2}, stats = actorStats,
    inventory = function(o) return bagOf(need(o, "inventory")) end,
    getEquipment = function(o, slot)
        local k = need(o, "getEquipment")
        if slot then local id = ask("worn", k, slot) return id and objectOf("item|" .. k .. "|" .. id) or nil end
        local r = {}
        for s = 0, 18 do local id = ask("worn", k, s) if id then r[s] = objectOf("item|" .. k .. "|" .. id) end end
        return r
    end,
    setEquipment = function(o, worn)
        local k = need(o, "setEquipment")
        if k ~= myKey then error("setEquipment is for one's own", 2) end
        local a = {}
        for s, what in pairs(worn) do
            local id = what
            if type(what) == "table" then local _, i = itemKey(need(what, "setEquipment")) id = i or what.recordId end
            a[#a + 1] = s
            a[#a + 1] = id
        end
        put("wear", k, unpack(a))
    end,
    hasEquipped = function(o, item)
        local k = need(o, "hasEquipped")
        local _, id = itemKey(need(item, "hasEquipped"))
        for s = 0, 18 do if id and ask("worn", k, s) == id then return true end end
        return false
    end,
    getStance = function(o) return ask("stance", need(o, "getStance")) or 0 end,
    setStance = function(o, s) local k = need(o, "setStance") if k ~= myKey then error("setStance is for one's own", 2) end put("setstance", k, s) end,
    isDead = function(o) return ask("dead", need(o, "isDead")) == true end,
    isDeathFinished = function(o) return ask("dead", need(o, "isDeathFinished")) == true end,
    canMove = function(o) return ask("canmove", need(o, "canMove")) ~= false end,
    isOnGround = function(o) return ask("onground", need(o, "isOnGround")) ~= false end,
    isSwimming = function(o) return ask("swims", need(o, "isSwimming")) == true end,
    getRunSpeed = function(o) return ask("speed", need(o), "run") or 0 end,
    getWalkSpeed = function(o) return ask("speed", need(o), "walk") or 0 end,
    getCurrentSpeed = function(o) return ask("speed", need(o), "now") or 0 end,
    getEncumbrance = function(o) return (ask("burden", need(o))) or 0 end,
    getCapacity = function(o) local _, most = ask("burden", need(o)) return most or 0 end,
    isInActorsProcessingRange = function(o) return ask("valid", need(o)) == true end,
    activeEffects = function(o)
        local k = need(o, "activeEffects")
        local function effect(id, extra) local m = ask("effect", k, id:lower(), extra) or 0 return readOnly{id = id, magnitude = m, magnitudeBase = m, magnitudeModifier = 0, affectedAttribute = extra, affectedSkill = extra} end
        return package_("activeEffects", {getEffect = function(_, id, extra) return effect(id, extra) end})
    end,
    spells = function(o)
        local k = need(o, "spells")
        local l = split(ask("spells", k))
        for i = 1, #l do l[i] = recordOf("Spell", l[i]) end
        return setmetatable({}, {__len = function() return #l end, __metatable = false, __pairs = function() return ipairs(l) end, __ipairs = function() return ipairs(l) end,
            __index = function(_, i)
                if type(i) == "number" then return l[i] end
                if i == "add" then return function(_, s) mine(o, "spells:add") put("learn", k, type(s) == "table" and s.id or s, true) end end
                if i == "remove" then return function(_, s) mine(o, "spells:remove") put("learn", k, type(s) == "table" and s.id or s, false) end end
                for _, s in ipairs(l) do if s.id == i then return s end end
            end})
    end,
    getSelectedSpell = function(o) return recordOf("Spell", ask("spell", need(o))) end,
}
-- As they were called in 0.48, and still are by mods.
actor.equipment, actor.isEquipped, actor.stance, actor.runSpeed, actor.walkSpeed, actor.currentSpeed = actor.getEquipment, actor.hasEquipped, actor.getStance, actor.getRunSpeed, actor.getWalkSpeed, actor.getCurrentSpeed
local function extend(base, t) for k, v in pairs(base) do if t[k] == nil then t[k] = v end end return t end
define("Actor", nil, actor)
local npc = extend(actor, {
    getDisposition = function(o) return ask("opinion", need(o)) or 0 end,
    getFactionRank = function(o, f) return ask("rank", need(o), f:lower()) or 0 end,
    getFactions = function(o) return split(ask("factions", need(o))) end,
    isExpelled = function(o, f) return ask("expelled", need(o), f:lower()) == true end,
    getFactionReputation = function(o, f) local _, r = ask("rank", need(o), f:lower()) return r or 0 end,
    setFactionRank = function(o, f, n) put("faction", mine(o, "setFactionRank"), f:lower(), "rank", n) end,
    modifyFactionRank = function(o, f, n) put("faction", mine(o, "modifyFactionRank"), f:lower(), "rank+", n) end,
    setFactionReputation = function(o, f, n) put("faction", mine(o, "setFactionReputation"), f:lower(), "reputation", n) end,
    modifyFactionReputation = function(o, f, n) put("faction", mine(o, "modifyFactionReputation"), f:lower(), "reputation+", n) end,
    joinFaction = function(o, f) put("faction", mine(o, "joinFaction"), f:lower(), "join", 1) end,
    leaveFaction = function(o, f) put("faction", mine(o, "leaveFaction"), f:lower(), "rank", 0) end,
    expel = function(o, f) put("faction", mine(o, "expel"), f:lower(), "expelled", 1) end,
    clearExpelled = function(o, f) put("faction", mine(o, "clearExpelled"), f:lower(), "expelled", 0) end,
    classes = package_("types.NPC.classes", {records = recordsOf("Class"), record = function(id) return recordOf("Class", id) end}),
    races = package_("types.NPC.races", {records = recordsOf("Race"), record = function(id) return recordOf("Race", id) end}),
    isWerewolf = function(o) return ask("werewolf", need(o)) == true end,
})
define("NPC", types.Actor, recorded("NPC", npc))
define("Creature", types.Actor, recorded("Creature", extend(actor, {TYPE = readOnly{Creatures = 0, Daedra = 1, Undead = 2, Humanoid = 3}})))
)lua"
R"lua(
define("Player", types.NPC, recorded("Player", extend(npc, {
    getCrimeLevel = function() return ask("bounty") or 0 end,
    setCrimeLevel = function(_, n) global_("setCrimeLevel") put("setbounty", n) end,
    isCharGenFinished = function() return ask("born") == true end,
    isTeleportingEnabled = function() return true end,
    getControlSwitch = function(_, which) return ask("control", which) ~= false end,
    setControlSwitch = function(_, which, on) put("setcontrol", which, on == true) end,
    CONTROL_SWITCH = readOnly{Controls = "playercontrols", Fighting = "playerfighting", Jumping = "playerjumping", Looking = "playerlooking", Magic = "playermagic", VanityMode = "vanitymode", ViewMode = "playerviewswitch"},
    addTopic = function(_, id) put("topic", id) end,
    sendMenuEvent = function(_, name, data) P.send("menu", name, data) end,
    quests = function()
        return setmetatable({}, {__metatable = false, __index = function(_, id)
            local stage, finished = ask("quest", id:lower())
            return setmetatable({id = id, stage = stage or 0, started = (stage or 0) > 0, finished = finished == true}, {__index = {addJournalEntry = function(_, n) put("journal", id:lower(), n) end}})
        end})
    end,
})))
local item = {
    isCarriable = function(o) local k = kindOf(need(o)) if k == "Light" then return recordOf("Light", o).isCarriable end return ofItem[k] == true end,
    isRestocking = function() return false end,
    itemData = function(o)
        local k = need(o, "itemData")
        return setmetatable({}, {__metatable = false, __index = function(_, f)
                local condition, charge, soul = ask("itemdata", k)
                return f == "condition" and condition or f == "enchantmentCharge" and charge or f == "soul" and soul or nil
            end, __newindex = function(_, f, v) put("setitemdata", k, f, v) end})
    end,
}
item.getEnchantmentCharge = function(o) return item.itemData(o).enchantmentCharge end
define("Item", nil, item)
define("Weapon", types.Item, recorded("Weapon", {TYPE = readOnly{ShortBladeOneHand = 0, LongBladeOneHand = 1, LongBladeTwoHand = 2, BluntOneHand = 3, BluntTwoClose = 4, BluntTwoWide = 5, SpearTwoWide = 6,
    AxeOneHand = 7, AxeTwoHand = 8, MarksmanBow = 9, MarksmanCrossbow = 10, MarksmanThrown = 11, Arrow = 12, Bolt = 13}}))
define("Armor", types.Item, recorded("Armor", {TYPE = readOnly{Helmet = 0, Cuirass = 1, LPauldron = 2, RPauldron = 3, Greaves = 4, Boots = 5, LGauntlet = 6, RGauntlet = 7, Shield = 8, LBracer = 9, RBracer = 10}}))
define("Clothing", types.Item, recorded("Clothing", {TYPE = readOnly{Pants = 0, Shoes = 1, Shirt = 2, Belt = 3, Robe = 4, RGlove = 5, LGlove = 6, Skirt = 7, Ring = 8, Amulet = 9}}))
define("Apparatus", types.Item, recorded("Apparatus", {TYPE = readOnly{MortarPestle = 0, Alembic = 1, Calcinator = 2, Retort = 3}}))
for _, name in ipairs{"Light", "Book", "Potion", "Ingredient", "Lockpick", "Probe", "Repair", "Miscellaneous"} do define(name, types.Item, recorded(name, {})) end
local lockable = {
    isLocked = function(o) return (ask("lock", need(o)) or 0) > 0 end,
    getLockLevel = function(o) return ask("lock", need(o)) or 0 end,
    lock = function(o, n) global_("lock") put("setlock", need(o), n or 1) end,
    unlock = function(o) global_("unlock") put("setlock", need(o), 0) end,
    getTrapSpell = function(o) local _, trap = ask("lock", need(o)) return trap and recordOf("Spell", trap) or nil end,
}
define("Lockable", nil, lockable)
define("Container", types.Lockable, recorded("Container", extend(lockable, {inventory = function(o) return bagOf(need(o)) end, content = function(o) return bagOf(need(o)) end})))
define("Door", types.Lockable, recorded("Door", extend(lockable, {
    isTeleport = function(o) return ask("leads", need(o)) ~= nil end,
    destCell = function(o) return cellOf((ask("leads", need(o)))) end,
    destPosition = function(o) local _, x, y, z = ask("leads", need(o)) return x and vec3(x, y, z) or nil end,
})))
define("Activator", nil, recorded("Activator", {}))
define("Static", nil, recorded("Static", {}))
types.LOCKABLE, types.PLAYER = types.Lockable, types.Player
typeOf = function(key) local k = kindOf(key) return k and types[k] or nil end
)lua"

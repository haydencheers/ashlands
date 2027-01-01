// Scripts, where each of them lives, their packages, events, timers, what is kept, and settings, as OpenMW's public documentation describes them.
R"lua(
-- ---- Where scripts live: the world ("global"), the menus ("menu"), or a thing, by its key ----
local places = {}          -- name -> {name, context, scripts, faces (interfaces), active}
local order = {}           -- the things', as they came
local events, nextEvents = {}, {}
local clock = {sim = 0, real = 0}
local now                  -- the script that runs
local off = {}             -- path -> why it is switched off
local errors = {}
local listed = {}          -- {flags = {..}, path = ..}
local running = false

local function placeOf(name) return places[name] end
-- Runs something of a script: nobody else is hurt when it goes wrong.
local function guard(script, f, ...)
    if off[script.path] then return nil end
    local was, wasContext, wasKey = now, context, myKey
    now, context, myKey = script, script.place.context, script.place.key
    local ok, a, b = pcall(f, ...)
    now, context, myKey = was, wasContext, wasKey
    if ok then return a, b end
    local e = errors[script.path] or {n = 0, from = clock.real}
    if clock.real - e.from > 60 then e.n, e.from = 0, clock.real end
    e.n = e.n + 1
    errors[script.path] = e
    ask("log", "error", script.path .. ": " .. tostring(a))
    if e.n >= 5 then off[script.path] = tostring(a) ask("off", script.path, tostring(a)) end
    return nil
end
-- After a program was cut off for its time: whose was it?
serve("cut", function(why)
    local s = now
    now, context, myKey = nil, nil, nil
    if s then off[s.path] = why ask("off", s.path, why) end
end)

local function send(place, name, data) nextEvents[#nextEvents + 1] = {place, name, pack(data)} end
P.send = send
function methods:sendEvent(name, data) send(need(self), name, data) end

-- ---- What is kept: sections of values ----
local LIFE = readOnly{Persistent = 0, GameSession = 1, Temporary = 2}
local sections = {global = {}, player = {}}
local changedStore = {}
local function section(where, name, mayWrite)
    local all = sections[where]
    local s = all[name]
    if not s then
        s = {values = {}, life = 0, heard = {}}
        all[name] = s
    end
    local function tell(key)
        changedStore[where] = true
        for i = 1, #s.heard do local h = s.heard[i] guard(h[1], h[2], name, key) end
    end
    local function writing() if not mayWrite then error("this is kept by global scripts: others only read it", 3) end end
    local m = {}
    function m:get(k) local v = s.values[k] if v == nil then return nil end return parse(v, true) end
    function m:getCopy(k) local v = s.values[k] if v == nil then return nil end return parse(v) end
    function m:set(k, v)
        writing()
        local p = v ~= nil and pack(v) or nil
        if s.values[k] == p then return end
        s.values[k] = p
        tell(k)
    end
    function m:asTable() local r = {} for k, v in pairs(s.values) do r[k] = parse(v) end return r end
    function m:reset(t) writing() s.values = {} for k, v in pairs(t or {}) do s.values[k] = pack(v) end tell(nil) end
    function m:subscribe(f) s.heard[#s.heard + 1] = {now, f} end
    function m:setLifeTime(n) writing() s.life = n changedStore[where] = true end
    function m:removeOnExit() m:setLifeTime(2) end
    return setmetatable({}, {__index = m, __newindex = function() error("use set", 2) end, __metatable = false})
end
local function sectionsText(where, life)
    local r = {}
    for name, s in pairs(sections[where]) do if s.life == life and next(s.values) ~= nil then r[name] = s.values end end
    return pack(r)
end
local function sectionsFrom(where, text, life)
    for name, values in pairs(text and text ~= "" and parse(text) or {}) do sections[where][name] = {values = values, life = life, heard = {}} end
end

-- ---- Texts in other words: l10n/<context>/en.yaml, of which the plain lines are read ----
local texts = {}
local function l10n(name)
    local t = texts[name]
    if not t then
        t = {}
        texts[name] = t
        local file = ask("read", "l10n/" .. name .. "/en.yaml")
        local last
        for line in ((file or "") .. "\n"):gmatch("(.-)\r?\n") do
            local key, value = line:match("^([^%s#:][^:]-)%s*:%s*(.-)%s*$")
            if not key then key, value = line:match('^"(.-)"%s*:%s*(.-)%s*$') end
            if key then
                key = key:gsub('^"(.*)"$', "%1"):gsub("^'(.*)'$", "%1")
                if value == "|" or value == ">" or value == "|-" or value == ">-" then last = key t[key] = ""
                else
                    last = nil
                    t[key] = (value:match('^"(.*)"') or value:match("^'(.*)'") or value:gsub("%s+#.*$", "")):gsub('\\n', "\n"):gsub('\\"', '"')
                end
            elseif last and line:find("^%s") then
                t[last] = t[last] .. (t[last] ~= "" and "\n" or "") .. line:gsub("^%s+", "")
            end
        end
    end
    return function(key, args)
        local s = t[key] or tostring(key)
        if type(args) == "table" then s = s:gsub("{%s*([%w_]+)[^}]*}", function(k) local v = args[k] if v ~= nil then return tostring(v) end end) end
        return s
    end
end

-- ---- Settings: pages, groups, and where their values are kept ----
local pages, groups, pageOrder, groupOrder = {}, {}, {}, {}
local function settingsFace(where)
    local f = {version = 0}
    function f.registerPage(o) if not pages[o.key] then pageOrder[#pageOrder + 1] = o.key end pages[o.key] = {key = o.key, l10n = o.l10n, name = o.name, description = o.description} end
    function f.registerGroup(o)
        local kept = section(where, o.key, true)
        sections[where][o.key].life = o.permanentStorage and 0 or 1
        local list_ = {}
        for i, s in ipairs(o.settings) do
            list_[i] = {key = s.key, renderer = s.renderer, name = s.name, description = s.description, default = s.default, argument = s.argument or {}}
            if kept:get(s.key) == nil and s.default ~= nil then kept:set(s.key, s.default) end
        end
        local id = where .. "|" .. o.key
        if not groups[id] then groupOrder[#groupOrder + 1] = id end
        groups[id] = {key = o.key, page = o.page, l10n = o.l10n, name = o.name, order = o.order or 0, settings = list_, where = where, kept = kept}
    end
    function f.updateRendererArgument(group, key, argument)
        local g = groups[where .. "|" .. group]
        for _, s in ipairs(g and g.settings or {}) do if s.key == key then s.argument = argument end end
    end
    function f.registerRenderer() notThere("Settings.registerRenderer: a setting drawn by a mod is shown as plain text") end
    return f
end
local bindingShown, bindingSet  -- with the keys, below
local function shown(s, g, v)
    if s.renderer == "inputBinding" then return bindingShown(s, v) end
    if type(v) == "table" then local n = {} for k, x in pairs(v) do n[#n + 1] = tostring(type(x) == "string" and x or k) end return #n > 0 and concat(n, ", ") or "-" end
    if type(v) == "boolean" then
        local t = l10n(s.argument.l10n or "Interface")
        return t(v and (s.argument.trueLabel or "Yes") or (s.argument.falseLabel or "No"))
    end
    if s.renderer == "select" then return l10n(s.argument.l10n or g.l10n)(tostring(v)) end
    return v == nil and "-" or tostring(v)
end
-- For the window: one row each, as text with tabs: group id, setting, kind, page's name, group's name, name, value, description
serve("settings", function()
    local r = {}
    table.sort(groupOrder, function(a, b) local x, y = groups[a], groups[b] if x.order ~= y.order then return x.order < y.order end return x.key < y.key end)
    for _, page in ipairs(pageOrder) do
        local p = pages[page]
        for _, id in ipairs(groupOrder) do
            local g = groups[id]
            if g.page == page then
                for _, s in ipairs(g.settings) do
                    local t = l10n(g.l10n)
                    local row = {id, s.key, s.renderer, l10n(p.l10n)(p.name), t(g.name), t(s.name or s.key), shown(s, g, g.kept:get(s.key)), s.description and t(s.description) or ""}
                    for i = 1, #row do row[i] = row[i]:gsub("[\t\n]", " ") end
                    r[#r + 1] = concat(row, "\t")
                end
            end
        end
    end
    return concat(r, "\n")
end)
-- Pressed: on to the next value; or the text typed in.
serve("set", function(id, key, typed)
    local g = groups[id]
    for _, s in ipairs(g and g.settings or {}) do
        if s.key == key then
            local v = g.kept:get(key)
            if s.argument.disabled then return end
            if s.renderer == "inputBinding" then bindingSet(s, g.kept, typed) return end
            if s.renderer == "checkbox" then v = not v
            elseif s.renderer == "select" then
                local items = s.argument.items or {}
                local at = 0
                for i, x in ipairs(items) do if x == v then at = i end end
                v = items[at % #items + 1]
            elseif s.renderer == "number" then
                local n = tonumber(typed)
                if not n then return end
                if s.argument.integer then n = util.round(n) end
                if s.argument.min then n = max(n, s.argument.min) end
                if s.argument.max then n = min(n, s.argument.max) end
                v = n
            elseif type(v) == "number" and tonumber(typed) then v = tonumber(typed)
            elseif type(v) == "table" then return
            elseif typed then v = typed else return end
            g.kept:set(key, v)
        end
    end
end)
)lua"
R"lua(
-- ---- Keys ----
local KEY = {A = 4, Enter = 40, Escape = 41, Backspace = 42, Tab = 43, Space = 44, Minus = 45, Equals = 46, LeftBracket = 47, RightBracket = 48, BackSlash = 49, Semicolon = 51, Apostrophe = 52,
    Comma = 54, Period = 55, Slash = 56, CapsLock = 57, PrintScreen = 70, ScrollLock = 71, Pause = 72, Insert = 73, Home = 74, PageUp = 75, Delete = 76, End = 77, PageDown = 78, RightArrow = 79,
    LeftArrow = 80, DownArrow = 81, UpArrow = 82, NumLock = 83, NP_Divide = 84, NP_Multiply = 85, NP_Minus = 86, NP_Plus = 87, NP_Enter = 88, NP_0 = 98, NP_Delete = 99, LeftCtrl = 224, LeftShift = 225,
    LeftAlt = 226, LeftSuper = 227, RightCtrl = 228, RightShift = 229, RightAlt = 230, RightSuper = 231, _0 = 39}
for i = 0, 25 do KEY[string.char(65 + i)] = 4 + i end
for i = 1, 9 do KEY["_" .. i] = 29 + i KEY["NP_" .. i] = 88 + i end
for i = 1, 12 do KEY["F" .. i] = 57 + i end
local keyNames = {}
for name, code in pairs(KEY) do keyNames[code] = name:gsub("^_", "") end
local BUTTON, AXIS, ACTION = {}, {}, {}
for i, n in ipairs{"A", "B", "X", "Y", "Back", "Guide", "Start", "LeftStick", "RightStick", "LeftShoulder", "RightShoulder", "DPadUp", "DPadDown", "DPadLeft", "DPadRight"} do BUTTON[n] = i - 1 end
for i, n in ipairs{"LeftX", "LeftY", "RightX", "RightY", "TriggerLeft", "TriggerRight"} do AXIS[n] = i - 1 end
local actionNames = {"GameMenu", "Screenshot", "Inventory", "Console", "MoveLeft", "MoveRight", "MoveForward", "MoveBackward", "Activate", "Use", "Jump", "AutoMove", "Rest", "Journal", "Run",
    "CycleSpellLeft", "CycleSpellRight", "CycleWeaponLeft", "CycleWeaponRight", "AlwaysRun", "Sneak", "QuickSave", "QuickLoad", "QuickMenu", "ToggleWeapon", "ToggleSpell", "TogglePOV", "QuickKey1", "QuickKey2",
    "QuickKey3", "QuickKey4", "QuickKey5", "QuickKey6", "QuickKey7", "QuickKey8", "QuickKey9", "QuickKey10", "QuickKeysMenu", "ToggleHUD", "ToggleDebug", "ZoomIn", "ZoomOut"}
for i, n in ipairs(actionNames) do ACTION[n] = i end
local held = {}            -- codes held down
local actions, triggers = {}, {}
local function actionValue(key)
    local a = actions[key]
    if not a then
        if ACTION[key] then return ask("action", key) end
        error("there is no action '" .. tostring(key) .. "'", 3)
    end
    return a.value
end
local function pulled(key)
    local t = triggers[key]
    for i = 1, #(t and t.heard or {}) do guard(t.heard[i][1], t.heard[i][2]) end
end
local function keyEvent(code, symbol)
    return {code = code, symbol = symbol or "", withShift = held[225] or held[229] or false, withCtrl = held[224] or held[228] or false, withAlt = held[226] or held[230] or false, withSuper = held[227] or held[231] or false}
end
local function infos(of)
    return setmetatable({}, {__metatable = false, __index = function(_, k) local a = of()[k] return a and a.info or nil end,
        __pairs = function() local r = {} for k, a in pairs(of()) do r[k] = a.info end return next, r, nil end})
end
local input = {
    KEY = readOnly(KEY), CONTROLLER_BUTTON = readOnly(BUTTON), CONTROLLER_AXIS = readOnly(AXIS), ACTION = readOnly(ACTION), ACTION_TYPE = readOnly{Boolean = "Boolean", Number = "Number", Range = "Range"},
    CONTROL_SWITCH = types.Player.CONTROL_SWITCH,
    isKeyPressed = function(code) return held[code] == true end,
    isShiftPressed = function() return keyEvent(0).withShift end, isCtrlPressed = function() return keyEvent(0).withCtrl end,
    isAltPressed = function() return keyEvent(0).withAlt end, isSuperPressed = function() return keyEvent(0).withSuper end,
    isControllerButtonPressed = function(b) return held["pad" .. b] == true end,
    isMouseButtonPressed = function(b) return held["mouse" .. b] == true end,
    getAxisValue = function(a) return ask("axis", a) or 0 end,
    getMouseMoveX = function() return 0 end, getMouseMoveY = function() return 0 end,
    isIdle = function() return next(held) == nil end,
    getKeyName = function(code) return keyNames[code] or tostring(code) end,
    isActionPressed = function(id) return ask("action", actionNames[id]) == true end,
    getControlSwitch = function(k) return types.Player.getControlSwitch(nil, k) end, setControlSwitch = function(k, v) types.Player.setControlSwitch(nil, k, v) end,
    registerAction = function(o) if actions[o.key] then error("the action '" .. o.key .. "' is there already", 2) end actions[o.key] = {info = o, value = o.defaultValue, binds = {}, heard = {}} end,
    registerActionHandler = function(key, f)
        local a = actions[key]
        if not a and ACTION[key] then a = {own = true, binds = {}, heard = {}, value = false, info = {key = key}} actions[key] = a end
        if not a then error("there is no action '" .. tostring(key) .. "'", 2) end
        a.heard[#a.heard + 1] = {now, f}
    end,
    bindAction = function(key, f, needs) local a = actions[key] if not a then error("there is no action '" .. tostring(key) .. "'", 2) end a.binds[#a.binds + 1] = {now, f, needs or {}} end,
    getBooleanActionValue = actionValue, getNumberActionValue = actionValue, getRangeActionValue = actionValue,
    registerTrigger = function(o) if triggers[o.key] and triggers[o.key].info then error("the trigger '" .. o.key .. "' is there already", 2) end triggers[o.key] = {info = o, heard = triggers[o.key] and triggers[o.key].heard or {}} end,
    registerTriggerHandler = function(key, f)
        local t = triggers[key]
        if not t and ACTION[key] then t = {heard = {}} triggers[key] = t end
        if not t then error("there is no trigger '" .. tostring(key) .. "'", 2) end
        t.heard[#t.heard + 1] = {now, f}
    end,
    activateTrigger = pulled, actions = infos(function() return actions end),
    triggers = infos(function() return triggers end),
}
-- Keys given to mods' actions and triggers. A setting of the kind "inputBinding" holds the name of a binding; the binding itself is kept in the player's
-- section OMWInputBindings as {device, button, type, key}. (Not documented: seen in what a mod kept there. Where a setting holds the name of a key instead,
-- that is taken.) `f` is told of each: its type, its action or trigger, and the code of the key or button.
local function codeOf(name)
    if type(name) ~= "string" then return nil end
    local w = name:lower():gsub("%s+", "")
    for n, code in pairs(KEY) do if n:gsub("^_", ""):lower() == w then return code end end
    for n, b in pairs(BUTTON) do if "pad" .. n:lower() == w then return "pad" .. b end end
    local m = w:match("^mouse(%d)$")
    return m and "mouse" .. m or nil
end
local function codeName(code)
    if type(code) == "number" then return keyNames[code] or tostring(code) end
    for n, b in pairs(BUTTON) do if code == "pad" .. b then return "Pad " .. n end end
    return tostring(code)
end
local function bindings() return section("player", "OMWInputBindings", true) end
local function bindingOf(s, value)
    local b = type(value) == "string" and bindings():getCopy(value) or nil
    if type(b) == "table" then return b.device == "controller" and "pad" .. tostring(b.button) or b.device == "mouse" and "mouse" .. tostring(b.button) or b.button, value end
    return codeOf(value), value
end
local function bound(f)
    -- What the setting says it is for goes before what stands in the binding: a mod may name the binding itself there.
    local told = {}
    for _, id in ipairs(groupOrder) do
        local g = groups[id]
        for _, s in ipairs(g.settings) do
            if s.renderer == "inputBinding" then
                local v = g.kept:get(s.key)
                if type(v) == "string" then
                    told[v] = true
                    f(s.argument.type, s.argument.key, (bindingOf(s, v)))
                end
            end
        end
    end
    for id, b in pairs(bindings():asTable()) do
        if not told[id] and type(b) == "table" and b.key then f(b.type, b.key, (bindingOf(nil, id))) end
    end
end
bindingShown = function(s, v) local code = bindingOf(s, v) return code and codeName(code) or "-" end
bindingSet = function(s, kept, typed)
    local code = codeOf(typed)
    if not code then return end
    local id = kept:get(s.key)
    if type(id) ~= "string" or codeOf(id) then id = s.argument.key or s.key kept:set(s.key, id) end
    local pad = type(code) == "string"
    bindings():set(id, {device = not pad and "keyboard" or code:find("^pad") and "controller" or "mouse", button = pad and tonumber(code:match("%d+$")) or code, type = s.argument.type, key = s.argument.key})
end

)lua"
R"lua(
-- ---- Packages ----
local function timers(kind) return function(_, delay, f, arg)
    local script = now
    script.timers[#script.timers + 1] = {kind = kind, at = (kind == "sim" and clock.sim or kind == "real" and clock.real or ask("gametime")) + delay, name = f.name, arg = pack(arg)}
end end
local function loose(kind) return function(_, delay, f)
    local script = now
    script.timers[#script.timers + 1] = {kind = kind, at = (kind == "sim" and clock.sim or kind == "real" and clock.real or ask("gametime")) + delay, f = f}
end end
local async = {
    callback = function(_, f) return f end,
    registerTimerCallback = function(_, name, f) now.named[name] = f return {name = name} end,
    newSimulationTimer = timers("sim"), newGameTimer = timers("game"), newRealTimeTimer = timers("real"),
    newUnsavableSimulationTimer = loose("sim"), newUnsavableGameTimer = loose("game"), newUnsavableRealTimeTimer = loose("real"),
}
local function gmst(name) return ask("gmst", name) end
local weathers = {}
for i, n in ipairs{"Clear", "Cloudy", "Foggy", "Overcast", "Rain", "Thunderstorm", "Ashstorm", "Blight", "Snow", "Blizzard"} do
    weathers[i] = readOnly{name = n, recordId = n:lower(), scriptId = i - 1, isStorm = i == 7 or i == 8 or i == 10}
end
for i = 1, 10 do weathers[weathers[i].recordId] = weathers[i] end
weathers = readOnly(weathers)
local core = {
    API_REVISION = 76, l10n = l10n,
    quit = function() error("a mod may not end the game", 2) end,
    sendGlobalEvent = function(name, data) send("global", name, data) end,
    getSimulationTime = function() return clock.sim end, getSimulationTimeScale = function() return 1 end,
    getGameTime = function() return ask("gametime") end, getGameTimeScale = function() return ask("timescale") end,
    getRealTime = function() return clock.real end, getRealFrameDuration = function() return clock.frame or 0.016 end,
    isWorldPaused = function() return clock.paused == true end, getGMST = gmst, getGameDifficulty = function() return 0 end,
    contentFiles = package_("core.contentFiles", {list = list(split(ask("files"))), has = function(f) for _, n in ipairs(split(ask("files"))) do if n:lower() == f:lower() then return true end end return false end,
        indexOf = function(f) for i, n in ipairs(split(ask("files"))) do if n:lower() == f:lower() then return i end end end}),
    sound = package_("core.sound", {isEnabled = function() return true end, playSound3d = function(id, o, opt) put("sound", id:lower(), need(o), opt and opt.volume or 1, opt and opt.pitch or 1) end,
        isSoundPlaying = function() return false end, stopSound3d = function() end, records = recordsOf("Sound")}),
    magic = package_("core.magic", {spells = package_("core.magic.spells", {records = recordsOf("Spell")}), enchantments = package_("core.magic.enchantments", {records = recordsOf("Enchantment")}),
        SPELL_TYPE = readOnly{Spell = 0, Ability = 1, Blight = 2, Disease = 3, Curse = 4, Power = 5}, RANGE = readOnly{Self = 0, Touch = 1, Target = 2},
        ENCHANTMENT_TYPE = readOnly{CastOnce = 0, CastOnStrike = 1, CastOnUse = 2, ConstantEffect = 3},
        EFFECT_TYPE = setmetatable({}, {__index = function(_, k) return tostring(k):lower() end})}),
    factions = package_("core.factions", {records = recordsOf("Faction")}), regions = package_("core.regions", {records = recordsOf("Region")}),
    weather = package_("core.weather", {records = weathers, getCurrent = function() return weathers[(ask("weather") or 0) + 1] end, getNext = function() return nil end, getTransition = function() return 0 end,
        changeWeather = function(region, w) put("weather", type(region) == "table" and region.id or region:lower(), type(w) == "table" and w.scriptId or weathers[w] and weathers[w].scriptId or tonumber(w)) end}),
    stats = package_("core.stats", {Skill = package_("core.stats.Skill", {records = recordsOf("Skill"), record = function(id) return recordOf("Skill", id) end}),
        Attribute = package_("core.stats.Attribute", {records = recordsOf("Attribute"), record = function(id) return recordOf("Attribute", id) end})}),
}
local world = {
    mwscript = package_("world.mwscript", {getGlobalVariables = function()
        return setmetatable({}, {__index = function(_, k) return ask("global", k:lower()) end, __newindex = function(_, k, v) put("setglobal", k:lower(), v) end, __metatable = false}) end}),
    createObject = function(id, n) return objectOf("new|" .. (n or 1) .. "|" .. id:lower()) end,
    getCellByName = function(n) return cellOf(ask("findcell", n)) end, getCellById = function(n) return cellOf(ask("findcell", n)) end, getExteriorCell = function(x, y) return cellOf(("%d,%d"):format(x, y)) end,
    getGameTime = core.getGameTime, getGameTimeScale = core.getGameTimeScale, getSimulationTime = core.getSimulationTime, getSimulationTimeScale = core.getSimulationTimeScale, isWorldPaused = core.isWorldPaused,
    setGameTimeScale = function(n) put("settimescale", n) end, advanceTime = function(h) put("advance", h) end,
}
local worldPackage = setmetatable({}, {__metatable = false, __index = function(_, k)
    if k == "players" then return list{objectOf("player")} end
    if k == "activeActors" then return objects(ask("near", "actors")) end
    if world[k] ~= nil then return world[k] end
    return notThere("world." .. tostring(k))
end})
local function rayResult(hit, x, y, z, nx, ny, nz, key) return {hit = hit == true, hitPos = hit and vec3(x, y, z) or nil, hitNormal = hit and vec3(nx, ny, nz) or nil, hitObject = key and objectOf(key) or nil} end
local nearbyPackage = setmetatable({}, {__metatable = false, __index = function(_, k)
    if k == "players" then return list{objectOf("player")} end
    if k == "actors" or k == "items" or k == "containers" or k == "doors" or k == "activators" then return objects(ask("near", k)) end
    if k == "castRay" or k == "castRenderingRay" then return function(a, b) return rayResult(ask("ray", a.x, a.y, a.z, b.x, b.y, b.z)) end end
    if k == "COLLISION_TYPE" then return readOnly{World = 1, Door = 2, Actor = 4, HeightMap = 8, Projectile = 16, Water = 32, Default = 15, AnyPhysical = 63, Camera = 64, VisualOnly = 128} end
    return notThere("nearby." .. tostring(k))
end})
local nothingDrawn = {update = function() end, destroy = function() end, layout = {}}
local ui = package_("ui", {showMessage = function(t) ask("message", tostring(t)) end, printToConsole = function(t) ask("log", "info", tostring(t)) end, updateAll = function() end,
    create = function() notThere("ui.create: windows and bars of mods") return nothingDrawn end, screenSize = function() return vec2(ask("screen")) end,
    TYPE = readOnly{Widget = "Widget", Text = "Text", TextEdit = "TextEdit", Window = "Window", Image = "Image", Flex = "Flex", Container = "Container"},
    ALIGNMENT = readOnly{Start = 0, Center = 1, End = 2}, CONSOLE_COLOR = readOnly{Default = color.rgb(1, 1, 1), Error = color.rgb(1, 0, 0), Success = color.rgb(0, 1, 0), Info = color.rgb(0, 1, 1)},
    content = function(t) return t end, texture = function(t) return t end})
local camera = package_("camera", {MODE = readOnly{Static = 0, FirstPerson = 1, ThirdPerson = 2, Vanity = 3, Preview = 4}, getMode = function() return ask("camera", "mode") end, getYaw = function() return ask("camera", "yaw") end,
    getPitch = function() return ask("camera", "pitch") end, getPosition = function() return vec3(ask("camera", "position")) end, getFieldOfView = function() return ask("camera", "view") end})
local ambient = package_("ambient", {playSound = function(id, o) ask("play", id:lower(), o and o.volume or 1, o and o.pitch or 1) end, isSoundPlaying = function() return false end, stopSound = function() end,
    streamMusic = function(f) put("music", f) end, stopMusic = function() put("music", "") end, isMusicPlaying = function() return true end, say = function(f, t) put("say", f, t or "") end,
    stopSay = function() end, isSayActive = function() return false end, isSoundFilePlaying = function() return false end, stopSoundFile = function() end, playSoundFile = function(f, o) put("playfile", f, o and o.volume or 1, o and o.pitch or 1) end})
local vfs = package_("vfs", {fileExists = function(f) return ask("exists", f) == true end, open = function(f)
    local t = ask("read", f)
    if not t then return nil, "there is no " .. f end
    local at = 1
    return {read = function(_, what) if what == "*all" or what == "*a" then local r = t:sub(at) at = #t + 1 return r end local e = t:find("\n", at, true) if at > #t then return nil end local r = t:sub(at, (e or #t + 1) - 1) at = (e or #t) + 1 return r end,
        lines = function() return t:sub(at):gmatch("([^\n]*)\n?") end, close = function() return true end}
end})
)lua"
R"lua(
local aux = {}
do
local timeKinds = {SimulationTime = "SimulationTime", GameTime = "GameTime", RealTime = "RealTime"}
aux["openmw_aux.time"] = package_("openmw_aux.time", extend(timeKinds, {second = 1, minute = 60, hour = 3600, day = 86400,
    runRepeatedly = function(f, period, o)
        if not (period > 0) then error("the time between must be more than nothing", 2) end
        o = o or {}
        local new = o.type == "GameTime" and async.newUnsavableGameTimer or o.type == "RealTime" and async.newUnsavableRealTimeTimer or async.newUnsavableSimulationTimer
        local goes = true
        local function again() if not goes then return end f() if goes then new(async, period, again) end end
        new(async, o.initialDelay or math.random() * period, again)
        return function() goes = false end
    end, registerTimerCallback = function(n, f) return async:registerTimerCallback(n, f) end,
    newSimulationTimer = function(...) return async:newSimulationTimer(...) end, newGameTimer = function(...) return async:newGameTimer(...) end, newRealTimeTimer = function(...) return async:newRealTimeTimer(...) end}))
local function handlers(l, ...) for i = #l, 1, -1 do if l[i](...) == false then return true end end return false end
aux["openmw_aux.util"] = package_("openmw_aux.util", {
    shallowCopy = function(t) local r = {} for k, v in pairs(t) do r[k] = v end return r end,
    deepToString = function(v, depth) local function f(x, d) if type(x) ~= "table" or keys[x] or getmetatable(x) or d < 0 then return tostring(x) end local r = {} for k, y in pairs(x) do r[#r + 1] = tostring(k) .. " = " .. f(y, d - 1) end return "{ " .. concat(r, ", ") .. " }" end return f(v, depth or 1) end,
    findMinScore = function(l, f) local best, score, at for i = 1, #l do local s = f(l[i]) if s and (not score or s < score) then best, score, at = l[i], s, i end end return best, score, at end,
    mapFilter = function(l, f) local r, s = {}, {} for i = 1, #l do local x = f(l[i]) if x then r[#r + 1], s[#s + 1] = l[i], x end end return r, s end,
    mapFilterSort = function(l, f) local p = {} for i = 1, #l do local x = f(l[i]) if x then p[#p + 1] = {l[i], x, i} end end table.sort(p, function(a, b) if a[2] ~= b[2] then return a[2] < b[2] end return a[3] < b[3] end)
        local r, s = {}, {} for i, x in ipairs(p) do r[i], s[i] = x[1], x[2] end return r, s end,
    random = function(a, b) if b <= a then return a end return math.random(a, b) end,
    callEventHandlers = handlers, callMultipleEventHandlers = function(ls, ...) for _, l in ipairs(ls) do if handlers(l, ...) then return true end end return false end,
})

end

-- Movements: this game has its own, which mods can neither see nor change yet. Asked what plays, nothing does; what they want played is passed over.
local function told(what) return function() notThere(what) end end
local animation = package_("animation", {
    PRIORITY = readOnly{Default = 0, WeaponLowerBody = 1, SneakIdleLowerBody = 2, SwimIdle = 3, Jump = 4, Movement = 5, Hit = 6, Weapon = 7, Block = 8, Knockdown = 9, Torch = 10, Storm = 11, Death = 12, Scripted = 13},
    BLEND_MASK = readOnly{LowerBody = 1, Torso = 2, LeftArm = 4, RightArm = 8, UpperBody = 14, All = 15}, BONE_GROUP = readOnly{LowerBody = 1, Torso = 2, LeftArm = 3, RightArm = 4},
    hasAnimation = function() return true end, hasGroup = function() return false end, hasBone = function() return false end, isPlaying = function() return false end, isLoopingAnimation = function() return false end,
    getActiveGroup = function() return "" end, getCompletion = function() return nil end, getCurrentTime = function() return -1 end, getLoopCount = function() return nil end, getSpeed = function() return nil end,
    getTextKeyTime = function() return -1 end, cancel = function() end, clearAnimationQueue = function() end, setSpeed = function() end, setLoopingEnabled = function() end, skipAnimationThisFrame = function() end,
    removeVfx = function() end, removeAllVfx = function() end,
    playBlended = told("animation.playBlended: movements played by mods"), playQueued = told("animation.playQueued: movements played by mods"), addVfx = told("animation.addVfx: lights on bodies"), addGlow = told("animation.addGlow"),
})
local function movements()
    local first = {}
    return {version = 1, addPlayBlendedAnimationHandler = function(f) first[#first + 1] = {now, f} end,
        playBlendedAnimation = function(group, options) for i = #first, 1, -1 do if guard(first[i][1], first[i][2], group, options) == false then return end end animation.playBlended(nil, group, options) end,
        addTextKeyHandler = function() notThere("AnimationController.addTextKeyHandler: marks in movements") end, addAnimationEndedHandler = function() notThere("AnimationController.addAnimationEndedHandler: ends of movements") end}
end
-- What the built-in scripts of OpenMW offer, answered by this game's own.
local activated = {objects = {}, kinds = {}}
local used = {objects = {}, kinds = {}}
local function asked(t)
    return {version = 0,
        addHandlerForObject = function(o, f) local k = need(o) t.objects[k] = t.objects[k] or {} table.insert(t.objects[k], {now, f}) end,
        addHandlerForType = function(kind, f) local n = types.__name(kind) t.kinds[n] = t.kinds[n] or {} table.insert(t.kinds[n], {now, f}) end}
end
local function goesOn(t, key, ...)
    for _, l in ipairs{t.objects[key] or {}, t.kinds[kindOf(key)] or {}, kindOf(key) and ofItem[kindOf(key)] and t.kinds.Item or {}} do
        for i = #l, 1, -1 do if guard(l[i][1], l[i][2], ...) == false then return false end end
    end
    return true
end
)lua"
R"lua(
-- ---- Blows, practice and orders: the game asks or tells, and mods have their say ----
-- (Lua allows two hundred names in one place: these share one.)
local Say = {}
do
local blows = {}               -- whose body -> those who want to hear of it
local practised, risen = {}, {}
function Say.forget() blows, practised, risen = {}, {}, {} end
function Say.hears(key, f) blows[key] = blows[key] or {} table.insert(blows[key], {now, f}) end
local SOURCE = readOnly{Magic = "magic", Melee = "melee", Ranged = "ranged", Unspecified = "unspecified"}
local function struck(key, attack)
    local l = blows[key] or {}
    for i = #l, 1, -1 do if guard(l[i][1], l[i][2], attack) == false then return false end end
    return true
end
local function strike(key, a)  -- a blow a mod deals
    if not struck(key, a) or a.successful == false then return end
    local d = a.damage or {}
    put("strike", key, a.attacker and keys[a.attacker] or nil, d.health or 0, d.fatigue or 0, d.magicka or 0)
end
-- Somebody is hit: what is left of it. Nothing at all: nobody here minds.
serve("hit", function(key, from, health, fatigue, source, weapon, ammo, strength)
    if not blows[key] then return nil end
    local a = {attacker = objectOf(from), damage = {health = health, fatigue = fatigue}, sourceType = source, weapon = from and weapon and objectOf("item|" .. from .. "|" .. weapon) or nil, ammo = ammo,
        strength = strength, windUp = -1, successful = true, ignoreArmor = false, ignoreDifficulty = false, ignoreStagger = false, muteSound = false}
    if not struck(key, a) or a.successful == false then return 0, 0 end
    return tonumber(a.damage.health) or 0, tonumber(a.damage.fatigue) or 0
end)
local USES = readOnly{Acrobatics_Jump = 0, Acrobatics_Fall = 1, Alchemy_CreatePotion = 0, Alchemy_UseIngredient = 1, Armor_HitByOpponent = 0, Armorer_Repair = 0, Athletics_RunOneSecond = 0, Athletics_SwimOneSecond = 1,
    Block_Success = 0, Enchant_Recharge = 0, Enchant_UseMagicItem = 1, Enchant_CreateMagicItem = 2, Enchant_CastOnStrike = 3, Mercantile_Success = 0, Mercantile_Bribe = 1, Security_DisarmTrap = 0, Security_PickLock = 1,
    Sneak_AvoidNotice = 0, Sneak_PickPocket = 1, Speechcraft_Success = 0, Speechcraft_Fail = 1, Spellcast_Success = 0, Weapon_SuccessfulHit = 0}
local function steps() return {skillIncreaseValue = 1, levelUpProgress = 1} end
serve("practised", function(skill, use, gain)  -- how much is learnt of it
    local o = {skillGain = gain, useType = use, scale = 1}
    for i = #practised, 1, -1 do if guard(practised[i][1], practised[i][2], skill, o) == false then return 0 end end
    return tonumber(o.skillGain) or 0
end)
serve("risen", function(skill, source) for i = #risen, 1, -1 do if guard(risen[i][1], risen[i][2], skill, source, steps()) == false then return end end end)
local function progression()
    return {version = 1, SKILL_USE_TYPES = USES, SKILL_INCREASE_SOURCES = readOnly{Book = "book", Jail = "jail", Trainer = "trainer", Usage = "usage"},
        addSkillUsedHandler = function(f) practised[#practised + 1] = {now, f} end, addSkillLevelUpHandler = function(f) risen[#risen + 1] = {now, f} end,
        skillUsed = function(id, o) put("practise", id:lower(), o.skillGain or -1, o.useType or 0, o.scale or 1) end, skillLevelUp = function(id) put("raise", id:lower()) end,
        getSkillProgressRequirement = function(id) return ask("need", id:lower()) or 0 end, getSkillLevelUpOptions = steps}
end
local function order(key, o)
    local to = o.destPosition or {}
    put("order", key, o.type, o.target and keys[o.target] or nil, to.x or 0, to.y or 0, to.z or 0, o.distance or 0, o.duration or 0, o.destCell and (o.destCell.id or o.destCell) or "")
end
local function orders(key)
    local function active() local kind, who = ask("order", key) return kind and readOnly{type = kind, target = objectOf(who), isRepeat = false, sideWithTarget = kind == "Follow" or kind == "Escort"} or nil end
    local function of(kind) local p = active() return p and p.type == kind and p.target or nil end
    return {version = 1, startPackage = function(o) order(key, o) end, getActivePackage = active, getActiveTarget = of, getTargets = function(kind) return {of(kind)} end, isFleeing = function() return select(3, ask("order", key)) == true end,
        forEachPackage = function(f) local p = active() if p then f(p) end end, filterPackages = function(f) local p = active() if p and f(p) == false then put("orderless", key, p.type) end end,
        removePackages = function(kind) put("orderless", key, kind) end}
end
Say.SOURCE, Say.strike, Say.progression, Say.order, Say.orders = SOURCE, strike, progression, order, orders
end
local function builtIn(context_, key)
    local f = {}
    if context_ == "global" then f.Settings, f.Activation, f.ItemUsage = settingsFace("global"), asked(activated), asked(used)
    elseif context_ == "player" or context_ == "menu" then
        f.Settings = settingsFace("player")
        f.UI = {version = 0, getMode = function() return ask("mode") end, isHudVisible = function() return true end, getWindowsForMode = function() return {} end,
            isWindowVisible = function(name) local m = ask("mode") return m == "Dialogue" and name == "Dialogue" or m == "Interface" and name == "Inventory" end,
            addMode = told("UI.addMode"), setMode = told("UI.setMode"), removeMode = told("UI.removeMode"), setPauseOnMode = told("UI.setPauseOnMode"), setHudVisibility = told("UI.setHudVisibility"),
            registerWindow = told("UI.registerWindow: this game's windows are its own"), showInteractiveMessage = function(t) ask("message", tostring(t)) end, MODE = setmetatable({}, {__index = function(_, k) return k end}), WINDOW = setmetatable({}, {__index = function(_, k) return k end})}
        setmetatable(f.UI, {__index = function(_, k) if k == "modes" then local m = ask("mode") return {m} end return notThere("I.UI." .. tostring(k)) end})
    end
    if context_ == "player" or context_ == "local" then f.AnimationController = movements() end
    if context_ ~= "menu" then
        -- What armour is worth, by this game's rules.
        local function id(o) local _, i = itemKey(need(o, "Combat")) return i or o.recordId end
        local function worth(o) local _, rating = ask("armor", id(o)) return rating or 0 end
        f.Combat = {version = 1, ATTACK_SOURCE_TYPES = Say.SOURCE, ATTACK_TYPES = readOnly{Any = 1, Chop = 2, Slash = 3, Thrust = 4},
            getArmorSkill = function(o) return o and types.Armor.objectIsInstance(o) and ask("armor", id(o)) or "unarmored" end,
            getArmorRating = function() return ask("guarded") or 0 end, getEffectiveArmorRating = worth, getSkillAdjustedArmorRating = worth,
            addOnHitHandler = function(h) if key and key ~= "global" then Say.hears(key, h) end end, onHit = function(a) Say.strike(key, a) end, applyArmor = told("Combat.applyArmor"), applyStagger = told("Combat.applyStagger"),
            adjustDamageForArmor = function(d) return d end, adjustDamageForDifficulty = function() end, spawnBloodEffect = function() end, pickRandomArmor = function() return nil end}
    end
    if context_ == "local" then f.AI = Say.orders(key) end
    if context_ == "player" then
        f.SkillProgression = Say.progression()
        f.GamepadControls = {version = 1, isControllerMenusEnabled = function() return ask("pad") == true end, isGamepadCursorActive = function() return false end, setGamepadCursorActive = function() end}
        f.Controls = {version = 1, overrideCombatControls = told("Controls.overrideCombatControls"), overrideMovementControls = told("Controls.overrideMovementControls"), overrideUiControls = told("Controls.overrideUiControls")}
    end
    return f
end

-- ---- A script: its own world of names, its packages ----
local function shallow(t) local r = {} for k, v in pairs(t) do r[k] = v end return r end
local base = {}
for _, n in ipairs{"assert", "error", "ipairs", "next", "pairs", "pcall", "select", "tonumber", "tostring", "type", "unpack", "xpcall", "rawequal", "rawget", "rawset", "setmetatable"} do base[n] = _G[n] end
base.getmetatable = function(v) if type(v) == "string" then return nil end return getmetatable(v) end
local libs = {string = string, math = math, table = table, coroutine = coroutine}
-- Those OpenMW has for some scripts only: asked for elsewhere they are an error, as a mod may try which it gets. Others that are documented and not made here
-- are given empty, so that the mod starts; what is in no documentation is an error too.
local elsewhere = {types = true, world = true, self = true, nearby = true, input = true, ui = true, camera = true, ambient = true, menu = true, animation = true}
local documented = {debug = true, markup = true, postprocessing = true, content = true, ["aux.calendar"] = true, ["aux.ui"] = true}
local function requireFor(script)
    local have = script.packages
    local function file(name)
        local path = name:gsub("%.", "/")
        for _, p in ipairs{path .. ".lua", path .. "/init.lua"} do
            local text = ask("read", p)
            if text then
                local f, why = load(text, "=" .. p, "t", script.env)
                if not f then error(why, 0) end
                local r = f(name)
                return r == nil and true or r
            end
        end
        error("there is no '" .. name .. "'", 3)
    end
    return function(name)
        if have[name] == nil then
            have[name] = script.env[name] ~= nil and libs[name] and script.env[name] or aux[name] or nil
            if have[name] == nil then
                if name:find("^openmw%.") or name:find("^openmw_aux%.") then
                    local short = name:gsub("^openmw%.", ""):gsub("^openmw_", "")
                    if elsewhere[short] then error("'" .. name .. "' is not for a " .. script.place.context .. " script", 2) end
                    if not documented[short] then error("there is no package '" .. name .. "'", 2) end
                    notThere("the package " .. name .. " in a " .. script.place.context .. " script")
                    have[name] = name:find("postprocessing") and package_(name, {load = function() return setmetatable({}, {__index = function() return function() end end}) end}) or package_(name, {})
                else have[name] = file(name) end
            end
        end
        return have[name]
    end
end
local function begin(place, path)
    if off[path] then return end
    local text = ask("read", path)
    if not text then off[path] = "there is no such file" ask("off", path, off[path]) return end
    local script = {path = path, place = place, timers = {}, named = {}, engine = {}, events = {}, packages = {}}
    local env = shallow(base)
    for n, t in pairs(libs) do env[n] = shallow(t) end
    env.math.randomseed = nil
    env.os = shallow(os)
    env._G = env
    env.print = function(...) local r = {} for i = 1, select("#", ...) do r[i] = tostring((select(i, ...))) end ask("log", "info", path .. ": " .. concat(r, "\t")) end
    script.env = env
    local p = script.packages
    p["openmw.util"], p["openmw.async"], p["openmw.core"], p["openmw.vfs"] = package_("util", util), package_("async", async), package_("core", core), vfs
    local c = place.context
    p["openmw.interfaces"] = setmetatable({}, {__index = function(_, k) local f = place.faces[k] return f and readOnly(f) or nil end, __newindex = function() error("interfaces can only be read", 2) end, __metatable = false})
    local player = c == "player" or c == "menu"
    p["openmw.storage"] = package_("storage", {LIFE_TIME = LIFE, globalSection = function(n) return section("global", n, context == "global") end,
        playerSection = function(n) if not player then error("this is for the player's scripts", 2) end return section("player", n, true) end,
        allGlobalSections = function() local r = {} for n in pairs(sections.global) do r[n] = section("global", n, context == "global") end return r end,
        allPlayerSections = function() local r = {} for n in pairs(sections.player) do r[n] = section("player", n, true) end return r end})
    if c ~= "menu" then p["openmw.types"] = package_("types", types) end
    if c == "global" then p["openmw.world"] = worldPackage end
    if c == "player" or c == "local" then
        p["openmw.nearby"] = nearbyPackage
        if not place.self then
            local own = {object = objectOf(place.key), controls = setmetatable({}, {__index = function(_, k) return ask("controls", place.key, k) end, __newindex = function(_, k) notThere("self.controls." .. tostring(k) .. " being set") end}),
                isActive = function() return place.active end, enableAI = function() notThere("self:enableAI") end, ATTACK_TYPE = readOnly{NoAttack = 0, Any = 1, Chop = 2, Slash = 3, Thrust = 4}}
            place.self = setmetatable({}, {__index = function(_, k) local v = own[k] if v ~= nil then return v end return Thing.__index(own.object, k) end,
                __newindex = function(_, k, v) Thing.__newindex(own.object, k, v) end, __tostring = function() return tostring(own.object) end, __metatable = false})
            keys[place.self] = place.key
        end
        p["openmw.self"] = place.self
        p["openmw.animation"] = animation
    end
    if player then p["openmw.ui"], p["openmw.input"], p["openmw.ambient"] = ui, package_("input", input), ambient end
    if c == "player" then p["openmw.camera"] = camera end
    if c == "menu" then p["openmw.menu"] = package_("menu", {STATE = readOnly{NoGame = 0, Running = 1, Ended = 2}, getState = function() return running and 1 or 0 end}) end
    env.require = requireFor(script)
    place.scripts[#place.scripts + 1] = script
    local made = guard(script, function()
        local f, why = load(text, "=" .. path, "t", env)
        if not f then error(why, 0) end
        return f() or {}
    end)
    if type(made) ~= "table" then
        if not off[path] then off[path] = "it could not be started" ask("off", path, off[path]) end
        return
    end
    script.engine, script.events = made.engineHandlers or {}, made.eventHandlers or {}
    if made.interfaceName then
        local was = place.faces[made.interfaceName]
        place.faces[made.interfaceName] = made.interface or {}
        if was and script.engine.onInterfaceOverride then guard(script, script.engine.onInterfaceOverride, readOnly(was)) end
    end
    return script
end
local function open(name, context_, key)
    local place = {name = name, context = context_, key = key, scripts = {}, faces = builtIn(context_, key), active = true}
    places[name] = place
    return place
end
local function flagged(...) local r = {} for _, l in ipairs(listed) do for i = 1, select("#", ...) do if l.flags[(select(i, ...))] then r[#r + 1] = l.path break end end end return r end
local function tell(place, handler, ...)
    if not place then return end
    for _, s in ipairs(place.scripts) do local h = s.engine[handler] if h then guard(s, h, ...) end end
end

)lua"
R"lua(
-- ---- From the game ----
serve("list", function(text)  -- a script a line: FLAG FLAG|path
    for _, l in ipairs(split(text)) do
        local flags, path = l:match("^(.-)|(.*)$")
        local f = {}
        for w in flags:gmatch("%S+") do f[w] = true end
        listed[#listed + 1] = {flags = f, path = path}
    end
    sectionsFrom("global", ask("kept", "global"), 0)
    sectionsFrom("player", ask("kept", "player"), 0)
end)
serve("kinds", function() local r = {} for _, l in ipairs(listed) do for k in pairs(l.flags) do r[k] = true end end local t = {} for k in pairs(r) do t[#t + 1] = k end return concat(t, " ") end)
local flagOf = {NPC = "NPC", Creature = "CREATURE", Container = "CONTAINER", Door = "DOOR", Activator = "ACTIVATOR", Weapon = "WEAPON", Armor = "ARMOR", Clothing = "CLOTHING", Light = "LIGHT", Book = "BOOK", Potion = "POTION",
    Ingredient = "INGREDIENT", Apparatus = "APPARATUS", Lockpick = "LOCKPICK", Probe = "PROBE", Repair = "REPAIR", Miscellaneous = "MISC_ITEM"}
local saved  -- of the game that is loaded
local function start(place, paths, kept, data)
    for _, path in ipairs(paths) do
        local s = begin(place, path)
        if s then
            local k = kept and kept[path]
            if k then
                for _, t in ipairs(k.timers or {}) do s.timers[#s.timers + 1] = t end
                if s.engine.onLoad then guard(s, s.engine.onLoad, k.data) end
            elseif s.engine.onInit then guard(s, s.engine.onInit, data) end
        end
    end
end
-- Scripts a mod puts on a thing while the game runs: those it has listed as CUSTOM. They come back with a save.
local function custom(path) for _, l in ipairs(listed) do if l.flags.CUSTOM and l.path:lower() == path:lower() then return l.path end end return nil end
addScript = function(key, path, data)
    local known = custom(path)
    if not known then error("'" .. path .. "' is not listed as CUSTOM", 3) end
    if scriptsOf(key, known) then error("it has the script '" .. path .. "' already", 3) end
    start(places[key] or open(key, "local", key), {known}, nil, data)
end
scriptsOf = function(key, path, off_)
    local p = places[key]
    for i, s in ipairs(p and p.scripts or {}) do
        if s.path:lower() == path:lower() then
            if off_ then table.remove(p.scripts, i) if saved and saved.places[key] then saved.places[key][s.path] = nil end end
            return s
        end
    end
end
-- A game begins: a new one, or one that was kept (`text`).
serve("begin", function(text, new)
    places, events, nextEvents, later, activated.objects, activated.kinds, used.objects, used.kinds = {}, {}, {}, {}, {}, {}, {}, {}
    Say.forget()
    actions, triggers, groups, groupOrder, pages, pageOrder = {}, {}, {}, {}, {}, {}
    for _, where in pairs(sections) do for n, s in pairs(where) do s.heard = {} if s.life == 1 then where[n] = nil end end end
    saved = text and text ~= "" and parse(text) or nil
    clock.sim = saved and saved.sim or 0
    if saved then for w in pairs(sections) do sectionsFrom(w, saved[w], 1) end end
    running = true
    start(open("menu", "menu"), flagged("MENU"))
    start(open("global", "global"), flagged("GLOBAL"), saved and saved.places.global)
    start(open("player", "player", "player"), flagged("PLAYER"), saved and saved.places.player)
    if new then tell(places.global, "onNewGame") end
    tell(places.global, "onPlayerAdded", objectOf("player"))
    tell(places.player, "onActive")
end)
-- A thing is here, or is no more.
serve("here", function(key, kind)
    local p = places[key]
    if not p then
        local paths = flagged(flagOf[kind] or "")
        local kept = saved and saved.places[key]
        for path in pairs(kept or {}) do if custom(path) then paths[#paths + 1] = custom(path) end end
        if #paths > 0 then
            p = open(key, "local", key)
            start(p, paths, kept)
        end
    end
    if p then p.active = true tell(p, "onActive") end
    if places.global then
        local o = objectOf(key)
        tell(places.global, "onObjectActive", o)
        if people[kind] then tell(places.global, "onActorActive", o) elseif ofItem[kind] then tell(places.global, "onItemActive", o) end
    end
end)
serve("gone", function(key) local p = places[key] if p then tell(p, "onInactive") p.active = false end end)
serve("tell", function(where, handler, ...)  -- a handler of the engine's; things as "@key"
    local a = {...}
    for i = 1, select("#", ...) do if type(a[i]) == "string" and a[i]:sub(1, 1) == "@" then a[i] = objectOf(a[i]:sub(2)) end end
    tell(places[where], handler, unpack(a, 1, select("#", ...)))
end)
serve("activate", function(key, who)  -- may it happen?
    local o, w = objectOf(key), objectOf(who)
    if not goesOn(activated, key, o, w) then return false end
    tell(places.global, "onActivate", o, w)
    tell(places[key], "onActivated", w)
    return true
end)
serve("use", function(key, who) return goesOn(used, key, objectOf(key), objectOf(who), {}) end)
serve("key", function(down, code, symbol)
    held[code] = down or nil
    if type(code) == "string" then
        local n = tonumber(code:match("%d+$"))
        local h = code:find("^pad") and (down and "onControllerButtonPress" or "onControllerButtonRelease") or (down and "onMouseButtonPress" or "onMouseButtonRelease")
        tell(places.menu, h, n) tell(places.player, h, n)
        if down then bound(function(kind, key, c) if kind == "trigger" and c == code then pulled(key) end end) end
        return
    end
    local e = keyEvent(code, symbol)
    if down then
        bound(function(kind, key, c) if kind == "trigger" and c == code then pulled(key) end end)
    end
    for _, w in ipairs{"menu", "player"} do tell(places[w], down and "onKeyPress" or "onKeyRelease", e) end
end)
)lua"
R"lua(
serve("wheel", function(n) tell(places.menu, "onMouseWheel", n, 0) tell(places.player, "onMouseWheel", n, 0) end)
serve("action", function(name)  -- one of the game's own has been pressed
    pulled(name)
    tell(places.menu, "onInputAction", ACTION[name]) tell(places.player, "onInputAction", ACTION[name])
end)
local function run(script)
    local t = script.timers
    if #t == 0 then return end
    local game = ask("gametime")
    local due = {}
    for i = #t, 1, -1 do if t[i].at <= (t[i].kind == "sim" and clock.sim or t[i].kind == "real" and clock.real or game) then table.insert(due, 1, table.remove(t, i)) end end
    table.sort(due, function(a, b) return a.at < b.at end)
    for _, d in ipairs(due) do
        if d.f then guard(script, d.f)
        elseif script.named[d.name] then guard(script, script.named[d.name], parse(d.arg)) end
    end
end
local function eachPlace(f)
    if places.global then f(places.global) end
    for name, p in pairs(places) do if p.context == "local" and p.active then f(p) end end
    if places.player then f(places.player) end
end
-- Events that OpenMW's built-in scripts answer: after the mods' own, unless one of those has ended it.
local function thing(o) return o and keys[o] or nil end
local builtInEvents = {
    global = {
        UseItem = function(d) put("use", thing(d.object), thing(d.actor), d.force == true) end,
        AddItem = function(d) put("moveinto", "new|" .. (d.count or 1) .. "|" .. d.recordId:lower(), thing(d.actor)) end,
        ConsumeItem = function(d) put("remove", thing(d.item), d.amount or 1) end,
        Lock = function(d) put("setlock", thing(d.target), d.magnitude or 1) end, Unlock = function(d) put("setlock", thing(d.target), 0) end,
        SetGameTimeScale = function(n) put("settimescale", n) end,
        PlaySound3d = function(d) if d.sound then put("sound", d.sound:lower()) end end,
    },
    actor = {
        ModifyStat = function(d, key) local now_ = select(2, ask("stat", key, d.stat)) ask("setstat", key, d.stat, "current", (now_ or 0) + d.amount) end,
        Hit = function(d, key) Say.strike(key, d) end, StartAIPackage = function(d, key) Say.order(key, d) end, RemoveAIPackages = function(d, key) put("orderless", key, type(d) == "string" and d or nil) end,
        PlaySound3d = function(d) if d.sound then put("sound", d.sound:lower()) end end,
        Unequip = function(d, key) local _, item_ = itemKey(d.item and thing(d.item) or "") put("takeoff", key, item_ or ask("worn", key, d.slot)) end,
    },
}
local function answerEvent(where, name, data)
    local own = where == "global" and builtInEvents.global[name] or where ~= "global" and builtInEvents.actor[name]
    if where == "player" and name == "ShowMessage" then ask("message", tostring(data.message)) return true end
    if not own then return false end
    local ok, why = pcall(own, data, where)
    if not ok then ask("log", "warn", "the event " .. name .. ": " .. tostring(why)) end
    return true
end
serve("event", function(where, name, data) send(where, name, data) end)
serve("frame", function(dt, real, paused)
    clock.real, clock.frame, clock.paused = clock.real + real, real, paused
    if not running then return end
    events, nextEvents = nextEvents, {}
    for _, e in ipairs(events) do
        local p = places[e[1]]
        local ended, heard = false, false
        for i = p and #p.scripts or 0, 1, -1 do
            local s = p.scripts[i]
            local h = s.events[e[2]]
            heard = heard or h ~= nil
            if h and guard(s, h, parse(e[3])) == false then ended = true break end
        end
        if not ended and not answerEvent(e[1], e[2], parse(e[3])) and not heard and (e[1] == "global" or e[1] == "player") then notThere("the event " .. e[2] .. ", which nobody answers") end
    end
    if not paused then
        clock.sim = clock.sim + dt
        eachPlace(function(p) for _, s in ipairs(p.scripts) do run(s) end end)
        if places.menu then for _, s in ipairs(places.menu.scripts) do run(s) end end
    end
    for key, a in pairs(actions) do
        local v = a.info.defaultValue
        if a.own then v = ask("action", key) end
        bound(function(kind, of, c) if kind == "action" and of == key and c and held[c] then v = true end end)
        for _, b in ipairs(a.binds) do
            local n = {}
            for i, k in ipairs(b[3]) do n[i] = actionValue(k) end
            local r = guard(b[1], b[2], real, v, unpack(n))
            if r ~= nil then v = r end
        end
        if v ~= a.value then a.value = v for _, h in ipairs(a.heard) do guard(h[1], h[2], v) end end
    end
    eachPlace(function(p) tell(p, "onUpdate", paused and 0 or dt) end)
    tell(places.menu, "onFrame", paused and 0 or real) tell(places.player, "onFrame", paused and 0 or real)
    local l = later
    later = {}
    for _, c in ipairs(l) do ask("do", unpack(c, 1, c.n)) end
    for where in pairs(changedStore) do changedStore[where] = nil ask("keep", where, sectionsText(where, 0)) end
end)
serve("save", function()
    local r = {sim = clock.sim, places = {}, global = sectionsText("global", 1), player = sectionsText("player", 1)}
    -- Whoever is not here keeps what they had.
    for key, kept in pairs(saved and saved.places or {}) do r.places[key] = kept end
    for name, p in pairs(places) do
        if p.context ~= "menu" then
            local kept = {}
            for path, had in pairs(r.places[name] or {}) do kept[path] = had end
            for _, s in ipairs(p.scripts) do
                local k = {timers = {}}
                for _, t in ipairs(s.timers) do if t.name then k.timers[#k.timers + 1] = {kind = t.kind, at = t.at, name = t.name, arg = t.arg} end end
                if s.engine.onSave then
                    local ok, data = pcall(function() local d = guard(s, s.engine.onSave) pack(d) return d end)
                    if ok then k.data = data else ask("log", "error", s.path .. ": what it wants to keep cannot be kept: " .. tostring(data)) k.data = kept[s.path] and kept[s.path].data end
                end
                kept[s.path] = k
            end
            r.places[name] = kept
        end
    end
    return pack(r)
end)
serve("ended", function() running = false places = {} end)
)lua"

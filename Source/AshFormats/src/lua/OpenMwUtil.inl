// The part of OpenMW's Lua interface that needs no game: vectors, turnings, colours, numbers; values written down and read again.
// Written from OpenMW's public documentation alone (docs/plan-lua.md, 4).
R"lua(
local P = ...
local ask, serve, setfenv, stopped = P.ask, P.serve, P.setfenv, P.stopped
local floor, sqrt, sin, cos, atan2, asin, pi, max, min = math.floor, math.sqrt, math.sin, math.cos, math.atan2, math.asin, math.pi, math.max, math.min
local concat, unpack = table.concat, table.unpack or unpack

local function readOnly(t, strict)
    return setmetatable({}, {
        __index = strict and function(_, k)
            local v = t[k]
            if v == nil then error("there is no '" .. tostring(k) .. "'", 2) end
            return v
        end or t,
        __newindex = function() error("this table can only be read", 2) end,
        __pairs = function() return next, t, nil end,
        __ipairs = function() return ipairs(t) end,
        __len = function() return #t end,
        __metatable = false,
    })
end

-- ---- Vectors ----
local Vec = {}          -- by number of parts: the metatable
local parts = {"x", "y", "z", "w"}
local make
local function isVec(v) local m = getmetatable(v) return type(m) == "table" and m.__vec or nil end
for n = 2, 4 do
    local M = {__vec = n, __metatable = nil}
    Vec[n] = M
    local function each(a, b, f)
        local r = {}
        for i = 1, n do r[parts[i]] = f(a[parts[i]], b and b[parts[i]]) end
        return setmetatable({v = r}, M)
    end
    local methods = {}
    function methods:dot(o) local s = 0 for i = 1, n do s = s + self[parts[i]] * o[parts[i]] end return s end
    function methods:length2() return self:dot(self) end
    function methods:length() return sqrt(self:dot(self)) end
    function methods:normalize()
        local l = self:length()
        if l == 0 then return each(self, nil, function() return 0 end), 0 end
        return self / l, l
    end
    function methods:emul(o) return each(self, o, function(a, b) return a * b end) end
    function methods:ediv(o) return each(self, o, function(a, b) return a / b end) end
    if n == 2 then
        function methods:rotate(a) local c, s = cos(a), sin(a) return make(self.x * c + self.y * s, self.y * c - self.x * s) end
    elseif n == 3 then
        function methods:cross(o) return make(self.y * o.z - self.z * o.y, self.z * o.x - self.x * o.z, self.x * o.y - self.y * o.x) end
    end
    M.__index = function(t, k)
        local v = rawget(t, "v")[k]
        if v ~= nil then return v end
        if methods[k] then return methods[k] end
        if type(k) == "string" and #k >= 2 and #k <= 4 and not k:find("[^xyzw01]") then  -- v.xy, v.zyx, v.xy01
            local r = {}
            for i = 1, #k do
                local c = k:sub(i, i)
                r[i] = c == "0" and 0 or c == "1" and 1 or rawget(t, "v")[c]
                if r[i] == nil then error("a vector of " .. n .. " has no " .. c, 2) end
            end
            return make(unpack(r))
        end
        error("a vector has no '" .. tostring(k) .. "'", 2)
    end
    M.__newindex = function() error("vectors cannot be changed", 2) end
    M.__add = function(a, b) return each(a, b, function(x, y) return x + y end) end
    M.__sub = function(a, b) return each(a, b, function(x, y) return x - y end) end
    M.__unm = function(a) return each(a, nil, function(x) return -x end) end
    M.__mul = function(a, b)
        if type(a) == "number" then a, b = b, a end
        if type(b) == "number" then return each(a, nil, function(x) return x * b end) end
        return a:dot(b)
    end
    M.__div = function(a, b) return each(a, nil, function(x) return x / b end) end
    if n == 3 then M.__pow = function(a, b) return a:cross(b) end end
    M.__eq = function(a, b) for i = 1, n do if a[parts[i]] ~= b[parts[i]] then return false end end return true end
    M.__tostring = function(a) local r = {} for i = 1, n do r[i] = tostring(a[parts[i]]) end return "(" .. concat(r, ", ") .. ")" end
end
make = function(...)
    local n = select("#", ...)
    local r = {}
    for i = 1, n do
        local v = select(i, ...)
        if type(v) ~= "number" then error("a vector is made of numbers", 3) end
        r[parts[i]] = v
    end
    return setmetatable({v = r}, Vec[n])
end
local function vec2(x, y) return make(x, y) end
local function vec3(x, y, z) return make(x, y, z) end
local function vec4(x, y, z, w) return make(x, y, z, w) end

-- ---- Turnings, moves, sizes: twelve numbers, three rows ----
local Trans = {__trans = true}
local tmeth = {}
local function trans(m) return setmetatable({m = m}, Trans) end
local function compose(a, b)
    a, b = a.m, b.m
    local r = {}
    for i = 0, 2 do
        for j = 1, 4 do
            r[i * 4 + j] = a[i * 4 + 1] * b[j] + a[i * 4 + 2] * b[4 + j] + a[i * 4 + 3] * b[8 + j] + (j == 4 and a[i * 4 + 4] or 0)
        end
    end
    return trans(r)
end
function tmeth:apply(v)
    local m = self.m
    return vec3(m[1] * v.x + m[2] * v.y + m[3] * v.z + m[4], m[5] * v.x + m[6] * v.y + m[7] * v.z + m[8], m[9] * v.x + m[10] * v.y + m[11] * v.z + m[12])
end
function tmeth:inverse()
    local m = self.m
    local a, b, c, d, e, f, g, h, i = m[1], m[2], m[3], m[5], m[6], m[7], m[9], m[10], m[11]
    local det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    if det == 0 then error("this cannot be turned back", 2) end
    local r = {(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det, 0, (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det, 0,
        (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det, 0}
    for k = 0, 2 do r[k * 4 + 4] = -(r[k * 4 + 1] * m[4] + r[k * 4 + 2] * m[8] + r[k * 4 + 3] * m[12]) end
    return trans(r)
end
-- Angles go clockwise about their axis, as the game's own do: yaw 0 looks north, a quarter turn east; a pitch above 0 looks down.
function tmeth:getAnglesXZ()
    local m = self.m
    return -asin(max(-1, min(1, m[10]))), atan2(m[2], m[6])
end
function tmeth:getPitch() return (self:getAnglesXZ()) end
function tmeth:getYaw() local _, yaw = self:getAnglesXZ() return yaw end
function tmeth:getAnglesZYX()
    local m = self.m
    local y = -asin(max(-1, min(1, -m[9])))
    return -atan2(m[5], m[1]), y, -atan2(m[10], m[11])
end
Trans.__index = function(_, k) return tmeth[k] end
Trans.__newindex = function() error("a transform cannot be changed", 2) end
Trans.__mul = function(a, b)
    if isVec(b) then return a:apply(b) end
    return compose(a, b)
end
Trans.__tostring = function(t) return "transform(" .. concat(t.m, ", ") .. ")" end
local function rotate(angle, axis)
    local l = axis:length()
    local x, y, z = axis.x / l, axis.y / l, axis.z / l
    local c, s = cos(angle), sin(angle)
    local k = 1 - c
    return trans{c + x * x * k, x * y * k - z * s, x * z * k + y * s, 0, y * x * k + z * s, c + y * y * k, y * z * k - x * s, 0, z * x * k - y * s, z * y * k + x * s, c + z * z * k, 0}
end
local function three(x, y, z) if isVec(x) then return x.x, x.y, x.z end return x, y, z end
local transform = {
    identity = trans{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0},
    move = function(...) local x, y, z = three(...) return trans{1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z} end,
    scale = function(...) local x, y, z = three(...) return trans{x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0} end,
    rotate = rotate,
    rotateX = function(a) return rotate(a, vec3(-1, 0, 0)) end,
    rotateY = function(a) return rotate(a, vec3(0, -1, 0)) end,
    rotateZ = function(a) return rotate(a, vec3(0, 0, -1)) end,
}

-- ---- Colours ----
local Col = {__col = true}
local cmeth = {}
local function rgba(r, g, b, a)
    local function c(v) return max(0, min(1, v)) end
    return setmetatable({v = {r = c(r), g = c(g), b = c(b), a = c(a)}}, Col)
end
function cmeth:asRgba() return vec4(self.r, self.g, self.b, self.a) end
function cmeth:asRgb() return vec3(self.r, self.g, self.b) end
function cmeth:asHex() return ("%02x%02x%02x"):format(floor(self.r * 255 + 0.5), floor(self.g * 255 + 0.5), floor(self.b * 255 + 0.5)) end
Col.__index = function(t, k) return rawget(t, "v")[k] or cmeth[k] end
Col.__newindex = function() error("a colour cannot be changed", 2) end
Col.__eq = function(a, b) return a.r == b.r and a.g == b.g and a.b == b.b and a.a == b.a end
Col.__tostring = function(c) return ("(%g, %g, %g, %g)"):format(c.r, c.g, c.b, c.a) end
local color = {
    rgb = function(r, g, b) return rgba(r, g, b, 1) end,
    rgba = rgba,
    hex = function(h)
        if type(h) ~= "string" or not h:find("^%x%x%x%x%x%x$") then error("a colour is six digits, as in ff8000", 2) end
        return rgba(tonumber(h:sub(1, 2), 16) / 255, tonumber(h:sub(3, 4), 16) / 255, tonumber(h:sub(5, 6), 16) / 255, 1)
    end,
    commaString = function(s)
        local n = {}
        for v in s:gmatch("[^,%s]+") do n[#n + 1] = tonumber(v) end
        if #n < 3 then error("a colour is three or four numbers with commas", 2) end
        return rgba(n[1] / 255, n[2] / 255, n[3] / 255, (n[4] or 255) / 255)
    end,
}

-- ---- Boxes ----
local function box(t, half)
    if half then t = transform.move(t) * transform.scale(half) end
    local m = t.m
    local v = {}
    for i = 0, 7 do v[#v + 1] = t:apply(vec3(i % 2 == 0 and -1 or 1, floor(i / 2) % 2 == 0 and -1 or 1, i < 4 and -1 or 1)) end
    return readOnly{transform = t, center = vec3(m[4], m[8], m[12]), vertices = v,
        halfSize = vec3(vec3(m[1], m[5], m[9]):length(), vec3(m[2], m[6], m[10]):length(), vec3(m[3], m[7], m[11]):length())}
end

local function folded(f) return function(a, ...) for i = 1, select("#", ...) do a = f(a, (select(i, ...))) end return a end end
local function positive(f) return function(...) local r = f(...) return r < 0 and r + 4294967296 or r end end
local util = {
    vector2 = vec2, vector3 = vec3, vector4 = vec4, transform = readOnly(transform), color = readOnly(color), box = box,
    clamp = function(v, a, b) return min(max(v, a), b) end,
    round = function(v) return v >= 0 and floor(v + 0.5) or -floor(-v + 0.5) end,
    remap = function(v, a, b, c, d) return c + (v - a) / (b - a) * (d - c) end,
    normalizeAngle = function(a) a = a % (2 * pi) return a > pi and a - 2 * pi or a end,
    bitAnd = folded(positive(bit.band)), bitOr = folded(positive(bit.bor)), bitXor = folded(positive(bit.bxor)), bitNot = positive(bit.bnot),
    makeReadOnly = function(t) return readOnly(t) end,
    makeStrictReadOnly = function(t) return readOnly(t, true) end,
    loadCode = function(code, env)
        local f, why = load(code, "=loadCode", "t", env)
        if not f then error(why, 2) end
        return f
    end,
}
)lua"
R"lua(
-- ---- Values written down: for events, what is kept on disk, and saves ----
-- n nothing, t f yes and no, d number; s length:text; { pairs }; v n numbers; m twelve; c four; o a thing by its key
local objectOf, keyOf  -- set further down
local function write(value, out, seen, depth)
    local kind = type(value)
    if value == nil then out[#out + 1] = "n"
    elseif kind == "boolean" then out[#out + 1] = value and "t" or "f"
    elseif kind == "number" then out[#out + 1] = value == floor(value) and value > -1e15 and value < 1e15 and ("d%.0f;"):format(value) or ("d%.17g;"):format(value)
    elseif kind == "string" then out[#out + 1] = "s" .. #value .. ":" .. value
    elseif kind == "table" then
        local key = keyOf(value)
        if key then out[#out + 1] = "o" .. #key .. ":" .. key return end
        local meta = getmetatable(value)
        local n = type(meta) == "table" and meta.__vec
        if n then
            out[#out + 1] = "v" .. n
            for i = 1, n do write(value[parts[i]], out, seen, depth) end
        elseif meta == Trans then
            out[#out + 1] = "m"
            for i = 1, 12 do write(value.m[i], out, seen, depth) end
        elseif meta == Col then
            out[#out + 1] = "c"
            for _, k in ipairs{"r", "g", "b", "a"} do write(value[k], out, seen, depth) end
        elseif meta then error("a table with rules of its own cannot be passed on or kept", 0)
        elseif seen[value] then error("the same table twice, or within itself, cannot be passed on or kept", 0)
        elseif depth > 32 then error("tables too deep within each other", 0)
        else
            seen[value] = true
            out[#out + 1] = "{"
            for k, v in (meta == false and pairs or function(t) return next, t end)(value) do write(k, out, seen, depth + 1) write(v, out, seen, depth + 1) end
            out[#out + 1] = "}"
        end
    else error("a " .. kind .. " cannot be passed on or kept", 0) end
end
local function pack(value) local out = {} write(value, out, {}, 0) return concat(out) end
local function read(s, at, fixed)
    local c = s:sub(at, at)
    if c == "n" then return nil, at + 1 end
    if c == "t" or c == "f" then return c == "t", at + 1 end
    if c == "d" then local e = s:find(";", at, true) return tonumber(s:sub(at + 1, e - 1)), e + 1 end
    if c == "s" or c == "o" then
        local e = s:find(":", at, true)
        local n = tonumber(s:sub(at + 1, e - 1))
        local t = s:sub(e + 1, e + n)
        if c == "o" then t = objectOf(t) end
        return t, e + n + 1
    end
    local function numbers(n, from)
        local r = {}
        for i = 1, n do r[i], from = read(s, from) end
        return r, from
    end
    if c == "v" then local r, e = numbers(tonumber(s:sub(at + 1, at + 1)), at + 2) return make(unpack(r)), e end
    if c == "m" then local r, e = numbers(12, at + 1) return trans(r), e end
    if c == "c" then local r, e = numbers(4, at + 1) return rgba(unpack(r)), e end
    if c == "{" then
        local t = {}
        at = at + 1
        while s:sub(at, at) ~= "}" do
            local k, v
            k, at = read(s, at, fixed)
            v, at = read(s, at, fixed)
            if k ~= nil then t[k] = v end
        end
        return fixed and readOnly(t) or t, at + 1
    end
    error("what was kept cannot be read", 0)
end
local function parse(s, fixed) return (read(s, 1, fixed)) end
)lua"

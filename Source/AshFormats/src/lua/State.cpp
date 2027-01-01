#include "ash/lua/State.h"

#include <chrono>

#if ASH_WITH_LUA
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "luajit.h"
#include "lualib.h"
}
#endif

namespace ash::lua {

#if ASH_WITH_LUA

using Clock = std::chrono::steady_clock;

struct State::Inner {
    State* owner = nullptr;
    lua_State* L = nullptr;
    Limits limits;
    Clock::time_point until;
    int depth = 0;
    bool stopped = false;
    const char* why = "";
    unsigned looks = 0;      // how often the watch has looked
    std::vector<Values> ins, outs;  // of the questions asked just now, one within the other: kept here, as an error may jump over whoever asks
    size_t asking = 0;
};

namespace {

// A Lua error may jump over what it passes without cleaning up. So no function here holds an object with a destructor while it can raise one.

const char kInner = 0;  // its address is the key in the registry
const char kServed = 0;  // what the prepared text has put there to be called
const char kSecrets = 0;  // what only the prepared text gets

State::Inner* innerOf(lua_State* L) {
    lua_pushlightuserdata(L, const_cast<char*>(&kInner));
    lua_rawget(L, LUA_REGISTRYINDEX);
    auto* s = static_cast<State::Inner*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return s;
}

constexpr int kSteps = 10000;

void watch(lua_State* L, lua_Debug*) {
    State::Inner* s = innerOf(L);
    if (!s) return;
    ++s->looks;
    if (!s->stopped) {
        if (Clock::now() > s->until) s->why = "it ran for too long";
        else if (size_t(lua_gc(L, LUA_GCCOUNT, 0)) * 1024 > s->limits.bytes) s->why = "it used too much memory";
        else return;
        s->stopped = true;
    }
    luaL_error(L, "stopped: %s", s->why);  // again at each look, until it is out of everything
}

int isStopped(lua_State* L) {
    const State::Inner* s = innerOf(L);
    lua_pushboolean(L, s && s->stopped);
    return 1;
}

int print(lua_State* L) {
    const int n = lua_gettop(L);
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    for (int i = 1; i <= n; ++i) {
        if (i > 1) luaL_addchar(&b, '\t');
        lua_getglobal(L, "tostring");
        lua_pushvalue(L, i);
        lua_call(L, 1, 1);
        if (!lua_isstring(L, -1)) { lua_pop(L, 1); lua_pushliteral(L, "?"); }
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    size_t len = 0;
    const char* text = lua_tolstring(L, -1, &len);
    if (State::Inner* s = innerOf(L); s && s->owner->onPrint) s->owner->onPrint(std::string(text, len));  // raises nothing
    return 0;
}

// load(text, name, mode, environment): text only, never what has been compiled before. Nothing of the mod's may run within lua_load: an error
// of the watch that goes up through it leaves LuaJIT believing that the watch is still at work, and it never looks again. So a function that
// gives the text piece by piece is asked beforehand (kFence).
int load(lua_State* L) {
    lua_settop(L, 4);
    size_t len = 0;
    const char* text = luaL_checklstring(L, 1, &len);
    if (luaL_loadbufferx(L, text, len, luaL_optstring(L, 2, text), "t")) {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    if (!lua_isnil(L, 4)) {
        lua_pushvalue(L, 4);
        lua_setfenv(L, -2);
    }
    return 1;
}

int rep(lua_State* L) {
    size_t len = 0, sep = 0;
    luaL_checklstring(L, 1, &len);
    const lua_Number n = luaL_checknumber(L, 2);
    luaL_optlstring(L, 3, "", &sep);
    const State::Inner* s = innerOf(L);
    if (s && n > 0 && lua_Number(len + sep) * n > lua_Number(s->limits.text)) return luaL_error(L, "string.rep: the text would be too long");
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}

// ask(what, ...): a question to the game. Reading and giving back may raise an error, the question itself may not, and no C++ object is open then.
void readIn(lua_State* L, State::Inner* s, int n) {
    Values& in = s->ins[s->asking];
    in.clear();
    for (int i = 2; i <= n; ++i) {
        switch (lua_type(L, i)) {
            case LUA_TBOOLEAN: in.emplace_back(lua_toboolean(L, i) != 0); break;
            case LUA_TNUMBER: in.emplace_back(double(lua_tonumber(L, i))); break;
            case LUA_TSTRING: {
                size_t len = 0;
                const char* t = lua_tolstring(L, i, &len);
                in.emplace_back(std::string(t, len));
                break;
            }
            default: in.emplace_back(); break;
        }
    }
}
void askGame(State::Inner* s, const char* what, size_t len) {
    const size_t at = s->asking++;
    s->outs[at].clear();
    if (s->owner->onAsk) s->owner->onAsk(std::string_view(what, len), s->ins[at], s->outs[at]);
    --s->asking;
}
int ask(lua_State* L) {
    size_t len = 0;
    const char* what = luaL_checklstring(L, 1, &len);
    State::Inner* s = innerOf(L);
    if (!s || s->asking >= s->ins.size()) return luaL_error(L, "too many questions within each other");
    readIn(L, s, lua_gettop(L));
    askGame(s, what, len);
    const int n = int(s->outs[s->asking].size());
    luaL_checkstack(L, n + 4, "too many answers");
    for (int i = 0; i < n; ++i) {
        const Value& v = s->outs[s->asking][size_t(i)];
        switch (v.kind) {
            case Value::Kind::Nil: lua_pushnil(L); break;
            case Value::Kind::Bool: lua_pushboolean(L, v.yes); break;
            case Value::Kind::Number: lua_pushnumber(L, v.number); break;
            case Value::Kind::Text: lua_pushlstring(L, v.text.data(), v.text.size()); break;
        }
    }
    return n;
}
int serve(lua_State* L) {
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushlightuserdata(L, const_cast<char*>(&kServed));
    lua_rawget(L, LUA_REGISTRYINDEX);
    lua_pushvalue(L, 1);
    lua_pushvalue(L, 2);
    lua_rawset(L, -3);
    return 0;
}

int memory(lua_State* L) {  // all of collectgarbage that a mod gets
    lua_pushnumber(L, lua_Number(lua_gc(L, LUA_GCCOUNT, 0)) + lua_Number(lua_gc(L, LUA_GCCOUNTB, 0)) / 1024);
    return 1;
}

int trace(lua_State* L) {
    const char* text = lua_tostring(L, 1);
    luaL_traceback(L, L, text ? text : "an error that is no text", 1);
    return 1;
}

// What only the language itself can put right: errors that may not be caught, and a watch on each coroutine.
constexpr char kFence[] = R"lua(
local stopped = ...
local pcall0, xpcall0, error0, resume0 = pcall, xpcall, error, coroutine.resume
local function out(...)
    if stopped() then error0("stopped", 0) end
    return ...
end
function pcall(...) return out(pcall0(...)) end
-- While an error of the watch goes up, nobody looks at the clock: the mod's own handler is not asked then.
function xpcall(f, h, ...)
    return out(xpcall0(f, function(e)
        if stopped() then return e end
        return h(e)
    end, ...))
end
function coroutine.resume(...) return out(resume0(...)) end
local load0, concat, kind, most = load, table.concat, type, ({...})[2]
function load(from, name, ...)
    if kind(from) == "function" then
        local all, size = {}, 0
        while true do
            local piece = from()
            if piece == nil or piece == "" then break end
            if kind(piece) ~= "string" then return nil, "load: the function must give texts" end
            size = size + #piece
            if size > most then return nil, "load: the text would be too long" end
            all[#all + 1] = piece
        end
        from, name = concat(all), name or "=(load)"
    end
    return load0(from, name, ...)
end
local date, time, clock, difftime = os.date, os.time, os.clock, os.difftime
os = {date = date, time = time, clock = clock, difftime = difftime}
debug = {traceback = debug.traceback}
for _, name in ipairs{"dofile", "loadfile", "loadstring", "require", "module", "package", "io", "ffi", "jit", "newproxy", "getfenv", "setfenv", "gcinfo"} do _G[name] = nil end
string.dump, math.randomseed = nil, nil
)lua";

int open(lua_State* L) {
    for (const auto& [name, f] : {std::pair<const char*, lua_CFunction>{"", luaopen_base}, {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
                                  {LUA_MATHLIBNAME, luaopen_math}, {LUA_DBLIBNAME, luaopen_debug}, {LUA_BITLIBNAME, luaopen_bit}, {LUA_OSLIBNAME, luaopen_os}}) {
        lua_pushcfunction(L, f);
        lua_pushstring(L, name);
        lua_call(L, 1, 0);
    }
    lua_pushcfunction(L, print); lua_setglobal(L, "print");
    lua_pushcfunction(L, load); lua_setglobal(L, "load");
    lua_pushcfunction(L, memory); lua_setglobal(L, "collectgarbage");
    lua_getglobal(L, "string");
    lua_getfield(L, -1, "rep");
    lua_pushcclosure(L, rep, 1);
    lua_setfield(L, -2, "rep");
    lua_pop(L, 1);
    lua_pushlightuserdata(L, const_cast<char*>(&kServed));
    lua_newtable(L);
    lua_rawset(L, LUA_REGISTRYINDEX);
    lua_pushlightuserdata(L, const_cast<char*>(&kSecrets));
    lua_newtable(L);
    lua_pushcfunction(L, ask); lua_setfield(L, -2, "ask");
    lua_pushcfunction(L, serve); lua_setfield(L, -2, "serve");
    lua_pushcfunction(L, isStopped); lua_setfield(L, -2, "stopped");
    lua_getglobal(L, "setfenv"); lua_setfield(L, -2, "setfenv");
    lua_rawset(L, LUA_REGISTRYINDEX);
    if (luaL_loadbuffer(L, kFence, sizeof kFence - 1, "=fence")) return lua_error(L);
    lua_pushcfunction(L, isStopped);
    lua_pushnumber(L, lua_Number(innerOf(L)->limits.text));
    lua_call(L, 2, 0);
    return 0;
}

}  // namespace

bool available() { return true; }
std::string version() { return LUAJIT_VERSION; }

State::State(const Limits& limits) : inner_(std::make_unique<Inner>()) {
    inner_->owner = this;
    inner_->limits = limits;
    inner_->ins.resize(8);
    inner_->outs.resize(8);
    lua_State* L = luaL_newstate();
    if (!L) return;
    lua_pushlightuserdata(L, const_cast<char*>(&kInner));
    lua_pushlightuserdata(L, inner_.get());
    lua_rawset(L, LUA_REGISTRYINDEX);
    luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);  // machine code would not look at the clock
    lua_pushcfunction(L, open);
    if (lua_pcall(L, 0, 0, 0)) {
        lua_close(L);
        return;
    }
    inner_->L = L;
}

State::~State() {
    if (inner_->L) lua_close(inner_->L);
}

namespace {
Value toValue(lua_State* L, int i) {
    switch (lua_type(L, i)) {
        case LUA_TBOOLEAN: return Value(lua_toboolean(L, i) != 0);
        case LUA_TNUMBER: return Value(double(lua_tonumber(L, i)));
        case LUA_TSTRING: {
            size_t len = 0;
            const char* t = lua_tolstring(L, i, &len);
            return Value(std::string(t, len));
        }
        default: return {};
    }
}
}  // namespace

Result State::run(std::string_view text, const std::string& name) { return enter(&text, name, false, {}, nullptr); }
Result State::prepare(std::string_view text, const std::string& name) {
    const double was = inner_->limits.seconds;
    inner_->limits.seconds = 10;
    Result r = enter(&text, name, true, {}, nullptr);
    inner_->limits.seconds = was;
    return r;
}
Result State::call(const std::string& name, const Values& in, Values* out) { return enter(nullptr, name, false, in, out); }
void State::setSeconds(double s) { inner_->limits.seconds = s; }

// Into the language: a text, or what has been put there to be called.
Result State::enter(const std::string_view* text, const std::string& name, bool secrets, const Values& in, Values* out) {
    Result r;
    lua_State* L = inner_->L;
    if (!L) {
        r.error = "the language could not be started";
        return r;
    }
    const auto from = Clock::now();
    const size_t asking = inner_->asking;
    if (inner_->depth++ == 0) {  // a call within a call has what is left of the first one's time
        inner_->stopped = false;
        inner_->until = from + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(inner_->limits.seconds));
        lua_sethook(L, watch, LUA_MASKCOUNT, kSteps);
    }
    const int top = lua_gettop(L);
    lua_pushcfunction(L, trace);
    int bad = 0, args = 0;
    if (text) {
        bad = luaL_loadbufferx(L, text->data(), text->size(), ("=" + name).c_str(), "t");
        if (!bad && secrets) {
            lua_pushlightuserdata(L, const_cast<char*>(&kSecrets));
            lua_rawget(L, LUA_REGISTRYINDEX);
            args = 1;
        }
    } else {
        lua_pushlightuserdata(L, const_cast<char*>(&kServed));
        lua_rawget(L, LUA_REGISTRYINDEX);
        lua_getfield(L, -1, name.c_str());
        lua_remove(L, -2);
        for (const Value& v : in) {
            switch (v.kind) {
                case Value::Kind::Nil: lua_pushnil(L); break;
                case Value::Kind::Bool: lua_pushboolean(L, v.yes); break;
                case Value::Kind::Number: lua_pushnumber(L, v.number); break;
                case Value::Kind::Text: lua_pushlstring(L, v.text.data(), v.text.size()); break;
            }
        }
        args = int(in.size());
    }
    if (!bad) bad = lua_pcall(L, args, out ? LUA_MULTRET : 0, top + 1);
    if (!bad && out)
        for (int i = top + 2; i <= lua_gettop(L); ++i) out->push_back(toValue(L, i));
    if (bad) {
        inner_->asking = asking;
        const char* e = lua_tostring(L, -1);
        r.error = e ? e : "an error that is no text";
    }
    if (inner_->stopped) r.error = "stopped, for " + std::string(inner_->why) + "\n" + r.error;
    lua_settop(L, top);
    r.stopped = inner_->stopped;
    r.ok = !bad && !r.stopped;
    if (--inner_->depth == 0) {
        if (r.stopped) {
            // Does the watch still look? If not, this state is given up rather than run without it.
            const unsigned before = inner_->looks;
            inner_->stopped = false;
            inner_->until = Clock::now() + std::chrono::seconds(5);
            if (luaL_dostring(L, "for i = 1, 50000 do end")) lua_pop(L, 1);
            if (inner_->looks == before) {
                lua_close(L);
                inner_->L = nullptr;
                r.error += "\n(the watch was lost: nothing more is run in this state)";
                return r;
            }
        }
        lua_sethook(L, nullptr, 0, 0);
        if (bytesInUse() > inner_->limits.bytes / 2) lua_gc(L, LUA_GCCOLLECT, 0);
    }
    r.seconds = std::chrono::duration<double>(Clock::now() - from).count();
    return r;
}

size_t State::bytesInUse() const { return inner_->L ? size_t(lua_gc(inner_->L, LUA_GCCOUNT, 0)) * 1024 : 0; }
void State::tidy(int steps) { if (inner_->L) lua_gc(inner_->L, LUA_GCSTEP, steps); }

#else

struct State::Inner {};
bool available() { return false; }
std::string version() { return {}; }
State::State(const Limits&) : inner_(std::make_unique<Inner>()) {}
State::~State() = default;
Result State::prepare(std::string_view, const std::string&) { return run({}, {}); }
Result State::call(const std::string&, const Values&, Values*) { return run({}, {}); }
void State::setSeconds(double) {}
Result State::run(std::string_view, const std::string&) {
    Result r;
    r.error = "this build has no Lua (tools/build-luajit.sh)";
    return r;
}
size_t State::bytesInUse() const { return 0; }
void State::tidy(int) {}

#endif

}  // namespace ash::lua

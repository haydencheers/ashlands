// Mods in Lua are kept in their place (docs/plan-lua.md, 3): what they must not reach, and how they are stopped.
#include "ash/lua/State.h"
#include "test.h"

#include <chrono>

using namespace ash::lua;

namespace {
struct Run : State {
    std::string said;
    explicit Run(const Limits& l = {}) : State(l) { onPrint = [this](const std::string& s) { said += s + "\n"; }; }
    std::string says(const std::string& text) { said.clear(); const Result r = run(text, "test"); return r.ok ? said : "error: " + r.error; }
};
#define NEEDS_LUA if (!available()) { ashtest::g_skipped = true; return; }
}  // namespace

TEST(lua_speaks_as_mods_expect) {
    NEEDS_LUA
    Run s;
    CHECK(s.says("print(1 + 1, 'a', nil, {} ~= nil)") == "2\ta\tnil\ttrue\n");
    CHECK(s.says("for i = 1, 3 do if i == 2 then goto next end print(i) ::next:: end") == "1\n3\n");
    CHECK(s.says("local t = setmetatable({}, {__pairs = function() return function(_, k) if not k then return 'x', 1 end end end}) for k in pairs(t) do print(k) end") == "x\n");
    CHECK(s.says("print(table.unpack{4, 5}, '\\x41', bit.band(6, 3))") == "4\t5\tA\t2\n" || s.says("print(table.unpack{4, 5})") == "4\t5\n");
    CHECK(s.says("local f = coroutine.wrap(function() pcall(function() coroutine.yield(7) end) coroutine.yield(8) end) print(f(), f())") == "7\t8\n");
    CHECK(s.says("local env = {} load('a = 5', 'x', 't', env)() print(env.a, a)") == "5\tnil\n");
    CHECK(s.says("x = 1") == "" && s.says("print(x)") == "1\n");  // what is set stays
}

TEST(lua_says_where_it_went_wrong) {
    NEEDS_LUA
    Run s;
    const Result r = s.run("local a = 1\nlocal b = a.b.c\n", "my mod/init.lua");
    CHECK(!r.ok && !r.stopped && r.error.find("my mod/init.lua:2:") != std::string::npos);
    CHECK(s.run("this is nothing", "x").error.find("x:1:") != std::string::npos);
    CHECK(!s.run("error({})", "x").ok);
    CHECK(s.says("print('still here')") == "still here\n");
}

TEST(lua_reaches_nothing_outside) {
    NEEDS_LUA
    Run s;
    for (const char* name : {"io", "dofile", "loadfile", "loadstring", "require", "module", "package", "ffi", "jit", "newproxy", "getfenv", "setfenv", "gcinfo",
                             "os.execute", "os.remove", "os.rename", "os.exit", "os.getenv", "os.tmpname", "os.setlocale", "string.dump", "debug.getregistry",
                             "debug.sethook", "debug.getinfo", "debug.setmetatable", "debug.getupvalue", "debug.setupvalue", "math.randomseed"})
        CHECK(s.says(std::string("print(") + name + ")") == "nil\n");
    CHECK(s.says("print(os.time() > 0, os.date ~= nil)") == "true\ttrue\n");
    CHECK(s.says("print(load('\\27LJ\\2'))").find("nil") == 0);                         // what has been compiled before
    CHECK(s.says("local n = 0 print(load(function() n = n + 1 return n == 1 and '\\27LJ' or nil end))").find("nil") == 0);
    CHECK(!s.run(std::string_view("\x1bLJ\x02\x00", 5), "x").ok);
    CHECK(s.says("local done print(load(function() if done then return nil end done = true return 'return 9' end)())") == "9\n");
}

TEST(lua_is_stopped_when_it_does_not_end) {
    NEEDS_LUA
    Limits l;
    l.seconds = 0.05;
    Run s(l);
    const char* evil[] = {
        "while true do end",
        "while true do pcall(function() while true do end end) end",
        "while true do xpcall(function() while true do end end, function() return 1 end) end",
        "xpcall(function() while true do end end, function() while true do end end)",
        "local c = coroutine.create(function() while true do end end) while true do coroutine.resume(c) end",
        "while true do local c = coroutine.create(function() pcall(function() while true do end end) end) coroutine.resume(c) end",
        "coroutine.wrap(function() while true do pcall(function() while true do end end) end end)()",
        "local function f() return f() end f()",
        "setmetatable({}, {__index = function(t, k) while true do end end}).x = nil local _ = setmetatable({}, {__index = function() while true do end end}).y",
        "print(setmetatable({}, {__tostring = function() while true do end end}))",
        "table.sort({3, 2, 1}, function() while true do end end)",
        "string.gsub('aaa', 'a', function() while true do end end)",
        "load(function() return ' ' end)",
        "load(function() while true do end end) while true do end",
        "load(function() while true do end end, 'x', 't', {})",
        "xpcall(error, function() while true do end end)",
    };
    for (const char* text : evil) {
        std::fflush(stdout);
        const Result r = s.run(text, "evil");
        if (!r.stopped || r.seconds > 1.0) std::printf("      %s: %s %.2f s\n", text, r.error.c_str(), r.seconds);
        CHECK(!r.ok && r.stopped);
        CHECK(r.seconds < 1.0);
        CHECK(s.says("print('on')") == "on\n");  // the others go on
    }
}

TEST(lua_is_stopped_when_it_takes_too_much) {
    NEEDS_LUA
    Limits l;
    l.seconds = 20;
    l.bytes = size_t(32) << 20;
    l.text = size_t(1) << 20;
    Run s(l);
    Result r = s.run("local t = {} while true do t[#t + 1] = {} end", "greedy");
    CHECK(r.stopped && r.error.find("memory") != std::string::npos);
    CHECK(s.says("local a = {} for i = 1, 10 do a[i] = i end print(#a)") == "10\n");
    CHECK(s.bytesInUse() < l.bytes);  // what it took is given back
    CHECK(!s.run("return ('x'):rep(1e9)", "greedy").ok);
    CHECK(s.says("print(#('ab'):rep(3, '-'))") == "8\n");
    r = s.run("local function f() return 1 + f() end f()", "deep");
    CHECK(!r.ok && !r.stopped);  // too deep: an error like any other
    CHECK(s.says("print(pcall(error, 'mine'))") == "false\tmine\n");
}

TEST(lua_is_fast_enough) {
    NEEDS_LUA
    Limits l;
    l.seconds = 20;
    Run s(l);
    const Result r = s.run("local n = 0 for i = 1, 2e7 do n = n + i % 7 end", "count");
    std::printf("    %s: 20 million rounds in %.0f ms\n", version().c_str(), r.seconds * 1000);
    CHECK(r.ok);
}

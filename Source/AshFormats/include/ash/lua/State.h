// The language mods are written in, kept in its place (docs/plan-lua.md, 3). One state for each of the two worlds of mods.
// No file, no other program, no machine code, and a limit of time and memory for each call. A call that goes over it is stopped, and the
// program cannot catch that. Without LuaJIT (tools/build-luajit.sh) nothing runs, and available() says so.
#pragma once

#include "ash/Export.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ash::lua {

ASH_API bool available();
ASH_API std::string version();

// What goes between the language and the game: nothing, yes or no, a number, a text.
struct Value {
    enum class Kind { Nil, Bool, Number, Text } kind = Kind::Nil;
    bool yes = false;
    double number = 0;
    std::string text;
    Value() = default;
    Value(bool b) : kind(Kind::Bool), yes(b) {}
    Value(double n) : kind(Kind::Number), number(n) {}
    Value(int n) : Value(double(n)) {}
    Value(std::string s) : kind(Kind::Text), text(std::move(s)) {}
    Value(const char* s) : Value(std::string(s)) {}
    bool isText() const { return kind == Kind::Text; }
    bool isNumber() const { return kind == Kind::Number; }
    bool given() const { return kind != Kind::Nil; }
};
using Values = std::vector<Value>;

struct Limits {
    double seconds = 0.25;   // for one call from outside
    size_t bytes = size_t(256) << 20;
    size_t text = size_t(16) << 20;  // the longest text made at once
};

struct Result {
    bool ok = false;
    bool stopped = false;    // over a limit: whoever it was should not be called again
    std::string error;       // with the file and the line
    double seconds = 0;
};

class ASH_API State {
public:
    explicit State(const Limits& limits = {});
    ~State();
    State(const State&) = delete;
    State& operator=(const State&) = delete;

    // Runs a text. `name` is what errors call it.
    Result run(std::string_view text, const std::string& name);
    // Our own text, before any of a mod: it gets what mods do not have (setfenv, load within an environment, `ask`) as a table, and may keep it.
    // It is given ten seconds.
    Result prepare(std::string_view text, const std::string& name);
    // Calls what the prepared text has put under this name (`serve`). `out`: what it gives back.
    Result call(const std::string& name, const Values& in, Values* out = nullptr);
    // The game answers what the prepared text asks. It must raise nothing.
    std::function<void(std::string_view what, const Values& in, Values& out)> onAsk;
    void setSeconds(double s);
    size_t bytesInUse() const;
    void tidy(int steps);    // a little cleaning up, each frame
    std::function<void(const std::string&)> onPrint;

    struct Inner;
private:
    Result enter(const std::string_view* text, const std::string& name, bool secrets, const Values& in, Values* out);
    std::unique_ptr<Inner> inner_;
};

}  // namespace ash::lua

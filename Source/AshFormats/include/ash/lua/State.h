// The language mods are written in, kept in its place (docs/plan-lua.md, 3). One state for each of the two worlds of mods.
// No file, no other program, no machine code, and a limit of time and memory for each call. A call that goes over it is stopped, and the
// program cannot catch that. Without LuaJIT (tools/build-luajit.sh) nothing runs, and available() says so.
#pragma once

#include "ash/Export.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace ash::lua {

ASH_API bool available();
ASH_API std::string version();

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
    size_t bytesInUse() const;
    void tidy(int steps);    // a little cleaning up, each frame
    std::function<void(const std::string&)> onPrint;

    struct Inner;
private:
    std::unique_ptr<Inner> inner_;
};

}  // namespace ash::lua

// Script virtual machine. Spec: spec/script-runtime.md §2-§5, §8.
//
// Morrowind scripts are not coroutines: every run goes from the top of the program to End or
// Return. The VM keeps nothing between runs except locals (and its global-script table).
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <map>
#include <memory>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "ash/script/Compiler.h"
#include "ash/script/Host.h"

namespace ash::esm {
class WorldDatabase;
}

namespace ash::script {

// Compiled scripts by id (case-insensitive), compiled on first use from registered sources.
class ASH_API ScriptLibrary {
public:
    // Registers every SCPT of the database (merged set) and its GLOB names as known globals.
    void addDatabase(const esm::WorldDatabase& db);
    // Registers one script source under `id` (replaces an earlier one).
    void addSource(std::string_view id, std::string source);
    void addGlobalName(std::string_view name);

    // Compiles on first use. Null if unknown or the source does not compile (reported once in errors()).
    const Program* find(std::string_view id);
    bool has(std::string_view id) const;
    // A dialogue result fragment compiled against the speaker's script (null owner: names by name).
    // Cached by (text, owner).
    const Program* fragment(std::string_view source, const Program* owner);

    bool isGlobal(std::string_view name) const;
    const std::vector<std::string>& errors() const { return errors_; }
    std::function<void(const std::string&)> onError;  // told of each as it is found

private:
    struct Entry {
        std::string id;
        std::string source;
        std::shared_ptr<Program> program;  // shared: exported class (see FakeHost.h)
        bool tried = false;
    };
    CompileOptions options(const Program* owner) const;

    std::map<std::string, Entry> scripts_;   // lower-cased id
    std::set<std::string> globals_;          // lower-cased
    std::map<std::pair<std::string, const Program*>, std::shared_ptr<Program>> fragments_;
    std::vector<std::string> errors_;
};

enum class RunStatus : uint8_t {
    Ok,        // reached End or Return
    CapHit,    // a while loop exceeded the iteration cap; the rest of the run was abandoned
    Error,     // bad program (stack underflow etc.; never for compiled data)
};

// A running global script (StartScript). Its locals live here.
struct GlobalInstance {
    const Program* program = nullptr;
    Locals locals;
    RefHandle target;      // ref->StartScript: implicit reference of the script (spec §2)
    bool active = true;
    uint64_t startOrder = 0;
};

class ASH_API Vm {
public:
    Vm(Host& host, ScriptLibrary& library);

    // ---- Frame ----
    // Sets GetSecondsPassed for the runs that follow.
    void beginFrame(float dt) { dt_ = dt; }
    // Runs every active global script once, in start order. Scripts started during the pass run
    // from the next pass; stopped ones are skipped from now on.
    void runGlobalScripts();
    // Runs an object script once: `locals` must be built for its program. `self` is the implicit reference.
    RunStatus runObject(RefHandle self, Locals& locals);
    // Runs a compiled program once with explicit locals (null: no locals; slot ops read 0).
    RunStatus run(const Program& p, Locals* locals, RefHandle self);
    // Runs a dialogue result fragment for `speaker`, against the speaker's script locals if any.
    RunStatus runFragment(std::string_view source, RefHandle speaker);

    // ---- Global scripts (the VM owns them) ----
    bool startScript(std::string_view id, RefHandle target = {});
    void stopScript(std::string_view id);
    bool scriptRunning(std::string_view id) const;
    // Every instance ever started (active or stopped, locals kept), keyed by lower-cased id.
    const std::map<std::string, GlobalInstance>& globalScripts() const { return globals_; }
    GlobalInstance* globalScript(std::string_view id);

    // ---- Settings ----
    void setWhileCap(uint32_t cap) { whileCap_ = cap; }
    void setRandomSeed(uint64_t seed) { rng_ = seed ? seed : 0x9E3779B97F4A7C15ull; }
    // Counters for tests and the debug overlay.
    uint64_t capHits() const { return capHits_; }
    uint64_t hostCalls() const { return hostCalls_; }

private:
    struct Context;
    double callFunction(Context& cx, const Instr& in, std::span<Value> args);
    bool readName(Context& cx, std::string_view name, double& out);
    void writeName(Context& cx, std::string_view name, double v);
    Locals* memberLocals(Context& cx, std::string_view object);
    void warnOnce(const Context& cx, int line, const std::string& key, const std::string& message);
    void report(const Context& cx, int line, Severity sev, const std::string& message);
    double random01();

    Host& host_;
    ScriptLibrary& library_;
    std::map<std::string, GlobalInstance> globals_;
    uint64_t nextStart_ = 1;
    float dt_ = 0;
    uint32_t whileCap_ = 10000;
    uint64_t rng_ = 0x9E3779B97F4A7C15ull;
    uint64_t capHits_ = 0, hostCalls_ = 0;
    std::set<std::string> warned_;
};

}  // namespace ash::script

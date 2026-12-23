// A Host for tests and tools: in-memory globals and references, every function returns 0 unless
// a handler says otherwise, and every call is recorded. Spec: spec/script-runtime.md §5.3.
#pragma once

#include "ash/Export.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "ash/script/Host.h"
#include "ash/script/Vm.h"

namespace ash::script {

class ASH_API FakeHost : public Host {
public:
    struct Call {
        std::string function;      // table name, e.g. "AddItem"
        uint64_t self = 0;
        std::string ref;           // explicit ref id ("" = implicit)
        std::vector<std::string> args;  // numbers printed with %g
        std::string text() const;  // "AddItem gold_001 5" / "player->AddItem ..."
    };

    explicit FakeHost(ScriptLibrary* library = nullptr) : library_(library) {}

    // ---- Setup ----
    void defineGlobal(std::string_view name, double value);
    // A reference with an id; its locals come from `script` (may be ""). Returns its handle.
    RefHandle addRef(std::string_view id, std::string_view script = "");
    // When true (default), findRef of an unknown id creates a script-less reference for it.
    bool autoCreateRefs = true;
    // Script of an auto-created reference, by id (e.g. the base record's SCRI). Null: none.
    std::function<std::string(std::string_view id)> scriptForId;
    // Answers calls (after they are recorded); return true to use `result`.
    std::function<bool(const CallInfo&, std::span<const Value>, double& result)> handler;
    bool recordCalls = true;

    // ---- Inspection ----
    std::vector<Call> calls;
    std::vector<Diagnostic> diagnostics;
    std::map<std::string, size_t> callCounts;   // by function name, always counted
    double global(std::string_view name) const;
    Locals* locals(std::string_view refId);
    std::string refId(RefHandle r) const;
    void clearLog() { calls.clear(); diagnostics.clear(); }

    // ---- Host ----
    bool getGlobal(std::string_view name, double& out) override;
    bool setGlobal(std::string_view name, double value) override;
    RefHandle findRef(std::string_view id) override;
    Locals* localsOf(RefHandle ref) override;
    double call(const CallInfo& c, std::span<const Value> args) override;
    void diagnostic(const Diagnostic& d) override;

private:
    struct Ref {
        std::string id;
        std::string script;
        std::shared_ptr<Locals> locals;  // shared, not unique: the class is exported (copy members instantiated)
    };
    ScriptLibrary* library_;
    std::map<std::string, double> globals_;   // lower-cased
    std::map<std::string, uint64_t> byId_;    // lower-cased
    std::map<uint64_t, Ref> refs_;
    uint64_t next_ = 1;
};

}  // namespace ash::script

// The game side of the script VM. Spec: spec/script-runtime.md §5.
//
// The VM owns control flow, expression evaluation, locals of global scripts and a small core of
// functions that need no game state; everything else goes through this interface. The Unreal
// runtime implements it; tests use FakeHost (FakeHost.h).
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ash/script/Compiler.h"

namespace ash::script {

// A placed reference (or the player). 0 = none. The host chooses the numbering.
struct RefHandle {
    uint64_t id = 0;
    explicit operator bool() const { return id != 0; }
    bool operator==(const RefHandle&) const = default;
};

// A call argument: a number, or a string (an id, a message, a format result). Strings point into
// the program's string pool or the VM's scratch space: valid for the duration of the call only.
struct Value {
    bool isString = false;
    double number = 0;
    std::string_view text;

    static Value num(double v) { return Value{false, v, {}}; }
    static Value str(std::string_view s) { return Value{true, 0, s}; }
};

// Typed local variables of one script instance (the slot layout of `program()`). The owner (the
// host for object scripts, the VM for global scripts) keeps them across frames and saves them.
class ASH_API Locals {
public:
    Locals() = default;
    explicit Locals(const Program& p);

    const Program* program() const { return program_; }
    double get(LocalSlot s) const;
    // Stores with the variable's type: short/long truncate toward zero and wrap, float rounds to float.
    void set(LocalSlot s, double v);
    // By name, case-insensitive. False if the script declares no such variable.
    bool find(std::string_view name, LocalSlot& out) const { return program_ && program_->findLocal(name, out); }

    std::vector<int16_t> shorts;
    std::vector<int32_t> longs;
    std::vector<float> floats;

private:
    const Program* program_ = nullptr;
};

// The names of a script's variables in the order of their numbers: "a,b;c;d" (shorts; longs; floats), lower-cased. Kept with a save.
ASH_API std::string layoutOf(const Program& p);
// Gives `to` the values of an older version of its script, by name. Without a layout (older saves): by number, if there are as many.
ASH_API void carryOver(Locals& to, std::span<const int16_t> shorts, std::span<const int32_t> longs, std::span<const float> floats, std::string_view layout);

// Value conversions used for every store (spec §4).
ASH_API int16_t toShort(double v);
ASH_API int32_t toLong(double v);

struct CallInfo {
    FunctionId fn = kNoFunction;
    RefHandle self;             // the reference the function acts on (explicit `ref->`, else implicit)
    bool explicitRef = false;   // written as ref->Func
    std::string_view refId;     // the id written before ->, if any
    RefHandle caller;           // the running instance's own reference (0 for an untargeted global script)
    std::string_view script;    // running script name ("" for a fragment)
    int line = 0;
};

enum class Severity : uint8_t { Warning, Error };

struct Diagnostic {
    Severity severity = Severity::Warning;
    std::string script;
    int line = 0;
    std::string message;
};

class Host {
public:
    virtual ~Host() = default;

    // GLOB globals. The host applies the global's type (s/l truncate like locals). False if unknown.
    virtual bool getGlobal(std::string_view name, double& out) = 0;
    virtual bool setGlobal(std::string_view name, double value) = 0;

    // A reference by id ("player" included): first match, active cells first. 0 if none.
    virtual RefHandle findRef(std::string_view id) = 0;
    // The locals of a reference's script, created zeroed on first access if its base has a script.
    // Null if the reference has no script. Build them with Locals(*library.find(scriptId)).
    virtual Locals* localsOf(RefHandle ref) = 0;

    // Every function in the table not implemented by the VM core (spec §5.2). MessageBox and Say
    // arrive with their text already formatted (args[0] / args[1]); MessageBox's further
    // arguments are the button labels. Returns the function's value (0 for commands).
    virtual double call(const CallInfo& c, std::span<const Value> args) = 0;

    virtual void diagnostic(const Diagnostic& d) = 0;
};

}  // namespace ash::script

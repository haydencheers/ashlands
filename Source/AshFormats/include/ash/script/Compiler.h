// Script compiler: AST -> bytecode of our own design. Spec: spec/script-runtime.md §6.
//
// A Program is a flat array of fixed-size instructions for a small stack machine, plus constant
// pools and a parallel line table. Locals are resolved to typed slots (short/long/float, SCVR
// order), functions to FunctionId (index into functionTable()). Names that cannot be resolved at
// compile time (dialogue fragments without a speaker layout, data typos) become by-name loads that
// the VM resolves at run time.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ash/script/Ast.h"

namespace ash::script {

// Index into functionTable(). kNoFunction for names not in the table.
using FunctionId = uint16_t;
constexpr FunctionId kNoFunction = 0xFFFF;
ASH_API FunctionId functionId(std::string_view name);   // case-insensitive
ASH_API const char* functionName(FunctionId id);        // "?" for kNoFunction / out of range

enum class Opcode : uint8_t {
    PushNum,      // b = number pool index
    PushStr,      // b = string pool index
    LoadLocal,    // a = slot, argc = VarType
    StoreLocal,   // a = slot, argc = VarType; pops
    LoadGlobal,   // b = string (global name)
    StoreGlobal,  // b = string; pops
    LoadName,     // b = string: resolved at run time (own locals by name, then global, else 0 + warning)
    StoreName,    // b = string; pops
    LoadMember,   // a = string (object id), b = string (variable)
    StoreMember,  // a = string (object id), b = string (variable); pops
    Neg,
    Add, Sub, Mul, Div,
    Eq, Ne, Lt, Le, Gt, Ge,
    Call,         // a = FunctionId, argc = arguments on the stack, b = string (explicit ref) or kNoRef; pushes result
    CallVoid,     // as Call, result discarded (command statement)
    CallUnknown,  // a = string (function name), argc, b = ref or kNoRef; pops args, pushes 0
    Jump,         // b = target
    JumpIfFalse,  // b = target; pops condition
    Loop,         // b = target: backward jump of a while loop, counted against the iteration cap
    Pop,
    Return,
    Count
};
ASH_API const char* opcodeName(Opcode op);

constexpr uint32_t kNoRef = 0xFFFFFFFF;

struct Instr {
    Opcode op = Opcode::Return;
    uint8_t argc = 0;   // call argument count, or VarType for local access
    uint16_t a = 0;
    uint32_t b = 0;
};
static_assert(sizeof(Instr) == 8, "instructions are 8 bytes");

struct LocalSlot {
    VarType type = VarType::Short;
    uint16_t index = 0;   // within its type
};

struct LocalInfo {
    std::string name;     // as declared
    LocalSlot slot;
};

struct Program {
    std::string name;                 // script id ("" for a fragment)
    bool fragment = false;
    const Program* owner = nullptr;   // fragment: layout it was compiled against (its slots index that layout)
    // Locals in SCVR order (shorts, longs, floats; declaration order within a type; duplicates kept).
    std::vector<LocalInfo> locals;
    uint16_t numShorts = 0, numLongs = 0, numFloats = 0;
    std::vector<Instr> code;
    std::vector<int32_t> lines;       // source line of each instruction
    std::vector<double> numbers;
    std::vector<std::string> strings;
    bool usesOnActivate = false;      // the engine leaves activation to the script (spec §3)

    // Case-insensitive; the first declaration wins (T28).
    ASH_API bool findLocal(std::string_view name, LocalSlot& out) const;
};

enum class CompileNoteKind : uint8_t {
    UnresolvedName,    // not a local or a known global: looked up at run time
    UnknownFunction,   // not in the function table: calls return 0
    TooManyConstants,  // pool overflow (never in the data)
};

struct CompileNote {
    CompileNoteKind kind = CompileNoteKind::UnresolvedName;
    int line = 0;
    std::string detail;
};

struct CompileOptions {
    // Fragments: the speaker's script; its locals resolve to slots. Null: by name at run time.
    const Program* owner = nullptr;
    // Known globals (GLOB). Null: every non-local name is resolved at run time.
    std::function<bool(std::string_view)> isGlobal;
};

struct CompileResult {
    bool ok = false;
    std::string error;
    int errorLine = 0;
    std::unique_ptr<Program> program;
    std::vector<CompileNote> notes;
};

// Compiles a parsed script (ast.name non-empty) or fragment.
ASH_API CompileResult compile(const ScriptAst& ast, bool fragment, const CompileOptions& opts = {});
// Parse + compile in one step.
ASH_API CompileResult compileScript(std::string_view source, const CompileOptions& opts = {});
ASH_API CompileResult compileFragment(std::string_view source, const CompileOptions& opts = {});

// One instruction per line: "  12 L5  Call GetItemCount argc=1 ref=player".
ASH_API std::string disassemble(const Program& p);

}  // namespace ash::script

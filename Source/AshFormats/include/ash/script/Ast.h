// Abstract syntax tree for Morrowind scripts. Spec: spec/scripts.md §4.
//
// The tree is deliberately plain (tagged structs, no virtuals) so an interpreter or a bytecode
// compiler can switch over the kinds. Every node carries the 1-based source line it started on.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ash::script {

enum class ExprKind : uint8_t {
    Number,  // number / isInteger
    String,  // text = literal contents (quotes removed)
    Name,    // text = bare identifier: a local, a global, or an object ID used as an argument
    Member,  // object.text: another object's script variable; object = object ID (objectQuoted if "...")
    Call,    // text = function; object = explicit reference ("" = the running object); children = args
    Negate,  // children[0]
    Binary,  // op, children[0] op children[1]
};

enum class BinOp : uint8_t { Add, Sub, Mul, Div, Eq, Ne, Lt, Le, Gt, Ge };
ASH_API const char* binOpText(BinOp op);
inline bool isComparison(BinOp op) { return op >= BinOp::Eq; }

struct Expr {
    ExprKind kind = ExprKind::Number;
    BinOp op = BinOp::Add;
    bool isInteger = true;     // Number: written without a decimal point
    bool objectQuoted = false; // Member / Call: the object was written as a "string"
    int line = 0;
    double number = 0;
    std::string text;
    std::string object;
    std::vector<Expr> children;
};

enum class VarType : uint8_t { Short, Long, Float };
ASH_API const char* varTypeName(VarType t);

enum class StmtKind : uint8_t {
    Declare,  // varType name: local variable declaration (also listed in ScriptAst::locals)
    Set,      // set [object.]name to value
    If,       // branches: if / elseif... / [else]
    While,    // branches[0]: condition + body
    Return,
    Call,     // value: a Call expression used as a command
};

struct Stmt;
struct Branch {
    bool hasCondition = true;  // false only for a trailing else
    int line = 0;
    Expr condition;
    std::vector<Stmt> body;
};

struct Stmt {
    StmtKind kind = StmtKind::Call;
    VarType varType = VarType::Short;
    bool objectQuoted = false;
    int line = 0;
    std::string name;    // Declare: variable; Set: target variable
    std::string object;  // Set: target object ("" = local or global)
    Expr value;          // Set: value; Call: the call
    std::vector<Branch> branches;  // If / While
};

struct LocalVar {
    std::string name;
    VarType type = VarType::Short;
    int line = 0;
};

struct ScriptAst {
    std::string name;     // Begin name ("" for a dialogue result fragment)
    int beginLine = 0;
    int endLine = 0;
    // Every declaration in source order, duplicates included. Grouped by type (shorts, then longs, then
    // floats) this is exactly the SCVR slot list (V). Name lookup uses the first declaration.
    std::vector<LocalVar> locals;
    std::vector<Stmt> body;
};

// S-expression rendering used by tests and the dump tool, e.g. (if (== (call GetJournalIndex A1) 10) ...).
ASH_API std::string toSExpr(const Expr& e);
ASH_API std::string toSExpr(const Stmt& s);
ASH_API std::string toSExpr(const std::vector<Stmt>& body);

// Visits every Call expression (statement calls and calls nested in expressions). `asStatement` is
// true when the call is a whole command statement.
template <typename F>
void forEachCall(const Expr& e, F&& f) {
    if (e.kind == ExprKind::Call) f(e, false);
    for (const Expr& c : e.children) forEachCall(c, f);
}
template <typename F>
void forEachCall(const std::vector<Stmt>& body, F&& f) {
    for (const Stmt& s : body) {
        switch (s.kind) {
            case StmtKind::Set: forEachCall(s.value, f); break;
            case StmtKind::Call:
                f(s.value, true);
                for (const Expr& c : s.value.children) forEachCall(c, f);
                break;
            case StmtKind::If:
            case StmtKind::While:
                for (const Branch& b : s.branches) {
                    if (b.hasCondition) forEachCall(b.condition, f);
                    forEachCall(b.body, f);
                }
                break;
            default: break;
        }
    }
}

}  // namespace ash::script

#include "ash/script/Compiler.h"

#include <cstdio>
#include <unordered_map>

#include "ash/esm/EsmFile.h"
#include "ash/script/Functions.h"
#include "ash/script/Parser.h"

namespace ash::script {

using esm::toLowerAscii;

FunctionId functionId(std::string_view name) {
    const FunctionSig* f = findFunction(name);
    if (!f) return kNoFunction;
    return FunctionId(f - functionTable().data());
}

const char* functionName(FunctionId id) {
    auto t = functionTable();
    return id < t.size() ? t[id].name : "?";
}

const char* opcodeName(Opcode op) {
    static const char* const names[] = {
        "PushNum",  "PushStr",    "LoadLocal", "StoreLocal", "LoadGlobal", "StoreGlobal", "LoadName",
        "StoreName", "LoadMember", "StoreMember", "Neg", "Add", "Sub", "Mul", "Div", "Eq", "Ne", "Lt", "Le",
        "Gt", "Ge", "Call", "CallVoid", "CallUnknown", "Jump", "JumpIfFalse", "Loop", "Pop", "Return",
    };
    static_assert(sizeof(names) / sizeof(names[0]) == size_t(Opcode::Count));
    return size_t(op) < size_t(Opcode::Count) ? names[size_t(op)] : "?";
}

bool Program::findLocal(std::string_view wanted, LocalSlot& out) const {
    for (const LocalInfo& l : locals) {
        if (l.name.size() != wanted.size()) continue;
        bool same = true;
        for (size_t i = 0; i < wanted.size() && same; ++i) {
            char a = l.name[i], b = wanted[i];
            if (a >= 'A' && a <= 'Z') a = char(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = char(b - 'A' + 'a');
            same = a == b;
        }
        if (same) {
            out = l.slot;
            return true;
        }
    }
    return false;
}

namespace {

// Argument kind of argument `i` of a signature: the letters of FunctionSig::args without '|'.
// Past the end, "x*" repeats x, and a bare "|*" cycles the required letters (Choice "sn|*" takes
// text/number pairs). A format string's trailing values are plain values ('n').
char argKind(const FunctionSig& sig, size_t i) {
    std::string letters;
    size_t required = 0;
    char repeat = 0;
    bool cycle = false;
    for (const char* p = sig.args; *p; ++p) {
        if (*p == ' ') continue;
        if (*p == '|') {
            required = letters.size();
            if (p[1] == '*') cycle = true;
            continue;
        }
        if (*p == '*') {
            repeat = letters.empty() ? 'n' : letters.back();
            continue;
        }
        letters.push_back(*p);
    }
    char k;
    if (i < letters.size()) k = letters[i];
    else if (cycle && required > 0) k = letters[i % required];
    else k = repeat ? repeat : 'n';
    if (k == 'f' && i > 0) k = 'n';
    return k;
}

class Compiler {
public:
    Compiler(const CompileOptions& opts, CompileResult& out) : opts_(opts), out_(out) {}

    bool run(const ScriptAst& ast, bool fragment) {
        p_ = std::make_unique<Program>();
        p_->name = ast.name;
        p_->fragment = fragment;
        p_->owner = fragment ? opts_.owner : nullptr;
        // Slots: shorts, then longs, then floats, each in declaration order (= SCVR order).
        for (VarType t : {VarType::Short, VarType::Long, VarType::Float}) {
            uint16_t n = 0;
            for (const LocalVar& v : ast.locals) {
                if (v.type != t) continue;
                p_->locals.push_back(LocalInfo{v.name, LocalSlot{t, n++}});
            }
            if (t == VarType::Short) p_->numShorts = n;
            if (t == VarType::Long) p_->numLongs = n;
            if (t == VarType::Float) p_->numFloats = n;
        }
        body(ast.body);
        emit(Opcode::Return, ast.endLine);
        if (failed_) return false;
        out_.program = std::move(p_);
        return true;
    }

private:
    size_t emit(Opcode op, int line, uint16_t a = 0, uint32_t b = 0, uint8_t argc = 0) {
        p_->code.push_back(Instr{op, argc, a, b});
        p_->lines.push_back(line);
        return p_->code.size() - 1;
    }

    uint32_t str(std::string_view s, int line) {
        auto it = strIndex_.find(std::string(s));
        if (it != strIndex_.end()) return it->second;
        uint32_t i = uint32_t(p_->strings.size());
        if (i >= 0xFFFF) fail(CompileNoteKind::TooManyConstants, line, "string pool full");
        p_->strings.emplace_back(s);
        strIndex_.emplace(std::string(s), i);
        return i;
    }

    uint32_t num(double v) {
        for (size_t i = 0; i < p_->numbers.size(); ++i)
            if (p_->numbers[i] == v) return uint32_t(i);
        p_->numbers.push_back(v);
        return uint32_t(p_->numbers.size() - 1);
    }

    void fail(CompileNoteKind k, int line, const char* msg) {
        if (!failed_) {
            out_.error = msg;
            out_.errorLine = line;
        }
        failed_ = true;
        out_.notes.push_back(CompileNote{k, line, msg});
    }

    void note(CompileNoteKind k, int line, std::string_view detail) {
        out_.notes.push_back(CompileNote{k, line, std::string(detail)});
    }

    // Where a bare name lives: own (or owner's) local, a known global, or unknown until run time.
    enum class Where { Local, Global, Runtime };
    Where resolve(std::string_view name, LocalSlot& slot) const {
        const Program* layout = p_->fragment ? opts_.owner : p_.get();
        if (layout && layout->findLocal(name, slot)) return Where::Local;
        if (opts_.isGlobal && opts_.isGlobal(name)) return Where::Global;
        return Where::Runtime;
    }

    void loadName(const std::string& name, int line) {
        LocalSlot slot;
        switch (resolve(name, slot)) {
            case Where::Local: emit(Opcode::LoadLocal, line, slot.index, 0, uint8_t(slot.type)); break;
            case Where::Global: emit(Opcode::LoadGlobal, line, 0, str(name, line)); break;
            case Where::Runtime:
                // A fragment without a speaker layout resolves its names at run time by design.
                if (!(p_->fragment && !opts_.owner)) note(CompileNoteKind::UnresolvedName, line, name);
                emit(Opcode::LoadName, line, 0, str(name, line));
                break;
        }
    }

    void storeName(const std::string& name, int line) {
        LocalSlot slot;
        switch (resolve(name, slot)) {
            case Where::Local: emit(Opcode::StoreLocal, line, slot.index, 0, uint8_t(slot.type)); break;
            case Where::Global: emit(Opcode::StoreGlobal, line, 0, str(name, line)); break;
            case Where::Runtime:
                if (!(p_->fragment && !opts_.owner)) note(CompileNoteKind::UnresolvedName, line, name);
                emit(Opcode::StoreName, line, 0, str(name, line));
                break;
        }
    }

    void expr(const Expr& e) {
        switch (e.kind) {
            case ExprKind::Number: emit(Opcode::PushNum, e.line, 0, num(e.number)); break;
            case ExprKind::String: emit(Opcode::PushStr, e.line, 0, str(e.text, e.line)); break;
            case ExprKind::Name: loadName(e.text, e.line); break;
            case ExprKind::Member:
                emit(Opcode::LoadMember, e.line, uint16_t(str(e.object, e.line)), str(e.text, e.line));
                break;
            case ExprKind::Call: call(e, false); break;
            case ExprKind::Negate:
                expr(e.children[0]);
                emit(Opcode::Neg, e.line);
                break;
            case ExprKind::Binary: {
                expr(e.children[0]);
                expr(e.children[1]);
                static const Opcode ops[] = {Opcode::Add, Opcode::Sub, Opcode::Mul, Opcode::Div, Opcode::Eq,
                                             Opcode::Ne,  Opcode::Lt,  Opcode::Le,  Opcode::Gt,  Opcode::Ge};
                emit(ops[size_t(e.op)], e.line);
                break;
            }
        }
    }

    void call(const Expr& e, bool statement) {
        const FunctionSig* sig = findFunction(e.text);
        for (size_t i = 0; i < e.children.size(); ++i) {
            const Expr& arg = e.children[i];
            char kind = sig ? argKind(*sig, i) : 's';
            if (arg.kind == ExprKind::Name && kind != 'n') {
                // IDs, strings and axis letters written as bare words.
                emit(Opcode::PushStr, arg.line, 0, str(arg.text, arg.line));
            } else {
                expr(arg);
            }
        }
        uint32_t ref = e.object.empty() ? kNoRef : str(e.object, e.line);
        uint8_t argc = uint8_t(e.children.size() > 255 ? 255 : e.children.size());
        if (!sig) {
            note(CompileNoteKind::UnknownFunction, e.line, e.text);
            emit(Opcode::CallUnknown, e.line, uint16_t(str(e.text, e.line)), ref, argc);
            if (statement) emit(Opcode::Pop, e.line);
            return;
        }
        FunctionId id = FunctionId(sig - functionTable().data());
        if (id == functionId("OnActivate")) p_->usesOnActivate = true;
        emit(statement ? Opcode::CallVoid : Opcode::Call, e.line, id, ref, argc);
    }

    void body(const std::vector<Stmt>& stmts) {
        for (const Stmt& s : stmts) stmt(s);
    }

    void stmt(const Stmt& s) {
        switch (s.kind) {
            case StmtKind::Declare: break;
            case StmtKind::Set:
                expr(s.value);
                if (!s.object.empty())
                    emit(Opcode::StoreMember, s.line, uint16_t(str(s.object, s.line)), str(s.name, s.line));
                else
                    storeName(s.name, s.line);
                break;
            case StmtKind::Return: emit(Opcode::Return, s.line); break;
            case StmtKind::Call: call(s.value, true); break;
            case StmtKind::If: {
                std::vector<size_t> toEnd;
                for (const Branch& b : s.branches) {
                    if (!b.hasCondition) {
                        body(b.body);
                        break;
                    }
                    expr(b.condition);
                    size_t skip = emit(Opcode::JumpIfFalse, b.line);
                    body(b.body);
                    if (&b != &s.branches.back()) toEnd.push_back(emit(Opcode::Jump, b.line));
                    p_->code[skip].b = uint32_t(p_->code.size());
                }
                for (size_t j : toEnd) p_->code[j].b = uint32_t(p_->code.size());
                break;
            }
            case StmtKind::While: {
                const Branch& b = s.branches[0];
                uint32_t top = uint32_t(p_->code.size());
                expr(b.condition);
                size_t exit = emit(Opcode::JumpIfFalse, b.line);
                body(b.body);
                emit(Opcode::Loop, b.line, 0, top);
                p_->code[exit].b = uint32_t(p_->code.size());
                break;
            }
        }
    }

    const CompileOptions& opts_;
    CompileResult& out_;
    std::unique_ptr<Program> p_;
    std::unordered_map<std::string, uint32_t> strIndex_;
    bool failed_ = false;
};

}  // namespace

CompileResult compile(const ScriptAst& ast, bool fragment, const CompileOptions& opts) {
    CompileResult r;
    Compiler c(opts, r);
    r.ok = c.run(ast, fragment);
    return r;
}

CompileResult compileScript(std::string_view source, const CompileOptions& opts) {
    ParseResult p = parseScript(source);
    if (!p.ok) {
        CompileResult r;
        r.error = p.error;
        r.errorLine = p.errorLine;
        return r;
    }
    return compile(p.script, false, opts);
}

CompileResult compileFragment(std::string_view source, const CompileOptions& opts) {
    ParseResult p = parseFragment(source);
    if (!p.ok) {
        CompileResult r;
        r.error = p.error;
        r.errorLine = p.errorLine;
        return r;
    }
    return compile(p.script, true, opts);
}

std::string disassemble(const Program& p) {
    std::string out;
    char buf[64];
    auto s = [&](uint32_t i) -> std::string { return i < p.strings.size() ? p.strings[i] : "?"; };
    for (size_t i = 0; i < p.code.size(); ++i) {
        const Instr& in = p.code[i];
        std::snprintf(buf, sizeof buf, "%4zu L%-4d %s", i, int(p.lines[i]), opcodeName(in.op));
        out += buf;
        switch (in.op) {
            case Opcode::PushNum:
                std::snprintf(buf, sizeof buf, " %g", p.numbers[in.b]);
                out += buf;
                break;
            case Opcode::PushStr: out += " \"" + s(in.b) + "\""; break;
            case Opcode::LoadLocal:
            case Opcode::StoreLocal:
                out += std::string(" ") + varTypeName(VarType(in.argc)) + "[" + std::to_string(in.a) + "]";
                break;
            case Opcode::LoadGlobal:
            case Opcode::StoreGlobal:
            case Opcode::LoadName:
            case Opcode::StoreName: out += " " + s(in.b); break;
            case Opcode::LoadMember:
            case Opcode::StoreMember: out += " " + s(in.a) + "." + s(in.b); break;
            case Opcode::Call:
            case Opcode::CallVoid:
            case Opcode::CallUnknown:
                out += std::string(" ") + (in.op == Opcode::CallUnknown ? s(in.a) : std::string(functionName(in.a)));
                out += " argc=" + std::to_string(in.argc);
                if (in.b != kNoRef) out += " ref=" + s(in.b);
                break;
            case Opcode::Jump:
            case Opcode::JumpIfFalse:
            case Opcode::Loop: out += " -> " + std::to_string(in.b); break;
            default: break;
        }
        out += "\n";
    }
    return out;
}

}  // namespace ash::script

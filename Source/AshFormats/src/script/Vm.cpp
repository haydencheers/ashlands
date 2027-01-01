#include "ash/script/Vm.h"

#include <set>

#include <algorithm>
#include <cmath>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/script/Format.h"

namespace ash::script {

using esm::toLowerAscii;

// ---- Values and locals ------------------------------------------------------------------------

int16_t toShort(double v) {
    if (!std::isfinite(v)) return 0;
    double m = std::fmod(std::trunc(v), 65536.0);
    if (m < 0) m += 65536.0;
    return int16_t(uint16_t(m));
}

int32_t toLong(double v) {
    if (!std::isfinite(v)) return 0;
    double m = std::fmod(std::trunc(v), 4294967296.0);
    if (m < 0) m += 4294967296.0;
    return int32_t(uint32_t(m));
}

Locals::Locals(const Program& p)
    : shorts(p.numShorts, 0), longs(p.numLongs, 0), floats(p.numFloats, 0.0f), program_(&p) {}

std::string layoutOf(const Program& p) {
    std::vector<std::string> names[3] = {std::vector<std::string>(p.numShorts), std::vector<std::string>(p.numLongs), std::vector<std::string>(p.numFloats)};
    for (const LocalInfo& l : p.locals) {
        auto& of = names[l.slot.type == VarType::Short ? 0 : l.slot.type == VarType::Long ? 1 : 2];
        if (l.slot.index < of.size()) of[l.slot.index] = toLowerAscii(l.name);
    }
    std::string out;
    for (int k = 0; k < 3; ++k) {
        if (k) out += ';';
        for (size_t i = 0; i < names[k].size(); ++i) out += (i ? "," : "") + names[k][i];
    }
    return out;
}

void carryOver(Locals& to, std::span<const int16_t> shorts, std::span<const int32_t> longs, std::span<const float> floats, std::string_view layout) {
    if (layout.empty() || !to.program() || layout == layoutOf(*to.program())) {
        if (shorts.size() == to.shorts.size()) to.shorts.assign(shorts.begin(), shorts.end());
        if (longs.size() == to.longs.size()) to.longs.assign(longs.begin(), longs.end());
        if (floats.size() == to.floats.size()) to.floats.assign(floats.begin(), floats.end());
        return;
    }
    int kind = 0;
    size_t at = 0, from = 0;
    std::set<std::string> done;  // of a name declared twice the first counts
    for (size_t i = 0; i <= layout.size(); ++i) {
        if (i < layout.size() && layout[i] != ',' && layout[i] != ';') continue;
        const std::string name(layout.substr(from, i - from));
        from = i + 1;
        LocalSlot s;
        if (!name.empty() && done.insert(name).second && to.find(name, s)) {
            if (kind == 0 && at < shorts.size()) to.set(s, shorts[at]);
            if (kind == 1 && at < longs.size()) to.set(s, longs[at]);
            if (kind == 2 && at < floats.size()) to.set(s, floats[at]);
        }
        ++at;
        if (i < layout.size() && layout[i] == ';') ++kind, at = 0;
    }
}

double Locals::get(LocalSlot s) const {
    switch (s.type) {
        case VarType::Short: return s.index < shorts.size() ? shorts[s.index] : 0.0;
        case VarType::Long: return s.index < longs.size() ? longs[s.index] : 0.0;
        case VarType::Float: return s.index < floats.size() ? floats[s.index] : 0.0;
    }
    return 0;
}

void Locals::set(LocalSlot s, double v) {
    switch (s.type) {
        case VarType::Short:
            if (s.index < shorts.size()) shorts[s.index] = toShort(v);
            break;
        case VarType::Long:
            if (s.index < longs.size()) longs[s.index] = toLong(v);
            break;
        case VarType::Float:
            if (s.index < floats.size()) floats[s.index] = std::isfinite(v) ? float(v) : 0.0f;
            break;
    }
}

// ---- Library ----------------------------------------------------------------------------------

void ScriptLibrary::addDatabase(const esm::WorldDatabase& db) {
    for (const auto& [key, rec] : db.scripts()) addSource(rec.id, rec.source);
    for (const auto& [name, value] : db.globals()) globals_.insert(name);
}

void ScriptLibrary::addSource(std::string_view id, std::string source) {
    Entry& e = scripts_[toLowerAscii(id)];
    e.id = std::string(id);
    e.source = std::move(source);
    e.program.reset();
    e.tried = false;
}

void ScriptLibrary::addGlobalName(std::string_view name) { globals_.insert(toLowerAscii(name)); }

bool ScriptLibrary::isGlobal(std::string_view name) const {
    return globals_.count(toLowerAscii(name)) != 0;
}

CompileOptions ScriptLibrary::options(const Program* owner) const {
    CompileOptions o;
    o.owner = owner;
    o.isGlobal = [this](std::string_view n) { return isGlobal(n); };
    return o;
}

bool ScriptLibrary::has(std::string_view id) const { return scripts_.count(toLowerAscii(id)) != 0; }

const Program* ScriptLibrary::find(std::string_view id) {
    auto it = scripts_.find(toLowerAscii(id));
    if (it == scripts_.end()) return nullptr;
    Entry& e = it->second;
    if (!e.tried) {
        e.tried = true;
        CompileResult r = compileScript(e.source, options(nullptr));
        if (r.ok) {
            e.program = std::move(r.program);
            e.program->name = e.id;  // references use the record id (SCHD), not the Begin name
        } else {
            errors_.push_back(e.id + ":" + std::to_string(r.errorLine) + ": " + r.error);
            if (onError) onError(errors_.back());
        }
    }
    return e.program.get();
}

const Program* ScriptLibrary::fragment(std::string_view source, const Program* owner) {
    auto key = std::make_pair(std::string(source), owner);
    auto it = fragments_.find(key);
    if (it != fragments_.end()) return it->second.get();
    CompileResult r = compileFragment(source, options(owner));
    if (!r.ok) {
        errors_.push_back("fragment:" + std::to_string(r.errorLine) + ": " + r.error);
        if (onError) onError(errors_.back());
    }
    Program* p = r.program.get();
    fragments_[key] = std::move(r.program);
    return p;
}

// ---- VM ---------------------------------------------------------------------------------------

namespace {

struct Core {
    FunctionId getSecondsPassed, random, getSquareRoot, startScript, stopScript, scriptRunning, messageBox, say;
};

const Core& core() {
    static const Core c{functionId("GetSecondsPassed"), functionId("Random"),     functionId("GetSquareRoot"),
                        functionId("StartScript"),      functionId("StopScript"), functionId("ScriptRunning"),
                        functionId("MessageBox"),       functionId("Say")};
    return c;
}

std::string valueText(const Value& v) {
    if (v.isString) return std::string(v.text);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v.number);
    return buf;
}

}  // namespace

struct Vm::Context {
    const Program* program = nullptr;
    Locals* locals = nullptr;
    bool slotsOk = false;   // locals match the program's slot layout
    RefHandle self;
    std::string_view name;  // for diagnostics
};

Vm::Vm(Host& host, ScriptLibrary& library) : host_(host), library_(library) {}

void Vm::report(const Context& cx, int line, Severity sev, const std::string& message) {
    host_.diagnostic(Diagnostic{sev, std::string(cx.name), line, message});
}

void Vm::warnOnce(const Context& cx, int line, const std::string& key, const std::string& message) {
    std::string k = toLowerAscii(cx.name) + '\x1f' + key;
    if (!warned_.insert(k).second) return;
    report(cx, line, Severity::Warning, message);
}

double Vm::random01() {
    // xorshift64*: deterministic for a given seed.
    rng_ ^= rng_ >> 12;
    rng_ ^= rng_ << 25;
    rng_ ^= rng_ >> 27;
    uint64_t r = rng_ * 0x2545F4914F6CDD1Dull;
    return double(r >> 11) * (1.0 / 9007199254740992.0);
}

bool Vm::readName(Context& cx, std::string_view name, double& out) {
    LocalSlot slot;
    if (cx.locals && cx.locals->find(name, slot)) {
        out = cx.locals->get(slot);
        return true;
    }
    if (!host_.getGlobal(name, out)) return false;
    if (!std::isfinite(out)) out = 0;  // e.g. GLOB ratskilled is stored as NaN
    return true;
}

void Vm::writeName(Context& cx, std::string_view name, double v) {
    LocalSlot slot;
    if (cx.locals && cx.locals->find(name, slot)) {
        cx.locals->set(slot, v);
        return;
    }
    host_.setGlobal(name, v);
}

Locals* Vm::memberLocals(Context&, std::string_view object) {
    RefHandle r = host_.findRef(object);
    if (r) {
        if (Locals* l = host_.localsOf(r)) return l;
    }
    // A global script's variables by script name (I).
    auto it = globals_.find(toLowerAscii(object));
    if (it != globals_.end()) return &it->second.locals;
    return nullptr;
}

double Vm::callFunction(Context& cx, const Instr& in, std::span<Value> args) {
    const Program& p = *cx.program;
    int line = p.lines[size_t(&in - p.code.data())];
    const Core& c = core();
    FunctionId fn = in.a;
    bool explicitRef = in.b != kNoRef;
    std::string_view refId = explicitRef ? std::string_view(p.strings[in.b]) : std::string_view();
    RefHandle self = cx.self;
    if (explicitRef) {
        self = host_.findRef(refId);
        if (!self) warnOnce(cx, line, "ref:" + toLowerAscii(refId), "unknown reference '" + std::string(refId) + "'");
    }
    auto num = [&](size_t i) { return i < args.size() && !args[i].isString ? args[i].number : 0.0; };
    auto text = [&](size_t i) { return i < args.size() ? valueText(args[i]) : std::string(); };

    // ---- Core: no game state ----
    if (fn == c.getSecondsPassed) return dt_;
    if (fn == c.random) {
        double n = std::trunc(num(0));
        return n <= 0 ? 0.0 : std::min(n - 1, std::floor(random01() * n));
    }
    if (fn == c.getSquareRoot) {
        double v = num(0);
        return v > 0 ? std::sqrt(v) : 0.0;
    }
    if (fn == c.startScript) {
        std::string id = text(0);
        // Whose script or talk starts it is who it is about, unless another is named (TeleportTanusea, "PositionCell" with nobody named).
        if (!startScript(id, self))
            warnOnce(cx, line, "start:" + toLowerAscii(id), "StartScript: unknown script '" + id + "'");
        return 0;
    }
    if (fn == c.stopScript) {
        stopScript(text(0));
        return 0;
    }
    if (fn == c.scriptRunning) return scriptRunning(text(0)) ? 1.0 : 0.0;

    // ---- Host ----
    CallInfo info;
    info.fn = fn;
    info.self = self;
    info.explicitRef = explicitRef;
    info.refId = refId;
    info.caller = cx.self;
    info.script = cx.name;
    info.line = line;
    ++hostCalls_;
    double r = 0;
    if (fn == c.messageBox && !args.empty()) {
        std::string fmt = text(0);
        size_t n = std::min(formatArgCount(fmt), args.size() - 1);
        std::string msg = formatText(fmt, args.subspan(1, n));
        std::vector<Value> out;
        out.push_back(Value::str(msg));
        for (size_t i = 1 + n; i < args.size(); ++i) out.push_back(args[i]);
        r = host_.call(info, out);
    } else if (fn == c.say && args.size() >= 2) {
        std::string msg = formatText(text(1), {});
        Value out[2] = {args[0], Value::str(msg)};
        r = host_.call(info, out);
    } else {
        r = host_.call(info, args);
    }
    return std::isfinite(r) ? r : 0.0;
}

RunStatus Vm::runObject(RefHandle self, Locals& locals) {
    if (!locals.program()) return RunStatus::Error;
    return run(*locals.program(), &locals, self);
}

RunStatus Vm::runFragment(std::string_view source, RefHandle speaker) {
    Locals* l = speaker ? host_.localsOf(speaker) : nullptr;
    const Program* p = library_.fragment(source, l ? l->program() : nullptr);
    if (!p) return RunStatus::Error;
    return run(*p, l, speaker);
}

RunStatus Vm::run(const Program& p, Locals* locals, RefHandle self) {
    Context cx;
    cx.program = &p;
    cx.locals = locals;
    cx.self = self;
    cx.name = p.fragment ? std::string_view("<result>") : std::string_view(p.name);
    const Program* layout = p.fragment ? p.owner : &p;
    cx.slotsOk = locals && layout && locals->program() == layout;

    std::vector<Value> stack;
    stack.reserve(16);
    uint32_t iterations = 0;
    size_t pc = 0;
    auto pop = [&]() -> Value {
        if (stack.empty()) return Value{};
        Value v = stack.back();
        stack.pop_back();
        return v;
    };
    while (pc < p.code.size()) {
        const Instr& in = p.code[pc];
        int line = p.lines[pc];
        ++pc;
        switch (in.op) {
            case Opcode::PushNum: stack.push_back(Value::num(p.numbers[in.b])); break;
            case Opcode::PushStr: stack.push_back(Value::str(p.strings[in.b])); break;
            case Opcode::LoadLocal: {
                LocalSlot s{VarType(in.argc), in.a};
                stack.push_back(Value::num(cx.slotsOk ? locals->get(s) : 0.0));
                break;
            }
            case Opcode::StoreLocal: {
                Value v = pop();
                if (cx.slotsOk) locals->set(LocalSlot{VarType(in.argc), in.a}, v.number);
                break;
            }
            case Opcode::LoadGlobal:
            case Opcode::LoadName: {
                double v = 0;
                if (!readName(cx, p.strings[in.b], v))
                    warnOnce(cx, line, "var:" + toLowerAscii(p.strings[in.b]),
                             "unknown variable '" + p.strings[in.b] + "' reads 0");
                stack.push_back(Value::num(v));
                break;
            }
            case Opcode::StoreGlobal:
            case Opcode::StoreName: {
                Value v = pop();
                LocalSlot slot;
                double dummy;
                const std::string& n = p.strings[in.b];
                if ((cx.locals && cx.locals->find(n, slot)) || host_.getGlobal(n, dummy))
                    writeName(cx, n, v.number);
                else
                    warnOnce(cx, line, "write:" + toLowerAscii(n), "unknown variable '" + n + "': write dropped");
                break;
            }
            case Opcode::LoadMember:
            case Opcode::StoreMember: {
                const std::string& obj = p.strings[in.a];
                const std::string& var = p.strings[in.b];
                Locals* l = memberLocals(cx, obj);
                LocalSlot slot;
                bool found = l && l->find(var, slot);
                if (!found)
                    warnOnce(cx, line, "member:" + toLowerAscii(obj) + "." + toLowerAscii(var),
                             "unknown variable '" + obj + "." + var + "'");
                if (in.op == Opcode::LoadMember) {
                    stack.push_back(Value::num(found ? l->get(slot) : 0.0));
                } else {
                    Value v = pop();
                    if (found) l->set(slot, v.number);
                }
                break;
            }
            case Opcode::Neg: {
                Value v = pop();
                stack.push_back(Value::num(-v.number));
                break;
            }
            case Opcode::Add: case Opcode::Sub: case Opcode::Mul: case Opcode::Div:
            case Opcode::Eq: case Opcode::Ne: case Opcode::Lt: case Opcode::Le: case Opcode::Gt: case Opcode::Ge: {
                double b = pop().number;
                double a = pop().number;
                double r = 0;
                switch (in.op) {
                    case Opcode::Add: r = a + b; break;
                    case Opcode::Sub: r = a - b; break;
                    case Opcode::Mul: r = a * b; break;
                    case Opcode::Div:
                        if (b == 0) {
                            warnOnce(cx, line, "div0:" + std::to_string(line), "division by zero gives 0");
                            r = 0;
                        } else {
                            r = a / b;
                        }
                        break;
                    case Opcode::Eq: r = a == b; break;
                    case Opcode::Ne: r = a != b; break;
                    case Opcode::Lt: r = a < b; break;
                    case Opcode::Le: r = a <= b; break;
                    case Opcode::Gt: r = a > b; break;
                    case Opcode::Ge: r = a >= b; break;
                    default: break;
                }
                stack.push_back(Value::num(r));
                break;
            }
            case Opcode::Call:
            case Opcode::CallVoid: {
                if (stack.size() < in.argc) return RunStatus::Error;
                size_t base = stack.size() - in.argc;
                // Copy the arguments: the host may re-enter the VM (stack is local, but be safe).
                std::vector<Value> args(stack.begin() + std::ptrdiff_t(base), stack.end());
                stack.resize(base);
                double r = callFunction(cx, in, args);
                if (in.op == Opcode::Call) stack.push_back(Value::num(r));
                break;
            }
            case Opcode::CallUnknown: {
                if (stack.size() < in.argc) return RunStatus::Error;
                stack.resize(stack.size() - in.argc);
                warnOnce(cx, line, "fn:" + toLowerAscii(p.strings[in.a]),
                         "unknown function '" + p.strings[in.a] + "' returns 0");
                stack.push_back(Value::num(0));
                break;
            }
            case Opcode::Jump: pc = in.b; break;
            case Opcode::JumpIfFalse:
                if (pop().number == 0) pc = in.b;
                break;
            case Opcode::Loop:
                if (++iterations > whileCap_) {
                    ++capHits_;
                    report(cx, line, Severity::Error,
                           "while loop exceeded " + std::to_string(whileCap_) + " iterations; run abandoned");
                    return RunStatus::CapHit;
                }
                pc = in.b;
                break;
            case Opcode::Pop: pop(); break;
            case Opcode::Return: return RunStatus::Ok;
            default: return RunStatus::Error;
        }
    }
    return RunStatus::Ok;
}

// ---- Global scripts ---------------------------------------------------------------------------

bool Vm::startScript(std::string_view id, RefHandle target) {
    const Program* p = library_.find(id);
    if (!p) return false;
    std::string key = toLowerAscii(id);
    auto it = globals_.find(key);
    if (it != globals_.end()) {
        GlobalInstance& g = it->second;
        if (target) g.target = target;
        if (!g.active) {
            // Restarting keeps the variables (I).
            g.active = true;
            g.startOrder = nextStart_++;
        }
        return true;
    }
    GlobalInstance& g = globals_[key];
    g.program = p;
    g.locals = Locals(*p);
    g.target = target;
    g.active = true;
    g.startOrder = nextStart_++;
    return true;
}

void Vm::stopScript(std::string_view id) {
    auto it = globals_.find(toLowerAscii(id));
    if (it != globals_.end()) it->second.active = false;
}

bool Vm::scriptRunning(std::string_view id) const {
    auto it = globals_.find(toLowerAscii(id));
    return it != globals_.end() && it->second.active;
}

GlobalInstance* Vm::globalScript(std::string_view id) {
    auto it = globals_.find(toLowerAscii(id));
    return it == globals_.end() ? nullptr : &it->second;
}

void Vm::runGlobalScripts() {
    std::vector<std::pair<uint64_t, GlobalInstance*>> order;
    for (auto& [key, g] : globals_)
        if (g.active) order.push_back({g.startOrder, &g});
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [n, g] : order) {
        if (!g->active || g->startOrder != n) continue;  // stopped (or restarted) during this pass
        run(*g->program, &g->locals, g->target);
    }
}

}  // namespace ash::script

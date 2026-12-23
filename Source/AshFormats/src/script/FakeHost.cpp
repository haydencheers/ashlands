#include "ash/script/FakeHost.h"

#include <cstdio>

#include "ash/esm/EsmFile.h"

namespace ash::script {

using esm::toLowerAscii;

std::string FakeHost::Call::text() const {
    std::string s = ref.empty() ? function : ref + "->" + function;
    for (const std::string& a : args) s += " " + a;
    return s;
}

void FakeHost::defineGlobal(std::string_view name, double value) { globals_[toLowerAscii(name)] = value; }

double FakeHost::global(std::string_view name) const {
    auto it = globals_.find(toLowerAscii(name));
    return it == globals_.end() ? 0.0 : it->second;
}

RefHandle FakeHost::addRef(std::string_view id, std::string_view script) {
    uint64_t h = next_++;
    Ref& r = refs_[h];
    r.id = std::string(id);
    r.script = std::string(script);
    byId_[toLowerAscii(id)] = h;
    return RefHandle{h};
}

Locals* FakeHost::locals(std::string_view refId) {
    auto it = byId_.find(toLowerAscii(refId));
    return it == byId_.end() ? nullptr : localsOf(RefHandle{it->second});
}

std::string FakeHost::refId(RefHandle r) const {
    auto it = refs_.find(r.id);
    return it == refs_.end() ? std::string() : it->second.id;
}

bool FakeHost::getGlobal(std::string_view name, double& out) {
    auto it = globals_.find(toLowerAscii(name));
    if (it == globals_.end()) return false;
    out = it->second;
    return true;
}

bool FakeHost::setGlobal(std::string_view name, double value) {
    auto it = globals_.find(toLowerAscii(name));
    if (it == globals_.end()) return false;
    it->second = value;
    return true;
}

RefHandle FakeHost::findRef(std::string_view id) {
    auto it = byId_.find(toLowerAscii(id));
    if (it != byId_.end()) return RefHandle{it->second};
    if (!autoCreateRefs || id.empty()) return {};
    return addRef(id, scriptForId ? scriptForId(id) : std::string());
}

Locals* FakeHost::localsOf(RefHandle ref) {
    auto it = refs_.find(ref.id);
    if (it == refs_.end()) return nullptr;
    Ref& r = it->second;
    if (!r.locals) {
        if (r.script.empty() || !library_) return nullptr;
        const Program* p = library_->find(r.script);
        if (!p) return nullptr;
        r.locals = std::make_unique<Locals>(*p);
    }
    return r.locals.get();
}

double FakeHost::call(const CallInfo& c, std::span<const Value> args) {
    const char* name = functionName(c.fn);
    callCounts[name]++;
    if (recordCalls) {
        Call rec;
        rec.function = name;
        rec.self = c.self.id;
        rec.ref = c.explicitRef ? std::string(c.refId) : std::string();
        for (const Value& v : args) {
            if (v.isString) {
                rec.args.emplace_back(v.text);
            } else {
                char buf[64];
                std::snprintf(buf, sizeof buf, "%g", v.number);
                rec.args.emplace_back(buf);
            }
        }
        calls.push_back(std::move(rec));
    }
    double result = 0;
    if (handler && handler(c, args, result)) return result;
    return 0;
}

void FakeHost::diagnostic(const Diagnostic& d) { diagnostics.push_back(d); }

}  // namespace ash::script

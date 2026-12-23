// esmdump script commands (spec/scripts.md):
//   esmdump scripts     <file>...          parse every SCPT and INFO result fragment; failures, tolerance survey
//   esmdump scriptfuncs <file>...          function usage table (markdown) across scripts and fragments
//   esmdump scriptast   <file>... <name>   notes and S-expression AST of one script
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ash/esm/EsmFile.h"
#include "ash/script/Functions.h"
#include "ash/script/Parser.h"
#include "ash/script/Script.h"

using namespace ash::esm;
using namespace ash::script;

namespace {

struct Item {
    std::string file;
    std::string label;
    std::string source;
    bool fragment = false;
};

bool collect(int argc, char** argv, std::vector<Item>& items, std::set<std::string>& globals) {
    for (int i = 0; i < argc; ++i) {
        EsmFile f;
        EsmError e;
        if (!f.load(argv[i], e)) {
            std::fprintf(stderr, "%s: %s\n", argv[i], e.message.c_str());
            return false;
        }
        std::string topic;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("SCPT")) {
                ScriptRecord s;
                if (decodeScript(r, s)) items.push_back({f.fileName(), s.id, s.source, false});
            } else if (r.tag == fourcc("DIAL")) {
                topic = std::string(r.id());
            } else if (r.tag == fourcc("GLOB")) {
                globals.insert(toLowerAscii(r.id()));
            } else if (r.tag == fourcc("INFO")) {
                std::string inam;
                for (const Subrecord& s : r.subrecords()) {
                    if (s.tag == fourcc("INAM")) inam = std::string(s.str());
                    if (s.tag == fourcc("BNAM")) {
                        std::string src(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                        while (!src.empty() && src.back() == '\0') src.pop_back();
                        items.push_back({f.fileName(), topic + "/" + inam, src, true});
                    }
                }
            }
        }
    }
    return true;
}

std::string sourceLine(const std::string& src, int line) {
    int cur = 1;
    size_t start = 0;
    for (size_t i = 0; i < src.size() && cur < line; ++i)
        if (src[i] == '\n' || (src[i] == '\r' && !(i + 1 < src.size() && src[i + 1] == '\n'))) {
            ++cur;
            start = i + 1;
        }
    size_t end = start;
    while (end < src.size() && src[end] != '\r' && src[end] != '\n') ++end;
    std::string s = src.substr(start, end - start);
    size_t b = s.find_first_not_of(" \t");
    return b == std::string::npos ? "" : s.substr(b);
}

ParseResult parse(const Item& it) { return it.fragment ? parseFragment(it.source) : parseScript(it.source); }

// Names in expression positions that are neither locals, globals nor known functions.
void collectNames(const Expr& e, std::vector<std::string>& out) {
    if (e.kind == ExprKind::Name) out.push_back(e.text);
    if (e.kind == ExprKind::Call) return;  // arguments are IDs, not variables
    for (const Expr& c : e.children) collectNames(c, out);
}
void collectNames(const std::vector<Stmt>& body, std::vector<std::string>& out) {
    for (const Stmt& s : body) {
        if (s.kind == StmtKind::Set) {
            if (s.object.empty()) out.push_back(s.name);
            collectNames(s.value, out);
        }
        for (const Branch& b : s.branches) {
            if (b.hasCondition) collectNames(b.condition, out);
            collectNames(b.body, out);
        }
    }
}

int cmdScripts(int argc, char** argv) {
    std::vector<Item> items;
    std::set<std::string> globals;
    if (!collect(argc, argv, items, globals)) return 1;
    size_t failures = 0, scripts = 0, fragments = 0;
    std::map<std::string, std::vector<std::string>> byRule;
    std::map<std::string, size_t> unknownNames;
    for (const Item& it : items) {
        (it.fragment ? fragments : scripts)++;
        ParseResult r = parse(it);
        if (!r.ok) {
            ++failures;
            std::printf("FAIL %s %s:%d: %s\n    | %s\n", it.file.c_str(), it.label.c_str(), r.errorLine, r.error.c_str(),
                        sourceLine(it.source, r.errorLine).c_str());
            continue;
        }
        for (const Note& n : r.notes)
            byRule[toleranceName(n.rule)].push_back(it.file + " " + it.label + ":" + std::to_string(n.line) + " [" + n.detail +
                                                    "] | " + sourceLine(it.source, n.line));
        if (it.fragment) continue;  // fragments read the speaker's locals
        std::set<std::string> locals;
        for (const LocalVar& v : r.script.locals) locals.insert(toLowerAscii(v.name));
        std::vector<std::string> names;
        collectNames(r.script.body, names);
        for (const std::string& n : names) {
            std::string l = toLowerAscii(n);
            if (!locals.count(l) && !globals.count(l) && !findFunction(l)) unknownNames[n + " (" + it.label + ")"]++;
        }
    }
    std::printf("scripts %zu, fragments %zu, failures %zu\n", scripts, fragments, failures);
    int examples = std::getenv("ASH_EXAMPLES") ? std::atoi(std::getenv("ASH_EXAMPLES")) : 3;
    for (auto& [rule, list] : byRule) {
        std::printf("%-22s %zu\n", rule.c_str(), list.size());
        for (int i = 0; i < examples && i < int(list.size()); ++i) std::printf("    %s\n", list[size_t(i)].c_str());
    }
    std::printf("names that are not locals, globals or functions: %zu\n", unknownNames.size());
    for (auto& [n, c] : unknownNames) std::printf("    %s x%zu\n", n.c_str(), c);
    return failures ? 1 : 0;
}

int cmdScriptFuncs(int argc, char** argv) {
    std::vector<Item> items;
    std::set<std::string> globals;
    if (!collect(argc, argv, items, globals)) return 1;
    struct Use {
        std::string spelling;
        size_t statement = 0, expression = 0, explicitRef = 0, scripts = 0, fragments = 0;
        size_t minArgs = 1000, maxArgs = 0;
    };
    std::map<std::string, Use> uses;
    for (const Item& it : items) {
        ParseResult r = parse(it);
        if (!r.ok) continue;
        forEachCall(r.script.body, [&](const Expr& call, bool asStatement) {
            Use& u = uses[toLowerAscii(call.text)];
            if (const FunctionSig* sig = findFunction(call.text)) u.spelling = sig->name;
            else if (u.spelling.empty()) u.spelling = call.text;
            (asStatement ? u.statement : u.expression)++;
            if (!call.object.empty()) u.explicitRef++;
            (it.fragment ? u.fragments : u.scripts)++;
            u.minArgs = std::min(u.minArgs, call.children.size());
            u.maxArgs = std::max(u.maxArgs, call.children.size());
        });
    }
    std::printf("| Function | Args | Value | Arg counts seen | Statement | Expression | With `ref->` | Uses in scripts | Uses in results |\n");
    std::printf("|---|---|---|---|---|---|---|---|---|\n");
    for (auto& [k, u] : uses) {
        const FunctionSig* sig = findFunction(k);
        std::string args = "**unknown**";
        if (sig) {
            std::string a = sig->args;
            size_t bar = a.find('|');
            if (bar != std::string::npos) a = a.substr(0, bar) + (bar ? " [" : "[") + a.substr(bar + 1) + "]";
            args = a.empty() ? "–" : "`" + a + "`";
        }
        const char* value = sig ? (sig->returnsValue ? "yes" : "") : "?";
        std::string counts = u.minArgs == u.maxArgs ? std::to_string(u.minArgs) : std::to_string(u.minArgs) + "–" + std::to_string(u.maxArgs);
        std::printf("| %s | %s | %s | %s | %zu | %zu | %zu | %zu | %zu |\n", u.spelling.c_str(), args.c_str(), value, counts.c_str(), u.statement,
                    u.expression, u.explicitRef, u.scripts, u.fragments);
    }
    std::printf("\n%zu distinct functions\n", uses.size());
    return 0;
}

int cmdScriptAst(int argc, char** argv) {
    std::vector<Item> items;
    std::set<std::string> globals;
    if (!collect(argc - 1, argv, items, globals)) return 1;
    std::string want = toLowerAscii(argv[argc - 1]);
    for (const Item& it : items) {
        if (toLowerAscii(it.label) != want) continue;
        ParseResult r = parse(it);
        std::printf("%s %s: %s\n", it.file.c_str(), it.label.c_str(), r.ok ? "ok" : r.error.c_str());
        for (const Note& n : r.notes) std::printf("  note line %d %s [%s]\n", n.line, toleranceName(n.rule), n.detail.c_str());
        for (const Stmt& s : r.script.body) std::printf("  %d: %s\n", s.line, toSExpr(s).c_str());
    }
    return 0;
}

}  // namespace

int cmdScriptTools(const std::string& cmd, int argc, char** argv) {
    if (cmd == "scripts") return cmdScripts(argc, argv);
    if (cmd == "scriptfuncs") return cmdScriptFuncs(argc, argv);
    if (cmd == "scriptast" && argc >= 2) return cmdScriptAst(argc, argv);
    return -1;
}

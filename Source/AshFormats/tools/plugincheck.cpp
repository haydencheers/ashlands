// plugincheck <Data Files> <folder with plugins> [all]: lays every plugin found over the game as the game does (spec/plugins.md) and says how
// long it takes and what does not fit: things without a record, scripts that cannot be read, functions we do not have, models that are missing.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "ash/dialogue/Dialogue.h"
#include "ash/esm/Plugins.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifFile.h"
#include "ash/script/Compiler.h"
#include "ash/script/Vm.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"
#include "ash/world/LandEdges.h"

using namespace ash;

namespace {
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

template <class M> void most(const char* what, const M& of, size_t n, bool all) {
    std::vector<std::pair<int, std::string>> v;
    int sum = 0;
    for (const auto& [k, c] : of) v.push_back({c, k}), sum += c;
    std::sort(v.rbegin(), v.rend());
    std::printf("%s: %d kinds, %d times\n", what, int(v.size()), sum);
    for (size_t i = 0; i < v.size() && (all || i < n); ++i) std::printf("    %6d  %s\n", v[i].first, v[i].second.c_str());
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: plugincheck <Data Files> <folder with plugins> [all]\n");
        return 2;
    }
    const std::string data = argv[1];
    const bool all = argc > 3;
    std::string err;
    esm::WorldDatabase db;
    vfs::FileSystem files;
    double t = seconds();
    files.openDataFiles(data, vfs::presentArchives(data), err);
    for (const std::string& m : vfs::presentMasters(data))
        if (!db.addFile(data + "/" + m, err)) return std::fprintf(stderr, "%s\n", err.c_str()), 1;
    std::printf("the game's own: %.2f s\n", seconds() - t);
    std::vector<esm::PluginFile> found;
    // As the game looks: each folder in it is a mod, and plugins may lie there by themselves.
    for (const auto& e : std::filesystem::directory_iterator(argv[2]))
        if (e.is_directory())
            for (auto& p : esm::findPlugins(e.path().generic_string(), 2)) found.push_back(std::move(p));
    for (auto& p : esm::findPlugins(argv[2], 0)) found.push_back(std::move(p));
    std::vector<esm::PluginChoice> choices;
    esm::addFound(choices, found);
    for (auto& c : choices) c.on = true;
    const esm::PluginOrder order = esm::orderPlugins(choices, found, vfs::presentMasters(data));
    for (const auto& [i, why] : order.left) std::printf("LEFT OUT %s: it %s\n", found[i].name.c_str(), why.c_str());
    std::set<std::string> laid;
    for (const size_t i : order.load) {
        t = seconds();
        int slot = 0;
        for (const auto& c : choices) if (c.name == found[i].name) slot = c.slot;
        if (!db.addPlugin(found[i].path, slot, err)) { std::printf("NOT READ %s\n", err.c_str()); continue; }
        if (laid.insert(found[i].folder).second) files.addDirectory(found[i].folder, err);
        std::printf("%-28s slot %d, %7d records, %.2f s\n", found[i].name.c_str(), slot, int(db.files().back()->records().size()), seconds() - t);
    }
    t = seconds();
    dialogue::DialogueDatabase talk;
    for (size_t i = 0; i < db.files().size(); ++i)
        if (!talk.addFile(*db.files()[i], uint16_t(i), err)) std::printf("DIALOGUE of %s: %s\n", db.files()[i]->fileName().c_str(), err.c_str());
    size_t lines = 0;
    for (const auto& topic : talk.topics()) lines += topic.responses.size();
    std::printf("dialogue: %d topics, %d lines, %.2f s\n", int(talk.topics().size()), int(lines), seconds() - t);
    std::printf("%d things, %d rooms, %d cells, %d pieces of land\n", int(db.baseObjects().size()), int(db.interiors().size()), int(db.exteriors().size()), int(db.lands().size()));
    {
        // Cut land: where one of its squares ends dry with nothing beside it.
        const ash::world::LandEdges edges(db);
        std::map<std::pair<int, int>, int> cells;
        for (const auto& c : edges.cuts()) ++cells[{int((c.x0 + c.x1) / 2 / ash::esm::kCellSize - (c.out == 0 ? 0.01f : 0) + 1000) - 1000, int((c.y0 + c.y1) / 2 / ash::esm::kCellSize - (c.out == 2 ? 0.01f : 0) + 1000) - 1000}];
        std::printf("cut land: %d cells end dry, %d made up beyond\n", int(cells.size()), int(edges.beyond().size()));
        size_t n = 0;
        for (const auto& [at, parts] : cells) if (all || n++ % (cells.size() / 24 + 1) == 0) std::printf("    %d,%d (%d eighths)\n", at.first, at.second, parts);
    }

    std::map<std::string, std::string> examples;
    std::map<std::string, int> lost, models;
    std::set<std::string> asked;
    size_t refs = 0;
    const auto count = [&](const esm::MergedCell& c) {
        std::set<uint32_t> numbers;
        for (const esm::PlacedRef& p : c.refs) {
            ++refs;
            const esm::BaseObject* b = db.findBase(p.ref.baseId);
            if (!b) { ++lost[p.ref.baseId]; continue; }
            if (!b->model.empty() && !files.exists("meshes/" + b->model)) ++models[b->model];
        }
    };
    for (const auto& [k, c] : db.interiors()) count(c);
    for (const auto& [k, c] : db.exteriors()) count(c);
    std::printf("%d placed things\n", int(refs));
    most("without a record", lost, 15, all);
    most("placed models that are not there", models, 15, all);

    // Every model any thing names, read as the game reads it.
    t = seconds();
    std::set<std::string> named;
    for (const auto& [id, b] : db.baseObjects()) if (!b.model.empty()) named.insert(esm::toLowerAscii(b.model));
    std::map<std::string, int> faults, gone;
    int fine = 0;
    for (const std::string& m : named) {
        std::vector<uint8_t> bytes;
        std::string e;
        if (!files.exists("meshes/" + m)) { ++gone[m]; continue; }
        if (!files.read("meshes/" + m, bytes, e)) { ++faults[e]; continue; }
        nif::NifFile n;
        nif::NifError why;
        if (n.parse(bytes.data(), bytes.size(), why)) ++fine;
        else ++faults[why.message], examples[why.message] = m;
    }
    std::printf("models: %d read, %.2f s\n", fine, seconds() - t);
    most("models that cannot be read", faults, 40, all);
    for (const auto& [k, v] : examples) std::printf("    %s: %s\n", k.c_str(), v.c_str());
    most("models named and not there", gone, 10, all);

    t = seconds();
    script::ScriptLibrary library;
    library.addDatabase(db);
    std::map<std::string, int> unknown;
    int bad = 0, good = 0;
    const auto look = [&](const script::Program* p) {
        if (!p) { ++bad; return; }
        ++good;
        for (const script::Instr& i : p->code)
            if (i.op == script::Opcode::CallUnknown) ++unknown[esm::toLowerAscii(p->strings[i.a])];
    };
    for (const auto& [id, s] : db.scripts()) look(library.find(id));
    std::printf("scripts: %d read, %d not, %.2f s\n", good, bad, seconds() - t);
    good = bad = 0;
    t = seconds();
    for (const auto& topic : talk.topics())
        for (const auto& r : topic.responses)
            if (!r.result.empty()) look(library.fragment(r.result, nullptr));
    std::printf("results of answers: %d read, %d not, %.2f s\n", good, bad, seconds() - t);
    most("functions we do not have", unknown, 40, all);
    int shown = 0;
    for (const std::string& e : library.errors()) if (all || shown++ < 25) std::printf("    %s\n", e.c_str());
    return 0;
}

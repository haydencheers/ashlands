// packcheck: do the solid shapes of art packs leave ways and doors clear? (docs/packs-and-mods.md, "Solid shapes")
//   packcheck <Data Files> <folder of packs>
// Exit code: 0 passed, 1 something is blocked or a shape cannot be used, 2 could not check.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/pack/Glb.h"
#include "ash/pack/Pack.h"
#include "ash/pack/Solid.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"

namespace {
// The bend: the lower half goes with one bone, the upper with another, as a shape of this name.
int box(const char* file, float h, float t, bool face = false, const char* shape = nullptr, const char* lower = nullptr, const char* upper = nullptr) {
    ash::pack::GlbPart p;
    p.material = "box";
    static const uint32_t side[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    static const std::array<float, 3> out[6] = {{0, 0, -1}, {0, 0, 1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}};
    for (uint32_t s = 0; s < 6; ++s) {
        for (int k = 0; k < 4; ++k) {
            const uint32_t i = side[s][k];
            p.positions.push_back({i & 1 ? h : -h, i & 2 ? h : -h, i & 4 ? t : 0.f});
            p.normals.push_back(out[s]);
            p.uvs.push_back({k == 1 || k == 2 ? 1.f : 0.f, k > 1 ? 1.f : 0.f});
        }
        p.triangles.push_back({s * 4, s * 4 + 1, s * 4 + 2});
        p.triangles.push_back({s * 4, s * 4 + 2, s * 4 + 3});
    }
    if (face)  // its lower half drops for the mouth, its upper narrows for the eyes
        for (auto& v : p.positions) {
            v[2] -= t / 2;
            p.talk.moves.push_back({0.f, 0.f, v[2] < 0 ? -t / 4 : 0.f});
            p.blink.moves.push_back({v[2] > 0 ? -v[0] / 2 : 0.f, 0.f, 0.f});
        }
    if (shape) {
        p.shape = shape;
        p.bones = {lower, upper};
        for (const auto& v : p.positions) p.weights.push_back({{{uint16_t(v[2] > t / 2 ? 1 : 0), 1.f}, {0, 0.f}, {0, 0.f}, {0, 0.f}}});
    }
    ash::pack::GlbMesh g;
    g.parts.push_back(p);
    const auto bytes = ash::pack::writeGlb(g, "box");
    std::FILE* f = std::fopen(file, "wb");
    if (!f) return 2;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    std::fclose(f);
    return ok ? 0 : 2;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc == 5 && std::string(argv[1]) == "--face") return box(argv[2], float(std::atof(argv[3])), float(std::atof(argv[4])), true);
    if (argc == 8 && std::string(argv[1]) == "--bend") return box(argv[2], float(std::atof(argv[3])), float(std::atof(argv[4])), false, argv[5], argv[6], argv[7]);
    if (argc == 5 && std::string(argv[1]) == "--box") return box(argv[2], float(std::atof(argv[3])), float(std::atof(argv[4])));  // for tests: half width, height
    if (argc != 3) { std::fprintf(stderr, "usage: packcheck <Data Files> <folder of packs>\n"); return 2; }
    const std::string data = argv[1];
    std::string err;
    ash::esm::WorldDatabase db;
    for (const std::string& m : ash::vfs::requiredMasters())
        if (!db.addFile(data + "/" + m, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
    ash::vfs::FileSystem files;
    if (!files.openDataFiles(data, ash::vfs::requiredArchives(), err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
    ash::pack::PackSet packs;
    std::vector<std::string> log;
    packs.open(argv[2], log);
    for (const auto& p : packs.packs()) for (const std::string& n : p.notes) log.push_back(p.id + ": " + n);
    for (const std::string& l : log) std::printf("note     %s\n", l.c_str());
    if (packs.packs().empty()) { std::fprintf(stderr, "no packs in %s\n", argv[2]); return 2; }
    const ash::pack::SolidReport r = ash::pack::checkSolids(db, files, packs);
    for (const std::string& n : r.notes) std::printf("NOT USED %s\n", n.c_str());
    for (const auto& f : r.findings)
        std::printf("%s %s in %s at %.0f %.0f %.0f: %s\n", f.fails ? "BLOCKED " : "note    ", f.model.c_str(), f.cell.c_str(), f.at[0], f.at[1], f.at[2], f.what.c_str());
    // Parts of bodies, clothes and armour that bend: bones the body has, shapes the original has.
    size_t bending = 0, unusable = 0;
    for (const auto& [id, b] : db.baseObjects()) {
        if (!b.body || b.model.empty()) continue;
        const std::string path = ash::vfs::FileSystem::normalize("meshes/" + b.model);
        const ash::pack::Pack* from = nullptr;
        const ash::pack::PackMesh* entry = packs.mesh(path, from);
        if (!entry) continue;
        std::vector<uint8_t> bytes;
        ash::nif::NifFile nif;
        ash::nif::NifError ne;
        if (!files.read(path, bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) continue;
        const auto original = ash::nif::extractMeshes(nif);
        bool bends = false;
        for (const auto& m : original) bends = bends || (m.skinned && !m.hidden);
        for (size_t level = 0; level < entry->lods.size(); ++level) {
            std::ifstream in(entry->lods[level], std::ios::binary);
            const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), {});
            ash::pack::GlbMesh g;
            std::string why;
            if (!ash::pack::readGlb(file.data(), file.size(), g, why)) { std::printf("NOT USED %s: %s\n", entry->lods[level].c_str(), why.c_str()); ++unusable; continue; }
            size_t triangles = 0;
            for (const auto& p : g.parts) {
                triangles += p.triangles.size();
                ash::nif::MeshPart m;
                ash::pack::giveSkin(p, m);
                if (!m.skinned && bends) why = "the original bends with the body, and '" + p.shape + "' has no bones";
                else if (m.skinned && ash::nif::bindLike(m, original, why) && bends)
                    for (size_t k = 0; k < m.skin.boneNames.size(); ++k)
                        if (m.skin.loose[k]) std::printf("note     %s: '%s' is no bone the original bends with; it must be one of the skeleton\n", entry->lods[level].c_str(), m.skin.boneNames[k].c_str());
                if (!why.empty()) break;
            }
            if (!why.empty()) { std::printf("NOT USED %s: %s\n", entry->lods[level].c_str(), why.c_str()); ++unusable; }
            if (level == 0 && triangles > 40000) std::printf("note     %s: %zu triangles, the most for a whole dressed person\n", entry->lods[level].c_str(), triangles);
        }
        bending += bends;
    }
    std::printf("%zu parts that bend, %zu not usable\n", bending, unusable);
    const bool ok = r.passed() && r.notes.empty() && !unusable;
    std::printf("%s: %zu models with a shape of their own, %zu placements, %zu places tried\n", ok ? "PASSED" : "NOT PASSED", r.models, r.placements, r.tried);
    return ok ? 0 : 1;
}

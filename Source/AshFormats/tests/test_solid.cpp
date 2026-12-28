// Solid shapes of art packs: what they stop, and when they may be used (docs/packs-and-mods.md, "Solid shapes").
#include "test.h"

#include "ash/pack/Glb.h"
#include "ash/pack/Pack.h"
#include "ash/pack/Solid.h"
#include "ash/vfs/FileSystem.h"

#include <filesystem>
#include <fstream>

using namespace ash::pack;
namespace fs = std::filesystem;

namespace {
Solid box(float half, float tall) {
    Solid s;
    for (int i = 0; i < 8; ++i) s.points.push_back({i & 1 ? half : -half, i & 2 ? half : -half, i & 4 ? tall : 0.f});
    s.triangles = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
    return s;
}
}  // namespace

TEST(solid_stops_what_touches_or_is_inside) {
    const Solid s = box(100, 200);
    CHECK(isClosed(s));
    CHECK(blocks(s, {0, 0, 60}, {0, 0, 100}, 20));        // deep inside, far from every side
    CHECK(blocks(s, {110, 0, 60}, {110, 0, 100}, 20));    // beside it, closer than the thickness
    CHECK(!blocks(s, {125, 0, 60}, {125, 0, 100}, 20));
    CHECK(blocks(s, {-300, 0, 60}, {300, 0, 60}, 1));     // right through
    CHECK(!blocks(s, {0, 0, 225}, {0, 0, 300}, 20));      // on top
    Solid open = s;
    open.triangles.pop_back();
    CHECK(!isClosed(open));
    CHECK(!blocks(open, {0, 0, 60}, {0, 0, 100}, 20, false));
}

TEST(pack_own_collision_needs_a_shape) {
    const fs::path at = fs::temp_directory_path() / "ash_solid_test";
    std::error_code e;
    fs::remove_all(at, e);
    fs::create_directories(at, e);
    std::ofstream(at / "b.glb") << "x";
    std::ofstream(at / "pack.json") << R"({"format":1,"id":"p","materials":{},"replaces":[
        {"original":"meshes/a.nif","kind":"mesh","lods":["b.glb"],"collision":"own"},
        {"original":"meshes/b.nif","kind":"mesh","lods":["b.glb"],"collision":"own","shape":"b.glb"}]})";
    Pack p;
    std::string err;
    CHECK(readPack(at.string(), p, err));
    CHECK_EQ(p.meshes.size(), size_t(2));  // the first keeps its looks and the original's shape
    CHECK(!p.meshes["meshes/a.nif"].ownCollision);
    CHECK(p.meshes["meshes/b.nif"].ownCollision);
    CHECK_EQ(p.notes.size(), size_t(1));
    Solid s;
    CHECK(!readSolid((at / "b.glb").string(), s, err));  // not a model at all
    GlbMesh g;
    GlbPart part;
    const Solid b = box(50, 50);
    part.positions = b.points;
    part.triangles = b.triangles;
    part.normals.assign(8, {0, 0, 1});
    part.uvs.assign(8, {0, 0});
    g.parts.push_back(part);
    const auto bytes = writeGlb(g, "box");
    std::ofstream(at / "c.glb", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    CHECK(readSolid((at / "c.glb").string(), s, err));
    CHECK_EQ(s.triangles.size(), size_t(12));
    fs::remove_all(at, e);
}

TEST(vfs_knows_a_model_a_mod_replaced) {
    const fs::path at = fs::temp_directory_path() / "ash_mod_test";
    std::error_code e;
    fs::remove_all(at, e);
    for (const char* d : {"Morrowind.bsa", "mod"}) fs::create_directories(at / d / "meshes", e);  // a folder stands in for the archive
    std::ofstream(at / "Morrowind.bsa/meshes/same.nif") << "one";
    std::ofstream(at / "Morrowind.bsa/meshes/other.nif") << "one";
    std::ofstream(at / "Morrowind.bsa/meshes/alone.nif") << "one";
    std::ofstream(at / "mod/meshes/same.nif") << "one";
    std::ofstream(at / "mod/meshes/other.nif") << "two";
    std::ofstream(at / "mod/meshes/new.nif") << "two";
    ash::vfs::FileSystem f;
    std::string err;
    CHECK(f.addDirectory((at / "Morrowind.bsa").string(), err));
    CHECK(f.addDirectory((at / "mod").string(), err));
    CHECK(f.replacedByMod("Meshes\\other.nif"));
    CHECK(!f.replacedByMod("meshes/same.nif"));   // the same contents, only unpacked
    CHECK(!f.replacedByMod("meshes/alone.nif"));
    CHECK(!f.replacedByMod("meshes/new.nif"));    // there is no original to have been replaced
    fs::remove_all(at, e);
}

// Reading art packs and which of them wins (docs/packs-and-mods.md).
#include "test.h"

#include "ash/pack/Pack.h"

#include <filesystem>
#include <fstream>

using namespace ash::pack;
namespace fs = std::filesystem;

namespace {
struct Folder {
    fs::path at = fs::temp_directory_path() / "ash_packset_test";
    Folder() { std::error_code e; fs::remove_all(at, e); fs::create_directories(at); }
    ~Folder() { std::error_code e; fs::remove_all(at, e); }
    void write(const std::string& name, const std::string& text) const {
        fs::create_directories((at / name).parent_path());
        std::ofstream(at / name, std::ios::binary) << text;
    }
    void pack(const std::string& id, const std::string& format = "1") const {
        write(id + "/s.dds", "x");
        write(id + "/pack.json", "{\"format\":" + format + ",\"id\":\"" + id + "\",\"materials\":{\"s\":{\"type\":\"opaque\",\"baseColor\":\"s.dds\"}},"
                                 "\"replaces\":[{\"original\":\"Textures\\\\Tx_Wall.dds\",\"kind\":\"texture\",\"material\":\"s\"}]}");
    }
};
}  // namespace

TEST(pack_leaves_out_only_what_is_wrong) {
    Folder f;
    f.write("p/a.dds", "x");
    f.write("p/b.glb", "x");
    f.write("outside.dds", "x");
    f.write("p/pack.json", R"({"format":1,"id":"p","materials":{
        "good":{"type":"opaque","baseColor":"a.dds","normal":"gone.dds"},
        "out":{"type":"opaque","baseColor":"../outside.dds"},
        "odd":{"type":"shiny","baseColor":"a.dds"}},
      "replaces":[
        {"original":"textures/one.dds","kind":"texture","material":"good"},
        {"original":"textures/two.dds","kind":"texture","material":"out"},
        {"original":"meshes/x/b.nif","kind":"mesh","lods":["b.glb"],"collision":"original"},
        {"original":"meshes/x/c.nif","kind":"mesh","lods":["b.glb","gone.glb"]},
        {"original":"sound/x.wav","kind":"sound"}]})");
    Pack p;
    std::string err;
    CHECK(readPack((f.at / "p").string(), p, err));
    CHECK_EQ(p.materials.size(), size_t(1));
    CHECK(p.materials.begin()->second.normal.empty());
    CHECK_EQ(p.textures.size(), size_t(1));
    CHECK_EQ(p.meshes.size(), size_t(1));
    CHECK_EQ(p.notes.size(), size_t(6));  // the missing normal map, two materials, a texture, a mesh and a sound
}

TEST(packs_win_in_order) {
    Folder f;
    for (const char* id : {"ashlands-ours", "zed", "alpha", "off"}) f.pack(id);
    f.pack("future", "2");
    f.write("order.txt", "zed\r\n-off\r\n");
    PackSet s;
    std::vector<std::string> log;
    s.open(f.at.string(), log);
    CHECK_EQ(s.packs().size(), size_t(3));
    if (s.packs().size() != 3) return;
    CHECK(s.packs()[0].id == std::string("zed"));  // named first by the player
    CHECK(s.packs()[1].id == std::string("alpha"));
    CHECK(s.packs()[2].id == std::string("ashlands-ours"));  // ours last
    CHECK_EQ(log.size(), size_t(2));
    const PackMaterial* m = s.texture("textures/TX_wall.TGA");  // the data may name another extension
    CHECK(m && m->baseColor.find("/zed/") != std::string::npos);
    CHECK(!s.texture("textures/tx_wall_02.dds"));
    const Pack* from = nullptr;
    CHECK(!s.mesh("meshes/x.nif", from));
}

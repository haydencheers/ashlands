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

TEST(pack_ground_and_air) {
    Folder f;
    f.write("a/pack.json", R"({"format":1,"id":"a","ground":{"wetEdge":0.3,"relief":0.03},"air":[
        {"regions":["Bitter Coast Region"],"haze":1.2,"warmth":0.9,"lasting":0.4},
        {"regions":["x"],"haze":2},
        {"regions":["x"],"lasting":-1},
        {"regions":[],"haze":1}]})");
    f.write("b/pack.json", R"({"format":1,"id":"b","ground":{"wetEdge":0.9},"air":[{"regions":["bitter coast region","other"],"mist":1.1}]})");
    f.write("c/pack.json", R"({"format":1,"id":"c","ground":{"relief":0.2}})");
    PackSet s;
    std::vector<std::string> log;
    s.open(f.at.string(), log);
    CHECK_EQ(log.size(), size_t(4));  // three airs and one ground that cannot be used
    CHECK(s.ground() && s.ground()->wetEdge == 0.3f && s.ground()->relief == 0.03f && s.ground()->damp == 0.f);
    const PackAir* a = s.air("bitter COAST region");
    CHECK(a && a->haze == 1.2f && a->warmth == 0.9f && a->lasting == 0.4f && a->mist == 1.f && a->sky == 1.f);
    a = s.air("other");
    CHECK(a && a->mist == 1.1f && a->lasting == 0.f);
    CHECK(!s.air("x"));
}

TEST(pack_water_by_region) {
    Folder f;
    f.write("a/pack.json", R"({"format":1,"id":"a","water":[
        {"regions":["Bitter Coast Region"],"absorption":[0.01,0.012,0.02],"scattering":[0.001,0.001,0.0004],"roughness":0.1,"swell":0.25},
        {"regions":["x"],"absorption":[0.01,0.01],"scattering":[0,0,0]},
        {"regions":["x"],"absorption":[0.01,0.01,9],"scattering":[0,0,0]},
        {"regions":["x"],"absorption":[0.01,0.01,0.01],"scattering":[0,0,0],"swell":-1},
        {"regions":[],"absorption":[0.01,0.01,0.01],"scattering":[0,0,0]}]})");
    f.write("b/pack.json", R"({"format":1,"id":"b","water":[
        {"regions":["bitter coast region","other"],"absorption":[0.05,0.05,0.05],"scattering":[0,0,0]}]})");
    PackSet s;
    std::vector<std::string> log;
    s.open(f.at.string(), log);
    CHECK_EQ(log.size(), size_t(4));  // each of the four that cannot be used
    const PackWater* w = s.water("bitter COAST region");
    CHECK(w && w->absorption[2] == 0.02f && w->scattering[0] == 0.001f && w->roughness == 0.1f && w->swell == 0.25f);  // of the higher pack
    w = s.water("other");
    CHECK(w && w->absorption[0] == 0.05f && w->roughness == 0.08f && w->swell == 1.f);  // left out: as the game's own
    CHECK(!s.water("x"));
    CHECK(!s.water(""));
}

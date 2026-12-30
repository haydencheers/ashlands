// Scattering (ash/scatter, docs/packs-and-mods.md "Scatter").
#include "test.h"

#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifFile.h"
#include "ash/pack/Glb.h"
#include "ash/pack/Pack.h"
#include "ash/scatter/Scatter.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"

#include <cmath>
#include <fstream>
#include <map>

using namespace ash;
using namespace ash::scatter;

namespace {
// A folder with the two files the entries name.
const std::string& folder() {
    static const std::string dir = [] {
        const auto p = std::filesystem::temp_directory_path() / "ash_scatter_test";
        std::filesystem::create_directories(p / "meshes");
        std::ofstream(p / "meshes/a.glb") << "x";
        std::ofstream(p / "meshes/b.glb") << "x";
        return p.generic_string();
    }();
    return dir;
}
std::string packOf(const std::string& id, const std::string& entries) { return R"({"format":1,"id":")" + id + R"(","scatter":[)" + entries + "]}"; }
std::string entry(const std::string& more, const std::string& on = R"("Textures\\Tx_BC_moss.tga","textures/tx_bc_grass.dds")", const std::string& id = "grass") {
    return R"({"id":")" + id + R"(","on":[)" + on + R"(],"models":[{"lods":["meshes/a.glb","meshes/b.glb"],"share":3},{"lods":["meshes/b.glb"]}],"perSquareMetre":4)" + more + "}";
}
List read(const std::string& text) {
    List l;
    std::string err;
    CHECK(readScatter(text, folder(), l, err));
    return l;
}
bool noted(const List& l, const std::string& what) {
    for (const std::string& n : l.notes) if (n.find(what) != n.npos) return true;
    return false;
}
bool refused(const std::string& more, const std::string& why) {
    const List l = read(packOf("p", entry(more) + "," + entry("", R"("textures/x.dds")", "good")));
    return l.entries.size() == 1 && l.entries[0].id == "good" && noted(l, why);
}
const esm::WorldDatabase& world() {
    static esm::WorldDatabase* db = [] {
        auto* d = new esm::WorldDatabase;
        std::string err;
        for (const char* m : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) CHECK(d->addFile(ashtest::dataDir() + m, err));
        return d;
    }();
    return *db;
}
Shapes shapes() {
    static vfs::FileSystem* files = [] {
        auto* f = new vfs::FileSystem;
        std::string err;
        CHECK(f->openDataFiles(ashtest::dataDir(), vfs::requiredArchives(), err));
        return f;
    }();
    static std::map<std::string, std::shared_ptr<const esm::GroundMesh>> known;
    return [](const std::string& model) {
        const auto [at, fresh] = known.emplace(model, nullptr);
        if (fresh) {
            std::vector<uint8_t> bytes;
            std::string err;
            nif::NifFile n;
            nif::NifError e;
            if (files->read("meshes/" + model, bytes, err) && n.parse(bytes.data(), bytes.size(), e)) at->second = shapeOf(n);
        }
        return at->second;
    };
}
// Every ground picture of a cell, so that nothing but the rules keeps anything away.
std::vector<List> everywhere(int x, int y, const std::string& more) {
    std::string on;
    std::map<std::string, int> seen;
    const esm::MergedLand* l = world().findLand(x, y);
    for (int i = 0; i < 256; ++i)
        if (const esm::LandTexture* t = world().findLandTexture(l->sourceFile, esm::landTextureAt(l->land, i % 16, i / 16)); t && seen[t->texture]++ == 0)
            on += std::string(on.empty() ? "" : ",") + "\"textures/" + t->texture + "\"";
    return {read(packOf("all", entry(more, on)))};
}
float metres(float ax, float ay, float bx, float by) { return std::hypot(ax - bx, ay - by) / kMetre; }
bool same(const std::vector<Place>& a, const std::vector<Place>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].at != b[i].at || a[i].yaw != b[i].yaw || a[i].scale != b[i].scale || a[i].model != b[i].model || a[i].rank != b[i].rank) return false;
    return true;
}
constexpr int kTownX = -2, kTownY = -9;  // Seyda Neen
}  // namespace

TEST(scatter_reads_a_list) {
    const List l = read(packOf("Own", entry(R"(,"regions":["Bitter Coast Region"],"patches":{"size":6,"cover":0.6},"scale":[0.7,1.2],"sink":0.03,"followSlope":0.4,
        "maxSlope":30,"aboveWater":[0.2,50],"clear":{"doors":3,"paths":1.5,"objects":0.3,"harvest":0.7},"fade":[20,30],"tint":0.5,"wind":0.3,"note":"ours")")));
    CHECK(l.pack == "Own");
    CHECK(l.notes.empty());
    CHECK_EQ(l.entries.size(), size_t(1));
    const Entry& e = l.entries.at(0);
    CHECK(e.on.at(0) == "textures/tx_bc_moss" && e.on.at(1) == "textures/tx_bc_grass");
    CHECK(e.regions.at(0) == "bitter coast region");
    CHECK(e.models.size() == 2 && e.models[0].lods.size() == 2 && e.models[0].share == 3 && e.models[1].share == 1);
    CHECK(e.models[0].lods[0] == folder() + "/meshes/a.glb");
    CHECK(e.perSquareMetre == 4 && e.patchSize == 6 && e.cover == 0.6f && e.smallest == 0.7f && e.largest == 1.2f && e.sink == 0.03f && e.followSlope == 0.4f);
    CHECK(e.maxSlope == 30 && e.lowest == 0.2f && e.highest == 50 && e.fadeFrom == 20 && e.fadeTo == 30 && e.tint == 0.5f && e.wind == 0.3f);
    CHECK(e.clear.doors == 3 && e.clear.paths == 1.5f && e.clear.objects == 0.3f && e.clear.harvest == 0.7f);
    CHECK(read(packOf("p", entry(""))).entries.at(0).clear.harvest == 0.6f);  // unless said otherwise
    CHECK(read(R"({"format":1,"id":"p"})").entries.empty());
}

TEST(scatter_passes_over_what_it_does_not_know) {
    // An unknown field: the entry stays, with a note.
    List l = read(packOf("p", entry(R"(,"colour":"red","near":{"trees":3},"clear":{"moons":1})")));
    CHECK_EQ(l.entries.size(), size_t(1));
    CHECK(noted(l, "colour") && noted(l, "\"near\" is not supported yet") && noted(l, "moons"));
    l = read(R"({"id":"p","places":[],"scatter":[]})");
    CHECK(l.notes.empty() && l.pieces.empty());
    // A bad entry goes, the others stay.
    CHECK(refused(R"(,"scale":[2,1])", "scale"));
    CHECK(refused(R"(,"scale":3)", "scale"));
    CHECK(refused(R"(,"maxSlope":"steep")", "maxSlope"));
    CHECK(refused(R"(,"patches":{"cover":4})", "cover"));
    CHECK(refused(R"(,"clear":7)", "clear"));
    CHECK(noted(read(packOf("p", R"({"id":"x","on":["textures/a.dds"],"models":[{"lods":["meshes/a.glb"]}],"perSquareMetre":4000})")), "perSquareMetre"));
    CHECK(noted(read(packOf("p", entry("") + "," + entry(""))), "a second entry"));
    CHECK(noted(read(packOf("p", R"({"id":"x","on":["textures/a.dds"],"models":[{"lods":["../a.glb"]}],"perSquareMetre":1})")), "not inside the pack"));
    CHECK(noted(read(packOf("p", R"({"id":"x","on":["textures/a.dds"],"models":[{"lods":["meshes/none.glb"]}],"perSquareMetre":1})")), "no file"));
    CHECK(noted(read(packOf("p", R"({"id":"x","on":["meshes/a.nif"],"models":[{"lods":["meshes/a.glb"]}],"perSquareMetre":1})")), "under textures/"));
    CHECK(noted(read(packOf("p", "7,{}")), "not an object"));
    std::string err;
    CHECK(!readScatter("{", folder(), l, err));
}

TEST(scatter_reads_what_floats) {
    const List l = read(packOf("p", entry(R"(,"depth":[0.1,1.5],"float":true,"shadow":true)")));
    CHECK(l.entries.size() == 1 && l.notes.empty());
    CHECK(l.entries[0].floats && l.entries[0].shadow && l.entries[0].lowest == -1.5f && l.entries[0].highest == -0.1f);
    CHECK(refused(R"(,"float":true)", "float without depth"));
    CHECK(refused(R"(,"float":1,"depth":[0,1])", "neither true nor false"));
    CHECK(refused(R"(,"depth":[2,1])", "least, most"));
    CHECK(refused(R"(,"depth":[0,1],"aboveWater":[0,1])", "both depth and aboveWater"));
}

TEST(places_reads_a_list) {
    const auto with = [](const std::string& more) { return read(R"({"id":"p","places":[{"id":"boat","lods":["meshes/a.glb","meshes/b.glb"])" + more + "}]}"); };
    List l = with(R"(,"at":[{"pos":[-10000,-70000,5],"turn":[0,0,90],"scale":1.5},{"pos":[1,2,3]}],"shadow":false)");
    CHECK(l.notes.empty() && l.pieces.size() == 1 && l.pieces[0].id == "boat" && l.pieces[0].lods.size() == 2 && !l.pieces[0].shadow);
    CHECK(l.pieces[0].spots.size() == 2 && l.pieces[0].spots[0].at[1] == -70000 && l.pieces[0].spots[0].scale == 1.5f && std::abs(l.pieces[0].spots[0].turn[2] - 1.5708f) < 1e-3f);
    CHECK(l.pieces[0].spots[1].scale == 1 && l.pieces[0].spots[1].turn[2] == 0);
    CHECK(l.pieces[0].shape.empty());
    for (const char* shape : {"\"meshes/none.glb\"", "\"meshes/a.glb\"", "3"}) {  // not there, no model, no name: the piece stays, one walks through it
        l = with(std::string(R"(,"at":[{"pos":[1,2,3]}],"shape":)") + shape);
        CHECK(l.pieces.size() == 1 && l.pieces[0].shape.empty() && noted(l, "the shape is not used"));
    }
    for (const auto& [more, why] : std::map<std::string, std::string>{{"", "at is not a list"}, {R"(,"at":[{"pos":[1,2]}])", "pos is not three numbers"}, {R"(,"solid":false,"at":[{"pos":[1,2,3]}])", "looks only"},
                                                                       {R"(,"at":[{"pos":[1,2,3],"solid":true}])", "looks only"}, {R"(,"at":[{"pos":[1,2,3],"scale":0}])", "scale is out of range"}}) {
        l = with(more);
        CHECK(l.pieces.empty() && noted(l, why));
    }
}

TEST(scatter_is_the_same_every_time) {
    REQUIRE_DATA();
    const std::vector<List> lists{read(packOf("p", entry(R"(,"patches":{"size":4,"cover":0.6})")))};
    const auto a = scatterCell(world(), lists, kTownX, kTownY, shapes()), b = scatterCell(world(), lists, kTownX, kTownY, shapes());
    CHECK(a.size() > 1000);
    CHECK(same(a, b));
    // Fewer are some of the same ones, about as many as asked.
    const auto half = scatterCell(world(), lists, kTownX, kTownY, shapes(), 0.5f);
    std::vector<Place> low;
    for (const Place& p : a) if (p.rank < 0.5f) low.push_back(p);
    CHECK(same(half, low));
    CHECK(std::abs(float(half.size()) / float(a.size()) - 0.5f) < 0.04f);
    int first = 0;
    for (const Place& p : a) first += p.model == 0;
    CHECK(std::abs(float(first) / float(a.size()) - 0.75f) < 0.04f);  // shares 3 and 1
}

TEST(scatter_is_about_as_dense_as_asked) {
    REQUIRE_DATA();
    // Every picture of an open cell, nothing kept clear: 4 for each square metre of 108.13 m x 108.13 m, less what is under water.
    const std::string bare = R"(,"maxSlope":90,"aboveWater":[-100,1000],"clear":{"doors":0,"paths":0,"objects":0,"harvest":0})";
    const float area = 8192 / kMetre * 8192 / kMetre;
    const Shapes none;
    const float all = float(scatterCell(world(), everywhere(-4, -7, bare), -4, -7, none).size()) / area;
    CHECK(all > 3.6f && all < 4.05f);  // a little is lost where a neighbour's picture comes in
    for (const float cover : {0.3f, 0.6f}) {
        size_t n = 0;
        int cells = 0;
        for (int x = -6; x <= -3; ++x)
            for (int y = -8; y <= -6; ++y, ++cells) n += scatterCell(world(), everywhere(x, y, bare + R"(,"patches":{"size":3,"cover":)" + std::to_string(cover) + "}"), x, y, none).size();
        const float share = float(n) / (area * float(cells)) / all;
        CHECK(std::abs(share - cover) < 0.07f);
    }
}

TEST(scatter_keeps_clear) {
    REQUIRE_DATA();
    // On every picture of the village, so that only the distances keep it away.
    const auto places = scatterCell(world(), everywhere(kTownX, kTownY, R"(,"clear":{"doors":2,"paths":1,"objects":0.2,"harvest":0.6},"aboveWater":[0.1,50],"maxSlope":35)"), kTownX, kTownY, shapes());
    CHECK(places.size() > 3000);
    esm::GroundQuery land;
    int doors = 0, plants = 0;
    size_t nearDoor = 0, nearPlant = 0, nearPath = 0, wet = 0, steep = 0, sunk = 0;
    for (int y = kTownY - 1; y <= kTownY + 1; ++y)
        for (int x = kTownX - 1; x <= kTownX + 1; ++x) {
            if (const esm::MergedLand* l = world().findLand(x, y)) land.addLand(l->land);
            const esm::MergedCell* c = world().findExterior(x, y);
            if (!c) continue;
            for (const esm::PlacedRef& r : c->refs) {
                const esm::BaseObject* b = world().findBase(r.ref.baseId);
                const bool door = b && b->type == esm::BaseType::Door, plant = b && b->container && (b->container->flags & esm::kContainerOrganic);
                doors += door;
                plants += plant;
                for (const Place& p : places) {
                    const float m = metres(p.at[0], p.at[1], r.ref.pos[0], r.ref.pos[1]);
                    nearDoor += door && m < 2;
                    nearPlant += plant && m < 0.6f;
                }
            }
            const nav::PathGrid* g = world().findPathGrid(x, y);
            if (!g) continue;
            for (size_t i = 0; i < g->points.size(); ++i)
                for (const uint32_t to : g->links[i])
                    for (const Place& p : places)
                        for (float t = 0; t <= 1; t += 0.05f)
                            nearPath += metres(p.at[0], p.at[1], std::lerp(g->points[i][0], g->points[to][0], t) + float(x) * 8192, std::lerp(g->points[i][1], g->points[to][1], t) + float(y) * 8192) < 0.99f;
        }
    for (const Place& p : places) {
        const float z = *land.terrainHeight(p.at[0], p.at[1]);
        sunk += std::abs(z - p.at[2]) > 0.5f;
        wet += z < 0.1f * kMetre - 0.01f;
        // The steepest way over a hand's breadth.
        for (const auto& [dx, dy] : {std::pair{4.f, 0.f}, {0.f, 4.f}})
            if (const auto n = land.terrainHeight(p.at[0] + dx, p.at[1] + dy)) steep += std::abs(*n - z) / 4 > std::tan(36 * 3.14159f / 180) * 1.01f;
    }
    CHECK(doors > 5 && plants > 5);
    CHECK_EQ(nearDoor, size_t(0));
    CHECK_EQ(nearPlant, size_t(0));
    CHECK_EQ(nearPath, size_t(0));
    CHECK_EQ(wet, size_t(0));
    CHECK(steep < places.size() / 500);  // where the hand's breadth goes over an edge of the land
    CHECK_EQ(sunk, size_t(0));
}

TEST(scatter_floats_on_the_water) {
    const std::string clear = R"(,"maxSlope":90,"clear":{"doors":0,"paths":0,"objects":0.1,"harvest":0})";
    const auto afloat = scatterCell(world(), everywhere(kTownX, kTownY, clear + R"(,"depth":[0.3,3],"float":true)"), kTownX, kTownY, shapes());
    const auto bed = scatterCell(world(), everywhere(kTownX, kTownY, clear + R"(,"depth":[0.3,3])"), kTownX, kTownY, shapes());
    CHECK(afloat.size() > 500 && bed.size() > 500);
    for (const Place& p : afloat) CHECK(p.at[2] == -1 && p.up[2] == 1);
    for (const Place& p : bed) CHECK(p.at[2] <= -0.3f * kMetre + 1 && p.at[2] >= -3 * kMetre - 1);
}

TEST(scatter_stays_off_other_pictures) {
    REQUIRE_DATA();
    // Moss and grass named; the village's road and sand are not (LTEX of the cell).
    const std::vector<List> lists{read(packOf("p", entry("")))};
    size_t off = 0;
    std::map<std::string, int> others;
    const auto places = scatterCell(world(), lists, kTownX, kTownY, shapes());
    const esm::MergedLand* l = world().findLand(kTownX, kTownY);
    for (const Place& p : places) {
        CHECK(p.ground && (pack::textureKey(p.ground->texture) == "tx_bc_moss" || pack::textureKey(p.ground->texture) == "tx_bc_grass"));
        // In the middle of a tile only its own picture is seen.
        const float tx = (p.at[0] / 8192 - kTownX) * 16, ty = (p.at[1] / 8192 - kTownY) * 16;
        if (std::abs(tx - std::floor(tx) - 0.5f) > 0.3f || std::abs(ty - std::floor(ty) - 0.5f) > 0.3f) continue;
        const esm::LandTexture* t = world().findLandTexture(l->sourceFile, esm::landTextureAt(l->land, int(tx), int(ty)));
        if (t != p.ground) ++off;
    }
    for (int i = 0; i < 256; ++i)
        if (const esm::LandTexture* t = world().findLandTexture(l->sourceFile, esm::landTextureAt(l->land, i % 16, i / 16))) ++others[pack::textureKey(t->texture)];
    CHECK(others.size() > 3);
    CHECK_EQ(off, size_t(0));
    // Another region: nothing.
    CHECK(scatterCell(world(), {read(packOf("p", entry(R"(,"regions":["Grazelands Region"])")))}, kTownX, kTownY, shapes()).empty());
}

TEST(scatter_the_highest_pack_decides) {
    REQUIRE_DATA();
    const List moss = read(packOf("high", entry("", R"("textures/tx_bc_moss.dds")"))), both = read(packOf("low", entry("")));
    const auto count = [](const std::vector<Place>& all) {
        std::map<std::pair<int, std::string>, int> n;
        for (const Place& p : all) ++n[{p.list, pack::textureKey(p.ground->texture)}];
        return n;
    };
    auto n = count(scatterCell(world(), {moss, both}, kTownX, kTownY, shapes()));
    CHECK((n[{0, "tx_bc_moss"}] > 100 && n[{1, "tx_bc_moss"}] == 0 && n[{1, "tx_bc_grass"}] > 100));
    n = count(scatterCell(world(), {both, moss}, kTownX, kTownY, shapes()));
    CHECK((n[{0, "tx_bc_moss"}] > 100 && n[{0, "tx_bc_grass"}] > 100 && n[{1, "tx_bc_moss"}] == 0));
    // Named only for another region, it leaves the picture to the next.
    n = count(scatterCell(world(), {read(packOf("high", entry(R"(,"regions":["Grazelands Region"])"))), both}, kTownX, kTownY, shapes()));
    CHECK((n[{1, "tx_bc_moss"}] > 100));
}

TEST(scatter_beside_takes_nothing_away) {
    const std::vector<List> plain = everywhere(kTownX, kTownY, "");
    std::vector<List> both = everywhere(kTownX, kTownY, R"(,"beside":true)");
    both[0].pack = "upper";
    both.push_back(plain[0]);
    const auto before = scatterCell(world(), plain, kTownX, kTownY, shapes()), after = scatterCell(world(), both, kTownX, kTownY, shapes());
    size_t lower = 0;
    for (const Place& p : after) lower += p.list == 1;
    CHECK(lower == before.size() && after.size() > before.size() * 3 / 2);
}

TEST(scatter_grows_through_nothing) {
    // A made-up shape: a slab over a cell's middle, seen from above, keeps the ground under it free; turned over it is a roof.
    REQUIRE_DATA();
    const auto lists = everywhere(kTownX, kTownY, R"(,"clear":{"doors":0,"paths":0,"objects":0,"harvest":0})");
    const auto count = [&](bool roof, float high) {
        auto slab = std::make_shared<esm::GroundMesh>();
        slab->positions = {{-150, -150, high}, {150, -150, high}, {150, 150, high}, {-150, 150, high}};
        if (roof) slab->triangles = {{0, 2, 1}, {0, 3, 2}}; else slab->triangles = {{0, 1, 2}, {0, 2, 3}};
        slab->computeRadius();
        return scatterCell(world(), lists, kTownX, kTownY, [&](const std::string& m) { return m.rfind("x\\", 0) == 0 ? slab : nullptr; }).size();
    };
    const size_t free = scatterCell(world(), lists, kTownX, kTownY, {}).size();
    CHECK(count(false, 200) < free);  // houses stand here (their models are under x\)
    CHECK(count(true, 5000) == free);
}

TEST(pack_glb_vertex_colours_go_round) {
    pack::GlbMesh m;
    pack::GlbPart p;
    p.material = "a";
    p.positions = {{0, 0, 0}, {10, 0, 0}, {0, 0, 20}};
    p.normals = {{0, 1, 0}, {0, 1, 0}, {0, 1, 0}};
    p.colours = {{0, 0, 0, 1}, {0.25f, 0.5f, 0.75f, 1}, {1, 1, 1, 1}};
    p.triangles = {{0, 1, 2}};
    m.parts.push_back(p);
    const auto bytes = pack::writeGlb(m, "x");
    pack::GlbMesh back;
    std::string err;
    CHECK(pack::readGlb(bytes.data(), bytes.size(), back, err));
    CHECK(back.parts.at(0).colours == p.colours);
    m.parts[0].colours.clear();
    const auto plain = pack::writeGlb(m, "x");
    CHECK(pack::readGlb(plain.data(), plain.size(), back, err));
    CHECK(back.parts.at(0).colours.empty());
}

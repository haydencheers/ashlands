// Pack files and the leak gate (docs/leak-gate.md). The "originals" here are made up on the spot.
#include "test.h"

#include "ash/image/Bc7.h"
#include "ash/pack/Glb.h"
#include "ash/pack/Json.h"
#include "ash/pack/LeakGate.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <random>

using namespace ash;
using namespace ash::pack;

namespace {
// Soft blotches, different for each seed; `size` only changes how finely they are drawn.
image::Image picture(unsigned seed, uint32_t size) {
    std::mt19937 r(seed);
    float grid[9][9];
    for (auto& row : grid) for (float& f : row) f = float(r() % 200) + 20;
    image::Image img;
    img.width = img.height = size;
    for (uint32_t y = 0; y < size; ++y)
        for (uint32_t x = 0; x < size; ++x) {
            const float u = float(x) * 8 / float(size), v = float(y) * 8 / float(size);
            const int i = int(u), k = int(v);
            const float a = u - float(i), b = v - float(k);
            const float f = (grid[k][i] * (1 - a) + grid[k][i + 1] * a) * (1 - b) + (grid[k + 1][i] * (1 - a) + grid[k + 1][i + 1] * a) * b;
            for (const uint8_t c : {uint8_t(f), uint8_t(f * 0.8f), uint8_t(f * 0.6f), uint8_t(255)}) img.rgba.push_back(c);
        }
    return img;
}
// A bumpy sheet, n by n squares.
GlbMesh sheet(unsigned seed, int n) {
    std::mt19937 r(seed);
    GlbMesh m;
    GlbPart& p = m.parts.emplace_back();
    p.material = "stone";
    for (int y = 0; y <= n; ++y)
        for (int x = 0; x <= n; ++x) {
            p.positions.push_back({float(x) * 20 + float(r() % 100) / 10, float(y) * 20 + float(r() % 100) / 10, float(r() % 300) / 10});
            p.normals.push_back({0, 0, 1});
            p.uvs.push_back({float(x) / float(n), float(y) / float(n)});
        }
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const uint32_t a = uint32_t(y * (n + 1) + x), b = a + uint32_t(n) + 1;
            p.triangles.push_back({a, a + 1, b});
            p.triangles.push_back({a + 1, b + 1, b});
        }
    return m;
}
// Each triangle in four, on the same surface.
GlbMesh finer(const GlbMesh& m) {
    GlbMesh o;
    for (const GlbPart& p : m.parts) {
        GlbPart& q = o.parts.emplace_back();
        q.material = p.material;
        for (const auto& t : p.triangles) {
            const uint32_t at = uint32_t(q.positions.size());
            for (size_t k = 0; k < 3; ++k) q.positions.push_back(p.positions[t[k]]);
            for (size_t k = 0; k < 3; ++k) {
                const auto &a = p.positions[t[k]], &b = p.positions[t[(k + 1) % 3]];
                q.positions.push_back({(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2});
            }
            q.triangles.push_back({at, at + 3, at + 5});
            q.triangles.push_back({at + 3, at + 1, at + 4});
            q.triangles.push_back({at + 5, at + 4, at + 2});
            q.triangles.push_back({at + 3, at + 4, at + 5});
        }
    }
    return o;
}
Verdict worst(const std::vector<Finding>& f) {
    Verdict v = Verdict::Note;
    for (const Finding& x : f) v = std::max(v, x.verdict);
    return v;
}
LeakIndex madeUp() {
    LeakIndex index;
    for (unsigned i = 0; i < 40; ++i) {
        index.addTexture("textures/old" + std::to_string(i) + ".dds", picture(i, 64));
        index.addMesh("meshes/old" + std::to_string(i) + ".nif", sheet(i, 8));
    }
    std::vector<uint8_t> b(6000);
    std::mt19937 r(5);
    for (uint8_t& c : b) c = uint8_t(r());
    index.addFile("sound/old.wav", b.data(), b.size());
    index.finish();
    return index;
}
Verdict picked(const LeakIndex& i, const image::Image& img) { std::vector<Finding> f; i.checkTexture("t", img, f); return worst(f); }
Verdict picked(const LeakIndex& i, const GlbMesh& m, const char* from) { std::vector<Finding> f; i.checkMesh("m", m, from, f); return worst(f); }
}  // namespace

TEST(json_reads_pack_files) {
    Json j;
    const std::string text = R"( {"a": [1, -2.5e1, true, null], "b": {"c": "x\"\u00e9\n"}} )";  // apart: older compilers trip over it inside the macro
    CHECK(Json::parse(text, j));
    CHECK(j["a"].items.size() == 4 && j["a"].at(1).number == -25 && j["a"].at(3).isNull());
    CHECK(j["b"]["c"].text == std::string("x\"\xC3\xA9\n"));
    CHECK(j["no"]["such"].at(3).isNull());
    for (const char* bad : {"", "{", "{\"a\":}", "[1,]", "[1] x", "\"open", "nul"}) CHECK(!Json::parse(bad, j));
}

TEST(glb_keeps_units_and_axes) {
    const GlbMesh m = sheet(3, 4);
    const std::vector<uint8_t> file = writeGlb(m, "sheet");
    GlbMesh back;
    std::string err;
    CHECK(readGlb(file.data(), file.size(), back, err));
    CHECK(back.parts.size() == 1 && back.parts[0].material == "stone" && back.images == 0);
    CHECK_EQ(back.parts[0].triangles.size(), m.parts[0].triangles.size());
    for (size_t i = 0; i < m.parts[0].positions.size(); ++i)
        for (size_t k = 0; k < 3; ++k) CHECK(std::fabs(back.parts[0].positions[i][k] - m.parts[0].positions[i][k]) < 0.001f);
    CHECK(std::fabs(back.parts[0].normals[0][2] - 1) < 1e-6f);
    for (const size_t n : {size_t(0), size_t(30), file.size() - 4}) CHECK(!readGlb(file.data(), n, back, err));
}

TEST(dds_reads_bc7_and_bc5) {
    std::vector<uint8_t> d(148 + 16, 0xFF);
    const auto put = [&](size_t at, uint32_t v) { std::memcpy(&d[at], &v, 4); };
    std::fill(d.begin(), d.begin() + 148, uint8_t(0));
    std::memcpy(d.data(), "DDS ", 4);
    put(4, 124); put(12, 4); put(16, 4); put(28, 1); put(80, 4);
    std::memcpy(&d[84], "DX10", 4);
    put(128, 99);
    d[148] = 0xC0;  // mode 6 with every other bit set: white
    image::Image img;
    std::string err;
    CHECK(image::decodeDds(d.data(), d.size(), img, err));
    CHECK(img.width == 4 && img.rgba[0] == 255 && img.rgba[63] == 255 && !img.hasAlpha);
    put(128, 83);
    CHECK(image::decodeDds(d.data(), d.size(), img, err) && img.rgba[0] == 255 && img.rgba[1] == 255 && img.rgba[2] == 0);
    put(128, 71);
    CHECK(!image::decodeDds(d.data(), d.size(), img, err));  // a format packs do not use
}

TEST(leak_gate_knows_a_changed_picture) {
    const LeakIndex index = madeUp();
    CHECK(picked(index, picture(7, 64)) == Verdict::Refuse);
    CHECK(picked(index, picture(7, 512)) == Verdict::Refuse);  // enlarged
    image::Image img = picture(7, 256), side = img;
    for (size_t i = 0; i < img.rgba.size(); ++i) if (i % 4 != 3) img.rgba[i] = uint8_t(img.rgba[i] / 2 + (i % 4) * 30);  // recoloured
    CHECK(picked(index, img) == Verdict::Refuse);
    for (uint32_t y = 0; y < 256; ++y) for (uint32_t x = 0; x < 256; ++x) std::memcpy(&side.rgba[(y * 256 + x) * 4], &img.rgba[(x * 256 + 255 - y) * 4], 4);  // turned
    CHECK(picked(index, side) == Verdict::Refuse);
    for (unsigned n = 100; n < 120; ++n) CHECK(picked(index, picture(n, 128)) != Verdict::Refuse);  // new ones
}

TEST(leak_gate_does_not_refuse_for_bands_alone) {
    LeakIndex index;
    image::Image old = picture(3, 64), fresh = picture(500, 64);
    for (image::Image* img : {&old, &fresh})
        for (size_t i = 0; i < img->rgba.size(); ++i)
            if (i % 4 != 3) img->rgba[i] = uint8_t(img->rgba[i] / 5 + (i / 256 < (img == &old ? 9u : 11u) ? 190 : i / 256 > 40 && i / 256 < 46 ? (img == &old ? 120 : 100) : 60));
    index.addTexture("textures/planks.dds", old);  // the new one has bands in nearly the same places
    index.finish();
    CHECK(picked(index, old) == Verdict::Refuse);
    CHECK(picked(index, fresh) == Verdict::Review);
}

TEST(leak_gate_knows_a_moved_or_finer_mesh) {
    const LeakIndex index = madeUp();
    const GlbMesh old = sheet(7, 8);
    CHECK(picked(index, old, "new") == Verdict::Refuse);
    CHECK(picked(index, old, "original") == Verdict::Refuse);  // marked, but not changed at all
    GlbMesh moved = old;
    for (auto& v : moved.parts[0].positions) v = {v[1] * 1.7f + 50, -v[0] * 1.7f, v[2] * 1.7f - 9};  // turned, moved, enlarged
    CHECK(picked(index, moved, "new") == Verdict::Refuse);
    CHECK(picked(index, finer(old), "new") == Verdict::Review);  // more triangles, wrongly marked
    CHECK(picked(index, finer(old), "") == Verdict::Review);
    CHECK(picked(index, finer(old), "original") == Verdict::Review);
    CHECK(picked(index, finer(finer(finer(finer(finer(old))))), "new") == Verdict::Review);  // only its corners are left to know it by
    for (unsigned n = 100; n < 120; ++n) CHECK(picked(index, sheet(n, 8), "new") == Verdict::Note);
}

TEST(leak_gate_finds_hidden_bytes) {
    const LeakIndex index = madeUp();
    std::vector<uint8_t> b(6000), other(20000);
    std::mt19937 r(5), q(77);
    for (uint8_t& c : b) c = uint8_t(r());
    for (uint8_t& c : other) c = uint8_t(q());
    std::vector<Finding> f;
    index.checkBytes("other", other.data(), other.size(), f);
    CHECK(f.empty());
    std::copy(b.begin() + 1500, b.begin() + 4500, other.begin() + 9001);
    index.checkBytes("other", other.data(), other.size(), f);
    CHECK(worst(f) == Verdict::Refuse);
}

TEST(leak_gate_fails_closed) {
    const LeakIndex index = madeUp();
    const auto dir = std::filesystem::temp_directory_path() / "ash_leak_gate_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    GateReport r;
    std::string err;
    CHECK(checkFolder(index, dir.string(), false, r, err));
    CHECK(!r.passed);  // nothing in it
    const auto put = [&](const char* name, const std::string& s) { std::ofstream(dir / name, std::ios::binary) << s; };
    put("pack.json", "{}");
    CHECK(checkFolder(index, dir.string(), false, r, err) && r.passed);
    put("a.zip", "hidden");
    CHECK(checkFolder(index, dir.string(), false, r, err) && !r.passed);
    CHECK(checkFolder(index, dir.string(), true, r, err) && r.passed);
    std::filesystem::remove(dir / "a.zip");
    put("a.dds", "not a texture");
    CHECK(checkFolder(index, dir.string(), true, r, err) && !r.passed);
    CHECK(!checkFolder(index, (dir / "missing").string(), false, r, err));
    LeakIndex none;
    CHECK(!none.build(dir.string(), err));  // no game there
    std::filesystem::remove_all(dir);
}

TEST(glb_keeps_the_shapes_of_a_face) {
    GlbMesh m = sheet(3, 4);
    const size_t n = m.parts[0].positions.size();
    m.parts[0].talk.moves.assign(n, {0, 0, -1.5f});
    m.parts[0].blink.moves.assign(n, {0, 0, 0});
    m.parts[0].blink.moves[2] = {0.25f, 0.5f, 0};
    std::vector<uint8_t> file = writeGlb(m, "head");
    GlbMesh back;
    std::string err;
    CHECK(readGlb(file.data(), file.size(), back, err));
    CHECK(back.parts[0].talk.moves.size() == n && back.parts[0].blink.moves.size() == n);
    CHECK(std::fabs(back.parts[0].talk.moves[1][2] + 1.5f) < 1e-3f);
    CHECK(std::fabs(back.parts[0].blink.moves[2][1] - 0.5f) < 1e-3f && std::fabs(back.parts[0].blink.moves[1][1]) < 1e-6f);
    // A shape the game knows nothing of is said, not dropped.
    const std::string text(file.begin(), file.end());
    file[text.find("\"blink\"") + 1] = 'w';
    CHECK(!readGlb(file.data(), file.size(), back, err) && err.find("wlink") != std::string::npos);
}

TEST(glb_reads_sparse_shape_keys) {
    // One triangle; "talk" moves only its second corner, as Blender writes a shape key that moves little.
    std::vector<uint8_t> bin;
    const auto f = [&](std::initializer_list<float> v) { for (float x : v) { const auto* p = reinterpret_cast<const uint8_t*>(&x); bin.insert(bin.end(), p, p + 4); } };
    f({0, 0, 0, 1, 0, 0, 0, 1, 0});  // 36 bytes
    f({0, 0.0132f, 0});              // the change, at 36
    bin.insert(bin.end(), {1, 0, 0, 0});  // which corner, at 48
    std::string head = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],"materials":[{"name":"skin"}],
"meshes":[{"extras":{"targetNames":["Talk"]},"primitives":[{"attributes":{"POSITION":0},"material":0,"targets":[{"POSITION":1}]}]}],
"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
{"componentType":5126,"count":3,"type":"VEC3","sparse":{"count":1,"indices":{"bufferView":2,"componentType":5123},"values":{"bufferView":1}}}],
"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12},{"buffer":0,"byteOffset":48,"byteLength":4}],
"buffers":[{"byteLength":52}]})";
    while (head.size() % 4) head += ' ';
    std::vector<uint8_t> file;
    const auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) file.push_back(uint8_t(v >> (8 * i))); };
    put(0x46546C67); put(2); put(uint32_t(28 + head.size() + bin.size()));
    put(uint32_t(head.size())); put(0x4E4F534A);
    file.insert(file.end(), head.begin(), head.end());
    put(uint32_t(bin.size())); put(0x004E4942);
    file.insert(file.end(), bin.begin(), bin.end());
    GlbMesh back;
    std::string err;
    CHECK(readGlb(file.data(), file.size(), back, err));
    if (!err.empty()) std::printf("    %s\n", err.c_str());
    CHECK(back.parts.size() == 1 && back.parts[0].talk.moves.size() == 3);
    if (back.parts.empty() || back.parts[0].talk.moves.size() != 3) return;
    CHECK(std::fabs(back.parts[0].talk.moves[1][2] - 1) < 1e-3f);  // up is y there and z here
    CHECK(back.parts[0].talk.moves[0][2] == 0 && back.parts[0].talk.moves[2][2] == 0);
}

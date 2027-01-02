// Smoothing of models of few triangles (ash/nif/Smooth.h).
#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "ash/bsa/BsaArchive.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/Smooth.h"
#include "test.h"

using namespace ash::nif;

namespace {

// Every edge counted by the places of its ends. At a closed surface each is used once each way.
std::map<std::pair<std::array<int, 3>, std::array<int, 3>>, int> openEdges(const std::vector<MeshPart>& parts) {
    std::map<std::pair<std::array<int, 3>, std::array<int, 3>>, int> n;
    for (const MeshPart& p : parts)
        for (const auto& t : p.triangles)
            for (size_t k = 0; k < 3; ++k) {
                const auto at = [&](size_t i) { const Vec3& v = p.positions[t[i % 3]]; return std::array<int, 3>{int(std::lround(v[0] * 256)), int(std::lround(v[1] * 256)), int(std::lround(v[2] * 256))}; };
                const auto a = at(k), b = at(k + 1);
                if (a < b) ++n[{a, b}]; else --n[{b, a}];
            }
    for (auto it = n.begin(); it != n.end();) it = it->second == 0 ? n.erase(it) : std::next(it);
    return n;
}

// A pillar of eight sides: a round wall and two flat ends, each a shape of its own.
std::vector<MeshPart> pillar() {
    MeshPart wall, ends;
    constexpr int kSides = 8;
    for (int i = 0; i <= kSides; ++i)
        for (const float z : {0.f, 300.f}) {
            const float a = float(i % kSides) * 2 * 3.14159265f / kSides;
            wall.positions.push_back({100 * std::cos(a), 100 * std::sin(a), z});
            wall.normals.push_back({std::cos(a), std::sin(a), 0});
        }
    wall.uvSets.resize(1);
    for (int i = 0; i <= kSides; ++i) for (const float v : {1.f, 0.f}) wall.uvSets[0].push_back({i / float(kSides), v});
    for (int i = 0; i < kSides; ++i) {
        const uint16_t a = uint16_t(i * 2);
        wall.triangles.push_back({a, uint16_t(a + 2), uint16_t(a + 3)});
        wall.triangles.push_back({a, uint16_t(a + 3), uint16_t(a + 1)});
    }
    for (const float z : {0.f, 300.f}) {
        const uint16_t first = uint16_t(ends.positions.size());
        for (int i = 0; i < kSides; ++i) {
            const float a = float(i) * 2 * 3.14159265f / kSides;
            ends.positions.push_back({100 * std::cos(a), 100 * std::sin(a), z});
            ends.normals.push_back({0, 0, z > 0 ? 1.f : -1.f});
        }
        for (uint16_t i = 1; i + 1 < kSides; ++i)
            ends.triangles.push_back(z > 0 ? std::array<uint16_t, 3>{first, uint16_t(first + i), uint16_t(first + i + 1)} : std::array<uint16_t, 3>{first, uint16_t(first + i + 1), uint16_t(first + i)});
    }
    return {wall, ends};
}

}  // namespace

TEST(smooth_rounds_a_pillar_without_gaps) {
    std::vector<MeshPart> parts = pillar();
    CHECK(openEdges(parts).empty());
    CHECK(smoothModel(parts));
    CHECK(openEdges(parts).empty());  // still closed, its rim included
    float least = 1e9f, most = 0;
    for (const auto& t : parts[0].triangles)
        for (size_t k = 0; k < 3; ++k) {
            const Vec3 &a = parts[0].positions[t[k]], &b = parts[0].positions[t[(k + 1) % 3]];
            const float r = std::hypot((a[0] + b[0]) / 2, (a[1] + b[1]) / 2);
            least = std::min(least, r);
            most = std::max(most, std::hypot(a[0], a[1]));
        }
    std::printf("    radius %.2f to %.2f\n", least, most);
    CHECK(least > 97.f && most < 101.f);  // before, the middle of a side was 92 from the axis
    for (const Vec2& uv : parts[0].uvSets[0]) CHECK(uv[0] >= -1e-4f && uv[0] <= 1.0001f && uv[1] >= -1e-4f && uv[1] <= 1.0001f);
    for (const Vec3& p : parts[1].positions) CHECK(p[2] == 0.f || p[2] == 300.f);  // the ends stay flat
}

TEST(smooth_leaves_boxes_and_borders) {
    // A box, and a bent sheet whose round edges are both open ones, which another model may meet: nothing to round.
    std::vector<MeshPart> box(1);
    for (int i = 0; i < 8; ++i) box[0].positions.push_back({i & 1 ? 50.f : 0.f, i & 2 ? 50.f : 0.f, i & 4 ? 50.f : 0.f});
    for (int i = 0; i < 8; ++i) box[0].normals.push_back({i & 1 ? .577f : -.577f, i & 2 ? .577f : -.577f, i & 4 ? .577f : -.577f});  // shaded as if round
    box[0].triangles = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
    CHECK(!smoothModel(box));

    std::vector<MeshPart> sheet = pillar();
    sheet.resize(1);
    const auto rim = openEdges(sheet);
    CHECK(rim.size() == 16);
    CHECK(!smoothModel(sheet));
    CHECK(openEdges(sheet) == rim);
}

// The user's bridge: a top that rises slightly in several pieces over a round opening. Only the opening is rounded.
TEST(smooth_keeps_a_bridge_flat) {
    MeshPart p;
    constexpr int kPieces = 6;
    const auto add = [&p](Vec3 v, Vec3 n) { p.positions.push_back(v); p.normals.push_back(n); return uint16_t(p.positions.size() - 1); };
    const auto quad = [&p](uint16_t a, uint16_t b, uint16_t c, uint16_t d) { p.triangles.push_back({a, b, c}); p.triangles.push_back({a, c, d}); };
    const auto arch = [](int i) { const float a = 3.14159265f * float(kPieces - i) / kPieces; return std::array<float, 4>{200 * std::cos(a), 200 * std::sin(a), -std::cos(a), -std::sin(a)}; };
    const auto top = [](int i) { return 300.f + 12.f * float(std::min(i, kPieces - i)); };
    for (int i = 0; i < kPieces; ++i) {
        const auto u = arch(i), v = arch(i + 1);
        const Vec3 up{0, 0, 1}, front{0, -1, 0}, back{0, 1, 0};
        quad(add({u[0], 0, u[1]}, front), add({v[0], 0, v[1]}, front), add({v[0], 0, top(i + 1)}, front), add({u[0], 0, top(i)}, front));
        quad(add({v[0], 100, v[1]}, back), add({u[0], 100, u[1]}, back), add({u[0], 100, top(i)}, back), add({v[0], 100, top(i + 1)}, back));
        quad(add({u[0], 0, top(i)}, up), add({v[0], 0, top(i + 1)}, up), add({v[0], 100, top(i + 1)}, up), add({u[0], 100, top(i)}, up));
        quad(add({v[0], 0, v[1]}, {v[2], 0, v[3]}), add({u[0], 0, u[1]}, {u[2], 0, u[3]}), add({u[0], 100, u[1]}, {u[2], 0, u[3]}), add({v[0], 100, v[1]}, {v[2], 0, v[3]}));
    }
    const size_t old = p.positions.size();
    std::vector<MeshPart> parts{p};
    const auto open = openEdges(parts);
    CHECK(smoothModel(parts));
    CHECK(openEdges(parts) == open);
    CHECK(parts[0].positions.size() > old);
    for (size_t i = old; i < parts[0].positions.size(); ++i) {
        const Vec3& v = parts[0].positions[i];
        const Vec3& n = parts[0].normals[i];
        CHECK(n[2] < 0.9f);  // nothing new on the top
        if (std::abs(n[1]) > 0.9f) CHECK(v[1] == 0.f || v[1] == 100.f);  // the sides stay flat
        else CHECK(std::hypot(v[0], v[2]) > 192.f && std::hypot(v[0], v[2]) < 201.f);  // the opening is rounder than its corners made it (193.2)
    }
}

// All the original's models: none tears open where it was closed, and corners stay.
TEST(smooth_masters) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    ash::bsa::BsaArchive a;
    std::string err;
    CHECK(a.open(ashtest::dataDir() + "/Morrowind.bsa", err));
    size_t models = 0, rounded = 0, before = 0, after = 0, torn = 0;
    for (size_t i = 0; i < a.entries().size(); ++i) {
        const auto& e = a.entries()[i];
        if (e.path.size() < 4 || e.path.substr(e.path.size() - 4) != ".nif" || (e.path.rfind("meshes\\x\\", 0) != 0 && e.path.rfind("meshes\\i\\", 0) != 0 && e.path.rfind("meshes\\m\\", 0) != 0)) continue;
        std::vector<uint8_t> bytes;
        NifFile nif;
        NifError bad;
        if (!a.read(e, bytes, err) || !nif.parse(bytes.data(), bytes.size(), bad)) continue;
        std::vector<MeshPart> parts;
        for (MeshPart& p : extractMeshes(nif, {}))
            if (!p.skinned && !p.hidden && !p.collision && !p.triangles.empty()) parts.push_back(std::move(p));
        ++models;
        for (const MeshPart& p : parts) before += p.triangles.size();
        std::vector<MeshPart> fine = parts;
        if (smoothModel(fine)) {
            ++rounded;
            if (openEdges(fine).size() > openEdges(parts).size() + 2) { if (++torn < 6) std::printf("    opens: %s (%zu, was %zu)\n", e.path.c_str(), openEdges(fine).size(), openEdges(parts).size()); }
        }
        for (const MeshPart& p : fine) after += p.triangles.size();
    }
    std::printf("    %zu models, %zu rounded, %zu -> %zu triangles, %zu with more open edges\n", models, rounded, before, after, torn);
    CHECK(models > 1500 && rounded > models / 20);
    CHECK(torn * 100 < rounded);
    CHECK(after < before * 8);
}

// ---- Relief (ash/nif/Relief.h): a block of two surfaces, open below, with stones painted on it ----
#include "ash/nif/Relief.h"
#include <map>
#include <set>
TEST(relief_raises_stones_and_opens_nothing) {
    using namespace ash::nif;
    HeightPicture stones;
    stones.width = stones.height = 64; stones.high.resize(64 * 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) stones.high[size_t(y * 64 + x)] = (x % 16 < 2 || y % 16 < 2) ? 60 : 180;
    // A wall 100 wide and 60 high, and its top 30 deep: they share the upper edge, each with corners of its own.
    const auto quad = [](Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n) { MeshPart p; p.positions = {a, b, c, d}; p.normals = {n, n, n, n}; p.uvSets = {{{0, 1}, {1, 1}, {1, 0}, {0, 0}}}; p.triangles = {{0, 1, 2}, {0, 2, 3}}; p.material.baseTexture = "stones.tga"; return p; };
    std::vector<MeshPart> parts{quad({0, 0, 0}, {100, 0, 0}, {100, 0, 60}, {0, 0, 60}, {0, -1, 0}), quad({0, 0, 60}, {100, 0, 60}, {100, 30, 60}, {0, 30, 60}, {0, 0, 1})};
    auto plain = parts;
    CHECK(!raiseRelief(plain, [](const std::string&) { return nullptr; }));
    CHECK_EQ(plain[0].positions.size(), size_t(4));
    CHECK(raiseRelief(parts, [&](const std::string& t) { return t == "stones.tga" ? &stones : nullptr; }));
    float out = 0, in = 0;
    std::map<std::pair<std::array<int, 3>, std::array<int, 3>>, int> uses;
    for (const MeshPart& p : parts) {
        CHECK(p.positions.size() > 500 && p.positions.size() < 65000);
        CHECK_EQ(p.normals.size(), p.positions.size()); CHECK_EQ(p.uvSets[0].size(), p.positions.size());
        const auto key = [&](uint16_t v) { std::array<int, 3> k; for (size_t i = 0; i < 3; ++i) k[i] = int(std::lround(p.positions[v][i] * 50)); return k; };
        for (const auto& t : p.triangles) for (size_t e = 0; e < 3; ++e) { auto a = key(t[e]), b = key(t[(e + 1) % 3]); if (b < a) std::swap(a, b); if (a != b) ++uses[{a, b}]; }
    }
    for (const Vec3& p : parts[0].positions) { out = std::min(out, p[1]); in = std::max(in, p[2] < 50 ? p[1] : 0.f); if (p[2] == 0.f) CHECK(p[1] == 0.f); }
    CHECK(out < -0.3f && out > -1.5f); CHECK(in > 2.5f);  // stones hardly before the wall, joints deep behind it, the foot where it was
    for (const auto& t : parts[0].triangles) {  // and none turned its back
        const Vec3 &a = parts[0].positions[t[0]], &b = parts[0].positions[t[1]], &c = parts[0].positions[t[2]];
        CHECK((b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]) <= 0.f);
    }
    // Kept in a file and taken out of it again; half a file is none.
    std::vector<MeshPart> kept(2);
    kept[0].material = parts[0].material;
    std::vector<uint8_t> file = packRelief(parts, {true});
    CHECK(unpackRelief(file, kept));
    CHECK(kept[0].positions == parts[0].positions && kept[0].normals == parts[0].normals && kept[0].triangles == parts[0].triangles && kept[0].uvSets == parts[0].uvSets);
    file.resize(file.size() - 5);
    CHECK(!unpackRelief(file, kept));
    size_t open = 0;  // edges with a triangle on one side only are on the outline
    for (const auto& [e, n] : uses) if (n == 1) { ++open; const auto on = [](const std::array<int, 3>& k) { return k[0] == 0 || k[0] == 5000 || k[2] == 0 || k[1] == 1500; }; CHECK(on(e.first) && on(e.second)); }
    CHECK(open > 40);
}

// ---- Soft joints (ash/nif/Joints.h): an arm of two stiff pieces that overlap at the elbow, and a head ----
#include "ash/nif/Joints.h"
TEST(soft_joints_bend_together) {
    using namespace ash::nif;
    SkinnedModel m;
    const auto bone = [&](const char* name, int parent, Vec3 at) { SkelBone b; b.name = name; b.parent = parent; b.refPose.translation = at; m.bones.push_back(b); };
    bone("Bip01 Spine2", -1, {0, 0, 0}); bone("Bip01 L UpperArm", 0, {10, 0, 0}); bone("Bip01 L Forearm", 1, {30, 0, 0}); bone("Left Forearm", 2, {30, 0, 0}); bone("Bip01 L Hand", 2, {50, 0, 0}); bone("Bip01 Head", 0, {0, 0, 20});
    const auto piece = [&](uint16_t b, float from, float to) { ModelPart p; for (float x = from; x <= to; x += 1) { p.mesh.positions.push_back({x, 2, 0}); p.weights.push_back({{b, 1.f}}); } m.parts.push_back(p); };
    piece(1, 10, 33); piece(3, 27, 50); piece(5, 0, 5);
    CHECK_EQ(softenJoints(m), 2);
    const auto of = [&](size_t part, float x, std::initializer_list<int> bones) { float w = 0, all = 0; for (size_t v = 0; v < m.parts[part].weights.size(); ++v) if (m.parts[part].mesh.positions[v][0] == x) for (const auto& [b, s] : m.parts[part].weights[v]) { all += s; for (int k : bones) if (b == k) w += s; } CHECK(std::abs(all - 1.f) < 1e-4f); return w; };
    for (float x = 27; x <= 33; x += 1) CHECK(std::abs(of(0, x, {2, 3}) - of(1, x, {2, 3})) < 1e-4f);  // where they overlap they go alike
    CHECK(std::abs(of(1, 30, {2, 3}) - 0.5f) < 1e-4f);                // at the joint half and half
    CHECK(of(0, 20, {1}) == 1.f && of(1, 40, {3}) == 1.f);           // and away from it as it was
    CHECK(of(0, 10, {0}) == 0.f && of(1, 50, {4}) > 0.4f);           // the shoulder stays as it was, the wrist goes with the hand
    for (const auto& w : m.parts[2].weights) CHECK(w.size() == 1);   // a head stays stiff
}

// ---- Rounder bodies (ash/nif/Flesh.h): a tube of six sides in two pieces that meet, and a box ----
#include "ash/nif/Flesh.h"
TEST(flesh_is_rounder_and_stays_closed) {
    using namespace ash::nif;
    SkinnedModel m;
    for (const char* n : {"Bip01 L UpperArm", "Bip01 L Forearm"}) { SkelBone b; b.name = n; b.parent = int(m.bones.size()) - 1; m.bones.push_back(b); }
    const auto tube = [&](uint16_t bone, float from, float to) {
        ModelPart p;
        for (const float x : {from, to}) for (int k = 0; k < 6; ++k) { const float a = float(k) * 3.14159265f / 3; p.mesh.positions.push_back({x, 10 * std::cos(a), 10 * std::sin(a)}); p.mesh.normals.push_back({0, std::cos(a), std::sin(a)}); p.weights.push_back({{bone, 1.f}}); }
        for (uint16_t k = 0; k < 6; ++k) { const uint16_t n = uint16_t((k + 1) % 6); p.mesh.triangles.push_back({k, n, uint16_t(k + 6)}); p.mesh.triangles.push_back({n, uint16_t(n + 6), uint16_t(k + 6)}); }
        m.parts.push_back(p);
    };
    tube(0, 0, 20); tube(1, 20, 40);
    CHECK(roundFlesh(m));
    const auto& s = m.parts[0].mesh;
    CHECK_EQ(s.triangles.size(), size_t(48)); CHECK_EQ(s.normals.size(), s.positions.size()); CHECK_EQ(m.parts[0].weights.size(), s.positions.size());
    for (size_t v = 0; v < 12; ++v) CHECK(std::abs(std::hypot(s.positions[v][1], s.positions[v][2]) - 10) < 1e-4f);  // corners stay
    for (const auto& part : m.parts) for (const Vec3& p : part.mesh.positions) { const float r = std::hypot(p[1], p[2]); CHECK(r > 9.7f && r < 10.1f); }  // and the middles of the sides were at 8.66
    for (const auto& part : m.parts) for (size_t v = 0; v < part.mesh.positions.size(); ++v) { const Vec3 &p = part.mesh.positions[v], &n = part.mesh.normals[v]; CHECK((p[1] * n[1] + p[2] * n[2]) / std::hypot(p[1], p[2]) > 0.98f); }
    size_t same = 0;  // where the pieces meet they still do
    for (const Vec3& p : m.parts[0].mesh.positions) for (const Vec3& q : m.parts[1].mesh.positions) same += p == q;
    CHECK_EQ(same, size_t(12));
    // A sharp edge stays one: two faces of a box, each lit by itself.
    SkinnedModel box;
    box.bones = m.bones;
    ModelPart p;
    p.mesh.positions = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}, {0, 0, 0}, {10, 0, 0}, {0, 0, 10}};
    p.mesh.normals = {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}, {0, -1, 0}};
    p.mesh.triangles = {{0, 2, 1}, {3, 4, 5}};
    p.weights.assign(6, {{0, 1.f}});
    box.parts.push_back(p);
    CHECK(roundFlesh(box));
    for (size_t v = 0; v < box.parts[0].mesh.positions.size(); ++v) { const Vec3& q = box.parts[0].mesh.positions[v]; CHECK(q[1] >= 0 && q[2] >= 0 && (q[1] == 0 || q[2] == 0)); }
}

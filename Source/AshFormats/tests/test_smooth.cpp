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

// A see-through skin close about a body is rounded with it, and stays outside: a kwama egg came out through its glow.
TEST(smooth_rounds_a_skin_with_its_body) {
    std::vector<MeshPart> parts = pillar();
    for (size_t i = 0; i < 2; ++i) {
        MeshPart skin = parts[i];
        for (Vec3& v : skin.positions) { v[0] *= 1.005f; v[1] *= 1.005f; }
        skin.material.hasAlphaProperty = true;
        parts.push_back(skin);
    }
    const size_t before = parts[0].triangles.size();
    CHECK(before >= 12);
    CHECK(smoothModel(parts));
    CHECK(parts[0].triangles.size() > before);
    CHECK(parts[2].triangles.size() == parts[0].triangles.size());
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

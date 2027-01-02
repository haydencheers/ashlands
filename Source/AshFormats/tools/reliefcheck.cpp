// reliefcheck: what raiseRelief makes of real models, without the game.
//   reliefcheck <Data Files> <folder of <texture>_h.dds> <model>...    models by their path under meshes, with /
// For each surface with heights: triangles so thin that they are not seen, and how much surface all of it has before and after.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>

#include "ash/bsa/BsaArchive.h"
#include "ash/image/Image.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/Relief.h"

using namespace ash::nif;

static Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
static float length(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static Vec3 cross(const Vec3& a, const Vec3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

struct Tally { size_t triangles = 0, thin = 0; float area = 0, longest = 0; };
static Tally tally(const MeshPart& p) {
    Tally t;
    for (const auto& i : p.triangles) {
        const Vec3 &a = p.positions[i[0]], &b = p.positions[i[1]], &c = p.positions[i[2]];
        const float area = length(cross(sub(b, a), sub(c, a))) / 2, edge = std::max({length(sub(a, b)), length(sub(b, c)), length(sub(c, a))});
        ++t.triangles;
        t.area += area;
        if (2 * area < 0.2f * edge || edge <= 0) { ++t.thin; t.longest = std::max(t.longest, edge); }
    }
    return t;
}

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: reliefcheck <Data Files> <heights> <model>...\n"); return 2; }
    std::string err;
    ash::bsa::ArchiveSet set;
    for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[1]) + "/" + n, err);
    std::map<std::string, std::unique_ptr<HeightPicture>> known;
    const auto heights = [&](const std::string& texture) -> const HeightPicture* {
        std::string n = texture.substr(texture.find_last_of("\\/") + 1);
        n = n.substr(0, n.find_last_of('.'));
        for (char& c : n) if (c >= 'A' && c <= 'Z') c = char(c + 32);
        if (const auto it = known.find(n); it != known.end()) return it->second.get();
        auto& h = known[n];
        std::ifstream f(std::string(argv[2]) + "/" + n + "_h.dds", std::ios::binary);
        const std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
        ash::image::Image img;
        if (b.empty() || !ash::image::decodeDds(reinterpret_cast<const uint8_t*>(b.data()), b.size(), img, err)) return nullptr;
        h = std::make_unique<HeightPicture>();
        h->width = img.width;
        h->height = img.height;
        for (size_t i = 0; i < size_t(img.width) * img.height; ++i) h->high.push_back(img.rgba[i * 4]);
        return h.get();
    };
    for (int m = 3; m < argc; ++m) {
        std::vector<uint8_t> bytes;
        NifFile nif;
        NifError ne;
        if (!set.read(std::string("meshes/") + argv[m], bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) { std::printf("%s: cannot be read\n", argv[m]); continue; }
        std::vector<MeshPart> parts;
        for (MeshPart& p : extractMeshes(nif)) if (!p.collision && !p.hidden) parts.push_back(std::move(p));
        const std::vector<MeshPart> was = parts;
        if (!raiseRelief(parts, heights)) continue;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (!heights(parts[i].material.baseTexture)) continue;
            const Tally a = tally(was[i]), b = tally(parts[i]);
            std::printf("%-28s %-26s %5zu -> %6zu triangles, surface %8.0f -> %8.0f, thin %3zu (longest %5.0f) -> %5zu\n", argv[m], parts[i].material.baseTexture.c_str(), a.triangles,
                        b.triangles, a.area, b.area, a.thin, a.longest, b.thin);
        }
    }
    return 0;
}

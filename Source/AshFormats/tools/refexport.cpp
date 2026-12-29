// refexport: one original model or texture as a .glb or .png, to look at and measure while making new art.
//   refexport <Data Files> <path, such as meshes/x/name.nif or textures/name.dds> <output folder>
// The result is the original game's art. The output folder must have a part named "local", which our repositories ignore.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "ash/esm/WorldDatabase.h"
#include "ash/image/Image.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/pack/Glb.h"
#include "ash/pack/Json.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"

using namespace ash;
namespace fs = std::filesystem;
using Counts = std::map<std::string, int>;

static bool write(const fs::path& p, const void* d, size_t n) {
    std::ofstream o(p, std::ios::binary);
    o.write(static_cast<const char*>(d), std::streamsize(n));
    if (o) std::printf("Wrote %s\n", p.string().c_str());
    else std::fprintf(stderr, "Cannot write %s\n", p.string().c_str());
    return bool(o);
}

static pack::GlbMesh toMesh(const std::vector<nif::MeshPart>& parts, bool collision) {
    pack::GlbMesh m;
    for (const nif::MeshPart& p : parts) {
        if (p.collision != collision || p.editorMarker) continue;
        pack::GlbPart g;
        g.material = p.material.baseTexture.empty() ? "untextured" : fs::path(vfs::FileSystem::normalize(p.material.baseTexture)).stem().string();
        for (const auto& v : p.positions) g.positions.push_back({v[0], v[1], v[2]});
        for (const auto& v : p.normals) g.normals.push_back({v[0], v[1], v[2]});
        if (!p.uvSets.empty()) for (const auto& v : p.uvSets[0]) g.uvs.push_back({v[0], v[1]});
        for (const auto& t : p.triangles) g.triangles.push_back({t[0], t[1], t[2]});
        for (const auto& [from, to] : {std::pair{&p.talk, &g.talk}, std::pair{&p.blink, &g.blink}})
            for (const auto& v : from->moves) to->moves.push_back({v[0], v[1], v[2]});
        if (p.skinned) pack::takeSkin(p, g);
        m.parts.push_back(std::move(g));
    }
    return m;
}

static bool hasNif(const vfs::FileSystem& files, const std::string& path, nif::NifFile& out) {
    std::vector<uint8_t> b;
    std::string err;
    nif::NifError ne;
    return files.read(path, b, err) && out.parse(b.data(), b.size(), ne);
}

static std::string list(const Counts& c, size_t most) {
    std::vector<std::pair<std::string, int>> v(c.begin(), c.end());
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string s;
    for (size_t i = 0; i < v.size() && i < most; ++i) s += (i ? ", " : "") + std::string("{ \"name\": ") + pack::jsonString(v[i].first) + ", \"count\": " + std::to_string(v[i].second) + " }";
    return "[" + s + "]";
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: refexport <Data Files> <meshes/... .nif | textures/... .dds> <output folder>\n");
        return 2;
    }
    const std::string data = argv[1], path = vfs::FileSystem::normalize(argv[2]);
    const fs::path folder = fs::weakly_canonical(fs::absolute(argv[3]));
    if (std::none_of(folder.begin(), folder.end(), [](const fs::path& p) { return p == "local"; })) {
        std::fprintf(stderr, "The output folder must be in one named \"local\": this is the original game's art and must not be shared.\n");
        return 2;
    }
    vfs::FileSystem files;
    std::string err;
    std::vector<uint8_t> bytes;
    if (!files.openDataFiles(data, vfs::requiredArchives(), err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    const bool mesh = path.rfind("meshes/", 0) == 0;
    const std::string source = mesh ? path : files.resolveTexture(path);
    if (source.empty() || !files.read(source, bytes, err)) { std::fprintf(stderr, "Not in the game: %s\n", path.c_str()); return 1; }
    fs::create_directories(folder);
    const std::string stem = fs::path(source).stem().string();

    // Placements of each model, by place.
    esm::WorldDatabase db;
    for (const std::string& m : vfs::requiredMasters()) if (!db.addFile(data + "/" + m, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::map<std::string, Counts> placed;
    const auto count = [&](const esm::MergedCell& c, const std::string& where) {
        for (const auto& r : c.refs)
            if (const esm::BaseObject* b = db.findBase(r.ref.baseId); b && !b->model.empty()) ++placed["meshes/" + vfs::FileSystem::normalize(b->model)][where];
    };
    for (const auto& c : db.interiors()) count(c.second, c.second.header.name);
    for (const auto& c : db.exteriors())
        count(c.second, (c.second.header.name.empty() ? c.second.header.region : c.second.header.name) + " (" + std::to_string(c.first.first) + ", " + std::to_string(c.first.second) + ")");
    const auto total = [](const Counts& c) { int n = 0; for (const auto& e : c) n += e.second; return n; };

    std::string info = "{\n  \"original\": " + pack::jsonString(source) + ",\n";
    char line[512];
    if (mesh) {
        nif::NifFile n;
        nif::NifError ne;
        if (!n.parse(bytes.data(), bytes.size(), ne)) { std::fprintf(stderr, "Cannot read the model\n"); return 1; }
        nif::ExtractOptions o;
        // As the game places it; but what is worn on a body hangs there with its file's own root.
        bool worn = false;
        for (const auto& b : db.baseObjects()) worn = worn || (b.second.body && "meshes/" + vfs::FileSystem::normalize(b.second.model) == path);
        o.ignoreRootNodeTransform = !worn;
        const auto parts = nif::extractMeshes(n, o);
        const pack::GlbMesh shown = toMesh(parts, false), solid = toMesh(parts, true);
        size_t triangles = 0;
        std::set<std::string> textures;
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (const auto& p : shown.parts) {
            triangles += p.triangles.size();
            for (const auto& v : p.positions) for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], v[size_t(k)]); hi[k] = std::max(hi[k], v[size_t(k)]); }
        }
        if (!triangles) { std::fprintf(stderr, "The model shows nothing\n"); return 1; }
        for (const auto& p : parts) if (!p.collision && !p.material.baseTexture.empty()) {
            const std::string t = files.resolveTexture(p.material.baseTexture);
            textures.insert(t.empty() ? p.material.baseTexture + " (missing)" : t);
        }
        const float k = pack::kMetresPerUnit;
        std::snprintf(line, sizeof line, "  \"triangles\": %zu,\n  \"sizeMetres\": { \"x\": %.4f, \"y\": %.4f, \"z\": %.4f },\n", triangles, (hi[0] - lo[0]) * k, (hi[2] - lo[2]) * k, (hi[1] - lo[1]) * k);
        info += line;
        std::snprintf(line, sizeof line, "  \"boundsMetres\": { \"min\": [%.4f, %.4f, %.4f], \"max\": [%.4f, %.4f, %.4f] },\n", lo[0] * k, lo[2] * k, -hi[1] * k, hi[0] * k, hi[2] * k, -lo[1] * k);
        info += line;
        std::string slots;
        std::set<std::string> bones;
        for (const auto& p : parts) if (p.skinned && !p.collision && !p.hidden) {
            slots += (slots.empty() ? "" : ", ") + pack::jsonString(p.name);
            bones.insert(p.skin.boneNames.begin(), p.skin.boneNames.end());
        }
        if (!slots.empty()) {
            info += "  \"bends\": true,\n  \"shapes\": [" + slots + "],\n  \"bones\": [";
            bool one = true;
            for (const std::string& b : bones) { info += (one ? "" : ", ") + pack::jsonString(b); one = false; }
            info += "],\n  \"parents\": {";
            // Each bone's parent up to the root, those in between included, from the skeletons people have (the last one is the beast races').
            nif::SkinnedModel tree;
            std::map<std::string, std::string> parents;
            for (const char* s : {"meshes/base_anim.nif", "meshes/base_animkna.nif"}) {
                nif::NifFile sk;
                if (!hasNif(files, s, sk)) continue;
                nif::SkinnedModelBuilder b;
                b.setSkeleton(sk, s);
                tree = b.build();
                for (const std::string& name : bones)
                    for (int at = tree.findBone(name); at >= 0; at = tree.bones[size_t(at)].parent) {
                        const int up = tree.bones[size_t(at)].parent;
                        parents.emplace(tree.bones[size_t(at)].name, up < 0 ? "" : tree.bones[size_t(up)].name);
                    }
            }
            one = true;
            for (const auto& [name, up] : parents) { info += (one ? "" : ", ") + pack::jsonString(name) + ": " + (up.empty() ? "null" : pack::jsonString(up)); one = false; }
            info += "},\n";
        }
        info += "  \"axes\": \"glTF: y is up; the origin is the original's\",\n  \"textures\": [";
        bool first = true;
        for (const std::string& t : textures) { info += (first ? "" : ", ") + pack::jsonString(t); first = false; }
        info += "],\n  \"ownCollision\": " + std::string(solid.parts.empty() ? "false" : "true") + ",\n";
        const Counts& where = placed[source];
        info += "  \"timesPlaced\": " + std::to_string(total(where)) + ",\n  \"places\": " + list(where, 40) + "\n}\n";
        const auto g = pack::writeGlb(shown, stem);
        if (!write(folder / (stem + ".glb"), g.data(), g.size())) return 1;
        if (!solid.parts.empty()) { const auto c = pack::writeGlb(solid, stem + "_collision"); if (!write(folder / (stem + "_collision.glb"), c.data(), c.size())) return 1; }
    } else {
        image::Image img;
        if (!image::decodeTexture(source, bytes.data(), bytes.size(), img, err)) { std::fprintf(stderr, "Cannot read the texture: %s\n", err.c_str()); return 1; }
        info += "  \"width\": " + std::to_string(img.width) + ",\n  \"height\": " + std::to_string(img.height) + ",\n  \"hasAlpha\": " + (img.hasAlpha ? "true" : "false") + ",\n";
        // Placed models that use it; how often is how many of them stand in the world.
        Counts models;
        std::map<std::string, std::string> resolved;
        for (const auto& m : placed) {
            nif::NifFile n;
            if (!hasNif(files, m.first, n)) continue;
            for (const auto& p : nif::extractMeshes(n)) {
                auto r = resolved.find(p.material.baseTexture);
                if (r == resolved.end()) r = resolved.emplace(p.material.baseTexture, files.resolveTexture(p.material.baseTexture)).first;
                if (r->second == source) { models[m.first] = total(m.second); break; }
            }
        }
        bool ground = false;
        for (const auto& t : db.landTextures()) ground |= files.resolveTexture(t.second.texture) == source;
        info += std::string("  \"usedOnGround\": ") + (ground ? "true" : "false") + ",\n  \"placedModelsUsingIt\": " + std::to_string(models.size()) + ",\n  \"models\": " + list(models, 60) + "\n}\n";
        const auto png = image::encodePng(img);
        if (!write(folder / (stem + ".png"), png.data(), png.size())) return 1;
    }
    return write(folder / (stem + ".json"), info.data(), info.size()) ? 0 : 1;
}

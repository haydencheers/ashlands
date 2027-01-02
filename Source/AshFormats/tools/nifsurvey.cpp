// nifsurvey: clean-room observation of NIF files inside BSA archives.
//   nifsurvey headers <bsa>...        header line / version / block-count statistics
//   nifsurvey types   <bsa>...        heuristic histogram of block type names (length-prefixed strings)
//   nifsurvey extract <bsa> <path> <out>   write one archived file to disk for hex inspection
//   nifsurvey find    <bsa>... <TypeName>  list files whose bytes contain the given type name
//   nifsurvey blockfiles <bsa>...      parsed block types: instances, .nif files, .kf files
//   nifsurvey moves <Data Files>      placed models with something that moves: how often placed, and each controller
//   nifsurvey round <bsa> <part of a name>  what smoothModel makes of these models: triangles before and after
//   nifsurvey layers <Data Files>     models in use with more than a base picture, or facing the viewer
//   nifsurvey textkeys <bsa>...        animation text keys: groups, key kinds, SoundGen arguments
#include <array>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ash/bsa/BsaArchive.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/image/Image.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/Smooth.h"

using namespace ash::bsa;

static bool isNifPath(const std::string& p) {
    std::string n = BsaArchive::normalize(p);
    return n.size() > 4 && (n.ends_with(".nif") || n.ends_with(".kf"));
}

static uint32_t u32at(const std::vector<uint8_t>& b, size_t o) {
    uint32_t v = 0;
    if (o + 4 <= b.size()) std::memcpy(&v, &b[o], 4);
    return v;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: nifsurvey headers|types|extract|find ...\n");
        return 2;
    }
    std::string cmd = argv[1];
    std::string err;
    std::vector<uint8_t> bytes;

    if (cmd == "round" && argc > 3) {
        using namespace ash::nif;
        BsaArchive a;
        if (!a.open(argv[2], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        size_t many = 0, round = 0;
        for (const auto& e : a.entries()) {
            NifFile nif;
            NifError ne;
            if (e.path.find(argv[3]) == std::string::npos || !e.path.ends_with(".nif") || !a.read(e, bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) continue;
            std::vector<MeshPart> parts;
            for (MeshPart& p : extractMeshes(nif, {})) if (!p.skinned && !p.hidden && !p.collision && !p.triangles.empty()) parts.push_back(std::move(p));
            const auto count = [&] { size_t n = 0; for (const MeshPart& p : parts) n += p.triangles.size(); return n; };
            const size_t before = count();
            const bool did = smoothModel(parts);
            ++many;
            round += did;
            std::printf("%-46s %5zu -> %6zu\n", e.path.c_str(), before, count());
        }
        std::printf("%zu models, %zu rounded\n", many, round);
        return 0;
    }

    if (cmd == "layers") {
        using namespace ash::nif;
        ash::esm::WorldDatabase db;
        for (const char* f : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"})
            if (!db.addFile(std::string(argv[2]) + "/" + f, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        ArchiveSet set;
        for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[2]) + "/" + n, err);
        std::map<std::string, int> placed;
        for (const auto& [k, b] : db.baseObjects()) if (!b.model.empty()) placed[ash::esm::toLowerAscii(b.model)] += 0;
        const auto count = [&](const ash::esm::MergedCell& c) { for (const auto& p : c.refs) if (const auto* b = db.findBase(p.ref.baseId); b && !b->model.empty()) ++placed[ash::esm::toLowerAscii(b->model)]; };
        for (const auto& [k, c] : db.exteriors()) count(c);
        for (const auto& [k, c] : db.interiors()) count(c);
        const char* names[] = {"base", "dark", "detail", "gloss", "glow", "bump", "decal"};
        std::map<std::string, std::array<int, 2>> sums;
        for (const auto& [model, n] : placed) {
            NifFile nif;
            NifError ne;
            if (!set.read("meshes\\" + model, bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) continue;
            std::set<std::string> has;
            std::string line;
            const auto picture = [&](int32_t ref) { const auto* s = ref >= 0 && size_t(ref) < nif.blocks().size() ? dynamic_cast<const NiSourceTexture*>(nif.blocks()[size_t(ref)].get()) : nullptr; return s ? s->fileName : std::string("-"); };
            for (const auto& b : nif.blocks()) {
                if (const auto* t = dynamic_cast<const NiTexturingProperty*>(b.get()))
                    for (size_t i = 1; i < t->textures.size(); ++i)
                        if (t->textures[i].present) { const std::string k = names[std::min<size_t>(i, 6)]; if (has.insert(k).second) line += " " + k + "=" + picture(t->textures[i].source) + "/uv" + std::to_string(t->textures[i].uvSet); }
                if (const auto* e = dynamic_cast<const NiTextureEffect*>(b.get()); e && has.insert("effect" + std::to_string(e->effectType)).second) line += " effect" + std::to_string(e->effectType) + "=" + picture(e->sourceTexture) + "/gen" + std::to_string(e->coordGen);
                if (b->type == BlockType::NiBillboardNode) has.insert("faces");
            }
            for (const auto& k : has) { ++sums[k][0]; sums[k][1] += n; }
            if (!has.empty()) { std::string all; for (const auto& k : has) all += k + ","; std::printf("%5d %-44s %s%s\n", n, model.c_str(), all.c_str(), line.c_str()); }
        }
        for (const auto& [k, n] : sums) std::printf("SUM %-10s %4d models, placed %6d times\n", k.c_str(), n[0], n[1]);
        return 0;
    }

    if (cmd == "moves") {
        // Every placed model with a controller: placements outdoors and in rooms, then each controller with what it hangs on.
        using namespace ash::nif;
        ash::esm::WorldDatabase db;
        for (const char* f : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"})
            if (!db.addFile(std::string(argv[2]) + "/" + f, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        ArchiveSet set;
        for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[2]) + "/" + n, err);
        std::map<std::string, std::array<int, 3>> placed;
        const auto count = [&](const ash::esm::MergedCell& c, size_t k) {
            for (const auto& p : c.refs)
                if (const auto* b = db.findBase(p.ref.baseId); b && !b->model.empty() && b->type != ash::esm::BaseType::Npc && b->type != ash::esm::BaseType::Creature) {
                    auto& n = placed[ash::esm::toLowerAscii(b->model)];
                    ++n[k];
                    n[2] = int(b->type);
                }
        };
        for (const auto& [k, c] : db.exteriors()) count(c, 0);
        for (const auto& [k, c] : db.interiors()) {
            count(c, 1);
            if (c.header.flags & 0x80)
                std::printf("OPEN ROOM '%s' flags %x region '%s' refs %zu water %g\n", c.header.name.c_str(), c.header.flags, c.header.region.c_str(), c.refs.size(), c.header.waterHeight.value_or(-1e9f));
        }
        for (const auto& [model, n] : placed) {
            NifFile nif;
            NifError ne;
            if (!set.read("meshes\\" + model, bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) continue;
            std::string line;
            int skins = 0;
            for (const auto& b : nif.blocks()) {
                if (b->type == BlockType::NiSkinInstance) ++skins;
                const auto* c = dynamic_cast<const NiTimeController*>(b.get());
                if (!c || b->type == BlockType::NiParticleSystemController || b->type == BlockType::NiBSPArrayController) continue;
                const NiObject* target = nif.block(c->target);
                const auto* on = dynamic_cast<const NiObjectNET*>(target);
                char buf[300];
                std::snprintf(buf, sizeof buf, "\n      %s on %s '%s' fl %d fr %g ph %g %g-%g", blockTypeName(b->type), target ? blockTypeName(target->type) : "?",
                              on ? on->name.c_str() : "", c->flags, c->frequency, c->phase, c->startTime, c->stopTime);
                line += buf;
                const auto* s = dynamic_cast<const NiSingleDataController*>(b.get());
                if (!s) continue;
                if (const auto* uv = dynamic_cast<const NiUVData*>(nif.block(s->data)))
                    for (size_t g = 0; g < 4; ++g) {
                        line += " g" + std::to_string(g) + "(" + std::to_string(uv->groups[g].interpolation) + "):";
                        for (const auto& k : uv->groups[g].keys) { std::snprintf(buf, sizeof buf, " %g=%g", k.time, k.value); line += buf; }
                    }
                if (const auto* v = dynamic_cast<const NiVisData*>(nif.block(s->data)))
                    for (const auto& k : v->keys) { std::snprintf(buf, sizeof buf, " %g=%d", k.time, k.visible); line += buf; }
                if (const auto* f = dynamic_cast<const NiFloatData*>(nif.block(s->data)))
                    for (const auto& k : f->keys.keys) { std::snprintf(buf, sizeof buf, " %g=%g", k.time, k.value); line += buf; }
                if (const auto* m = dynamic_cast<const NiMorphData*>(nif.block(s->data))) {
                    std::snprintf(buf, sizeof buf, " morphs %zu verts %u rel %d", m->morphs.size(), m->numVertices, m->relativeTargets);
                    line += buf;
                    for (const auto& mo : m->morphs) { std::snprintf(buf, sizeof buf, " |%zu keys ip %u", mo.keys.keys.size(), mo.keys.interpolation); line += buf; }
                }
            }
            if (!line.empty()) std::printf("MODEL %s type %d out %d in %d skins %d%s\n", model.c_str(), n[2], n[0], n[1], skins, line.c_str());
        }
        return 0;
    }

    if (cmd == "morphs") {
        // Every file with changing shapes: its shapes, their keys and how far they move, and the times the file names.
        for (int i = 2; i < argc; ++i) {
            BsaArchive a;
            if (!a.open(argv[i], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            for (const BsaEntry& e : a.entries()) {
                ash::nif::NifFile nif;
                ash::nif::NifError ne;
                if (!isNifPath(e.path) || !a.read(e, bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) continue;
                std::string line;
                for (size_t b = 0; b < nif.blocks().size(); ++b) {
                    const auto* o = nif.block(int32_t(b));
                    if (!o) continue;
                    if (const auto* t = dynamic_cast<const ash::nif::NiTextKeyExtraData*>(o))
                        for (const auto& k : t->keys) { line += " [" + std::to_string(k.time).substr(0, 6) + " " + k.text + "]"; }
                    if (const auto* c = dynamic_cast<const ash::nif::NiSingleDataController*>(o); c && dynamic_cast<const ash::nif::NiMorphData*>(nif.block(c->data)))
                        line += " (flags " + std::to_string(c->flags) + " " + std::to_string(c->startTime) + "-" + std::to_string(c->stopTime) + ")";
                    if (const auto* m = dynamic_cast<const ash::nif::NiMorphData*>(o)) {
                        line += " {relative " + std::to_string(m->relativeTargets) + " verts " + std::to_string(m->numVertices);
                        for (const auto& s : m->morphs) {
                            float far = 0;
                            for (const auto& v : s.vertices) far = std::max(far, std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
                            line += " | far " + std::to_string(far) + " ip " + std::to_string(s.keys.interpolation) + ":";
                            for (const auto& k : s.keys.keys) line += " " + std::to_string(k.time).substr(0, 5) + "=" + std::to_string(k.value).substr(0, 5);
                        }
                        line += "}";
                    }
                }
                if (line.find('{') != std::string::npos) std::printf("%s:%s\n", e.path.c_str(), line.c_str());
            }
        }
        return 0;
    }

    if (cmd == "parse") {
        // Parses every NIF/KF with ash::nif and groups failures by message.
        std::map<std::string, std::pair<size_t, std::string>> failures;  // message -> (count, example)
        size_t total = 0, okCount = 0;
        std::map<std::string, size_t> blockCounts;
        for (int i = 2; i < argc; ++i) {
            BsaArchive a;
            if (!a.open(argv[i], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            for (const BsaEntry& e : a.entries()) {
                if (!isNifPath(e.path) || !a.read(e, bytes, err)) continue;
                ++total;
                ash::nif::NifFile nif;
                ash::nif::NifError ne;
                if (nif.parse(bytes.data(), bytes.size(), ne)) {
                    ++okCount;
                    for (auto& b : nif.blocks()) blockCounts[ash::nif::blockTypeName(b->type)]++;
                } else {
                    auto& f = failures[ne.message];
                    if (f.first++ == 0) {
                        char buf[64];
                        std::snprintf(buf, sizeof buf, " (block %d, offset 0x%llx)", ne.block, (unsigned long long)ne.offset);
                        f.second = e.path + buf;
                    }
                }
            }
        }
        std::printf("parsed %zu / %zu files\n", okCount, total);
        for (auto& [msg, f] : failures) std::printf("  %5zu x %s\n        e.g. %s\n", f.first, msg.c_str(), f.second.c_str());
        if (failures.empty())
            for (auto& [k, v] : blockCounts) std::printf("  %-28s %zu\n", k.c_str(), v);
        return failures.empty() ? 0 : 1;
    }

    if (cmd == "blocks" && argc >= 4) {
        // Lists block offsets for one file, then the failure (if any).
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) { std::fprintf(stderr, "not found\n"); return 1; }
        // Locate type strings heuristically so we can show offsets even past a failure.
        ash::nif::NifFile nif;
        ash::nif::NifError ne;
        bool ok = nif.parse(bytes.data(), bytes.size(), ne);
        for (auto& b : nif.blocks())
            std::printf("  [%u] 0x%06llx %s\n", b->index, (unsigned long long)b->fileOffset, ash::nif::blockTypeName(b->type));
        if (!ok) std::printf("FAIL block %d at 0x%llx: %s\n", ne.block, (unsigned long long)ne.offset, ne.message.c_str());
        return ok ? 0 : 1;
    }

    if (cmd == "nodes" && argc >= 4) {
        // Prints every AV object's root-space position (used to measure the unit scale, see spec/units.md).
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) return 1;
        ash::nif::NifFile nif;
        ash::nif::NifError ne;
        if (!nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        auto world = ash::nif::computeRootTransforms(nif, ash::nif::MatrixConvention::AsStored);
        for (auto& b : nif.blocks()) {
            auto t = b->type;
            if (t != ash::nif::BlockType::NiNode && t != ash::nif::BlockType::NiTriShape) continue;
            auto* av = static_cast<const ash::nif::NiAVObject*>(b.get());
            auto& w = world[b->index];
            std::printf("  %-36s (% 9.2f % 9.2f % 9.2f)\n", av->name.c_str(), w.translation[0], w.translation[1], w.translation[2]);
        }
        return 0;
    }

    if (cmd == "dds") {
        // DDS header survey (spec/dds.md): flags, pixel format, sizes, mip counts.
        std::map<std::string, size_t> formats, mipCounts, sizes, caps;
        size_t total = 0, notPow2 = 0;
        for (int i = 2; i < argc; ++i) {
            BsaArchive a;
            if (!a.open(argv[i], err)) return 1;
            for (const BsaEntry& e : a.entries()) {
                if (!BsaArchive::normalize(e.path).ends_with(".dds") || !a.read(e, bytes, err)) continue;
                ++total;
                if (bytes.size() < 128) { formats["<short>"]++; continue; }
                uint32_t h = u32at(bytes, 12), w = u32at(bytes, 16), mips = u32at(bytes, 28);
                uint32_t pfFlags = u32at(bytes, 80), bits = u32at(bytes, 88);
                char fcc[5] = {char(bytes[84]), char(bytes[85]), char(bytes[86]), char(bytes[87]), 0};
                char buf[160];
                if (pfFlags & 0x4) std::snprintf(buf, sizeof buf, "FOURCC %s", fcc);
                else std::snprintf(buf, sizeof buf, "flags 0x%x bits %u masks R%08x G%08x B%08x A%08x", pfFlags, bits,
                                   u32at(bytes, 92), u32at(bytes, 96), u32at(bytes, 100), u32at(bytes, 104));
                formats[buf]++;
                mipCounts[std::to_string(mips)]++;
                std::snprintf(buf, sizeof buf, "%ux%u", w, h);
                sizes[buf]++;
                std::snprintf(buf, sizeof buf, "caps1 0x%x caps2 0x%x", u32at(bytes, 108), u32at(bytes, 112));
                caps[buf]++;
                if ((w & (w - 1)) || (h & (h - 1))) ++notPow2;
            }
        }
        std::printf("dds files: %zu, non-power-of-two: %zu\n", total, notPow2);
        for (auto& [k, v] : formats) std::printf("  format %-70s %zu\n", k.c_str(), v);
        for (auto& [k, v] : caps) std::printf("  %-30s %zu\n", k.c_str(), v);
        std::vector<std::pair<size_t, std::string>> s;
        for (auto& [k, v] : sizes) s.push_back({v, k});
        std::sort(s.rbegin(), s.rend());
        for (size_t i = 0; i < s.size() && i < 12; ++i) std::printf("  size %-12s %zu\n", s[i].second.c_str(), s[i].first);
        for (auto& [k, v] : mipCounts) std::printf("  mips %-4s %zu\n", k.c_str(), v);
        return 0;
    }

    if (cmd == "parts" && argc >= 4) {
        // Every extracted mesh part with its flags and material (importer diagnostics).
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) return 1;
        ash::nif::NifFile nif;
        ash::nif::NifError ne;
        if (!nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        ash::nif::ExtractOptions o;
        o.includeHidden = true;
        o.ignoreRootNodeTransform = std::getenv("ASH_PLACED") != nullptr;
        if (std::getenv("ASH_WIND")) {
            for (auto& p : ash::nif::extractMeshes(nif, o)) {
                if (p.collision || p.normals.size() != p.positions.size()) continue;
                size_t ag = 0, dis = 0;
                for (auto& t : p.triangles) {
                    auto& a = p.positions[t[0]]; auto& b = p.positions[t[1]]; auto& c = p.positions[t[2]];
                    float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                    float d = 0;
                    for (int k = 0; k < 3; ++k) d += n[k] * (p.normals[t[0]][k] + p.normals[t[1]][k] + p.normals[t[2]][k]);
                    (d >= 0 ? ag : dis)++;
                }
                auto& m = p.toRoot.rotation;
                double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
                if (dis > 0) std::printf("  %-28s agree %5zu disagree %5zu det %+.3f tex=%s\n", p.name.c_str(), ag, dis, det, p.material.baseTexture.c_str());
            }
            return 0;
        }
        if (std::getenv("ASH_VC")) {
            for (auto& p : ash::nif::extractMeshes(nif, o)) {
                if (p.colors.empty() || p.collision) continue;
                double s[4] = {0, 0, 0, 0}, mn[4] = {9, 9, 9, 9}, mx[4] = {-9, -9, -9, -9};
                for (auto& c : p.colors) for (int k = 0; k < 4; ++k) { s[k] += c[k]; mn[k] = std::min(mn[k], double(c[k])); mx[k] = std::max(mx[k], double(c[k])); }
                double n = double(p.colors.size());
                std::printf("  %-28s mean (%.2f %.2f %.2f %.2f) min (%.2f %.2f %.2f %.2f) max (%.2f %.2f %.2f %.2f) tex=%s\n", p.name.c_str(), s[0] / n, s[1] / n, s[2] / n, s[3] / n, mn[0], mn[1], mn[2], mn[3], mx[0], mx[1], mx[2], mx[3], p.material.baseTexture.c_str());
            }
            return 0;
        }
        for (auto& p : ash::nif::extractMeshes(nif, o)) {
            float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
            for (auto& v : p.positions) for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], v[k]); hi[k] = std::max(hi[k], v[k]); }
            std::printf("  box (%.0f %.0f %.1f) to (%.0f %.0f %.1f)", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
            std::printf("  %-28s %-40s verts %5zu tris %5zu %s%s%s vc=%d alpha=%d/0x%04x tex='%s' emis=(%.2f %.2f %.2f) diff=(%.2f %.2f %.2f) amb=(%.2f %.2f %.2f)\n", p.name.c_str(),
                        p.path.c_str(), p.positions.size(), p.triangles.size(), p.collision ? "COLL " : "", p.hidden ? "HIDDEN " : "",
                        p.skinned ? "SKIN " : "", int(p.material.vertexColors), int(p.material.hasAlphaProperty), p.material.alphaFlags,
                        p.material.baseTexture.c_str(), p.material.emissive[0], p.material.emissive[1], p.material.emissive[2], p.material.diffuse[0], p.material.diffuse[1], p.material.diffuse[2], p.material.ambient[0], p.material.ambient[1], p.material.ambient[2]);
        }
        return 0;
    }

    if (cmd == "ls" && argc >= 4) {
        // Lists archive paths containing a substring (case-insensitive), with sizes.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        std::string needle = BsaArchive::normalize(argv[3]);
        for (const BsaEntry& e : a.entries())
            if (BsaArchive::normalize(e.path).find(needle) != std::string::npos) std::printf("  %-60s %u\n", e.path.c_str(), e.size);
        return 0;
    }

    if (cmd == "texsizes" && argc >= 3) {
        // Dimensions of textures named on stdin-free argv list (resolved through all three archives).
        ash::bsa::ArchiveSet set;
        for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[2]) + "/" + n, err);
        std::map<std::string, size_t> sizes;
        for (int i = 3; i < argc; ++i) {
            std::string path = set.resolveTexture(argv[i]);
            ash::image::DdsInfo info;
            if (path.empty() || !set.read(path, bytes, err) || !ash::image::readDdsInfo(bytes.data(), bytes.size(), info, err)) {
                sizes["unresolved/non-dds"]++;
                continue;
            }
            sizes[std::to_string(info.width) + "x" + std::to_string(info.height) + " " + ash::image::ddsFormatName(info.format)]++;
        }
        for (auto& [k, v] : sizes) std::printf("  %-24s %zu\n", k.c_str(), v);
        return 0;
    }

    if (cmd == "texbmp" && argc >= 5) {
        // Decodes a texture (any archive in the set) and writes a 32-bit BMP for visual checks.
        ash::bsa::ArchiveSet set;
        for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[2]) + "/" + n, err);
        std::string path = set.resolveTexture(argv[3]);
        if (path.empty() || !set.read(path, bytes, err)) { std::printf("not found\n"); return 1; }
        ash::image::Image img;
        if (!ash::image::decodeTexture(path, bytes.data(), bytes.size(), img, err)) { std::printf("%s\n", err.c_str()); return 1; }
        FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        uint32_t rowBytes = img.width * 4, dataSize = rowBytes * img.height;
        uint8_t hdr[54] = {'B', 'M'};
        auto put = [&](int o, uint32_t v) { std::memcpy(hdr + o, &v, 4); };
        put(2, 54 + dataSize); put(10, 54); put(14, 40); put(18, img.width); put(22, img.height);
        hdr[26] = 1; hdr[28] = 32; put(34, dataSize);
        std::fwrite(hdr, 1, 54, f);
        for (uint32_t y = img.height; y-- > 0;)
            for (uint32_t x = 0; x < img.width; ++x) {
                const uint8_t* p = &img.rgba[(size_t(y) * img.width + x) * 4];
                uint8_t bgra[4] = {p[2], p[1], p[0], p[3]};
                std::fwrite(bgra, 1, 4, f);
            }
        std::fclose(f);
        std::printf("%s %ux%u alpha=%d\n", path.c_str(), img.width, img.height, int(img.hasAlpha));
        return 0;
    }

    if (cmd == "attach" && argc >= 6) {
        // attach <bsa> <skeleton.nif> <attachNode> <part.nif>: compares the skeleton's placeholder geometry under
        // <attachNode> (in that node's local space) with the part file's vertices under several hypotheses
        // (part root transform applied or not, mirrored in x or not). Mean nearest-vertex distance per hypothesis.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        auto load = [&](const char* p, ash::nif::NifFile& n) {
            const BsaEntry* e = a.find(p);
            ash::nif::NifError ne;
            return e && a.read(*e, bytes, err) && n.parse(bytes.data(), bytes.size(), ne);
        };
        ash::nif::NifFile skel, part;
        if (!load(argv[3], skel) || !load(argv[5], part)) { std::printf("load failed\n"); return 1; }
        using namespace ash::nif;
        auto world = computeRootTransforms(skel, MatrixConvention::AsStored);
        int node = -1;
        for (size_t i = 0; i < skel.blocks().size(); ++i)
            if (auto* av = dynamic_cast<const NiAVObject*>(skel.blocks()[i].get()); av && av->name == argv[4] && skel.blocks()[i]->type == BlockType::NiNode) node = int(i);
        if (node < 0) { std::printf("node not found\n"); return 1; }
        ExtractOptions o; o.bakeTransforms = true; o.includeCollision = false; o.includeHidden = true;
        std::vector<Vec3> ph;
        Transform inv = world[size_t(node)].inverse();
        for (auto& p : extractMeshes(skel, o))
            if (p.path.find(std::string("/") + argv[4] + "/") != std::string::npos)
                for (auto& v : p.positions) ph.push_back(inv.apply(v));
        ExtractOptions raw; raw.bakeTransforms = false; raw.includeCollision = false;
        auto parts = extractMeshes(part, raw);
        std::printf("placeholder verts %zu, part shapes %zu\n", ph.size(), parts.size());
        if (ph.empty()) return 0;
        for (int useRoot = 0; useRoot < 3; ++useRoot)
            for (int mirror = 0; mirror < 2; ++mirror) {
                std::vector<Vec3> pv;
                for (auto& p : parts) {
                    Transform t = useRoot == 0 ? Transform{} : useRoot == 1 ? p.toRoot : Transform::fromAV(*static_cast<const NiAVObject*>(part.block(part.roots()[0])), MatrixConvention::AsStored).inverse() * p.toRoot;
                    for (auto& v : p.positions) { Vec3 w = t.apply(v); if (mirror) w[0] = -w[0]; pv.push_back(w); }
                }
                double sum = 0;
                for (auto& q : ph) {
                    double best = 1e30;
                    for (auto& w : pv) { double dx = q[0]-w[0], dy = q[1]-w[1], dz = q[2]-w[2]; best = std::min(best, dx*dx+dy*dy+dz*dz); }
                    sum += std::sqrt(best);
                }
                std::printf("  %-28s mirrorX=%d  mean dist %.3f\n", useRoot == 0 ? "shape local only" : useRoot == 1 ? "full chain incl. part root" : "chain excl. part root", mirror, sum / double(ph.size()));
            }
        return 0;
    }

    if (cmd == "seam" && argc >= 8) {
        // seam <bsa> <skeleton.nif> <nodeA> <partA.nif> <nodeB> <partB.nif>: attaches both parts to their skeleton
        // nodes (part file chain including its root) and counts A's vertices that coincide (< 0.05 units) with a
        // vertex of B, for each choice of mirroring x in the part frame. Prints the attach nodes' determinants.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        using namespace ash::nif;
        auto load = [&](const char* p, NifFile& n) {
            const BsaEntry* e = a.find(p);
            NifError ne;
            return e && a.read(*e, bytes, err) && n.parse(bytes.data(), bytes.size(), ne);
        };
        NifFile skel, pa, pb;
        if (!load(argv[3], skel) || !load(argv[5], pa) || !load(argv[7], pb)) { std::printf("load failed\n"); return 1; }
        auto world = computeRootTransforms(skel, MatrixConvention::AsStored);
        auto nodeWorld = [&](const char* name, Transform& out) {
            for (size_t i = 0; i < skel.blocks().size(); ++i)
                if (skel.blocks()[i]->type == BlockType::NiNode && static_cast<const NiAVObject*>(skel.blocks()[i].get())->name == name) { out = world[i]; return true; }
            return false;
        };
        auto det = [](const Mat3& m) { return m[0]*(m[4]*m[8]-m[5]*m[7]) - m[1]*(m[3]*m[8]-m[5]*m[6]) + m[2]*(m[3]*m[7]-m[4]*m[6]); };
        Transform na, nb;
        if (!nodeWorld(argv[4], na) || !nodeWorld(argv[6], nb)) { std::printf("node not found\n"); return 1; }
        std::printf("det(%s)=%.3f det(%s)=%.3f\n", argv[4], det(na.rotation), argv[6], det(nb.rotation));
        auto verts = [&](const NifFile& n, const Transform& node, bool mirror) {
            ExtractOptions o; o.bakeTransforms = false; o.includeCollision = false;
            std::vector<Vec3> out;
            for (auto& p : extractMeshes(n, o))
                for (auto& v : p.positions) { Vec3 w = p.toRoot.apply(v); if (mirror) w[0] = -w[0]; out.push_back(node.apply(w)); }
            return out;
        };
        for (int ma = 0; ma < 2; ++ma)
            for (int mb = 0; mb < 2; ++mb) {
                auto va = verts(pa, na, ma), vb = verts(pb, nb, mb);
                int hit = 0;
                for (auto& p : va)
                    for (auto& q : vb) { float dx = p[0]-q[0], dy = p[1]-q[1], dz = p[2]-q[2]; if (dx*dx+dy*dy+dz*dz < 0.0025f) { ++hit; break; } }
                std::printf("  mirrorA=%d mirrorB=%d: %d of %zu A-vertices on B\n", ma, mb, hit, va.size());
            }
        return 0;
    }

    if (cmd == "bind" && argc >= 5) {
        // bind <bsa> <skeleton.nif> <skinned.nif>: for every bone of every skinned shape, the bind position
        // inverse(boneFromMesh) next to the skeleton's stored (posed) root-space position of the same name.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        using namespace ash::nif;
        auto load = [&](const char* p, NifFile& n) {
            const BsaEntry* e = a.find(p);
            NifError ne;
            return e && a.read(*e, bytes, err) && n.parse(bytes.data(), bytes.size(), ne);
        };
        NifFile skel, sk;
        if (!load(argv[3], skel) || !load(argv[4], sk)) { std::printf("load failed\n"); return 1; }
        auto world = computeRootTransforms(skel, MatrixConvention::AsStored);
        std::map<std::string, Transform> byName;
        for (size_t i = 0; i < skel.blocks().size(); ++i)
            if (skel.blocks()[i]->type == BlockType::NiNode) byName[static_cast<const NiAVObject*>(skel.blocks()[i].get())->name] = world[i];
        ExtractOptions o; o.includeCollision = false;
        for (auto& p : extractMeshes(sk, o)) {
            if (!p.skinned) continue;
            std::printf("%s (toRoot t=%.2f %.2f %.2f)\n", p.name.c_str(), p.toRoot.translation[0], p.toRoot.translation[1], p.toRoot.translation[2]);
            for (size_t b = 0; b < p.skin.boneNames.size(); ++b) {
                Transform bind = p.skin.skinFromRoot.inverse() * p.skin.boneFromMesh[b].inverse();
                auto it = byName.find(p.skin.boneNames[b]);
                std::printf("  %-22s bind (%7.2f %7.2f %7.2f)", p.skin.boneNames[b].c_str(), bind.translation[0], bind.translation[1], bind.translation[2]);
                if (it != byName.end()) {
                    const Mat3& r1 = bind.rotation; const Mat3& r2 = it->second.rotation;
                    double tr = 0; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) tr += r1[i*3+j] * r2[i*3+j];
                    double ang = std::acos(std::clamp((tr - 1) / 2, -1.0, 1.0)) * 180 / 3.14159265;
                    std::printf("  stored (%7.2f %7.2f %7.2f) rotdiff %5.1f deg", it->second.translation[0], it->second.translation[1], it->second.translation[2], ang);
                }
                std::printf("\n");
            }
        }
        return 0;
    }

    if (cmd == "clips" && argc >= 4) {
        // clips <bsa> <path.kf> [filter]: each clip's range, loop range and how far the root bones move
        // across the loop (root motion, spec §12.4).
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) return 1;
        using namespace ash::nif;
        NifFile nif;
        NifError ne;
        if (!nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        const Animation an = extractAnimation(nif);
        const std::string filter = argc >= 5 ? argv[4] : "";
        for (const auto& c : an.clips) {
            if (!filter.empty() && c.name.find(filter) == std::string::npos) continue;
            const float t0 = c.loopStart >= 0 ? c.loopStart : c.start, t1 = c.loopStart >= 0 ? c.loopStop : c.stop;
            std::printf("%-20s [%7.3f %7.3f] loop [%7.3f %7.3f]", c.name.c_str(), c.start, c.stop, c.loopStart, c.loopStop);
            for (const char* bn : {"Bip01", "Bip01 Pelvis"}) {
                const AnimTrack* t = an.findTrack(bn);
                if (!t || t->translations.keys.empty()) continue;
                const Transform a0 = sampleTrack(*t, t0, Transform{}), a1 = sampleTrack(*t, t1, Transform{});
                std::printf("  %s d=(%.1f %.1f %.1f) over %.2fs", bn, a1.translation[0] - a0.translation[0],
                            a1.translation[1] - a0.translation[1], a1.translation[2] - a0.translation[2], t1 - t0);
            }
            std::printf("\n");
        }
        return 0;
    }

    if (cmd == "pose" && argc >= 6) {
        // pose <bsa> <path.kf> <path.nif> <seconds>...: where each bone is at that time, and which way its z axis points, by the same steps as the game.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        using namespace ash::nif;
        NifFile kf, nif;
        NifError ne;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err) || !kf.parse(bytes.data(), bytes.size(), ne)) return 1;
        e = a.find(argv[4]);
        if (!e || !a.read(*e, bytes, err) || !nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        const Animation an = extractAnimation(kf);
        SkinnedModelBuilder b;
        b.setSkeleton(nif, argv[4]);
        const SkinnedModel m = b.build();
        for (int k = 5; k < argc; ++k) {
            const float t = float(std::atof(argv[k]));
            std::printf("--- %.2f s\n", t);
            std::vector<Transform> at(m.bones.size());
            for (size_t i = 0; i < m.bones.size(); ++i) {
                const AnimTrack* tr = an.findTrack(m.bones[i].name);
                const Transform l = tr ? sampleTrack(*tr, t, m.bones[i].local) : m.bones[i].local;
                at[i] = m.bones[i].parent >= 0 ? at[size_t(m.bones[i].parent)] * l : l;
                std::printf("%-22s %s parent %2d  at (%.0f %.0f %.0f)  z axis (%.1f %.1f %.1f)\n", m.bones[i].name.c_str(), tr ? "track" : "  -  ", m.bones[i].parent, at[i].translation[0], at[i].translation[1], at[i].translation[2],
                            at[i].rotation[2], at[i].rotation[5], at[i].rotation[8]);
            }
        }
        return 0;
    }

    if (cmd == "kf" && argc >= 4) {
        // kf <bsa> <path.kf> [textkeys]: the root's extra-data chain (text keys, target names) and controller
        // chain, paired by position (spec §6.1).
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) return 1;
        using namespace ash::nif;
        NifFile nif;
        NifError ne;
        if (!nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        const auto* root = nif.get<NiObjectNET>(nif.roots()[0]);
        std::printf("root type %s name '%s'\n", blockTypeName(nif.block(nif.roots()[0])->type), root->name.c_str());
        std::vector<std::string> names;
        for (int32_t x = root->extraData; x != kNullRef;) {
            const NiObject* o = nif.block(x);
            if (!o) break;
            if (o->type == BlockType::NiTextKeyExtraData) {
                const auto* t = static_cast<const NiTextKeyExtraData*>(o);
                std::printf("text keys: %zu\n", t->keys.size());
                if (argc >= 5)
                    for (auto& k : t->keys) {
                        std::string s = k.text;
                        for (char& c : s) if (c == '\r' || c == '\n') c = '|';
                        std::printf("  %8.3f  %s\n", k.time, s.c_str());
                    }
            } else if (o->type == BlockType::NiStringExtraData) {
                names.push_back(static_cast<const NiStringExtraData*>(o)->value);
            }
            x = static_cast<const NiExtraData*>(o)->next;
        }
        size_t i = 0;
        for (int32_t c = root->controller; c != kNullRef; ++i) {
            const auto* ctl = nif.get<NiTimeController>(c);
            if (!ctl) break;
            std::string info = blockTypeName(nif.block(c)->type);
            if (nif.block(c)->type == BlockType::NiKeyframeController) {
                const auto* kd = nif.get<NiKeyframeData>(static_cast<const NiSingleDataController*>(ctl)->data);
                if (kd) {
                    char buf[160];
                    std::snprintf(buf, sizeof buf, " rot %zu (type %u) xyz %zu/%zu/%zu trans %zu (i%u) scale %zu  t=[%.2f,%.2f] flags 0x%x",
                                  kd->rotations.size(), kd->rotationType, kd->xyzRotations[0].keys.size(), kd->xyzRotations[1].keys.size(),
                                  kd->xyzRotations[2].keys.size(), kd->translations.keys.size(), kd->translations.interpolation,
                                  kd->scales.keys.size(), ctl->startTime, ctl->stopTime, ctl->flags);
                    info += buf;
                }
            }
            if (i < 12 || argc >= 5) std::printf("  [%zu] %-22s %s\n", i, i < names.size() ? names[i].c_str() : "(no name)", info.c_str());
            c = ctl->next;
        }
        std::printf("%zu names, %zu controllers\n", names.size(), i);
        return 0;
    }

    if (cmd == "kfstats" && argc >= 3) {
        // kfstats <bsa>: interpolation types used by NiKeyframeData in every .kf / .nif of the archive.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        using namespace ash::nif;
        std::map<std::string, size_t> counts;
        size_t files = 0;
        for (const auto& en : a.entries()) {
            std::string n = BsaArchive::normalize(en.path);
            if (!n.ends_with(".kf") && !n.ends_with(".nif")) continue;
            if (!a.read(en, bytes, err)) continue;
            NifFile nif;
            NifError ne;
            if (!nif.parse(bytes.data(), bytes.size(), ne)) continue;
            const bool kf = n.ends_with(".kf");
            files += kf;
            for (auto& up : nif.blocks()) {
                if (up->type != BlockType::NiKeyframeData) continue;
                auto* kd = static_cast<const NiKeyframeData*>(up.get());
                const std::string pre = kf ? "kf " : "nif ";
                if (!kd->rotations.empty() || kd->rotationType == 4) counts[pre + "rotation type " + std::to_string(kd->rotationType)]++;
                if (!kd->translations.keys.empty()) counts[pre + "translation type " + std::to_string(kd->translations.interpolation)]++;
                if (!kd->scales.keys.empty()) counts[pre + "scale type " + std::to_string(kd->scales.interpolation)]++;
                if (kd->rotationType == 4) for (auto& g : kd->xyzRotations) if (!g.keys.empty()) counts[pre + "xyz axis type " + std::to_string(g.interpolation)]++;
            }
        }
        std::printf("%zu kf files\n", files);
        for (auto& [k, v] : counts) std::printf("  %-28s %zu\n", k.c_str(), v);
        return 0;
    }

    if (cmd == "bounds" && argc >= 4) {
        // Root-space bounding box of visible (non-collision) geometry.
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) return 1;
        ash::nif::NifFile nif;
        ash::nif::NifError ne;
        if (!nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        ash::nif::ExtractOptions o;
        o.includeCollision = false;
        for (auto& p : ash::nif::extractMeshes(nif, o))
            for (auto& v : p.positions)
                for (int i = 0; i < 3; ++i) { lo[i] = std::min(lo[i], v[i]); hi[i] = std::max(hi[i], v[i]); }
        std::printf("min (%.2f %.2f %.2f) max (%.2f %.2f %.2f) size (%.2f %.2f %.2f)\n", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2],
                    hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
        return 0;
    }

    if (cmd == "skin" && argc >= 4) {
        // Prints the first skinned shape's transforms for manual inspection (spec §8).
        BsaArchive a;
        if (!a.open(argv[2], err)) return 1;
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) return 1;
        ash::nif::NifFile nif;
        ash::nif::NifError ne;
        if (!nif.parse(bytes.data(), bytes.size(), ne)) return 1;
        auto world = ash::nif::computeRootTransforms(nif, ash::nif::MatrixConvention::AsStored);
        auto pr = [](const char* label, const ash::nif::Mat3& m, const ash::nif::Vec3& t, float s) {
            std::printf("  %-28s R=[% .3f % .3f % .3f | % .3f % .3f % .3f | % .3f % .3f % .3f] t=(% .2f % .2f % .2f) s=%.3f\n", label,
                        m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], t[0], t[1], t[2], s);
        };
        for (auto& up : nif.blocks()) {
            if (up->type != ash::nif::BlockType::NiTriShape) continue;
            auto* s = static_cast<const ash::nif::NiGeometry*>(up.get());
            auto* si = nif.get<ash::nif::NiSkinInstance>(s->skin);
            if (!si) continue;
            auto* sd = nif.get<ash::nif::NiSkinData>(si->data);
            std::printf("shape '%s' block %u, skeleton root %d\n", s->name.c_str(), s->index, si->skeletonRoot);
            pr("shape local", s->rotation, s->translation, s->scale);
            pr("shape world", world[s->index].rotation, world[s->index].translation, world[s->index].scale);
            if (si->skeletonRoot >= 0) pr("skeleton root world", world[size_t(si->skeletonRoot)].rotation, world[size_t(si->skeletonRoot)].translation, world[size_t(si->skeletonRoot)].scale);
            pr("skin overall", sd->rotation, sd->translation, sd->scale);
            for (size_t b = 0; b < std::min<size_t>(3, si->bones.size()); ++b) {
                auto* bone = nif.get<ash::nif::NiAVObject>(si->bones[b]);
                std::printf(" bone %zu '%s'\n", b, bone ? bone->name.c_str() : "?");
                pr("  bone world", world[size_t(si->bones[b])].rotation, world[size_t(si->bones[b])].translation, world[size_t(si->bones[b])].scale);
                pr("  skin bone xform", sd->bones[b].rotation, sd->bones[b].translation, sd->bones[b].scale);
                std::printf("    bounds c=(%.2f %.2f %.2f) r=%.2f, %zu weights\n", sd->bones[b].boundsCenter[0], sd->bones[b].boundsCenter[1], sd->bones[b].boundsCenter[2], sd->bones[b].boundsRadius, sd->bones[b].weights.size());
            }
            return 0;
        }
        return 0;
    }

    if (cmd == "blockfiles") {
        // blockfiles <bsa>...: parsed block types with instance and file counts, split by .nif / .kf (docs/inventory.md §9).
        std::map<std::string, std::array<size_t, 3>> counts;  // type -> instances, nif files, kf files
        size_t nifs = 0, kfs = 0;
        for (int i = 2; i < argc; ++i) {
            BsaArchive a;
            if (!a.open(argv[i], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            for (const BsaEntry& e : a.entries()) {
                if (!isNifPath(e.path) || !a.read(e, bytes, err)) continue;
                ash::nif::NifFile nif;
                ash::nif::NifError ne;
                if (!nif.parse(bytes.data(), bytes.size(), ne)) { std::printf("FAIL %s: %s\n", e.path.c_str(), ne.message.c_str()); continue; }
                const bool kf = BsaArchive::normalize(e.path).ends_with(".kf");
                (kf ? kfs : nifs)++;
                std::set<std::string> seen;
                for (auto& b : nif.blocks()) {
                    std::string n = ash::nif::blockTypeName(b->type);
                    counts[n][0]++;
                    if (seen.insert(n).second) counts[n][kf ? 2 : 1]++;
                }
            }
        }
        std::printf("nif files %zu, kf files %zu\n| Block type | Instances | .nif files | .kf files |\n|---|---|---|---|\n", nifs, kfs);
        std::vector<std::pair<size_t, std::string>> sorted;
        for (auto& [k, v] : counts) sorted.push_back({v[0], k});
        std::sort(sorted.rbegin(), sorted.rend());
        for (auto& [n, k] : sorted) std::printf("| %s | %zu | %zu | %zu |\n", k.c_str(), n, counts[k][1], counts[k][2]);
        return 0;
    }

    if (cmd == "textkeys") {
        // textkeys <bsa>...: every NiTextKeyExtraData line split into "Group: key" (docs/inventory.md §8). Prints
        // animation groups (keys and files per group), key kinds (the part after the colon, with Sound / SoundGen
        // arguments collapsed) and SoundGen arguments.
        std::map<std::string, std::array<size_t, 2>> groups;  // group -> keys, files
        std::map<std::string, size_t> kinds, soundGens, odd;
        size_t filesWithKeys = 0, keyLines = 0;
        auto trim = [](std::string s) {
            size_t b = s.find_first_not_of(" \t"), e = s.find_last_not_of(" \t");
            return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
        };
        auto lower = [](std::string s) { for (char& c : s) c = char(std::tolower(uint8_t(c))); return s; };
        for (int i = 2; i < argc; ++i) {
            BsaArchive a;
            if (!a.open(argv[i], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            for (const BsaEntry& e : a.entries()) {
                if (!isNifPath(e.path) || !a.read(e, bytes, err)) continue;
                ash::nif::NifFile nif;
                ash::nif::NifError ne;
                if (!nif.parse(bytes.data(), bytes.size(), ne)) continue;
                std::set<std::string> groupsInFile;
                bool any = false;
                for (auto& b : nif.blocks()) {
                    if (b->type != ash::nif::BlockType::NiTextKeyExtraData) continue;
                    any = true;
                    for (const auto& k : static_cast<const ash::nif::NiTextKeyExtraData*>(b.get())->keys) {
                        std::string t = k.text;
                        size_t p = 0;
                        while (p <= t.size()) {
                            size_t q = t.find_first_of("\r\n", p);
                            if (q == std::string::npos) q = t.size();
                            std::string line = trim(t.substr(p, q - p));
                            p = q + 1;
                            if (line.empty()) continue;
                            ++keyLines;
                            size_t colon = line.find(':');
                            if (colon == std::string::npos) { odd[lower(line)]++; continue; }
                            std::string g = lower(trim(line.substr(0, colon))), v = lower(trim(line.substr(colon + 1)));
                            if (g == "sound") { kinds["sound: <SOUN id>"]++; continue; }
                            if (g == "soundgen") { kinds["soundgen: <type>"]++; soundGens[v]++; continue; }
                            groups[g][0]++;
                            groupsInFile.insert(g);
                            kinds[v]++;
                        }
                    }
                }
                filesWithKeys += any;
                for (auto& g : groupsInFile) groups[g][1]++;
            }
        }
        std::printf("files with text keys %zu, key lines %zu, groups %zu, key kinds %zu\n", filesWithKeys, keyLines, groups.size(), kinds.size());
        std::printf("\n| Group | Keys | Files |\n|---|---|---|\n");
        for (auto& [g, v] : groups) std::printf("| %s | %zu | %zu |\n", g.c_str(), v[0], v[1]);
        std::printf("\n| Key | Count |\n|---|---|\n");
        for (auto& [k, v] : kinds) std::printf("| %s | %zu |\n", k.c_str(), v);
        std::printf("\n| SoundGen argument | Count |\n|---|---|\n");
        for (auto& [k, v] : soundGens) std::printf("| %s | %zu |\n", k.c_str(), v);
        if (!odd.empty()) {
            std::printf("\n| Line without colon | Count |\n|---|---|\n");
            for (auto& [k, v] : odd) std::printf("| %s | %zu |\n", k.c_str(), v);
        }
        return 0;
    }

    if (cmd == "extract" && argc >= 5) {
        BsaArchive a;
        if (!a.open(argv[2], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        const BsaEntry* e = a.find(argv[3]);
        if (!e || !a.read(*e, bytes, err)) { std::fprintf(stderr, "not found\n"); return 1; }
        std::FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        std::fwrite(bytes.data(), 1, bytes.size(), f);
        std::fclose(f);
        return 0;
    }

    int lastBsa = cmd == "find" ? argc - 1 : argc;
    std::map<std::string, size_t> headerLines, versions, typeCount, typeFiles;
    size_t files = 0, minBlocks = SIZE_MAX, maxBlocks = 0;
    for (int i = 2; i < lastBsa; ++i) {
        BsaArchive a;
        if (!a.open(argv[i], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        for (const BsaEntry& e : a.entries()) {
            if (!isNifPath(e.path)) continue;
            if (!a.read(e, bytes, err)) return 1;
            ++files;
            size_t nl = std::find(bytes.begin(), bytes.end(), uint8_t('\n')) - bytes.begin();
            if (cmd == "headers") {
                headerLines[std::string(bytes.begin(), bytes.begin() + nl)]++;
                char buf[32];
                std::snprintf(buf, sizeof buf, "0x%08x", u32at(bytes, nl + 1));
                versions[buf]++;
                size_t blocks = u32at(bytes, nl + 5);
                minBlocks = std::min(minBlocks, blocks);
                maxBlocks = std::max(maxBlocks, blocks);
                continue;
            }
            // Heuristic: u32 length L (3..48) followed by L ASCII identifier chars beginning with an
            // upper-case letter. Collect those that look like class names.
            std::set<std::string> inFile;
            for (size_t p = nl + 9; p + 4 < bytes.size(); ++p) {
                uint32_t len = u32at(bytes, p);
                if (len < 6 || len > 48 || p + 4 + len > bytes.size()) continue;
                const uint8_t* s = &bytes[p + 4];
                if (!(s[0] == 'N' && s[1] == 'i') && std::memcmp(s, "Root", 4) != 0 && std::memcmp(s, "Avoid", 5) != 0)
                    continue;
                bool ok = true;
                for (uint32_t k = 0; k < len && ok; ++k) ok = std::isalnum(s[k]) || s[k] == '_';
                if (!ok) continue;
                std::string name(reinterpret_cast<const char*>(s), len);
                if (cmd == "types") {
                    typeCount[name]++;
                    inFile.insert(name);
                } else if (cmd == "find" && name == argv[argc - 1]) {
                    std::printf("%s  %s (%u bytes)\n", argv[i], e.path.c_str(), e.size);
                    break;
                }
            }
            for (auto& n : inFile) typeFiles[n]++;
        }
    }
    if (cmd == "headers") {
        std::printf("files: %zu, blocks min %zu max %zu\n", files, minBlocks, maxBlocks);
        for (auto& [k, v] : headerLines) std::printf("header '%s': %zu\n", k.c_str(), v);
        for (auto& [k, v] : versions) std::printf("version %s: %zu\n", k.c_str(), v);
    } else if (cmd == "types") {
        std::vector<std::pair<size_t, std::string>> sorted;
        for (auto& [k, v] : typeCount) sorted.push_back({v, k});
        std::sort(sorted.rbegin(), sorted.rend());
        std::printf("files scanned: %zu\n| Type | Occurrences | Files |\n|---|---|---|\n", files);
        for (auto& [n, k] : sorted) std::printf("| %s | %zu | %zu |\n", k.c_str(), n, typeFiles[k]);
    }
    return 0;
}

// Tests for spec/nif.md. Data-driven tests run over every .nif/.kf in the three master archives.
#include <cmath>
#include <cstring>
#include <functional>
#include <map>

#include "ash/bsa/BsaArchive.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"
#include "test.h"

using namespace ash::nif;
using ash::bsa::BsaArchive;

namespace {

// Calls fn(path, nif) for every parsed NIF/KF in the masters' archives; returns files seen.
size_t forEachNif(const std::function<void(const std::string&, const NifFile&)>& fn, size_t* failures = nullptr) {
    size_t seen = 0, failed = 0;
    std::vector<uint8_t> bytes;
    std::string err;
    for (const char* name : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) {
        BsaArchive a;
        if (!a.open(ashtest::dataDir() + "/" + name, err)) continue;
        for (const auto& e : a.entries()) {
            std::string n = BsaArchive::normalize(e.path);
            if (!n.ends_with(".nif") && !n.ends_with(".kf")) continue;
            if (!a.read(e, bytes, err)) continue;
            ++seen;
            NifFile nif;
            NifError ne;
            if (!nif.parse(bytes.data(), bytes.size(), ne)) {
                ++failed;
                continue;
            }
            fn(e.path, nif);
        }
    }
    if (failures) *failures = failed;
    return seen;
}

bool isType(const NifFile& nif, int32_t ref, std::initializer_list<BlockType> types) {
    const NiObject* o = nif.block(ref);
    if (!o) return false;
    for (BlockType t : types)
        if (o->type == t) return true;
    return false;
}

const std::initializer_list<BlockType> kAV = {
    BlockType::NiNode, BlockType::RootCollisionNode, BlockType::NiBSAnimationNode, BlockType::NiBSParticleNode,
    BlockType::NiBillboardNode, BlockType::AvoidNode, BlockType::NiCamera, BlockType::NiTextureEffect,
    BlockType::NiTriShape, BlockType::NiRotatingParticles, BlockType::NiAutoNormalParticles};
const std::initializer_list<BlockType> kProps = {
    BlockType::NiTexturingProperty, BlockType::NiMaterialProperty, BlockType::NiAlphaProperty,
    BlockType::NiZBufferProperty, BlockType::NiVertexColorProperty, BlockType::NiWireframeProperty,
    BlockType::NiShadeProperty, BlockType::NiDitherProperty, BlockType::NiSpecularProperty};

std::vector<uint8_t> minimalNif() {
    std::vector<uint8_t> b;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); };
    auto f32 = [&](float f) { uint32_t v; std::memcpy(&v, &f, 4); u32(v); };
    auto str = [&](const std::string& s) { u32(uint32_t(s.size())); b.insert(b.end(), s.begin(), s.end()); };
    std::string hdr = "NetImmerse File Format, Version 4.0.0.2\n";
    b.insert(b.end(), hdr.begin(), hdr.end());
    u32(0x04000002);
    u32(1);           // one block
    str("NiNode");
    str("Root");
    u32(0xffffffff);  // extra
    u32(0xffffffff);  // controller
    b.push_back(0x0c); b.push_back(0);  // flags
    f32(1); f32(2); f32(3);             // translation
    for (int i = 0; i < 9; ++i) f32(i % 4 == 0 ? 1.0f : 0.0f);
    f32(2);                             // scale
    f32(0); f32(0); f32(0);             // velocity
    u32(0);                             // properties
    u32(0);                             // no bounding volume
    u32(0);                             // children
    u32(0);                             // effects
    u32(1); u32(0);                     // footer: one root, block 0
    return b;
}

}  // namespace

TEST(nif_minimal_synthetic) {
    auto b = minimalNif();
    NifFile nif;
    NifError err;
    CHECK(nif.parse(b.data(), b.size(), err));
    CHECK_EQ(nif.blocks().size(), size_t(1));
    CHECK_EQ(nif.roots().size(), size_t(1));
    const auto* n = nif.get<NiNode>(0);
    CHECK(n && n->name == "Root" && n->translation[2] == 3.0f && n->scale == 2.0f);
    b.pop_back();  // truncated footer must fail
    NifFile bad;
    CHECK(!bad.parse(b.data(), b.size(), err));
}

// A switch shows one of its branches (spec/nif.md §16): the file's own, or the one it is turned to by name.
TEST(nif_switches_show_one_branch) {
    std::vector<uint8_t> b;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); };
    auto str = [&](const std::string& s) { u32(uint32_t(s.size())); b.insert(b.end(), s.begin(), s.end()); };
    const std::string hdr = "NetImmerse File Format, Version 4.0.0.2\n";
    b.insert(b.end(), hdr.begin(), hdr.end());
    u32(0x04000002);
    u32(4);
    auto node = [&](const std::string& type, const std::string& name, std::vector<uint32_t> children) {
        str(type);
        str(name);
        u32(0xffffffff); u32(0xffffffff);
        b.push_back(0); b.push_back(0);
        for (int i = 0; i < 3; ++i) u32(0);
        for (int i = 0; i < 9; ++i) u32(i % 4 == 0 ? 0x3f800000 : 0);
        u32(0x3f800000);
        for (int i = 0; i < 5; ++i) u32(0);  // velocity, properties, no bounding volume
        u32(uint32_t(children.size()));
        for (uint32_t c : children) u32(c);
        u32(0);
    };
    node("NiSwitchNode", "NightDaySwitch", {1, 2, 3});
    u32(0);
    node("NiNode", "off", {});
    node("NiNode", "on", {});
    node("NiCollisionSwitch", "by day", {});
    u32(1); u32(0);
    NifFile nif;
    NifError err;
    CHECK(nif.parse(b.data(), b.size(), err));
    const auto shown = [&] {
        const auto* s = nif.get<NiNode>(0);
        return s && s->children.size() == 1 ? nif.get<NiNode>(s->children[0])->name : std::string("?");
    };
    CHECK(shown() == "off");
    CHECK(nif.turn("nightdayswitch", 1));
    CHECK(shown() == "on");
    CHECK(nif.turn("NightDaySwitch", 2));
    CHECK(shown() == "by day");
    CHECK(nif.turn("NightDaySwitch", 7));  // more than it has
    CHECK(shown() == "off");
    CHECK(!nif.turn("HerbalismSwitch", 1));
}

TEST(nif_transform_math) {
    Transform a;
    a.rotation = {0, -1, 0, 1, 0, 0, 0, 0, 1};  // 90 degrees about Z
    a.translation = {10, 0, 0};
    a.scale = 2;
    Vec3 p = a.apply({1, 0, 0});
    CHECK(std::fabs(p[0] - 10) < 1e-5f && std::fabs(p[1] - 2) < 1e-5f);
    Vec3 q = a.inverse().apply(p);
    CHECK(std::fabs(q[0] - 1) < 1e-5f && std::fabs(q[1]) < 1e-5f);
}

TEST(nif_every_archived_file_parses) {
    REQUIRE_DATA();
    size_t failures = 0, blocks = 0;
    size_t seen = forEachNif([&](const std::string&, const NifFile& nif) { blocks += nif.blocks().size(); }, &failures);
    std::printf("    %zu files, %zu blocks, %zu failures\n", seen, blocks, failures);
    CHECK_EQ(seen, size_t(7482));
    CHECK_EQ(failures, size_t(0));
}

// Semantic checks that framing cannot catch (spec §9).
TEST(nif_semantic_invariants) {
    REQUIRE_DATA();
    std::map<std::string, size_t> bad;
    size_t normals = 0, badNormals = 0, quats = 0, badQuats = 0, oddTextureNames = 0, nonFiniteUvShapes = 0;
    std::string example;
    forEachNif([&](const std::string& path, const NifFile& nif) {
        auto flag = [&](const char* what) {
            if (bad[what]++ == 0) example += std::string("      ") + what + ": " + path + "\n";
        };
        for (const auto& up : nif.blocks()) {
            const NiObject* o = up.get();
            switch (o->type) {
                case BlockType::NiNode: case BlockType::RootCollisionNode: case BlockType::NiBSAnimationNode:
                case BlockType::NiBSParticleNode: case BlockType::NiBillboardNode: case BlockType::AvoidNode: {
                    auto* n = static_cast<const NiNode*>(o);
                    for (int32_t c : n->children) if (c != kNullRef && !isType(nif, c, kAV)) flag("node child not AV");
                    for (int32_t p : n->properties) if (!isType(nif, p, kProps)) flag("property ref not a property");
                    for (int32_t e : n->effects) if (!isType(nif, e, {BlockType::NiTextureEffect})) flag("effect ref");
                    break;
                }
                case BlockType::NiTriShape: {
                    auto* s = static_cast<const NiGeometry*>(o);
                    if (!isType(nif, s->data, {BlockType::NiTriShapeData})) flag("trishape data type");
                    if (s->skin != kNullRef && !isType(nif, s->skin, {BlockType::NiSkinInstance})) flag("skin type");
                    for (int32_t p : s->properties) if (!isType(nif, p, kProps)) flag("property ref not a property");
                    if (const auto* d = nif.get<NiTriShapeData>(s->data); d && isType(nif, s->data, {BlockType::NiTriShapeData}))
                        for (auto& t : d->triangles)
                            if (t[0] >= d->numVertices || t[1] >= d->numVertices || t[2] >= d->numVertices) { flag("triangle index out of range"); break; }
                    break;
                }
                case BlockType::NiRotatingParticles: case BlockType::NiAutoNormalParticles: {
                    auto* s = static_cast<const NiGeometry*>(o);
                    if (!isType(nif, s->data, {BlockType::NiRotatingParticlesData, BlockType::NiAutoNormalParticlesData})) flag("particle data type");
                    break;
                }
                case BlockType::NiTriShapeData: {
                    auto* d = static_cast<const NiTriShapeData*>(o);
                    for (auto& n : d->normals) {
                        float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                        ++normals;
                        if (len < 0.9f || len > 1.1f) ++badNormals;
                    }
                    for (auto& set : d->uvSets) for (auto& uv : set) if (!std::isfinite(uv[0]) || !std::isfinite(uv[1])) { ++nonFiniteUvShapes; break; }
                    break;
                }
                case BlockType::NiSkinInstance: {
                    auto* s = static_cast<const NiSkinInstance*>(o);
                    if (!isType(nif, s->data, {BlockType::NiSkinData})) flag("skin data type");
                    for (int32_t b : s->bones) if (!isType(nif, b, kAV)) flag("skin bone not AV");
                    if (const auto* sd = nif.get<NiSkinData>(s->data); sd && sd->bones.size() != s->bones.size()) flag("skin bone count mismatch");
                    break;
                }
                case BlockType::NiTexturingProperty: {
                    auto* t = static_cast<const NiTexturingProperty*>(o);
                    for (auto& td : t->textures) if (td.present && !isType(nif, td.source, {BlockType::NiSourceTexture})) flag("texture source type");
                    break;
                }
                case BlockType::NiSourceTexture: {
                    auto* s = static_cast<const NiSourceTexture*>(o);
                    if (s->external) {
                        std::string f = BsaArchive::normalize(s->fileName);
                        if (!f.ends_with(".tga") && !f.ends_with(".dds") && !f.ends_with(".bmp")) ++oddTextureNames;  // known data anomaly: .nif/.psd names (spec §9)
                    } else if (!isType(nif, s->pixelData, {BlockType::NiPixelData})) flag("internal texture pixel data");
                    break;
                }
                case BlockType::NiKeyframeController: {
                    auto* c = static_cast<const NiSingleDataController*>(o);
                    if (c->data != kNullRef && !isType(nif, c->data, {BlockType::NiKeyframeData})) flag("keyframe controller data type");
                    break;
                }
                case BlockType::NiKeyframeData: {
                    auto* k = static_cast<const NiKeyframeData*>(o);
                    for (auto& key : k->rotations) {
                        auto& v = key.value;
                        float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
                        ++quats;
                        if (std::fabs(len - 1.0f) > 0.01f) ++badQuats;
                    }
                    break;
                }
                default: break;
            }
        }
    });
    std::printf("    normals: %zu, not unit length: %zu; rotation keys: %zu, not unit: %zu\n", normals, badNormals, quats, badQuats);
    for (auto& [k, v] : bad) std::printf("    VIOLATION %s x%zu\n", k.c_str(), v);
    if (!example.empty()) std::printf("%s", example.c_str());
    CHECK(bad.empty());
    // Known anomalies in the original data (spec §9): exact counts, so new ones are caught.
    std::printf("    known anomalies: odd texture names %zu (expect 9), shapes with non-finite UVs %zu (expect 2)\n", oddTextureNames, nonFiniteUvShapes);
    CHECK_EQ(oddTextureNames, size_t(9));
    CHECK_EQ(nonFiniteUvShapes, size_t(2));
    CHECK(double(badNormals) < 0.001 * double(normals));
    CHECK(double(badQuats) < 0.001 * double(quats));
}


namespace {
// Standard rotation matrix (applied as M * v) of a unit quaternion given as (w, x, y, z).
Mat3 quatToMatrix(float w, float x, float y, float z) {
    return {1 - 2 * (y * y + z * z), 2 * (x * y - w * z),     2 * (x * z + w * y),
            2 * (x * y + w * z),     1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
            2 * (x * z - w * y),     2 * (y * z + w * x),     1 - 2 * (x * x + y * y)};
}
float maxDiff(const Mat3& a, const Mat3& b, bool transposeB) {
    float m = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m = std::max(m, std::fabs(a[i * 3 + j] - (transposeB ? b[j * 3 + i] : b[i * 3 + j])));
    return m;
}
}  // namespace

// spec §8 oracle 1: a node animated by NiKeyframeController usually stores one of its key poses.
// Quaternion → matrix is convention-free, so the stored matrix matches either as-is or transposed.
TEST(nif_matrix_convention_from_keyframes) {
    REQUIRE_DATA();
    // [quat order wxyz / xyzw][as-stored / transposed]
    size_t match[2][2] = {{0, 0}, {0, 0}};
    size_t controllers = 0;
    forEachNif([&](const std::string&, const NifFile& nif) {
        for (const auto& up : nif.blocks()) {
            if (up->type != BlockType::NiKeyframeController) continue;
            auto* c = static_cast<const NiSingleDataController*>(up.get());
            auto* av = nif.get<NiAVObject>(c->target);
            auto* kd = nif.get<NiKeyframeData>(c->data);
            if (!av || !isType(nif, c->target, kAV) || !kd || !isType(nif, c->data, {BlockType::NiKeyframeData}) || kd->rotations.empty()) continue;
            ++controllers;
            bool hit[2][2] = {{false, false}, {false, false}};
            for (auto& k : kd->rotations) {
                const Vec4& q = k.value;
                Mat3 m[2] = {quatToMatrix(q[0], q[1], q[2], q[3]), quatToMatrix(q[3], q[0], q[1], q[2])};
                for (int o = 0; o < 2; ++o)
                    for (int t = 0; t < 2; ++t)
                        if (maxDiff(m[o], av->rotation, t == 1) < 1e-3f) hit[o][t] = true;
            }
            for (int o = 0; o < 2; ++o)
                for (int t = 0; t < 2; ++t) match[o][t] += hit[o][t];
        }
    });
    const char* order[2] = {"(w,x,y,z)", "(x,y,z,w)"};
    const char* conv[2] = {"as-stored", "transposed"};
    for (int o = 0; o < 2; ++o)
        for (int t = 0; t < 2; ++t)
            std::printf("    quat %s, matrix %-10s: %zu / %zu animated nodes store a key pose\n", order[o], conv[t], match[o][t], controllers);
    // Verified result (spec §8): quaternions are (w,x,y,z) and matrices are used as stored.
    // Transposed matches are expected for symmetric rotations (identity, 180-degree turns).
    CHECK(match[0][0] > 3 * match[0][1]);
    CHECK(double(match[0][0]) > 0.95 * double(controllers));
}

// spec §8 oracle 2: bone offsets are pose-independent. Rebuilding bind-pose bones from the skin
// transforms (bind = inverse(skinBone)), each child's offset from its parent must equal the
// child's stored local translation. Run for both conventions.
TEST(nif_matrix_convention_from_skin_bone_offsets) {
    REQUIRE_DATA();
    size_t pairs[2] = {0, 0}, good[2] = {0, 0};
    forEachNif([&](const std::string&, const NifFile& nif) {
        // Parent of each block.
        std::vector<int32_t> parent(nif.blocks().size(), -1);
        for (const auto& up : nif.blocks())
            if (isType(nif, int32_t(up->index), {BlockType::NiNode, BlockType::RootCollisionNode, BlockType::NiBSAnimationNode, BlockType::NiBSParticleNode, BlockType::NiBillboardNode, BlockType::AvoidNode}))
                for (int32_t ch : static_cast<const NiNode*>(up.get())->children)
                    if (ch >= 0 && size_t(ch) < parent.size()) parent[size_t(ch)] = int32_t(up->index);
        for (const auto& up : nif.blocks()) {
            if (up->type != BlockType::NiTriShape) continue;
            auto* s = static_cast<const NiGeometry*>(up.get());
            auto* si = nif.get<NiSkinInstance>(s->skin);
            if (!si || !isType(nif, s->skin, {BlockType::NiSkinInstance})) continue;
            auto* sd = nif.get<NiSkinData>(si->data);
            if (!sd || sd->bones.size() != si->bones.size()) continue;
            std::map<int32_t, size_t> boneSlot;
            for (size_t b = 0; b < si->bones.size(); ++b) boneSlot[si->bones[b]] = b;
            for (int ci = 0; ci < 2; ++ci) {
                auto conv = ci == 0 ? MatrixConvention::AsStored : MatrixConvention::Transposed;
                for (size_t b = 0; b < si->bones.size(); ++b) {
                    int32_t node = si->bones[b];
                    if (node < 0) continue;
                    auto pit = boneSlot.find(parent[size_t(node)]);
                    if (pit == boneSlot.end()) continue;
                    const SkinBone& child = sd->bones[b];
                    const SkinBone& par = sd->bones[pit->second];
                    Transform childBind = Transform::fromStored(child.rotation, child.translation, child.scale, conv).inverse();
                    Transform parBind = Transform::fromStored(par.rotation, par.translation, par.scale, conv).inverse();
                    Transform rel = parBind.inverse() * childBind;
                    const Vec3& local = nif.get<NiAVObject>(node)->translation;
                    float d = std::sqrt((rel.translation[0] - local[0]) * (rel.translation[0] - local[0]) +
                                        (rel.translation[1] - local[1]) * (rel.translation[1] - local[1]) +
                                        (rel.translation[2] - local[2]) * (rel.translation[2] - local[2]));
                    ++pairs[ci];
                    if (d < 0.05f) ++good[ci];
                }
            }
        }
    });
    std::printf("    as-stored:  %zu / %zu parent-child bone offsets match\n", good[0], pairs[0]);
    std::printf("    transposed: %zu / %zu parent-child bone offsets match\n", good[1], pairs[1]);
    // Verified result (spec §8): as-stored, with bind pose = inverse(skin bone transform).
    CHECK(double(good[0]) > 0.9 * double(pairs[0]));
    CHECK(good[0] > 2 * good[1]);
}

// spec §9: texture references resolve to archived files by base name.
TEST(nif_texture_references_resolve) {
    REQUIRE_DATA();
    ash::bsa::ArchiveSet set;
    std::string err;
    for (const char* name : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) CHECK(set.add(ashtest::dataDir() + "/" + name, err));
    std::map<std::string, size_t> missing;
    size_t refs = 0;
    forEachNif([&](const std::string&, const NifFile& nif) {
        for (const auto& up : nif.blocks()) {
            if (up->type != BlockType::NiSourceTexture) continue;
            auto* s = static_cast<const NiSourceTexture*>(up.get());
            if (!s->external) continue;
            ++refs;
            if (set.resolveTexture(s->fileName).empty()) missing[BsaArchive::normalize(s->fileName)]++;
        }
    });
    std::printf("    %zu texture references, %zu distinct names unresolved\n", refs, missing.size());
    int shown = 0;
    for (auto& [k, v] : missing)
        if (shown++ < 15) std::printf("      unresolved '%s' x%zu\n", k.c_str(), v);
    CHECK(double(missing.size()) < 0.01 * double(refs));
}

// spec §8/§10: mesh extraction over every file, plus a hand-checked example.
TEST(nif_extract_meshes) {
    REQUIRE_DATA();
    size_t files = 0, parts = 0, collisionParts = 0, skinnedParts = 0, untextured = 0, badIndex = 0;
    forEachNif([&](const std::string& path, const NifFile& nif) {
        ++files;
        for (auto& p : extractMeshes(nif)) {
            ++parts;
            collisionParts += p.collision;
            skinnedParts += p.skinned;
            if (!p.collision && p.material.baseTexture.empty()) ++untextured;
            for (auto& t : p.triangles)
                if (t[0] >= p.positions.size() || t[1] >= p.positions.size() || t[2] >= p.positions.size()) { ++badIndex; break; }
        }
        if (BsaArchive::normalize(path) == "meshes\\m\\misc_com_bucket_01.nif") {
            auto ps = extractMeshes(nif);
            // Three NiTriShapes under the root (blocks 1, 6, 10); the first is the planked body.
            CHECK_EQ(ps.size(), size_t(3));
            if (ps.size() == 3) {
                CHECK(ps[0].material.baseTexture == "Tx_wood_grey_planks_01.tga");
                CHECK_EQ(ps[0].positions.size(), size_t(62));
                CHECK(!ps[0].collision && !ps[0].skinned && ps[0].baked);
            }
        }
    });
    std::printf("    %zu files -> %zu mesh parts (%zu collision, %zu skinned, %zu visible untextured)\n", files, parts,
                collisionParts, skinnedParts, untextured);
    CHECK_EQ(badIndex, size_t(0));
    CHECK(parts > 30000);
}

// spec/nif.md §8: triangle winding. For each triangle compare the geometric normal
// cross(v1 - v0, v2 - v0) (right-handed) with the average stored vertex normal.
TEST(nif_triangle_winding_matches_normals) {
    REQUIRE_DATA();
    size_t agree = 0, disagree = 0;
    forEachNif([&](const std::string&, const NifFile& nif) {
        for (auto& p : extractMeshes(nif)) {
            if (p.normals.size() != p.positions.size()) continue;
            for (auto& t : p.triangles) {
                auto& a = p.positions[t[0]];
                auto& b = p.positions[t[1]];
                auto& c = p.positions[t[2]];
                float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
                float d = 0;
                for (int k = 0; k < 3; ++k) d += n[k] * (p.normals[t[0]][k] + p.normals[t[1]][k] + p.normals[t[2]][k]);
                if (d > 0) ++agree; else if (d < 0) ++disagree;
            }
        }
    });
    std::printf("    triangles whose right-handed cross product agrees with stored normals: %zu, disagrees: %zu\n", agree, disagree);
    // Verified: front faces are counter-clockwise in right-handed original space.
    CHECK(agree > 10 * disagree);
}

// spec §10: editor-only geometry is flagged by an EditorMarker* node on its path.
TEST(nif_editor_marker_geometry) {
    REQUIRE_DATA();
    size_t files = 0, parts = 0;
    bool boxFlagged = false;
    forEachNif([&](const std::string& path, const NifFile& nif) {
        bool any = false;
        for (auto& p : extractMeshes(nif))
            if (p.editorMarker && !p.collision) { ++parts; any = true; }
        files += any;
        if (BsaArchive::normalize(path) == "meshes\\editormarker_box_01.nif") boxFlagged = any;
    });
    std::printf("    %zu files with %zu editor-marker parts\n", files, parts);
    CHECK(boxFlagged);
    CHECK(files > 0 && files < 100);
}

// A shop's banner is a skin on bones that no actor poses: placed, it must hang (its mesh is stored lying flat).
TEST(nif_placed_banner_hangs) {
    REQUIRE_DATA();
    size_t banners = 0;
    forEachNif([&](const std::string& path, const NifFile& nif) {
        if (BsaArchive::normalize(path) != "meshes\\f\\furn_bannerd_goods_01.nif") return;
        ++banners;
        ExtractOptions o;
        o.ignoreRootNodeTransform = true;
        for (auto& p : extractMeshes(nif, o)) {
            CHECK(!p.skinned);
            Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
            for (auto& v : p.positions)
                for (size_t k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], v[k]); hi[k] = std::max(hi[k], v[k]); }
            CHECK(std::fabs(hi[2] - lo[2] - 128.f) < 8.f);
            CHECK(std::min(hi[0] - lo[0], hi[1] - lo[1]) < 40.f);
        }
    });
    CHECK_EQ(banners, size_t(1));
}

// Lava has a floor 32 units under its surface and, above it, a box for walkers to avoid: only the floor is solid.
TEST(nif_avoid_volume_is_not_solid) {
    REQUIRE_DATA();
    size_t lava = 0;
    forEachNif([&](const std::string& path, const NifFile& nif) {
        const std::string n = BsaArchive::normalize(path);
        if (n != "meshes\\i\\in_lava_256.nif" && n != "meshes\\i\\in_lava_1024.nif") return;
        ++lava;
        for (auto& p : extractMeshes(nif))
            for (auto& v : p.positions) CHECK(p.collision ? std::fabs(v[2] + 32.f) < 0.1f : v[2] < 0.1f);
    });
    CHECK_EQ(lava, size_t(2));
}

// spec/nif.md §10.1: collision hints. Counts over all three archives, plus two known models.
TEST(nif_collision_hints) {
    REQUIRE_DATA();
    size_t emptyRoots = 0, ncMarkers = 0;
    bool bush = false, grass = false;
    forEachNif([&](const std::string& path, const NifFile& nif) {
        const CollisionHint h = collisionHint(nif);
        bool anyCollisionPart = false;
        for (auto& p : extractMeshes(nif)) anyCollisionPart = anyCollisionPart || p.collision;
        if (h.hasCollisionRoot && !anyCollisionPart) ++emptyRoots;
        ncMarkers += h.noCollision;
        const std::string n = BsaArchive::normalize(path);
        if (n == "meshes\\f\\flora_bush_01.nif") bush = h.hasCollisionRoot && anyCollisionPart && !h.noCollision;  // a hidden 10-point hull
        if (n == "meshes\\f\\flora_ash_grass_r_01.nif") grass = h.noCollision;
    });
    std::printf("    %zu models with an empty RootCollisionNode, %zu with an NC marker\n", emptyRoots, ncMarkers);
    CHECK(bush);
    CHECK(grass);
    CHECK_EQ(emptyRoots, size_t(0));  // O: none in the three archives; the importer still treats one as "no collision"
}

#include "ash/nif/NifScene.h"

#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace ash::nif {

namespace {
Mat3 transpose(const Mat3& m) { return {m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]}; }
Mat3 mul(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
    return r;
}
Vec3 mul(const Mat3& m, const Vec3& v) {
    return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
            m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}
bool isAV(BlockType t) {
    if (isNodeType(t)) return true;
    switch (t) {
        case BlockType::NiPointLight: case BlockType::NiCamera: case BlockType::NiTextureEffect: case BlockType::NiTriShape:
        case BlockType::NiRotatingParticles: case BlockType::NiAutoNormalParticles:
            return true;
        default: return false;
    }
}
bool isNode(BlockType t) { return isNodeType(t); }
}  // namespace

Transform Transform::fromStored(const Mat3& m, const Vec3& t, float s, MatrixConvention c) {
    Transform x;
    x.rotation = c == MatrixConvention::AsStored ? m : transpose(m);
    x.translation = t;
    x.scale = s;
    return x;
}

Transform Transform::fromAV(const NiAVObject& av, MatrixConvention c) {
    return fromStored(av.rotation, av.translation, av.scale, c);
}

Vec3 Transform::apply(const Vec3& v) const {
    Vec3 r = mul(rotation, Vec3{v[0] * scale, v[1] * scale, v[2] * scale});
    return {r[0] + translation[0], r[1] + translation[1], r[2] + translation[2]};
}

Vec3 Transform::applyRotation(const Vec3& v) const { return mul(rotation, v); }

Transform Transform::operator*(const Transform& c) const {
    Transform r;
    r.rotation = mul(rotation, c.rotation);
    r.scale = scale * c.scale;
    r.translation = apply(c.translation);
    return r;
}

Transform Transform::inverse() const {
    Transform r;
    r.rotation = transpose(rotation);
    r.scale = scale != 0 ? 1.0f / scale : 0.0f;
    Vec3 t = mul(r.rotation, translation);
    r.translation = {-t[0] * r.scale, -t[1] * r.scale, -t[2] * r.scale};
    return r;
}

std::vector<Transform> computeRootTransforms(const NifFile& nif, MatrixConvention c) {
    std::vector<Transform> out(nif.blocks().size());
    std::vector<uint8_t> visited(nif.blocks().size(), 0);
    std::function<void(int32_t, const Transform&)> walk = [&](int32_t ref, const Transform& parent) {
        const NiObject* o = nif.block(ref);
        if (!o || !isAV(o->type) || visited[size_t(ref)]) return;
        visited[size_t(ref)] = 1;
        const auto* av = static_cast<const NiAVObject*>(o);
        Transform world = parent * Transform::fromAV(*av, c);
        out[size_t(ref)] = world;
        if (isNode(o->type))
            for (int32_t child : static_cast<const NiNode*>(o)->children) walk(child, world);
    };
    for (int32_t root : nif.roots()) walk(root, Transform{});
    return out;
}

namespace {
// The shapes of a face. The file names two stretches of time, "Talk" and "Blink"; a shape belongs to the one in which it is
// at its fullest (some heads hold the blink first). Files without the names (creatures, bows, magic) have no face.
void readFace(const NifFile& nif, const NiGeometry& shape, MeshPart& part) {
    const NiMorphData* data = nullptr;
    const NiTimeController* by = nullptr;
    int32_t at = shape.controller;
    for (int guard = 0; at != kNullRef && guard < 16 && !data; ++guard) {
        const auto* c = nif.get<NiTimeController>(at);
        if (!c) break;
        if (c->type == BlockType::NiGeomMorpherController) by = c, data = nif.get<NiMorphData>(static_cast<const NiSingleDataController*>(c)->data);
        at = c->next;
    }
    if (!data || data->morphs.empty()) return;
    float talk[2] = {0, -1}, blink[2] = {0, -1};
    for (const auto& b : nif.blocks()) {
        if (!b || b->type != BlockType::NiTextKeyExtraData) continue;
        const auto* t = static_cast<const NiTextKeyExtraData*>(b.get());
        for (const auto& k : t->keys) {
            std::string s = k.text;
            for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
            const auto has = [&](const char* w) { return s.find(w) != std::string::npos; };
            if (has("talk: start")) talk[0] = k.time;
            if (has("talk: stop")) talk[1] = k.time;
            if (has("blink: start")) blink[0] = k.time;
            if (has("blink: stop")) blink[1] = k.time;
        }
    }
    const std::vector<Vec3>& base = data->morphs[0].vertices;
    if (talk[1] < 0 || blink[1] < 0) {
        if (!by || !(by->flags & 8)) return;
        for (size_t m = 1; m < data->morphs.size(); ++m) {
            const auto& morph = data->morphs[m];
            float most = 0;
            for (const auto& k : morph.keys.keys) most = std::max(most, std::abs(k.value));
            if (morph.vertices.size() != part.positions.size() || most <= 0.001f) continue;
            MeshPart::Bend b;
            b.keys = morph.keys;
            b.cycles = ((by->flags >> 1) & 3) != 2;
            b.start = by->startTime;
            b.stop = by->stopTime;
            b.moves = morph.vertices;
            if (!data->relativeTargets && base.size() == b.moves.size())
                for (size_t v = 0; v < b.moves.size(); ++v)
                    for (size_t k = 0; k < 3; ++k) b.moves[v][k] -= base[v][k];
            part.bends.push_back(std::move(b));
        }
        return;
    }
    for (size_t m = 1; m < data->morphs.size(); ++m) {
        const auto& morph = data->morphs[m];
        if (morph.vertices.size() != part.positions.size()) continue;
        float full = 0, when = -1;
        for (const auto& k : morph.keys.keys) if (k.value > full) { full = k.value; when = k.time; }
        if (full <= 0) continue;
        // Two heads name the end of their talk a moment before the mouth is widest, so what counts is before or after the blink begins.
        MeshPart::Shape& into = (when < blink[0]) == (talk[0] < blink[0]) ? part.talk : part.blink;
        into.moves = morph.vertices;
        for (size_t v = 0; v < into.moves.size(); ++v)
            for (size_t k = 0; k < 3; ++k) into.moves[v][k] = (into.moves[v][k] - (data->relativeTargets || base.size() != into.moves.size() ? 0.f : base[v][k])) * full;
    }
}

// A picture that slides. Its keys run evenly from one whole number of repeats to another, or a little to one side and the other; what
// a clip starts (mode 2, stops at its end) is not ours.
void readFlow(const NifFile& nif, const NiGeometry& shape, MeshMaterial& m) {
    int32_t at = shape.controller;
    for (int guard = 0; at != kNullRef && guard < 16; ++guard) {
        const auto* c = nif.get<NiTimeController>(at);
        if (!c) return;
        at = c->next;
        if (c->type != BlockType::NiUVController || !(c->flags & 8) || ((c->flags >> 1) & 3) == 2) continue;
        const auto* data = nif.get<NiUVData>(static_cast<const NiSingleDataController*>(c)->data);
        const float length = c->stopTime - c->startTime;
        if (!data || length <= 0.01f) return;
        for (size_t k = 0; k < 2; ++k) {
            const auto& keys = data->groups[k].keys;
            if (keys.size() < 2) continue;
            m.flow[k] = (keys.back().value - keys.front().value) / length * c->frequency;
            float most = 0;
            for (const auto& key : keys) {
                const float off = key.value - keys.front().value - (keys.back().value - keys.front().value) * (key.time - keys.front().time) / length;
                if (std::abs(off) > std::abs(most) + 1e-4f) most = off;  // the first of them says which way it goes first
            }
            if (k == 0 && std::abs(most) > 1e-3f) {
                m.flow[2] = most;
                m.flow[3] = length / c->frequency;
            }
        }
        return;
    }
}
}  // namespace

std::vector<MeshPart> extractMeshes(const NifFile& nif, const ExtractOptions& opts) {
    std::vector<MeshPart> parts;
    std::vector<uint8_t> visited(nif.blocks().size(), 0);
    using PropMap = std::map<BlockType, const NiProperty*>;
    std::vector<Transform> stored;  // where the file's nodes stand, for the skins of placed objects
    std::set<int32_t> passable;     // what stands under a switch that turns collision off

    std::function<void(int32_t, const Transform&, PropMap, bool, bool, const std::string&)> walk =
        [&](int32_t ref, const Transform& parent, PropMap props, bool collision, bool hidden, const std::string& path) {
            const NiObject* o = nif.block(ref);
            if (!o || !isAV(o->type) || visited[size_t(ref)]) return;
            visited[size_t(ref)] = 1;
            const auto* av = static_cast<const NiAVObject*>(o);
            Transform world = parent * Transform::fromAV(*av, opts.convention);
            if (opts.ignoreRootNodeTransform && path.empty() && isNode(o->type)) world = parent;
            hidden = hidden || (av->flags & 0x1);
            collision = collision || o->type == BlockType::RootCollisionNode;
            for (int32_t p : av->properties)
                if (const NiObject* po = nif.block(p)) props[po->type] = static_cast<const NiProperty*>(po);
            std::string here = path.empty() ? av->name : path + "/" + av->name;

            // A volume walkers are to keep out of (lava, hot oil), neither drawn nor solid: spec/nif.md §10.1.
            if (o->type == BlockType::AvoidNode) return;
            if (isNode(o->type)) {
                if (passable.count(ref) || (o->type == BlockType::NiCollisionSwitch && !(av->flags & 0x20)))
                    for (int32_t child : static_cast<const NiNode*>(o)->children) passable.insert(child);
                // A round picture of surroundings shines on everything under the node that holds it.
                static const NiProperty shines{};
                const auto effect = [&](int32_t at) {
                    const NiObject* e = nif.block(at);
                    if (e && e->type == BlockType::NiTextureEffect && static_cast<const NiTextureEffect*>(e)->effectType == 2) props[BlockType::NiTextureEffect] = &shines;
                };
                for (int32_t child : static_cast<const NiNode*>(o)->children) effect(child);
                for (int32_t e : static_cast<const NiNode*>(o)->effects) effect(e);
                for (int32_t child : static_cast<const NiNode*>(o)->children)
                    walk(child, world, props, collision, hidden, here);
                return;
            }
            if (o->type != BlockType::NiTriShape) return;  // particles/cameras/effects not exported here
            if (collision && !opts.includeCollision) return;
            if (hidden && !opts.includeHidden && !collision) return;
            const auto* shape = static_cast<const NiGeometry*>(o);
            const auto* data = nif.get<NiTriShapeData>(shape->data);
            if (!data || nif.block(shape->data)->type != BlockType::NiTriShapeData) return;

            MeshPart part;
            part.name = av->name;
            part.path = here;
            part.block = ref;
            part.toRoot = world;
            part.collision = collision;
            part.walkedThrough = passable.count(ref) != 0;
            part.hidden = hidden;
            // Editor-only geometry (spec/nif.md §10): any node on the path named EditorMarker*.
            {
                std::string lower = here;
                for (char& ch : lower) ch = char(std::tolower(static_cast<unsigned char>(ch)));
                part.editorMarker = lower.rfind("editormarker", 0) == 0 || lower.find("/editormarker") != std::string::npos;
            }
            part.positions = data->vertices;
            part.normals = data->normals;
            part.colors = data->colors;
            part.uvSets = data->uvSets;
            part.triangles = data->triangles;
            if (shape->controller != kNullRef) {
                readFace(nif, *shape, part);
                readFlow(nif, *shape, part.material);
            }

            // Material from inherited + own properties.
            MeshMaterial& m = part.material;
            if (auto it = props.find(BlockType::NiTexturingProperty); it != props.end()) {
                const auto* tex = static_cast<const NiTexturingProperty*>(it->second);
                if (!tex->textures.empty() && tex->textures[0].present)
                    if (const auto* src = nif.get<NiSourceTexture>(tex->textures[0].source);
                        src && nif.block(tex->textures[0].source)->type == BlockType::NiSourceTexture)
                        m.baseTexture = src->fileName;
                const auto layer = [&](size_t slot, std::string& name, uint8_t& uv) {
                    if (tex->textures.size() <= slot || !tex->textures[slot].present) return;
                    const int32_t at = tex->textures[slot].source;
                    if (const auto* src = nif.get<NiSourceTexture>(at); src && nif.block(at)->type == BlockType::NiSourceTexture) {
                        name = src->fileName;
                        uv = tex->textures[slot].uvSet == 1 && data->uvSets.size() > 1 ? 1 : 0;
                    }
                };
                layer(1, m.darkTexture, m.darkUv);
                layer(4, m.glowTexture, m.glowUv);
                if (tex->controller != kNullRef) m.hasTextureAnimation = true;
            }
            if (auto it = props.find(BlockType::NiMaterialProperty); it != props.end()) {
                const auto* mat = static_cast<const NiMaterialProperty*>(it->second);
                m.ambient = mat->ambient;
                m.diffuse = mat->diffuse;
                m.specular = mat->specular;
                m.emissive = mat->emissive;
                m.glossiness = mat->glossiness;
                m.alpha = mat->alpha;
            }
            if (auto it = props.find(BlockType::NiAlphaProperty); it != props.end()) {
                const auto* a = static_cast<const NiAlphaProperty*>(it->second);
                m.hasAlphaProperty = true;
                m.alphaFlags = a->flags;
                m.alphaThreshold = a->threshold;
            }
            m.vertexColors = !data->colors.empty();
            m.mirror = props.count(BlockType::NiTextureEffect) != 0;
            m.wireframe = props.count(BlockType::NiWireframeProperty) != 0;

            // Drawn from both sides: the same again, turned about. What is cut out by its picture's alpha is drawn so anyway.
            if (auto it = props.find(BlockType::NiStencilProperty); it != props.end() && static_cast<const NiStencilProperty*>(it->second)->draw == 3 &&
                !m.hasAlphaProperty && !collision && shape->skin == kNullRef && part.bends.empty() && part.talk.moves.empty() && part.positions.size() < 32768) {
                const auto n = uint16_t(part.positions.size());
                const auto twice = [](auto& v) { const auto once = v; v.insert(v.end(), once.begin(), once.end()); };
                twice(part.positions);
                twice(part.normals);
                twice(part.colors);
                for (auto& set : part.uvSets) twice(set);
                for (size_t i = part.normals.size() / 2; i < part.normals.size(); ++i)
                    for (float& k : part.normals[i]) k = -k;
                const size_t t = part.triangles.size();
                for (size_t i = 0; i < t; ++i) {
                    const auto& [a, b, c] = part.triangles[i];
                    part.triangles.push_back({uint16_t(a + n), uint16_t(c + n), uint16_t(b + n)});
                }
            }

            // Skinning (spec §8).
            if (const auto* si = nif.get<NiSkinInstance>(shape->skin);
                si && nif.block(shape->skin)->type == BlockType::NiSkinInstance) {
                const auto* sd = nif.get<NiSkinData>(si->data);
                if (sd && nif.block(si->data)->type == BlockType::NiSkinData && sd->bones.size() == si->bones.size()) {
                    part.skinned = true;
                    part.skin.skinFromRoot = Transform::fromStored(sd->rotation, sd->translation, sd->scale, opts.convention);
                    part.skin.vertexWeights.resize(part.positions.size());
                    for (size_t b = 0; b < si->bones.size(); ++b) {
                        const auto* bone = nif.get<NiAVObject>(si->bones[b]);
                        part.skin.boneNames.push_back(bone ? bone->name : std::string());
                        const SkinBone& sb = sd->bones[b];
                        part.skin.boneFromMesh.push_back(
                            Transform::fromStored(sb.rotation, sb.translation, sb.scale, opts.convention));
                        for (const SkinWeight& w : sb.weights)
                            if (w.vertex < part.skin.vertexWeights.size())
                                part.skin.vertexWeights[w.vertex].push_back({uint16_t(b), w.weight});
                    }
                }
            }

            // A placed object has no skeleton to pose it: its skin (a shop's banner) hangs as the file's own nodes stand.
            if (opts.bakeTransforms && opts.ignoreRootNodeTransform && part.skinned) {
                const auto* si = nif.get<NiSkinInstance>(shape->skin);
                if (stored.empty()) stored = computeRootTransforms(nif, opts.convention);
                Transform unroot;
                for (int32_t r : nif.roots())
                    if (const NiObject* ro = nif.block(r); ro && isNode(ro->type)) { unroot = stored[size_t(r)].inverse(); break; }
                std::vector<Transform> pose;
                for (size_t b = 0; b < si->bones.size(); ++b)
                    pose.push_back(nif.block(si->bones[b]) ? unroot * stored[size_t(si->bones[b])] * part.skin.boneFromMesh[b] : world);
                for (size_t v = 0; v < part.positions.size(); ++v) {
                    Vec3 p{}, n{};
                    float sum = 0;
                    for (auto& [b, w] : part.skin.vertexWeights[v]) {
                        const Vec3 q = pose[b].apply(part.positions[v]);
                        const Vec3 r = v < part.normals.size() ? pose[b].applyRotation(part.normals[v]) : Vec3{};
                        for (size_t k = 0; k < 3; ++k) { p[k] += w * q[k]; n[k] += w * r[k]; }
                        sum += w;
                    }
                    if (sum <= 0) { p = world.apply(part.positions[v]); sum = 1; if (v < part.normals.size()) n = world.applyRotation(part.normals[v]); }
                    for (size_t k = 0; k < 3; ++k) p[k] /= sum;
                    part.positions[v] = p;
                    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    if (v < part.normals.size() && len > 0) part.normals[v] = {n[0] / len, n[1] / len, n[2] / len};
                }
                part.skinned = false;
                part.baked = true;
            } else if (opts.bakeTransforms && !part.skinned) {
                for (auto& p : part.positions) p = world.apply(p);
                for (auto& n : part.normals) n = world.applyRotation(n);
                for (auto* f : {&part.talk, &part.blink})
                    for (Vec3& d : f->moves) {
                        d = world.applyRotation(d);
                        for (float& k : d) k *= world.scale;
                    }
                part.baked = true;
            }
            parts.push_back(std::move(part));
        };

    for (int32_t root : nif.roots()) walk(root, Transform{}, {}, false, false, "");
    return parts;
}

}  // namespace ash::nif

namespace ash::nif {

CollisionHint collisionHint(const NifFile& nif) {
    CollisionHint h;
    for (const auto& b : nif.blocks()) {
        if (!b) continue;
        if (b->type == BlockType::RootCollisionNode) h.hasCollisionRoot = true;
        if (b->type == BlockType::NiStringExtraData) {
            const auto& v = static_cast<const NiStringExtraData&>(*b).value;
            if (v.size() >= 2 && (v[0] == 'N' || v[0] == 'n') && (v[1] == 'C' || v[1] == 'c')) h.noCollision = true;
        }
    }
    return h;
}

}  // namespace ash::nif

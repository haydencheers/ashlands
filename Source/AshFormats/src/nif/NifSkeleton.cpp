#include "ash/nif/NifSkeleton.h"

#include <cctype>
#include <cmath>
#include <functional>
#include <map>

namespace ash::nif {

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool isBoneNode(BlockType t) {
    switch (t) {
        case BlockType::NiNode: case BlockType::NiBSAnimationNode: case BlockType::NiBSParticleNode:
        case BlockType::NiBillboardNode: case BlockType::AvoidNode:
            return true;
        default: return false;  // RootCollisionNode subtrees are not part of the skeleton
    }
}
std::vector<std::string> splitPath(const std::string& p) {
    std::vector<std::string> out;
    size_t s = 0;
    for (size_t i = 0; i <= p.size(); ++i)
        if (i == p.size() || p[i] == '/') { out.push_back(p.substr(s, i - s)); s = i + 1; }
    return out;
}
Vec3 mirror(const Vec3& v) { return {-v[0], v[1], v[2]}; }
}  // namespace

int SkinnedModel::findBone(const std::string& name) const {
    const std::string n = lower(name);
    for (size_t i = 0; i < bones.size(); ++i)
        if (lower(bones[i].name) == n) return int(i);
    return -1;
}

void SkinnedModelBuilder::setSkeleton(const NifFile& nif, const std::string& source) {
    bones_.clear();
    std::map<std::string, int> seen;
    std::vector<uint8_t> visited(nif.blocks().size(), 0);
    std::function<void(int32_t, int)> walk = [&](int32_t ref, int parent) {
        const NiObject* o = nif.block(ref);
        if (!o || !isBoneNode(o->type) || visited[size_t(ref)]) return;
        visited[size_t(ref)] = 1;
        const auto* node = static_cast<const NiNode*>(o);
        SkelBone b;
        b.name = node->name.empty() ? "Node" : node->name;
        // Names must be unique for engines; duplicates get a suffix (none expected in actor skeletons).
        if (int& n = seen[lower(b.name)]; n++ > 0) {
            b.name += "#" + std::to_string(n);
            warnings_.push_back(source + ": duplicate node name renamed to " + b.name);
        }
        b.parent = parent;
        b.local = Transform::fromAV(*node, MatrixConvention::AsStored);
        const int self = int(bones_.size());
        bones_.push_back(b);
        for (int32_t c : node->children) walk(c, self);
    };
    for (int32_t r : nif.roots()) walk(r, -1);
}

void SkinnedModelBuilder::addMeshes(const NifFile& nif, const AddOptions& opts, const std::string& source) {
    SkinnedModel lookup;  // name lookup only
    lookup.bones = bones_;
    ExtractOptions eo;
    eo.bakeTransforms = false;
    eo.includeCollision = false;
    eo.includeHidden = opts.includeHidden;
    const auto world = computeRootTransforms(nif, MatrixConvention::AsStored);

    // Block index of the node reached by following `names` (from a root) in this file.
    auto findByPath = [&](const std::vector<std::string>& names, size_t count) -> int32_t {
        std::vector<int32_t> level(nif.roots().begin(), nif.roots().end());
        int32_t found = -1;
        for (size_t d = 0; d < count; ++d) {
            found = -1;
            for (int32_t r : level) {
                const NiObject* o = nif.block(r);
                if (o && isBoneNode(o->type) && static_cast<const NiAVObject*>(o)->name == names[d]) { found = r; break; }
            }
            if (found < 0) return -1;
            level = static_cast<const NiNode*>(nif.block(found))->children;
        }
        return found;
    };

    std::vector<MeshPart> extracted = extractMeshes(nif, eo);
    if (!opts.shapePrefix.empty()) {
        const std::string pre = lower(opts.shapePrefix);
        auto matches = [&](const MeshPart& m) { return lower(m.name).rfind(pre, 0) == 0; };
        bool any = false;
        for (const auto& m : extracted) any = any || matches(m);
        if (any) std::erase_if(extracted, [&](const MeshPart& m) { return !matches(m); });
    }
    for (MeshPart& part : extracted) {
        if (part.editorMarker) continue;
        Pending p;
        p.source = source;
        p.mirrorX = opts.mirrorX;
        if (part.skinned) {
            for (const std::string& bn : part.skin.boneNames) {
                const int b = lookup.findBone(bn);
                if (b < 0) warnings_.push_back(source + ": " + part.name + ": skin bone not in skeleton: " + bn);
                p.skinBones.push_back(b);
            }
        } else if (!opts.attachBone.empty()) {
            p.attachBone = lookup.findBone(opts.attachBone);
            if (p.attachBone < 0) {
                warnings_.push_back(source + ": attach bone not in skeleton: " + opts.attachBone);
                continue;
            }
            p.attachLocal = part.toRoot;
        } else {
            // Deepest ancestor whose name is a bone.
            const auto names = splitPath(part.path);
            for (size_t d = names.size() > 0 ? names.size() - 1 : 0; d > 0; --d) {
                const int b = lookup.findBone(names[d - 1]);
                if (b < 0) continue;
                const int32_t blk = findByPath(names, d);
                if (blk < 0) continue;
                p.attachBone = b;
                p.attachLocal = world[size_t(blk)].inverse() * part.toRoot;
                break;
            }
            if (p.attachBone < 0) {
                if (bones_.empty()) continue;
                p.attachBone = 0;  // fall back to the first root
                p.attachLocal = part.toRoot;
                warnings_.push_back(source + ": " + part.name + ": no ancestor bone, attached to root");
            }
        }
        p.part = std::move(part);
        pending_.push_back(std::move(p));
    }
}

void SkinnedModelBuilder::addParts(std::vector<MeshPart> parts, const AddOptions& opts, const std::string& source) {
    SkinnedModel lookup;
    lookup.bones = bones_;
    const int bone = lookup.findBone(opts.attachBone);
    if (bone < 0) { warnings_.push_back(source + ": attach bone not in skeleton: " + opts.attachBone); return; }
    for (MeshPart& part : parts) {
        Pending p;
        p.source = source;
        p.mirrorX = opts.mirrorX;
        p.attachBone = bone;
        p.attachLocal = part.toRoot;
        p.part = std::move(part);
        pending_.push_back(std::move(p));
    }
}

SkinnedModel SkinnedModelBuilder::build(std::vector<std::string>* warnings) const {
    SkinnedModel m;
    m.bones = bones_;
    const size_t nb = m.bones.size();

    // bone → list of (pending index, skin bone index) using it.
    std::vector<std::vector<std::pair<size_t, size_t>>> users(nb);
    for (size_t i = 0; i < pending_.size(); ++i)
        for (size_t s = 0; s < pending_[i].skinBones.size(); ++s)
            if (int b = pending_[i].skinBones[s]; b >= 0) users[size_t(b)].push_back({i, s});

    // Skin frame per pending part (root space ← skin space), established lazily (spec §11.2).
    std::vector<Transform> frame(pending_.size());
    std::vector<uint8_t> hasFrame(pending_.size(), 0);
    for (size_t b = 0; b < nb; ++b) {  // parents precede children
        SkelBone& bone = m.bones[b];
        const Transform chain = bone.parent >= 0 ? m.bones[size_t(bone.parent)].refPose * bone.local : bone.local;
        bool set = false;
        for (auto [pi, s] : users[b])
            if (hasFrame[pi]) {
                bone.refPose = frame[pi] * pending_[pi].part.skin.boneFromMesh[s].inverse();
                bone.fromSkin = set = true;
                break;
            }
        if (!set) bone.refPose = chain;
        // Skins first touching this bone take their frame from it.
        for (auto [pi, s] : users[b])
            if (!hasFrame[pi]) {
                frame[pi] = bone.refPose * pending_[pi].part.skin.boneFromMesh[s];
                hasFrame[pi] = 1;
                bone.fromSkin = true;
            }
    }

    for (size_t i = 0; i < pending_.size(); ++i) {
        const Pending& p = pending_[i];
        ModelPart out;
        out.mesh = p.part;
        out.source = p.source;
        const size_t nv = p.part.positions.size();
        out.weights.resize(nv);
        if (p.part.skinned) {
            out.mesh.talk = out.mesh.blink = {};  // no file has a face on a skin
            std::vector<Transform> skinToRoot(p.skinBones.size());
            for (size_t s = 0; s < p.skinBones.size(); ++s)
                if (p.skinBones[s] >= 0)
                    skinToRoot[s] = m.bones[size_t(p.skinBones[s])].refPose * p.part.skin.boneFromMesh[s];
            for (size_t v = 0; v < nv; ++v) {
                Vec3 pos{}, nrm{};
                float total = 0;
                for (auto [s, w] : p.part.skin.vertexWeights[v]) {
                    if (s >= p.skinBones.size() || p.skinBones[s] < 0 || w <= 0) continue;
                    const Vec3 q = skinToRoot[s].apply(p.part.positions[v]);
                    for (int k = 0; k < 3; ++k) pos[k] += w * q[k];
                    if (v < p.part.normals.size()) {
                        const Vec3 n = skinToRoot[s].applyRotation(p.part.normals[v]);
                        for (int k = 0; k < 3; ++k) nrm[k] += w * n[k];
                    }
                    out.weights[v].push_back({uint16_t(p.skinBones[s]), w});
                    total += w;
                }
                if (total <= 0) {  // unweighted vertex: keep it rigid on the skin's frame
                    const int root = 0;
                    pos = (hasFrame[i] ? frame[i] : Transform{}).apply(p.part.positions[v]);
                    out.weights[v] = {{uint16_t(root), 1.0f}};
                } else {
                    for (int k = 0; k < 3; ++k) pos[k] /= total;
                    for (auto& w : out.weights[v]) w.second /= total;
                }
                out.mesh.positions[v] = pos;
                if (v < out.mesh.normals.size()) {
                    const float len = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
                    if (len > 0) out.mesh.normals[v] = {nrm[0] / len, nrm[1] / len, nrm[2] / len};
                }
            }
        } else {
            const Transform& at = m.bones[size_t(p.attachBone)].refPose;
            for (size_t v = 0; v < nv; ++v) {
                Vec3 q = p.attachLocal.apply(p.part.positions[v]);
                if (p.mirrorX) q = mirror(q);
                out.mesh.positions[v] = at.apply(q);
                if (v < out.mesh.normals.size()) {
                    Vec3 n = p.attachLocal.applyRotation(p.part.normals[v]);
                    if (p.mirrorX) n = mirror(n);
                    out.mesh.normals[v] = at.applyRotation(n);
                }
                if (v < out.mesh.tangents.size()) {
                    const Vec4& s = p.part.tangents[v];
                    Vec3 n = p.attachLocal.applyRotation({s[0], s[1], s[2]});
                    if (p.mirrorX) n = mirror(n);
                    n = at.applyRotation(n);
                    out.mesh.tangents[v] = {n[0], n[1], n[2], p.mirrorX ? -s[3] : s[3]};
                }
                out.weights[v] = {{uint16_t(p.attachBone), 1.0f}};
            }
            // What moves in a face turns and grows with it.
            for (MeshPart::Shape* f : {&out.mesh.talk, &out.mesh.blink}) {
                const auto turn = [&](Vec3& d, float grow) {
                    Vec3 q = p.attachLocal.applyRotation(d);
                    if (p.mirrorX) q = mirror(q);
                    q = at.applyRotation(q);
                    d = {q[0] * grow, q[1] * grow, q[2] * grow};
                };
                for (Vec3& d : f->moves) turn(d, p.attachLocal.scale * at.scale);
                for (Vec3& d : f->normals) turn(d, 1.0f);
            }
            // A mirror reverses handedness: swap two indices to keep front faces counter-clockwise.
            if (p.mirrorX)
                for (auto& t : out.mesh.triangles) std::swap(t[1], t[2]);
        }
        out.mesh.toRoot = Transform{};
        out.mesh.baked = true;
        out.mesh.skinned = false;
        out.mesh.skin = {};
        m.parts.push_back(std::move(out));
    }
    if (warnings) *warnings = warnings_;
    return m;
}

}  // namespace ash::nif

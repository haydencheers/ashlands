#include "ash/nif/NifSkeleton.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>

namespace ash::nif {

namespace {
// "Bip01 L Hand" for "Bip01 R Hand", and the other way round.
std::string otherSide(std::string name) {
    for (size_t i = 0; i + 2 < name.size(); ++i)
        if (name[i] == ' ' && name[i + 2] == ' ' && (name[i + 1] == 'L' || name[i + 1] == 'R')) { name[i + 1] = name[i + 1] == 'L' ? 'R' : 'L'; break; }
    return name;
}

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
        for (int32_t c = node->controller, guard = 0; c != kNullRef && guard < 16; ++guard) {
            const auto* t = nif.get<NiTimeController>(c);
            if (!t) break;
            if (t->type == BlockType::NiVisController && (t->flags & 8))
                if (const auto* d = nif.get<NiVisData>(static_cast<const NiSingleDataController*>(t)->data)) b.shown = d->keys;
            c = t->next;
        }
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
    const std::string pre = lower(opts.shapePrefix);
    const auto matches = [&](const MeshPart& m) { return lower(m.name).rfind(pre, 0) == 0; };
    const bool slots = !pre.empty() && std::any_of(parts.begin(), parts.end(), [&](const MeshPart& m) { return m.skinned && matches(m); });
    for (MeshPart& part : parts) {
        if (slots && !matches(part)) continue;
        Pending p;
        p.source = source;
        p.mirrorX = opts.mirrorX;
        p.attachBone = bone;
        for (const std::string& name : part.skin.boneNames) p.skinBones.push_back(lookup.findBone(part.skin.hung && opts.mirrorX ? otherSide(name) : name));
        p.attachLocal = part.toRoot;
        p.part = std::move(part);
        pending_.push_back(std::move(p));
    }
}

bool bindLike(MeshPart& part, const std::vector<MeshPart>& original, std::string& err) {
    std::vector<const MeshPart*> bend, like;
    for (const MeshPart& m : original) if (m.skinned && !m.hidden) bend.push_back(&m);
    for (const MeshPart* m : bend) if (!part.name.empty() && lower(m->name).rfind(lower(part.name), 0) == 0) like.push_back(m);
    MeshSkin& skin = part.skin;
    skin.boneFromMesh.assign(skin.boneNames.size(), Transform{});
    skin.loose.assign(skin.boneNames.size(), 1);
    part.skinned = true;
    if (bend.empty()) { skin.hung = true; return true; }
    if (like.empty() && bend.size() == 1) like = bend;
    if (like.empty()) { err = "the original has no shape named '" + part.name + "'"; return false; }
    skin.skinFromRoot = like[0]->skin.skinFromRoot;
    // The shapes of one slot stand in one space when a bone they share rests in the same place in both.
    const auto same = [](const Transform& a, const Transform& b) {
        for (int k = 0; k < 3; ++k) if (std::fabs(a.translation[k] - b.translation[k]) > 0.05f) return false;
        for (int k = 0; k < 9; ++k) if (std::fabs(a.rotation[k] - b.rotation[k]) > 0.01f) return false;
        return true;
    };
    const auto shares = [&](const MeshPart& m) {
        for (size_t a = 0; a < m.skin.boneNames.size(); ++a)
            for (size_t b = 0; b < like[0]->skin.boneNames.size(); ++b)
                if (lower(m.skin.boneNames[a]) == lower(like[0]->skin.boneNames[b])) return same(m.skin.boneFromMesh[a], like[0]->skin.boneFromMesh[b]);
        return false;
    };
    bool any = false;
    for (const MeshPart* m : like) {
        if (m != like[0] && !shares(*m)) continue;
        for (size_t b = 0; b < skin.boneNames.size(); ++b)
            for (size_t o = 0; o < m->skin.boneNames.size() && skin.loose[b]; ++o)
                if (lower(skin.boneNames[b]) == lower(m->skin.boneNames[o])) {
                    skin.boneFromMesh[b] = m->skin.boneFromMesh[o];
                    skin.loose[b] = 0;
                    any = true;
                }
    }
    if (!any) { err = "none of its bones is one the original bends with"; return false; }
    return true;
}

SkinnedModel SkinnedModelBuilder::build(std::vector<std::string>* warnings) const {
    SkinnedModel m;
    m.bones = bones_;
    const size_t nb = m.bones.size();

    // bone → list of (pending index, skin bone index) using it.
    std::vector<std::vector<std::pair<size_t, size_t>>> users(nb);
    for (size_t i = 0; i < pending_.size(); ++i)
        for (size_t s = 0; s < pending_[i].skinBones.size(); ++s)
            if (int b = pending_[i].skinBones[s]; b >= 0 && !(s < pending_[i].part.skin.loose.size() && pending_[i].part.skin.loose[s])) users[size_t(b)].push_back({i, s});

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
        if (p.part.skinned && !p.part.skin.hung) {
            out.mesh.talk = out.mesh.blink = {};  // no file has a face on a skin
            for (MeshPart::Bend& f : out.mesh.bends) f.moves.resize(nv);
            std::vector<Transform> skinToRoot(p.skinBones.size());
            for (size_t s = 0; s < p.skinBones.size(); ++s)
                if (s < p.part.skin.loose.size() && p.part.skin.loose[s]) skinToRoot[s] = frame[i];
                else if (p.skinBones[s] >= 0)
                    skinToRoot[s] = m.bones[size_t(p.skinBones[s])].refPose * p.part.skin.boneFromMesh[s];
            for (size_t v = 0; v < nv; ++v) {
                Vec3 pos{}, nrm{}, tan{};
                float total = 0;
                for (auto [s, w] : p.part.skin.vertexWeights[v]) {
                    if (s >= p.skinBones.size() || p.skinBones[s] < 0 || w <= 0) continue;
                    const Vec3 q = skinToRoot[s].apply(p.part.positions[v]);
                    for (int k = 0; k < 3; ++k) pos[k] += w * q[k];
                    if (v < p.part.normals.size()) {
                        const Vec3 n = skinToRoot[s].applyRotation(p.part.normals[v]);
                        for (int k = 0; k < 3; ++k) nrm[k] += w * n[k];
                    }
                    if (v < p.part.tangents.size()) {
                        const Vec3 n = skinToRoot[s].applyRotation({p.part.tangents[v][0], p.part.tangents[v][1], p.part.tangents[v][2]});
                        for (int k = 0; k < 3; ++k) tan[k] += w * n[k];
                    }
                    out.weights[v].push_back({uint16_t(p.skinBones[s]), w});
                    total += w;
                }
                for (size_t b = 0; b < out.mesh.bends.size(); ++b) {  // a jaw on a skin goes with the bones of its vertex
                    Vec3 sum{};
                    for (auto [s, w] : p.part.skin.vertexWeights[v]) {
                        if (s >= p.skinBones.size() || p.skinBones[s] < 0 || w <= 0 || total <= 0) continue;
                        const Vec3 q = skinToRoot[s].applyRotation(p.part.bends[b].moves[v]);
                        for (int k = 0; k < 3; ++k) sum[k] += w / total * skinToRoot[s].scale * q[k];
                    }
                    out.mesh.bends[b].moves[v] = sum;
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
                if (v < out.mesh.tangents.size())
                    if (const float len = std::sqrt(tan[0] * tan[0] + tan[1] * tan[1] + tan[2] * tan[2]); len > 0)
                        out.mesh.tangents[v] = {tan[0] / len, tan[1] / len, tan[2] / len, p.part.tangents[v][3]};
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
                if (p.part.skinned && v < p.part.skin.vertexWeights.size()) {  // rigid in the original, bending here: it stands the same, but goes with several bones
                    std::vector<std::pair<uint16_t, float>> own;
                    for (const auto& [s, w] : p.part.skin.vertexWeights[v])
                        if (s < p.skinBones.size() && p.skinBones[s] >= 0 && w > 0) own.push_back({uint16_t(p.skinBones[s]), w});
                    if (!own.empty()) out.weights[v] = std::move(own);
                }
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
            for (MeshPart::Bend& f : out.mesh.bends)
                for (Vec3& d : f.moves) {
                    Vec3 q = p.attachLocal.applyRotation(d);
                    if (p.mirrorX) q = mirror(q);
                    q = at.applyRotation(q);
                    const float grow = p.attachLocal.scale * at.scale;
                    d = {q[0] * grow, q[1] * grow, q[2] * grow};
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

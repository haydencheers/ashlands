#include "ash/nif/NifBending.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ash::nif {

namespace {
bool bendIsNode(BlockType t) {
    return t == BlockType::NiNode || t == BlockType::RootCollisionNode || t == BlockType::NiBSAnimationNode || t == BlockType::NiBSParticleNode ||
           t == BlockType::NiBillboardNode || t == BlockType::AvoidNode;
}
bool bendIsPlaced(BlockType t) { return bendIsNode(t) || t == BlockType::NiTriShape; }

struct BendNode {
    int32_t block;
    int parent;  // in the list, before it
    Moving::Node moves;
};

// The shapes a shape turns into, by the time line.
struct BendMorph {
    const NiMorphData* data = nullptr;
    bool cycles = false;
    float start = 0, stop = 0, frequency = 1, phase = 0;
};

BendMorph bendMorph(const NifFile& nif, const NiAVObject& av, size_t points, bool clips) {
    for (int32_t c = av.controller; c != kNullRef;) {
        const auto* t = nif.get<NiTimeController>(c);
        if (!t) break;
        c = t->next;
        const bool cycles = ((t->flags >> 1) & 3) != 2;
        if (t->type != BlockType::NiGeomMorpherController || !(t->flags & 8) || t->stopTime - t->startTime <= 0.05f || !(cycles || clips)) continue;
        const auto* d = nif.get<NiMorphData>(static_cast<const NiSingleDataController*>(t)->data);
        if (!d) continue;
        for (size_t m = 1; m < d->morphs.size(); ++m)
            if (d->morphs[m].keys.keys.size() > 1 && d->morphs[m].vertices.size() == points) return {d, cycles, t->startTime, t->stopTime, t->frequency, t->phase};
    }
    return {};
}

float bendTime(bool cycles, float start, float stop, float frequency, float phase, float clip, float clock) {
    if (!cycles) return clip;
    return start + float(std::fmod(double(clock) * frequency + phase, double(stop) - start));
}
}  // namespace

const AnimClip* Bending::findClip(const std::string& name) const {
    for (const AnimClip& c : clips)
        if (c.name.size() == name.size() && std::equal(name.begin(), name.end(), c.name.begin(), [](char a, char b) { return std::tolower(uint8_t(a)) == std::tolower(uint8_t(b)); })) return &c;
    return nullptr;
}

float Bending::furthest(float time) const {
    if (!any() || length <= 0) return 0;
    const size_t row = size_t(std::clamp((time - start) / length * float(frames - 1) + 0.5f, 0.f, float(frames - 1)));
    return row < reach.size() ? reach[row] : 0;
}

Bending bendingParts(const NifFile& nif, const std::vector<MeshPart>& parts, const ExtractOptions& opts, float framesPerSecond, int mostFrames, bool held) {
    Bending out, none;
    namedClips(nif, out.clips, out.sounds);
    const bool clips = held || !out.clips.empty();

    // Every node and shape with what moves it, parents first.
    std::vector<BendNode> nodes;
    std::vector<int> nodeAt(nif.blocks().size(), -1);
    const auto add = [&](int32_t block, int parent, bool root) {
        if (block < 0 || size_t(block) >= nodeAt.size() || !nif.block(block) || !bendIsPlaced(nif.block(block)->type) || nodeAt[size_t(block)] >= 0) return;
        const auto& av = *static_cast<const NiAVObject*>(nif.block(block));
        BendNode n{block, parent, {}};
        if (!(root && opts.ignoreRootNodeTransform && bendIsNode(nif.block(block)->type))) {
            n.moves.rest = Transform::fromAV(av, opts.convention);
            readTrack(nif, av, clips, n.moves);
        }
        nodeAt[size_t(block)] = int(nodes.size());
        nodes.push_back(std::move(n));
    };
    for (int32_t r : nif.roots()) add(r, -1, true);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (bendIsNode(nif.block(nodes[i].block)->type)) {
            const std::vector<int32_t> children = static_cast<const NiNode*>(nif.block(nodes[i].block))->children;
            for (int32_t c : children) add(c, int(i), false);
        }
    std::vector<uint8_t> moves(nodes.size(), 0);
    for (size_t i = 0; i < nodes.size(); ++i) moves[i] = !nodes[i].moves.track.empty() || (nodes[i].parent >= 0 && moves[size_t(nodes[i].parent)]);

    // What is drawn, and whether any of it bends.
    std::vector<BendMorph> morphs(parts.size());
    out.firstOf.assign(parts.size(), -1);
    bool bends = false, playsClips = false;
    float longest = 0;
    const auto took = [&](bool cycles, float start, float stop, float frequency) {
        if (cycles && frequency > 0) longest = std::max(longest, (stop - start) / frequency);
        else playsClips = true;
        if (held) longest = std::max(longest, stop);
    };
    for (size_t p = 0; p < parts.size(); ++p) {
        const MeshPart& part = parts[p];
        if (part.collision || part.hidden || part.triangles.empty() || part.block < 0 || nodeAt[size_t(part.block)] < 0) continue;
        out.firstOf[p] = out.points;
        out.points += int(part.positions.size());
        const auto& shape = *static_cast<const NiGeometry*>(nif.block(part.block));
        morphs[p] = bendMorph(nif, shape, part.positions.size(), clips);
        bends = bends || morphs[p].data;
        if (morphs[p].data) took(morphs[p].cycles, morphs[p].start, morphs[p].stop, morphs[p].frequency);
        if (const auto* si = nif.get<NiSkinInstance>(shape.skin); si && !part.skin.vertexWeights.empty())
            for (int32_t b : si->bones)
                if (b >= 0 && nodeAt[size_t(b)] >= 0 && moves[size_t(nodeAt[size_t(b)])]) bends = true;
    }
    if (!bends || !out.points) return none;
    for (const BendNode& n : nodes)
        if (!n.moves.track.empty()) took(n.moves.cycles, n.moves.track.startTime, n.moves.track.stopTime, n.moves.frequency);
    if (held) {
        out.length = longest;
    } else if (playsClips && clips) {
        float from = 1e9f, to = -1e9f;
        for (const AnimClip& c : out.clips) { from = std::min(from, c.start); to = std::max(to, c.stop); }
        out.start = from;
        out.length = to - from;
    } else {
        out.cycles = true;
        out.length = longest;
    }
    if (out.length <= 0.05f) return none;
    out.frames = std::clamp(int(std::ceil(out.length * framesPerSecond)) + 1, 2, mostFrames);
    out.moves.resize(size_t(out.frames) * size_t(out.points));
    out.normals.resize(out.moves.size());

    std::vector<Transform> now(nodes.size());
    std::vector<Vec3> points;
    for (int f = 0; f < out.frames; ++f) {
        const float gone = out.length * float(f) / float(out.frames - 1), clip = out.start + gone;
        for (size_t i = 0; i < nodes.size(); ++i) {
            const Moving::Node& m = nodes[i].moves;
            Transform here = m.rest;
            if (!m.track.empty()) here = sampleTrack(m.track, bendTime(m.cycles, m.track.startTime, m.track.stopTime, m.frequency, m.phase, clip, gone), m.rest);
            now[i] = nodes[i].parent >= 0 ? now[size_t(nodes[i].parent)] * here : here;
        }
        for (size_t p = 0; p < parts.size(); ++p) {
            if (out.firstOf[p] < 0) continue;
            const MeshPart& part = parts[p];
            const auto& shape = *static_cast<const NiGeometry*>(nif.block(part.block));
            const auto* data = nif.get<NiTriShapeData>(shape.data);
            const size_t row = size_t(f) * size_t(out.points) + size_t(out.firstOf[p]), count = part.positions.size();
            const Transform& at = now[size_t(nodeAt[size_t(part.block)])];
            points = data && data->vertices.size() == count ? data->vertices : part.positions;
            const bool normals = data && data->normals.size() == count;
            if (const BendMorph& b = morphs[p]; b.data) {
                const float t = bendTime(b.cycles, b.start, b.stop, b.frequency, b.phase, clip, gone);
                const auto& base = b.data->morphs[0].vertices;
                for (size_t m = 1; m < b.data->morphs.size(); ++m) {
                    const auto& to = b.data->morphs[m];
                    const float w = to.vertices.size() == count ? sampleKeys(to.keys, t, 0) : 0;
                    if (w == 0) continue;
                    const bool whole = !b.data->relativeTargets && base.size() == count;
                    for (size_t v = 0; v < count; ++v)
                        for (size_t k = 0; k < 3; ++k) points[v][k] += w * (to.vertices[v][k] - (whole ? base[v][k] : 0));
                }
            }
            const auto* si = part.skin.vertexWeights.size() == count ? nif.get<NiSkinInstance>(shape.skin) : nullptr;
            std::vector<Transform> pose;
            if (si)
                for (size_t b = 0; b < si->bones.size(); ++b) {
                    const int n = si->bones[b] >= 0 ? nodeAt[size_t(si->bones[b])] : -1;
                    pose.push_back(n >= 0 ? now[size_t(n)] * part.skin.boneFromMesh[b] : at);
                }
            for (size_t v = 0; v < count; ++v) {
                Vec3 to{}, up{};
                float sum = 0;
                if (si)
                    for (const auto& [b, w] : part.skin.vertexWeights[v]) {
                        const Vec3 q = pose[b].apply(points[v]), r = normals ? pose[b].applyRotation(data->normals[v]) : Vec3{};
                        for (size_t k = 0; k < 3; ++k) { to[k] += w * q[k]; up[k] += w * r[k]; }
                        sum += w;
                    }
                if (sum > 0) for (float& k : to) k /= sum;
                else {
                    to = at.apply(points[v]);
                    if (normals) up = at.applyRotation(data->normals[v]);
                }
                const float len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
                if (len > 0) for (float& k : up) k /= len;
                else up = v < part.normals.size() ? part.normals[v] : Vec3{0, 0, 1};
                for (size_t k = 0; k < 3; ++k) out.moves[row + v][k] = to[k] - part.positions[v][k];
                out.normals[row + v] = up;
            }
        }
        if (held)
            for (size_t i = 0; i < nodes.size(); ++i)
                if (static_cast<const NiObjectNET*>(nif.block(nodes[i].block))->name == "ArrowBone") { out.perch.push_back(now[i]); break; }
        float most = 0;
        for (size_t p = 0; p < size_t(out.points); ++p) {
            const Vec3& m = out.moves[size_t(f) * size_t(out.points) + p];
            most = std::max(most, m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
        }
        out.reach.push_back(std::sqrt(most));
    }
    return out;
}

}  // namespace ash::nif

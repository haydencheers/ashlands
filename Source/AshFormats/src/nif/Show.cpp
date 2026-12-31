#include "ash/nif/Show.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "ash/nif/NifAnimation.h"
#include "ash/nif/Particles.h"

namespace ash::nif {

namespace {

bool showHolds(BlockType t) {
    switch (t) {
        case BlockType::NiNode: case BlockType::NiBSAnimationNode: case BlockType::NiBSParticleNode: case BlockType::NiBillboardNode:
        case BlockType::NiSwitchNode: case BlockType::NiLODNode: case BlockType::NiCollisionSwitch: case BlockType::NiSortAdjustNode: return true;
        default: return false;
    }
}

float showDice(uint32_t& seed) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return float(seed & 0xffffff) / float(0x1000000);
}

// The scene as a list: each block's parent, how it stands and how it moves.
struct Stage {
    struct Place { int32_t parent = -1; Transform rest; AnimTrack track; bool moves = false, round = false, faces = false; };
    const NifFile& nif;
    std::vector<Place> places;

    explicit Stage(const NifFile& n) : nif(n), places(n.blocks().size()) {
        std::vector<uint8_t> seen(n.blocks().size(), 0);
        std::function<void(int32_t, int32_t)> walk = [&](int32_t ref, int32_t parent) {
            const NiObject* o = n.block(ref);
            if (!o || seen[size_t(ref)]) return;
            const bool holds = showHolds(o->type);
            if (!holds && o->type != BlockType::NiTriShape && o->type != BlockType::NiRotatingParticles && o->type != BlockType::NiAutoNormalParticles) return;
            seen[size_t(ref)] = 1;
            const auto* av = static_cast<const NiAVObject*>(o);
            Place& p = places[size_t(ref)];
            p.parent = parent;
            p.rest = Transform::fromAV(*av, MatrixConvention::AsStored);
            p.faces = o->type == BlockType::NiBillboardNode;
            for (int32_t at = av->controller, guard = 0; guard < 16; ++guard) {
                const NiObject* c = n.block(at);
                if (!c) break;
                const auto* t = static_cast<const NiTimeController*>(c);
                if (c->type == BlockType::NiKeyframeController && !p.moves)
                    if (const NiObject* d = n.block(static_cast<const NiSingleDataController*>(c)->data); d && d->type == BlockType::NiKeyframeData) {
                        const auto* k = static_cast<const NiKeyframeData*>(d);
                        p.track.rotationType = k->rotationType;
                        p.track.rotations = k->rotations;
                        p.track.translations = k->translations;
                        p.track.scales = k->scales;
                        p.track.startTime = t->startTime;
                        p.track.stopTime = t->stopTime;
                        p.moves = !p.track.empty();
                        p.round = ((t->flags >> 1) & 3) == 0;
                    }
                at = t->next;
            }
            if (holds) for (int32_t child : static_cast<const NiNode*>(o)->children) walk(child, ref);
        };
        for (int32_t root : n.roots()) walk(root, -1);
    }

    Transform at(int32_t ref, float t) const {
        Transform out;
        for (int guard = 0; ref >= 0 && guard < 64; ref = places[size_t(ref)].parent, ++guard) {
            const Place& p = places[size_t(ref)];
            if (p.parent < 0 && showHolds(nif.block(ref)->type)) break;  // the model's own place is the player's to choose
            float when = t;
            const float whole = p.track.stopTime - p.track.startTime;
            if (p.moves && whole > 0.01f) when = p.round ? p.track.startTime + std::fmod(t, whole) : std::clamp(t, p.track.startTime, p.track.stopTime);
            out = (p.moves ? sampleTrack(p.track, when, p.rest) : p.rest) * out;
        }
        return out;
    }
    template <class Fn>
    bool any(int32_t ref, Fn fn) const {
        for (int guard = 0; ref >= 0 && guard < 64; ref = places[size_t(ref)].parent, ++guard) if (fn(places[size_t(ref)])) return true;
        return false;
    }
};

float showValue(const KeyGroup<float>& g, float t) {
    if (g.keys.empty()) return 1.f;
    if (t <= g.keys.front().time) return g.keys.front().value;
    for (size_t i = 1; i < g.keys.size(); ++i) {
        const auto &a = g.keys[i - 1], &b = g.keys[i];
        if (t <= b.time) return b.time > a.time ? a.value + (b.value - a.value) * (t - a.time) / (b.time - a.time) : b.value;
    }
    return g.keys.back().value;
}

float showSize(const Vec3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

}  // namespace

Show extractShow(const NifFile& nif, int most) {
    Show out;
    float last = 0;
    for (const auto& b : nif.blocks())
        switch (b->type) {
            case BlockType::NiKeyframeController: case BlockType::NiParticleSystemController: case BlockType::NiBSPArrayController:
            case BlockType::NiAlphaController: case BlockType::NiUVController:
                last = std::max(last, static_cast<const NiTimeController*>(b.get())->stopTime);
                break;
            default: break;
        }
    out.length = std::clamp(last > 0.05f ? last : 1.f, 0.2f, 6.f);

    const Stage stage(nif);
    uint32_t seed = 0x51f15ee1u;
    const auto about = [&seed]() { return showDice(seed) - 0.5f; };

    ExtractOptions placed;
    placed.ignoreRootNodeTransform = true;
    for (const ParticleSystem& p : extractParticles(nif, placed)) {
        Cloud c;
        c.material = p.material;
        c.adds = p.adds;
        c.colours = p.colours;
        c.pull = p.pull;
        const float begin = std::clamp(p.begin, 0.f, out.length), end = std::clamp(p.end, begin + 0.05f, std::max(out.length, begin + 0.05f)), whole = end - begin;
        // Never more alive at once than the file has room for, and no more in all than asked.
        const float held = float(std::max(1, p.room)) * std::max(1.f, whole / std::max(0.05f, p.life));
        const int n = int(std::clamp(p.rate > 0 ? std::min(p.rate * whole, held) : held, 1.f, float(most)));
        for (int i = 0; i < n; ++i) {
            Mote m;
            m.birth = begin + whole * (float(i) + showDice(seed)) / float(n);
            m.life = std::max(0.05f, p.life + p.lifeRandom * about());
            const Transform from = stage.at(p.from, m.birth);
            const float tilt = p.tilt + 2 * about() * p.tiltSpread, turn = p.turn + 2 * about() * p.turnSpread, fast = p.speed + p.speedRandom * about();
            const Vec3 way = from.applyRotation({std::sin(tilt) * std::cos(turn), std::sin(tilt) * std::sin(turn), std::cos(tilt)});
            m.at = from.apply({p.box[0] * about(), p.box[1] * about(), p.box[2] * about()});
            m.speed = {way[0] * fast, way[1] * fast, way[2] * fast};
            m.size = p.size;
            m.grow = std::min(p.grow, m.life * 0.5f);
            m.fade = std::min(p.fade, m.life);
            c.motes.push_back(m);
        }
        out.clouds.push_back(std::move(c));
    }

    placed.bakeTransforms = false;
    const int steps = std::max(1, int(std::ceil(out.length * kShowRate)));
    for (const MeshPart& part : extractMeshes(nif, placed)) {
        if (part.skinned || part.hidden || part.collision || part.triangles.empty() || part.material.baseTexture.empty()) continue;
        Shell s;
        s.part = part;
        s.faces = stage.any(part.block, [](const Stage::Place& p) { return p.faces; });
        const bool moves = stage.any(part.block, [](const Stage::Place& p) { return p.moves; });
        for (int i = 0; i <= (moves ? steps : 0); ++i) s.way.push_back(stage.at(part.block, float(i) / kShowRate));
        // The picture's slide and its coming and going, from the shape and its properties.
        const auto* shape = static_cast<const NiAVObject*>(nif.block(part.block));
        std::vector<int32_t> chains{shape->controller};
        for (int32_t p : shape->properties) if (const NiObject* o = nif.block(p)) chains.push_back(static_cast<const NiObjectNET*>(o)->controller);
        for (int32_t at : chains)
            for (int guard = 0; guard < 16; ++guard) {
                const NiObject* o = nif.block(at);
                if (!o) break;
                if (o->type == BlockType::NiUVController) {
                    if (const NiObject* d = nif.block(static_cast<const NiSingleDataController*>(o)->data); d && d->type == BlockType::NiUVData)
                        for (int k = 0; k < 2; ++k) {
                            const auto& keys = static_cast<const NiUVData*>(d)->groups[size_t(k)].keys;
                            if (keys.size() < 2 || keys.back().time - keys.front().time < 0.01f) continue;
                            (k ? s.slideV : s.slideU) = (keys.back().value - keys.front().value) / (keys.back().time - keys.front().time);
                        }
                } else if (o->type == BlockType::NiAlphaController && s.alpha.empty()) {
                    if (const NiObject* d = nif.block(static_cast<const NiSingleDataController*>(o)->data); d && d->type == BlockType::NiFloatData)
                        for (int i = 0; i <= steps; ++i) s.alpha.push_back(std::clamp(showValue(static_cast<const NiFloatData*>(d)->keys, float(i) / kShowRate), 0.f, 1.f));
                }
                at = static_cast<const NiTimeController*>(o)->next;
            }
        // Some shapes are as small as a grain and swell a million times: they are kept at their largest.
        float widest = 0, half = 0;
        for (const Transform& t : s.way) widest = std::max(widest, std::abs(t.scale));
        if (!(widest > 0) || !std::isfinite(widest)) continue;
        for (Vec3& v : s.part.positions) { for (float& x : v) x *= widest; half = std::max(half, showSize(v)); }
        for (Transform& t : s.way) t.scale /= widest;
        if (!(half > 0.5f)) continue;
        if (half > 1500.f) {  // none of ours is larger than a house: what is, is meant to fill the view
            for (Vec3& v : s.part.positions) for (float& x : v) x *= 1500.f / half;
            half = 1500.f;
        }

        const bool additive = part.material.hasAlphaProperty && (part.material.alphaFlags & 1) && ((part.material.alphaFlags >> 5) & 15) == 0;
        if (part.triangles.size() == 2 && moves && additive) {
            // A flat square that swells and shrinks: a mote for each time it does.
            Cloud c;
            c.material = part.material;
            c.adds = c.flash = true;
            const float side = half / 1.4142f;
            for (size_t i = 0; i < s.way.size();) {
                if (s.way[i].scale < 0.03f) { ++i; continue; }
                size_t to = i, top = i;
                for (; to < s.way.size() && s.way[to].scale >= 0.03f; ++to) if (s.way[to].scale > s.way[top].scale) top = to;
                Mote m;
                m.birth = std::max(0.f, (float(i) - 1.f) / kShowRate);
                m.life = float(to) / kShowRate - m.birth;
                m.size = side * s.way[top].scale;
                m.grow = std::max(0.02f, float(top) / kShowRate - m.birth);
                m.fade = std::max(0.02f, m.life - m.grow);
                const Vec3 &a = s.way[i].translation, &b = s.way[to - 1].translation;
                for (size_t k = 0; k < 3; ++k) m.speed[k] = (b[k] - a[k]) / m.life;
                m.at = a;
                if (m.size > 0.5f) c.motes.push_back(m);
                i = to;
            }
            if (!c.motes.empty()) out.clouds.push_back(std::move(c));
            continue;
        }
        out.shells.push_back(std::move(s));
    }

    for (const Cloud& c : out.clouds)
        for (const Mote& m : c.motes)
            for (float t : {0.f, m.life}) {
                Vec3 v{};
                for (size_t k = 0; k < 3; ++k) v[k] = m.at[k] + m.speed[k] * t;
                out.reach = std::max(out.reach, showSize(v) + m.size);
            }
    for (const Shell& s : out.shells) {
        float half = 0;
        for (const Vec3& v : s.part.positions) half = std::max(half, showSize(v));
        for (const Transform& t : s.way) out.reach = std::max(out.reach, showSize(t.translation) + half * std::abs(t.scale));
    }
    return out;
}

}  // namespace ash::nif

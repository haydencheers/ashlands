#include "ash/nif/Particles.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>

namespace ash::nif {

namespace {

bool isParticles(BlockType t) { return t == BlockType::NiRotatingParticles || t == BlockType::NiAutoNormalParticles; }
bool holds(BlockType t) {
    switch (t) {
        case BlockType::NiNode: case BlockType::RootCollisionNode: case BlockType::NiBSAnimationNode:
        case BlockType::NiBSParticleNode: case BlockType::NiBillboardNode: return true;
        default: return false;
    }
}
bool places(BlockType t) { return holds(t) || t == BlockType::AvoidNode || t == BlockType::NiTriShape || isParticles(t); }

// (The game is built without run-time type information: blocks are told apart by their type.)
template <class T>
const T* as(const NiObject* o, BlockType type) { return o && o->type == type ? static_cast<const T*>(o) : nullptr; }

Vec4 colourAt(const KeyGroup<Vec4>& g, float t) {
    if (g.keys.empty()) return {1, 1, 1, 1};
    if (t <= g.keys.front().time) return g.keys.front().value;
    for (size_t i = 1; i < g.keys.size(); ++i) {
        const auto &a = g.keys[i - 1], &b = g.keys[i];
        if (t > b.time) continue;
        const float s = b.time > a.time ? (t - a.time) / (b.time - a.time) : 1.f;
        Vec4 v{};
        for (size_t c = 0; c < 4; ++c) v[c] = a.value[c] + (b.value[c] - a.value[c]) * s;
        return v;
    }
    return g.keys.back().value;
}

float spread(uint32_t& seed) {  // 0 to 1
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return float(seed & 0xffffff) / float(0x1000000);
}

}  // namespace

std::vector<ParticleSystem> extractParticles(const NifFile& nif, const ExtractOptions& options) {
    std::vector<ParticleSystem> out;
    std::vector<uint8_t> visited(nif.blocks().size(), 0);
    std::vector<Transform> stands(nif.blocks().size());
    struct Found { int32_t shape; std::map<BlockType, const NiProperty*> props; };
    std::vector<Found> found;
    std::function<void(int32_t, const Transform&, std::map<BlockType, const NiProperty*>, bool)> walk =
        [&](int32_t ref, const Transform& parent, std::map<BlockType, const NiProperty*> props, bool root) {
            const NiObject* o = nif.block(ref);
            if (!o || !places(o->type) || visited[size_t(ref)]) return;
            visited[size_t(ref)] = 1;
            const auto* av = static_cast<const NiAVObject*>(o);
            const Transform world = root && options.ignoreRootNodeTransform && holds(o->type) ? parent : parent * Transform::fromAV(*av, options.convention);
            stands[size_t(ref)] = world;
            if ((av->flags & 0x1) && !options.includeHidden) return;
            for (int32_t p : av->properties)
                if (const NiObject* po = nif.block(p)) props[po->type] = static_cast<const NiProperty*>(po);
            if (holds(o->type)) for (int32_t child : static_cast<const NiNode*>(o)->children) walk(child, world, props, false);
            else if (isParticles(o->type)) found.push_back({ref, props});
        };
    for (int32_t root : nif.roots()) walk(root, Transform{}, {}, true);

    for (const Found& f : found) {
        const auto* shape = static_cast<const NiGeometry*>(nif.block(f.shape));
        const NiParticleSystemController* c = nullptr;
        for (int32_t at = shape->controller, guard = 0; !c && guard < 16; ++guard) {
            const NiObject* o = nif.block(at);  // a controller, as everything in this chain
            if (!o) break;
            if (o->type == BlockType::NiParticleSystemController || o->type == BlockType::NiBSPArrayController) c = static_cast<const NiParticleSystemController*>(o);
            else at = static_cast<const NiTimeController*>(o)->next;
        }
        if (!c || c->particles.empty() || !(c->lifetime > 0)) continue;
        ParticleSystem s;
        const NiObject* from = nif.block(c->emitter);
        s.emitter = from && places(from->type) && visited[size_t(c->emitter)] ? stands[size_t(c->emitter)] : stands[size_t(f.shape)];
        s.life = c->lifetime;
        s.shape = f.shape;
        s.from = from && places(from->type) && visited[size_t(c->emitter)] ? c->emitter : f.shape;
        s.begin = c->emitStart;
        s.end = c->emitStop;
        s.rate = (c->emitFlags & 1) ? 0.f : std::max(0.f, c->emitRate);
        s.room = int(c->particles.size());
        s.lifeRandom = std::min(std::abs(c->lifetimeRandom), c->lifetime * 1.6f);
        // Flag 1: the rate is whatever keeps all of them in the air.
        const float room = float(c->particles.size());
        const float wanted = (c->emitFlags & 1) || !(c->emitRate > 0) ? room : std::ceil(c->emitRate * (s.life + s.lifeRandom * 0.5f));
        s.count = int(std::clamp(wanted, 1.f, std::min(room, 128.f)));
        s.speed = c->speed;
        s.speedRandom = c->speedRandom;
        s.tilt = c->verticalDir;
        s.tiltSpread = c->verticalAngle;
        s.turn = c->horizontalDir;
        s.turnSpread = c->horizontalAngle;
        s.box = c->startRandom;
        s.size = c->size;
        for (int32_t at = c->modifier, guard = 0; guard < 16; ++guard) {
            const NiObject* o = nif.block(at);
            const bool known = o && (o->type == BlockType::NiParticleGrowFade || o->type == BlockType::NiGravity || o->type == BlockType::NiParticleColorModifier ||
                                     o->type == BlockType::NiParticleRotation || o->type == BlockType::NiPlanarCollider);
            if (!known) break;
            const auto* m = static_cast<const NiParticleModifier*>(o);
            if (const auto* g = as<NiParticleGrowFade>(o, BlockType::NiParticleGrowFade)) { s.grow = std::max(0.f, g->grow); s.fade = std::max(0.f, g->fade); }
            else if (const auto* w = as<NiGravity>(o, BlockType::NiGravity)) {
                // A field with a direction. One that pulls to a point (type 1) is left out: few models have it.
                if (w->fieldType == 0) for (size_t k = 0; k < 3; ++k) s.pull[k] += w->force * w->direction[k];
            }
            else if (const auto* colour = as<NiParticleColorModifier>(o, BlockType::NiParticleColorModifier))
                if (const auto* d = as<NiColorData>(nif.block(colour->colorData), BlockType::NiColorData); d && !d->keys.keys.empty()) {
                    // Over its life, whatever length the keys were given.
                    const float end = std::max(d->keys.keys.back().time, 1e-4f);
                    for (size_t k = 0; k < 4; ++k) s.colours[k] = colourAt(d->keys, end * float(k) / 3.f);
                }
            at = m->next;
        }
        MeshMaterial& m = s.material;
        if (auto it = f.props.find(BlockType::NiTexturingProperty); it != f.props.end()) {
            const auto* tex = static_cast<const NiTexturingProperty*>(it->second);
            if (!tex->textures.empty() && tex->textures[0].present)
                if (const auto* src = as<NiSourceTexture>(nif.block(tex->textures[0].source), BlockType::NiSourceTexture)) m.baseTexture = src->fileName;
        }
        if (auto it = f.props.find(BlockType::NiMaterialProperty); it != f.props.end()) {
            const auto* mat = static_cast<const NiMaterialProperty*>(it->second);
            m.diffuse = mat->diffuse;
            m.emissive = mat->emissive;
            m.alpha = mat->alpha;
        }
        if (auto it = f.props.find(BlockType::NiAlphaProperty); it != f.props.end()) {
            const auto* a = static_cast<const NiAlphaProperty*>(it->second);
            m.hasAlphaProperty = true;
            m.alphaFlags = a->flags;
            s.adds = (a->flags & 1) && ((a->flags >> 5) & 15) == 0;  // what is behind is kept whole: destination factor ONE
        }
        if (m.baseTexture.empty() || !(s.size > 0)) continue;
        out.push_back(s);
    }
    return out;
}

std::vector<ParticleStart> particleStarts(const ParticleSystem& s) {
    std::vector<ParticleStart> out;
    uint32_t seed = 0x9e3779b9u;
    const auto about = [&seed]() { return spread(seed) - 0.5f; };
    for (int i = 0; i < s.count; ++i) {
        ParticleStart p;
        const float tilt = s.tilt + 2 * about() * s.tiltSpread, turn = s.turn + 2 * about() * s.turnSpread;
        p.direction = s.emitter.applyRotation({std::sin(tilt) * std::cos(turn), std::sin(tilt) * std::sin(turn), std::cos(tilt)});
        p.at = s.emitter.apply({s.box[0] * about(), s.box[1] * about(), s.box[2] * about()});
        p.speed = s.speed + s.speedRandom * about();
        p.life = std::max(0.05f, s.life + s.lifeRandom * about());
        p.phase = (float(i) + spread(seed)) / float(s.count);  // evenly through time, not in puffs
        out.push_back(p);
    }
    return out;
}

}  // namespace ash::nif

namespace ash::nif {

bool lightPoint(const NifFile& nif, const ExtractOptions& opts, Vec3& out) {
    const std::vector<Transform> world = computeRootTransforms(nif, opts.convention);
    for (const auto& b : nif.blocks()) {
        if (b->type != BlockType::NiNode) continue;
        std::string name = static_cast<const NiAVObject*>(b.get())->name;
        for (char& c : name) c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        if (name != "attachlight") continue;
        out = world[b->index].translation;
        if (opts.ignoreRootNodeTransform)
            for (int32_t r : nif.roots())
                if (const NiObject* root = nif.block(r); root && root->type == BlockType::NiNode && r != int32_t(b->index)) {
                    out = world[size_t(r)].inverse().apply(out);
                    break;
                }
        return true;
    }
    const std::vector<ParticleSystem> all = extractParticles(nif, opts);
    for (const bool flames : {true, false}) {  // what glows, before smoke
        Vec3 sum{};
        int n = 0;
        for (const ParticleSystem& p : all) {
            if (p.adds != flames) continue;
            for (size_t k = 0; k < 3; ++k) sum[k] += p.emitter.translation[k];
            ++n;
        }
        if (!n) continue;
        for (size_t k = 0; k < 3; ++k) out[k] = sum[k] / float(n);
        return true;
    }
    return false;
}

}  // namespace ash::nif

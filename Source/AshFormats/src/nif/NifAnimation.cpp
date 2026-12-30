#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifMoving.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>

namespace ash::nif {

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// NiAVObject block types (no RTTI: Unreal builds with /GR-).
bool isAV(BlockType t) {
    switch (t) {
        case BlockType::NiNode: case BlockType::RootCollisionNode: case BlockType::NiBSAnimationNode:
        case BlockType::NiBSParticleNode: case BlockType::NiBillboardNode: case BlockType::AvoidNode:
        case BlockType::NiCamera: case BlockType::NiTextureEffect: case BlockType::NiTriShape:
        case BlockType::NiRotatingParticles: case BlockType::NiAutoNormalParticles:
            return true;
        default: return false;
    }
}
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

AnimTrack trackFrom(const NifFile& nif, const NiSingleDataController& c, const std::string& node) {
    AnimTrack t;
    t.node = node;
    t.startTime = c.startTime;
    t.stopTime = c.stopTime;
    if (const auto* kd = nif.get<NiKeyframeData>(c.data); kd && nif.block(c.data)->type == BlockType::NiKeyframeData) {
        t.rotationType = kd->rotationType;
        t.rotations = kd->rotations;
        t.translations = kd->translations;
        t.scales = kd->scales;
    }
    return t;
}

void addEvents(const NiTextKeyExtraData& tk, std::vector<AnimEvent>& out) {
    for (const TextKey& k : tk.keys) {
        size_t s = 0;
        const std::string& txt = k.text;
        for (size_t i = 0; i <= txt.size(); ++i) {
            if (i < txt.size() && txt[i] != '\r' && txt[i] != '\n') continue;
            const std::string line = trim(txt.substr(s, i - s));
            s = i + 1;
            if (line.empty()) continue;
            AnimEvent e;
            e.time = k.time;
            if (const size_t colon = line.find(':'); colon != std::string::npos) {
                e.group = trim(line.substr(0, colon));
                e.event = trim(line.substr(colon + 1));
            } else {
                e.event = line;
            }
            out.push_back(std::move(e));
        }
    }
}

void buildClips(Animation& a) {
    std::stable_sort(a.events.begin(), a.events.end(), [](const AnimEvent& x, const AnimEvent& y) { return x.time < y.time; });
    std::map<std::string, size_t> open;  // lower name → clip index
    for (const AnimEvent& e : a.events) {
        if (e.group.empty()) continue;
        const std::string key = lower(e.group), ev = lower(e.event);
        if (ev == "start") {
            if (open.count(key)) continue;  // first Start wins (I)
            AnimClip c;
            c.name = e.group;
            c.start = c.stop = e.time;
            c.stop = -1;
            open[key] = a.clips.size();
            a.clips.push_back(c);
        } else if (auto it = open.find(key); it != open.end()) {
            AnimClip& c = a.clips[it->second];
            if (ev == "stop" && c.stop < 0) c.stop = e.time;
            else if (ev == "loop start" && c.loopStart < 0) c.loopStart = e.time;
            else if (ev == "loop stop" && c.loopStop < 0) c.loopStop = e.time;
        }
    }
    std::erase_if(a.clips, [](const AnimClip& c) { return c.stop < c.start; });
    // 21 clips have "Loop Start" without "Loop Stop" (spec/nif.md §12.1, O): loop to the clip's Stop (I).
    for (AnimClip& c : a.clips)
        if (c.loopStart >= 0 && c.loopStop < 0) c.loopStop = c.stop;
}

template <typename T>
T lerp(const T& a, const T& b, float f);
template <>
float lerp(const float& a, const float& b, float f) { return a + (b - a) * f; }
template <>
Vec3 lerp(const Vec3& a, const Vec3& b, float f) { return {a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f}; }

float addv(float a, float b) { return a + b; }
Vec3 addv(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
float subv(float a, float b) { return a - b; }
Vec3 subv(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float mulv(float a, float s) { return a * s; }
Vec3 mulv(const Vec3& a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }

// Index i such that keys[i].time <= t < keys[i+1].time; -1 before the first key; size-1 at or after the last.
template <typename K>
int bracket(const std::vector<K>& keys, float t) {
    if (keys.empty() || t < keys.front().time) return -1;
    auto it = std::upper_bound(keys.begin(), keys.end(), t, [](float v, const K& k) { return v < k.time; });
    return int(it - keys.begin()) - 1;
}

// Kochanek-Bartels tangents (outgoing at i, incoming at i) from the neighbouring keys.
template <typename T>
void tbcTangents(const std::vector<Key<T>>& k, int i, T& out, T& in) {
    const int n = int(k.size());
    const T p = k[size_t(i)].value;
    const T prev = i > 0 ? k[size_t(i - 1)].value : p;
    const T next = i + 1 < n ? k[size_t(i + 1)].value : p;
    const float te = k[size_t(i)].tbc[0], b = k[size_t(i)].tbc[1], c = k[size_t(i)].tbc[2];
    const T d0 = subv(p, prev), d1 = subv(next, p);
    out = addv(mulv(d0, (1 - te) * (1 + b) * (1 + c) / 2), mulv(d1, (1 - te) * (1 - b) * (1 - c) / 2));
    in = addv(mulv(d0, (1 - te) * (1 + b) * (1 - c) / 2), mulv(d1, (1 - te) * (1 - b) * (1 + c) / 2));
}

template <typename T>
T hermite(const T& p0, const T& m0, const T& p1, const T& m1, float f) {
    const float f2 = f * f, f3 = f2 * f;
    return addv(addv(mulv(p0, 2 * f3 - 3 * f2 + 1), mulv(m0, f3 - 2 * f2 + f)), addv(mulv(p1, -2 * f3 + 3 * f2), mulv(m1, f3 - f2)));
}

template <typename T>
std::optional<T> sampleGroup(const KeyGroup<T>& g, float t) {
    const auto& k = g.keys;
    if (k.empty()) return std::nullopt;
    const int i = bracket(k, t);
    if (i < 0) return k.front().value;
    if (i >= int(k.size()) - 1) return k.back().value;
    const auto& a = k[size_t(i)];
    const auto& b = k[size_t(i + 1)];
    const float span = b.time - a.time;
    const float f = span > 0 ? (t - a.time) / span : 0;
    switch (g.interpolation) {
        case 2: return hermite(a.value, a.forward, b.value, b.backward, f);  // stored tangents (I: per interval)
        case 3: {
            T outA, inA, outB, inB;
            tbcTangents(k, i, outA, inA);
            tbcTangents(k, i + 1, outB, inB);
            return hermite(a.value, outA, b.value, inB, f);
        }
        default: return lerp(a.value, b.value, f);
    }
}

Vec4 slerp(Vec4 a, Vec4 b, float f) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (d < 0) { for (float& x : b) x = -x; d = -d; }
    float wa, wb;
    if (d > 0.9995f) { wa = 1 - f; wb = f; }
    else {
        const float th = std::acos(d), s = std::sin(th);
        wa = std::sin((1 - f) * th) / s;
        wb = std::sin(f * th) / s;
    }
    Vec4 r{wa * a[0] + wb * b[0], wa * a[1] + wb * b[1], wa * a[2] + wb * b[2], wa * a[3] + wb * b[3]};
    const float len = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
    if (len > 0) for (float& x : r) x /= len;
    return r;
}
}  // namespace

const AnimTrack* Animation::findTrack(const std::string& node) const {
    const std::string n = lower(node);
    for (const auto& t : tracks)
        if (lower(t.node) == n) return &t;
    return nullptr;
}

const AnimClip* Animation::findClip(const std::string& name) const {
    const std::string n = lower(name);
    for (const auto& c : clips)
        if (lower(c.name) == n) return &c;
    return nullptr;
}

Animation extractAnimation(const NifFile& nif) {
    Animation a;
    if (nif.roots().empty()) return a;
    const int32_t rootRef = nif.roots()[0];
    const NiObject* root = nif.block(rootRef);
    if (!root) return a;

    if (root->type == BlockType::NiSequenceStreamHelper) {
        const auto* r = static_cast<const NiObjectNET*>(root);
        std::vector<std::string> names;
        for (int32_t x = r->extraData; x != kNullRef;) {
            const NiObject* o = nif.block(x);
            if (!o) break;
            if (o->type == BlockType::NiTextKeyExtraData) addEvents(*static_cast<const NiTextKeyExtraData*>(o), a.events);
            else if (o->type == BlockType::NiStringExtraData) names.push_back(static_cast<const NiStringExtraData*>(o)->value);
            x = static_cast<const NiExtraData*>(o)->next;
        }
        size_t i = 0;
        for (int32_t c = r->controller; c != kNullRef; ++i) {
            const NiObject* o = nif.block(c);
            if (!o) break;
            const auto* tc = static_cast<const NiTimeController*>(o);
            if (o->type == BlockType::NiKeyframeController && i < names.size()) {
                AnimTrack t = trackFrom(nif, *static_cast<const NiSingleDataController*>(o), names[i]);
                if (!t.empty()) a.tracks.push_back(std::move(t));
            }
            c = tc->next;
        }
    } else {
        if (isAV(root->type))
            if (const auto* r = static_cast<const NiObjectNET*>(root))
            for (int32_t x = r->extraData; x != kNullRef;) {
                const NiObject* o = nif.block(x);
                if (!o) break;
                if (o->type == BlockType::NiTextKeyExtraData) addEvents(*static_cast<const NiTextKeyExtraData*>(o), a.events);
                x = static_cast<const NiExtraData*>(o)->next;
            }
        for (size_t b = 0; b < nif.blocks().size(); ++b) {
            if (!isAV(nif.blocks()[b]->type)) continue;
            const auto* av = static_cast<const NiAVObject*>(nif.blocks()[b].get());
            for (int32_t c = av->controller; c != kNullRef;) {
                const NiObject* o = nif.block(c);
                if (!o) break;
                if (o->type == BlockType::NiKeyframeController) {
                    AnimTrack t = trackFrom(nif, *static_cast<const NiSingleDataController*>(o), av->name);
                    if (!t.empty()) a.tracks.push_back(std::move(t));
                }
                c = static_cast<const NiTimeController*>(o)->next;
            }
        }
    }
    buildClips(a);
    return a;
}

Mat3 quatToMatrix(const Vec4& q) {
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    return {1 - 2 * (y * y + z * z), 2 * (x * y - w * z),     2 * (x * z + w * y),
            2 * (x * y + w * z),     1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
            2 * (x * z - w * y),     2 * (y * z + w * x),     1 - 2 * (x * x + y * y)};
}

Transform sampleTrack(const AnimTrack& track, float t, const Transform& rest) {
    Transform out = rest;
    if (!track.rotations.empty()) {
        const auto& k = track.rotations;
        const int i = bracket(k, t);
        Vec4 q;
        if (i < 0) q = k.front().value;
        else if (i >= int(k.size()) - 1) q = k.back().value;
        else {
            const float span = k[size_t(i + 1)].time - k[size_t(i)].time;
            q = slerp(k[size_t(i)].value, k[size_t(i + 1)].value, span > 0 ? (t - k[size_t(i)].time) / span : 0);
        }
        out.rotation = quatToMatrix(q);
    }
    if (auto p = sampleGroup(track.translations, t)) out.translation = *p;
    if (auto s = sampleGroup(track.scales, t)) out.scale = *s;
    return out;
}

}  // namespace ash::nif

namespace ash::nif {

void clipLoopRange(const AnimClip& clip, float& t0, float& t1) {
    const bool loop = clip.loopStart >= 0 && clip.loopStop > clip.loopStart;
    t0 = loop ? clip.loopStart : clip.start;
    t1 = loop ? clip.loopStop : clip.stop;
}

int rootMotionBone(const Animation& anim, const std::vector<std::string>& boneNames, const std::vector<int>& boneParents) {
    int best = -1, bestDepth = 1 << 30;
    for (size_t i = 0; i < boneNames.size(); ++i) {
        const AnimTrack* t = anim.findTrack(boneNames[i]);
        if (!t || t->translations.keys.empty()) continue;
        int depth = 0;
        for (int p = boneParents[i]; p >= 0 && depth < 1000; p = boneParents[size_t(p)]) ++depth;
        if (depth < bestDepth) { bestDepth = depth; best = int(i); }
    }
    return best;
}

Vec3 trackDisplacement(const AnimTrack& track, float t0, float t1) {
    const Transform a = sampleTrack(track, t0, Transform{}), b = sampleTrack(track, t1, Transform{});
    return {b.translation[0] - a.translation[0], b.translation[1] - a.translation[1], b.translation[2] - a.translation[2]};
}

}  // namespace ash::nif

namespace ash::nif {

std::optional<SoundGenEvent> parseSoundGenEvent(const AnimEvent& e) {
    if (lower(e.group) != "soundgen") return std::nullopt;
    // Split on spaces and punctuation; the first word is the kind, numbers after it are volume and pitch.
    std::vector<std::string> words;
    std::string w;
    for (char c : e.event + " ") {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '.') w += c;
        else if (!w.empty()) { words.push_back(w); w.clear(); }
    }
    if (words.empty()) return std::nullopt;
    static const char* kKinds[] = {"left", "right", "swimleft", "swimright", "moan", "roar", "scream", "land"};
    SoundGenEvent out;
    const std::string k = lower(words[0]);
    for (int i = 0; i < 8; ++i)
        if (k == kKinds[i]) out.type = i;
    if (out.type < 0) return std::nullopt;
    if (words.size() > 1) out.volume = std::strtof(words[1].c_str(), nullptr);
    if (words.size() > 2) out.pitch = std::strtof(words[2].c_str(), nullptr);
    return out;
}

// ---- Things that move by their own file (NifMoving.h) --------------------------------------------

const AnimClip* Moving::findClip(const std::string& name) const {
    for (const AnimClip& c : clips)
        if (lower(c.name) == lower(name)) return &c;
    return nullptr;
}

bool Moving::cyclesUnder(int node) const {
    for (; node >= 0; node = nodes[size_t(node)].parent)
        if (const Node& n = nodes[size_t(node)]; n.cycles || (!n.shown.empty() && n.showBy.cycles) || (!n.fade.keys.empty() && n.fadeBy.cycles)) return true;
    return false;
}

bool Moving::showsUnder(int node) const {
    for (; node >= 0; node = nodes[size_t(node)].parent)
        if (!nodes[size_t(node)].shown.empty()) return true;
    return false;
}

float Moving::Node::Look::at(float clipTime, double clock) const {
    const double length = double(stop) - start;
    return cycles && length > 0.01 ? start + float(std::fmod(clock * frequency + phase, length)) : clipTime;
}

bool Moving::playsUnder(int node) const {
    for (; node >= 0; node = nodes[size_t(node)].parent)
        if (const Node& n = nodes[size_t(node)]; (!n.cycles && !n.track.empty()) || (!n.shown.empty() && !n.showBy.cycles) || (!n.fade.keys.empty() && !n.fadeBy.cycles)) return true;
    return false;
}

void namedClips(const NifFile& nif, std::vector<AnimClip>& clips, std::vector<AnimEvent>& sounds) {
    Animation named;
    for (const auto& b : nif.blocks())
        if (b && b->type == BlockType::NiTextKeyExtraData) addEvents(*static_cast<const NiTextKeyExtraData*>(b.get()), named.events);
    buildClips(named);
    clips = named.clips;
    for (const AnimEvent& e : named.events)
        if (lower(e.group) == "sound" && !e.event.empty()) sounds.push_back(e);
}

void readTrack(const NifFile& nif, const NiAVObject& av, bool clips, Moving::Node& n) {
    for (int32_t c = av.controller; c != kNullRef;) {
        const auto* t = nif.get<NiTimeController>(c);
        if (!t) break;
        const int mode = (t->flags >> 1) & 3;  // 0 begins again, 1 goes back, 2 stops at the end
        const bool cycles = mode != 2;
        if (t->type == BlockType::NiKeyframeController && (t->flags & 8) && t->stopTime - t->startTime > 0.05f && (cycles || clips)) {
            n.track = trackFrom(nif, *static_cast<const NiSingleDataController*>(t), av.name);
            n.cycles = cycles && !n.track.empty();
            n.frequency = t->frequency;
            n.phase = t->phase;
        }
        if (t->type == BlockType::NiVisController && (t->flags & 8) && (cycles || clips))
            if (const auto* d = nif.get<NiVisData>(static_cast<const NiSingleDataController*>(t)->data)) {
                n.shown = d->keys;
                n.showBy = {cycles, t->frequency, t->phase, t->startTime, t->stopTime};
            }
        c = t->next;
    }
    for (int32_t p : av.properties) {
        const auto* m = nif.block(p) && nif.block(p)->type == BlockType::NiMaterialProperty ? static_cast<const NiObjectNET*>(nif.block(p)) : nullptr;
        for (int32_t c = m ? m->controller : kNullRef; c != kNullRef;) {
            const auto* t = nif.get<NiTimeController>(c);
            if (!t) break;
            const bool cycles = ((t->flags >> 1) & 3) != 2;
            if (t->type == BlockType::NiAlphaController && (t->flags & 8) && (cycles || clips))
                if (const auto* d = nif.get<NiFloatData>(static_cast<const NiSingleDataController*>(t)->data)) {
                    n.fade = d->keys;
                    n.fadeBy = {cycles, t->frequency, t->phase, t->startTime, t->stopTime};
                }
            c = t->next;
        }
    }
}

float sampleKeys(const KeyGroup<float>& keys, float t, float fallback) { return sampleGroup(keys, t).value_or(fallback); }

Moving movingParts(const NifFile& nif, const std::vector<MeshPart>& parts, const ExtractOptions& opts) {
    Moving out;
    out.nodeOf.assign(parts.size(), -1);
    namedClips(nif, out.clips, out.sounds);

    std::vector<int32_t> parentOf(nif.blocks().size(), kNullRef);
    for (size_t b = 0; b < nif.blocks().size(); ++b) {
        const NiObject* o = nif.block(int32_t(b));
        if (!o || !isAV(o->type) || o->type == BlockType::NiCamera || o->type == BlockType::NiTextureEffect || o->type == BlockType::NiTriShape ||
            o->type == BlockType::NiRotatingParticles || o->type == BlockType::NiAutoNormalParticles)
            continue;
        for (int32_t child : static_cast<const NiNode*>(o)->children)
            if (nif.block(child) && parentOf[size_t(child)] == kNullRef) parentOf[size_t(child)] = int32_t(b);
    }
    std::map<int32_t, int> known;  // block -> node of ours
    for (size_t p = 0; p < parts.size(); ++p) {
        if (parts[p].skinned || parts[p].block < 0) continue;
        std::vector<int32_t> line;  // from the shape up to the root
        for (int32_t b = parts[p].block; b != kNullRef && line.size() < 64; b = parentOf[size_t(b)]) line.push_back(b);
        std::vector<Moving::Node> chain;
        bool moves = false;
        for (size_t i = line.size(); i-- > 0;) {
            const auto* av = static_cast<const NiAVObject*>(nif.block(line[i]));
            Moving::Node n;
            if (!(opts.ignoreRootNodeTransform && i + 1 == line.size() && i > 0)) n.rest = Transform::fromAV(*av, opts.convention);
            readTrack(nif, *av, !out.clips.empty(), n);
            moves = moves || n.alive();
            chain.push_back(std::move(n));
        }
        if (!moves) continue;
        int at = -1;
        for (size_t i = 0; i < chain.size(); ++i) {
            const int32_t block = line[line.size() - 1 - i];
            auto it = known.find(block);
            if (it == known.end()) {
                chain[i].parent = at;
                it = known.emplace(block, int(out.nodes.size())).first;
                out.nodes.push_back(std::move(chain[i]));
            }
            at = it->second;
        }
        // The shapes of one node share a piece: go up from what only goes along.
        while (at >= 0 && !out.nodes[size_t(at)].alive()) at = out.nodes[size_t(at)].parent;
        out.nodeOf[p] = at;
    }
    return out;
}

std::vector<Transform> movedBy(const Moving& m, float clipTime, double clock) {
    std::vector<Transform> now(m.nodes.size()), rest(m.nodes.size()), out(m.nodes.size());
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        const Moving::Node& n = m.nodes[i];
        Transform here = n.rest;
        if (!n.track.empty()) {
            float t = clipTime;
            if (n.cycles) {
                const double length = double(n.track.stopTime) - n.track.startTime;
                t = n.track.startTime + float(std::fmod(clock * n.frequency + n.phase, length));
            }
            here = sampleTrack(n.track, t, n.rest);
        }
        now[i] = n.parent >= 0 ? now[size_t(n.parent)] * here : here;
        rest[i] = n.parent >= 0 ? rest[size_t(n.parent)] * n.rest : n.rest;
        out[i] = now[i] * rest[i].inverse();
    }
    return out;
}

std::vector<float> seenAs(const Moving& m, float clipTime, double clock) {
    std::vector<float> there(m.nodes.size(), 1.f), out(m.nodes.size(), 1.f);
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        const Moving::Node& n = m.nodes[i];
        there[i] = n.parent >= 0 ? there[size_t(n.parent)] : 1.f;
        if (!n.shown.empty()) {
            const float t = n.showBy.at(clipTime, clock);
            bool on = n.shown.front().visible != 0;
            for (const auto& k : n.shown) if (k.time <= t) on = k.visible != 0;
            if (!on) there[i] = 0.f;
        }
        out[i] = there[i] * std::clamp(sampleKeys(n.fade, n.fadeBy.at(clipTime, clock), 1.f), 0.f, 1.f);
    }
    return out;
}

}  // namespace ash::nif

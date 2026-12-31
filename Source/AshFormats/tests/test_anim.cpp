// Tests for keyframe animation (spec/nif.md §12).
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "ash/bsa/BsaArchive.h"
#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifBending.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifMoving.h"
#include "ash/nif/NifSkeleton.h"
#include "test.h"

using namespace ash::nif;
using ash::bsa::BsaArchive;

namespace {
struct Arch {
    std::vector<BsaArchive> list;
    Arch() {
        std::string err;
        for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) {
            BsaArchive a;
            if (a.open(ashtest::dataDir() + "/" + n, err)) list.push_back(std::move(a));
        }
    }
    bool load(const std::string& path, NifFile& out) {
        std::vector<uint8_t> bytes;
        std::string err;
        for (auto& a : list)
            if (const auto* e = a.find(path); e && a.read(*e, bytes, err)) {
                NifError ne;
                return out.parse(bytes.data(), bytes.size(), ne);
            }
        return false;
    }
};
}  // namespace

// Spec §12.2: interpolation on known values.
TEST(anim_sampling_synthetic) {
    AnimTrack t;
    t.translations.interpolation = 1;
    t.translations.keys = {{0, {0, 0, 0}}, {2, {2, 4, 6}}};
    Transform r = sampleTrack(t, 1, Transform{});
    CHECK(std::fabs(r.translation[1] - 2) < 1e-5f);
    CHECK(std::fabs(sampleTrack(t, -1, Transform{}).translation[0]) < 1e-6f);   // clamp before
    CHECK(std::fabs(sampleTrack(t, 9, Transform{}).translation[2] - 6) < 1e-6f);  // clamp after

    // TBC with tension = bias = continuity = 0 is Catmull-Rom: evenly spaced 0,1,2,3 gives 1.5 midway.
    t.translations.interpolation = 3;
    t.translations.keys = {{0, {0, 0, 0}}, {1, {1, 0, 0}}, {2, {2, 0, 0}}, {3, {3, 0, 0}}};
    CHECK(std::fabs(sampleTrack(t, 1.5f, Transform{}).translation[0] - 1.5f) < 1e-5f);

    // Quadratic: Hermite with stored tangents; zero tangents give smoothstep (0.5 midway, 0.15625 at 1/4).
    t.translations.interpolation = 2;
    t.translations.keys = {{0, {0, 0, 0}}, {1, {1, 0, 0}}};
    CHECK(std::fabs(sampleTrack(t, 0.25f, Transform{}).translation[0] - 0.15625f) < 1e-5f);

    // Rotation: 0° to 90° about z, half way is 45°. Rest translation is kept when there are no position keys.
    AnimTrack q;
    const float s = std::sqrt(0.5f);
    q.rotations = {{0, {1, 0, 0, 0}}, {1, {s, 0, 0, s}}};
    Transform rest;
    rest.translation = {5, 6, 7};
    Transform m = sampleTrack(q, 0.5f, rest);
    CHECK(std::fabs(m.rotation[0] - std::cos(0.785398f)) < 1e-4f);
    CHECK(std::fabs(m.rotation[3] - std::sin(0.785398f)) < 1e-4f);  // M·x = (cos, sin, 0)
    CHECK(m.translation[1] == 6);
}

// Spec §12.1: every .kf names its tracks after nodes of the matching skeleton (x<name>.kf ↔ <name>.nif).
TEST(kf_tracks_pair_with_skeleton_nodes) {
    REQUIRE_DATA();
    Arch ar;
    size_t files = 0, noSkeleton = 0, tracks = 0, matched = 0, withIdle = 0, clips = 0, badLoops = 0;
    std::map<std::string, int> unmatchedNames;
    for (auto& a : ar.list)
        for (const auto& e : a.entries()) {
            const std::string n = BsaArchive::normalize(e.path);
            if (!n.ends_with(".kf")) continue;
            NifFile kf;
            if (!ar.load(n, kf)) continue;
            ++files;
            const Animation anim = extractAnimation(kf);
            for (const auto& c : anim.clips) {
                ++clips;
                if (c.loopStart >= 0 && (c.loopStart < c.start || c.loopStop > c.stop || c.loopStop < c.loopStart)) {
                    if (++badLoops <= 6)
                        std::printf("      loop outside clip: %s %s [%.3f %.3f] loop [%.3f %.3f]\n", n.c_str(), c.name.c_str(),
                                    c.start, c.stop, c.loopStart, c.loopStop);
                }
            }
            withIdle += anim.findClip("Idle") != nullptr;
            // Skeleton: same folder, file name without the leading 'x', .nif.
            const size_t slash = n.find_last_of('\\');
            std::string file = n.substr(slash + 1);
            if (file.empty() || file[0] != 'x') { ++noSkeleton; continue; }
            const std::string skelPath = n.substr(0, slash + 1) + file.substr(1, file.size() - 4) + ".nif";
            NifFile skel;
            if (!ar.load(skelPath, skel)) { ++noSkeleton; continue; }
            SkinnedModelBuilder b;
            b.setSkeleton(skel);
            const SkinnedModel m = b.build();
            for (const auto& t : anim.tracks) {
                ++tracks;
                if (m.findBone(t.node) >= 0) ++matched;
                else unmatchedNames[t.node]++;
            }
        }
    std::printf("    %zu kf files (%zu without skeleton file), %zu tracks, %zu match a skeleton node; %zu with Idle; "
                "%zu clips, %zu bad loop ranges\n", files, noSkeleton, tracks, matched, withIdle, clips, badLoops);
    int shown = 0;
    for (auto& [name, c] : unmatchedNames)
        if (shown++ < 8) std::printf("      unmatched: %s (%d)\n", name.c_str(), c);
    CHECK(files > 150);
    CHECK(matched * 100 >= tracks * 99);
    CHECK_EQ(badLoops, size_t(0));
}

// Spec §12.3: base_anim.nif's stored pose is a frame of xbase_anim.kf. For each bone, the stored local rotation
// equals the sampled rotation at some key time; the best common time is reported.
TEST(kf_skeleton_stored_pose_is_a_frame) {
    REQUIRE_DATA();
    Arch ar;
    NifFile skel, kf;
    CHECK(ar.load("meshes\\base_anim.nif", skel));
    CHECK(ar.load("meshes\\xbase_anim.kf", kf));
    const Animation anim = extractAnimation(kf);
    SkinnedModelBuilder b;
    b.setSkeleton(skel);
    const SkinnedModel m = b.build();
    // Try each key time of the root track; count bones whose sampled local matches the stored local.
    const AnimTrack* root = anim.findTrack("Bip01 Pelvis");
    CHECK(root != nullptr);
    if (!root) return;
    int bestCount = -1;
    float bestTime = 0;
    for (size_t k = 0; k < root->rotations.size(); k += 1) {
        const float t = root->rotations[k].time;
        int count = 0;
        for (const auto& tr : anim.tracks) {
            const int bi = m.findBone(tr.node);
            if (bi < 0) continue;
            const Transform s = sampleTrack(tr, t, m.bones[size_t(bi)].local);
            float d = 0;
            for (int i = 0; i < 9; ++i) d = std::max(d, std::fabs(s.rotation[size_t(i)] - m.bones[size_t(bi)].local.rotation[size_t(i)]));
            count += d < 1e-3f;
        }
        if (count > bestCount) { bestCount = count; bestTime = t; }
    }
    std::printf("    best time %.3f: %d of %zu tracks equal the stored local rotation\n", bestTime, bestCount, anim.tracks.size());
    CHECK(bestCount >= int(anim.tracks.size()) * 9 / 10);
}

// Spec §12.4: forward clips move the root-motion bone along +y (the facing direction of characters, spec/nif.md §11),
// with little sideways or vertical drift; the reported speed is the importer's walking speed.
TEST(kf_walk_forward_moves_root_along_y) {
    REQUIRE_DATA();
    Arch ar;
    size_t clips = 0, forward = 0, noRoot = 0, stationary = 0;
    for (auto& a : ar.list)
        for (const auto& e : a.entries()) {
            const std::string n = BsaArchive::normalize(e.path);
            if (!n.ends_with(".kf")) continue;
            NifFile kf, skel;
            if (!ar.load(n, kf)) continue;
            const Animation anim = extractAnimation(kf);
            const size_t slash = n.find_last_of('\\');
            const std::string file = n.substr(slash + 1);
            if (!ar.load(n.substr(0, slash + 1) + file.substr(1, file.size() - 4) + ".nif", skel)) continue;
            SkinnedModelBuilder b;
            b.setSkeleton(skel);
            const SkinnedModel m = b.build();
            std::vector<std::string> names;
            std::vector<int> parents;
            for (const auto& bone : m.bones) { names.push_back(bone.name); parents.push_back(bone.parent); }
            for (const char* clipName : {"WalkForward", "RunForward"}) {
                const AnimClip* c = anim.findClip(clipName);
                if (!c) continue;
                ++clips;
                const int r = rootMotionBone(anim, names, parents);
                if (r < 0) { ++noRoot; continue; }
                float t0, t1;
                clipLoopRange(*c, t0, t1);
                const Vec3 d = trackDisplacement(*anim.findTrack(names[size_t(r)]), t0, t1);
                if (std::fabs(d[1]) < 1) { ++stationary; continue; }
                const bool ok = d[1] > 0 && std::fabs(d[0]) < 0.1f * d[1] && std::fabs(d[2]) < 0.1f * d[1];
                forward += ok;
                if (!ok || std::string(clipName) == "WalkForward")
                    if (clips <= 400 && (!ok || clips % 12 == 1))
                        std::printf("      %-34s %-11s root %-12s d=(%.1f %.1f %.1f) speed %.0f/s%s\n", n.c_str(), clipName,
                                    names[size_t(r)].c_str(), d[0], d[1], d[2], d[1] / (t1 - t0), ok ? "" : "  <-- not forward");
            }
        }
    std::printf("    %zu forward clips: %zu move +y, %zu stationary, %zu no root track\n", clips, forward, stationary, noRoot);
    CHECK(clips > 100);
    CHECK(forward * 100 >= (clips - stationary - noRoot) * 95);
}

// spec/esm.md §4.8-4.9 and spec/nif.md §12.1: sound records resolve, and every "SoundGen: X" event in the
// animations names an SNDG type.
#include <filesystem>
#include "ash/esm/WorldDatabase.h"
TEST(sounds_resolve_and_soundgen_events_map) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) CHECK(db.addFile(ashtest::dataDir() + "/" + n, err));
    // SOUN files on disk (Windows paths are case-insensitive; the importer looks them up the same way).
    std::set<std::string> there;
    for (const auto& f : std::filesystem::recursive_directory_iterator(ashtest::dataDir() + "/Sound"))
        there.insert(BsaArchive::normalize(std::filesystem::relative(f.path(), ashtest::dataDir() + "/Sound").generic_string()));
    size_t missing = 0;
    for (const auto& [id, s] : db.sounds()) {
        if (!there.count(BsaArchive::normalize(s.file))) {
            if (++missing <= 5) std::printf("      missing: %s -> %s\n", s.id.c_str(), s.file.c_str());
        }
    }
    size_t badCreature = 0, badSound = 0, generic = 0;
    for (const auto& g : db.soundGens()) {
        if (g.creature.empty()) ++generic;
        else if (const auto* b = db.findBase(g.creature); !b || b->type != ash::esm::BaseType::Creature) ++badCreature;
        if (!db.findSound(g.sound)) ++badSound;
    }
    std::printf("    %zu sounds (%zu files missing); %zu sound generators (%zu generic, %zu unknown creature, %zu unknown sound)\n",
                db.sounds().size(), missing, db.soundGens().size(), generic, badCreature, badSound);
    // SoundGen event names used by animations.
    Arch ar;
    std::map<std::string, int> events;
    for (auto& a : ar.list)
        for (const auto& e : a.entries()) {
            const std::string n = BsaArchive::normalize(e.path);
            if (!n.ends_with(".kf")) continue;
            NifFile kf;
            if (!ar.load(n, kf)) continue;
            for (const auto& ev : extractAnimation(kf).events)
                if (ev.group == "SoundGen" || ev.group == "soundgen" || ev.group == "Soundgen") events[ev.event]++;
        }
    size_t unparsed = 0;
    for (auto& [k, v] : events) {
        AnimEvent e;
        e.group = "SoundGen";
        e.event = k;
        const auto p = parseSoundGenEvent(e);
        if (!p) unparsed += size_t(v);
        std::printf("      SoundGen: %-12s %4d -> type %d volume %.1f pitch %.1f\n", k.c_str(), v, p ? p->type : -1, p ? p->volume : 0.f, p ? p->pitch : 0.f);
    }
    // Two SOUN records name files absent from the shipped data ("Sound Test", "spriggan resurrect"; O).
    CHECK(missing <= 2);
    CHECK_EQ(unparsed, size_t(0));
    CHECK_EQ(badSound, size_t(0));
}

// A lever follows its clips, whose names stand on a node below the root; a gear turns by its own clock (counts O, from the data).
TEST(moving_lever_and_gear) {
    Arch a;
    NifFile lever, gear;
    if (!a.load("meshes\\i\\act_sotha_lever.nif", lever) || !a.load("meshes\\i\\act_sotha_gear00.nif", gear)) return;
    ExtractOptions o;
    o.ignoreRootNodeTransform = true;
    const auto farthest = [](const Moving& m, float t, double clock) {
        float most = 0;
        const std::vector<Transform> by = movedBy(m, t, clock);
        for (const Transform& x : by) {
            for (int k = 0; k < 9; k += 4) most = std::max(most, std::abs(x.rotation[size_t(k)] - 1.0f));
            most = std::max(most, std::abs(x.translation[2]) / 100.0f);  // the lever is a wheel: it goes in and turns once round
        }
        return most;
    };
    const std::vector<MeshPart> leverParts = extractMeshes(lever, o), gearParts = extractMeshes(gear, o);
    const Moving l = movingParts(lever, leverParts, o), g = movingParts(gear, gearParts, o);
    CHECK(l.findClip("Idle2") && l.findClip("idle3"));
    CHECK(l.sounds.size() == 2);
    CHECK(farthest(l, 0, 0) < 0.01f);
    CHECK(farthest(l, l.findClip("idle2")->stop, 0) > 0.1f);
    CHECK(farthest(l, l.findClip("idle3")->stop, 0) < 0.01f);
    CHECK(farthest(l, 0, 5) < 0.01f);  // the clock is nothing to it
    CHECK(g.any() && g.clips.empty());
    CHECK(farthest(g, 0, 0.7) > 0.1f);
    CHECK(g.nodeOf.size() == gearParts.size());
}

// Banners and silt striders bend; what they do lies on a time line the graphics card reads (spec/nif.md §14). The clips are the file's:
// a banner hangs still, stirs, and stands out in a gale (script OutsideBanner says so).
TEST(nif_bending_banners_and_striders) {
    const std::string dir = ashtest::dataDir();
    if (dir.empty()) { ashtest::g_skipped = true; return; }
    ash::bsa::ArchiveSet set;
    std::string err;
    CHECK(set.add(dir + "/Morrowind.bsa", err));
    ash::nif::ExtractOptions placed;
    placed.ignoreRootNodeTransform = true;
    const auto parts = [&](const char* path, ash::nif::NifFile& n) {
        std::vector<uint8_t> bytes;
        ash::nif::NifError e;
        CHECK(set.read(path, bytes, err) && n.parse(bytes.data(), bytes.size(), e));
        return ash::nif::extractMeshes(n, placed);
    };
    const auto bend = [&](const char* path) {
        ash::nif::NifFile n;
        const auto p = parts(path, n);
        return ash::nif::bendingParts(n, p, placed);
    };
    const auto most = [](const ash::nif::Bending& b, const char* clip) {
        const auto* c = b.findClip(clip);
        float far = -1;
        for (float t = c ? c->start : 1; c && t <= c->stop; t += 0.05f) far = std::max(far, b.furthest(t));
        return far;
    };
    const auto banner = bend("meshes\\f\\furn_banner_tavern_01.nif");
    CHECK(banner.any() && !banner.cycles && banner.points == 20 && banner.frames == 61);
    CHECK(banner.furthest(banner.start) < 0.01f);  // it hangs as the still model does
    CHECK(most(banner, "idle") == 0 && most(banner, "Idle2") > 15 && most(banner, "Idle3") > 2.5f * most(banner, "Idle2"));
    for (const auto& n : banner.normals) CHECK(std::abs(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] - 1) < 0.01f);
    const auto vivec = bend("meshes\\x\\ex_v_ban_arena_01.nif");
    CHECK(vivec.cycles && std::abs(vivec.length - 4) < 0.01f && vivec.furthest(2.4f) > 15 && vivec.furthest(0) < 1);
    const auto strider = bend("meshes\\r\\siltstrider.nif");
    CHECK(strider.any() && !strider.cycles && strider.points == 5350 && most(strider, "Idle") > 50 && strider.furthest(strider.start) < 1);
    CHECK(!bend("meshes\\i\\in_lava_1024.nif").any());

    // Pictures that slide: lava, two repeats in 48 seconds; the ghostfence also sways; a waterfall runs down.
    ash::nif::NifFile a, b, c, d;
    const auto lava = parts("meshes\\i\\in_lava_1024.nif", a);
    CHECK(std::abs(lava[1].material.flow[0] + 2 / 48.f) < 1e-4f && std::abs(lava[2].material.flow[1] - 1 / 48.f) < 1e-4f);
    const auto fence = parts("meshes\\x\\ex_gg_fence_s_01.nif", b);
    CHECK(std::abs(fence[0].material.flow[1] - 0.25f) < 1e-4f && std::abs(fence[0].material.flow[2] - 0.05f) < 1e-3f && fence[0].material.flow[3] == 8);
    CHECK(!parts("meshes\\l\\light_torch_01.nif", c)[0].material.flows());
    for (const auto& p : parts("meshes\\x\\ex_vivec_waterfall_01.nif", d)) {
        CHECK(p.material.flow[1] <= -2);
        const auto [lo, hi] = std::minmax_element(p.positions.begin(), p.positions.end(), [](const auto& x, const auto& y) { return x[2] < y[2]; });
        // The picture at a point is the one from flow x time further along v: it comes down where v grows downwards.
        CHECK(p.uvSets[0][size_t(lo - p.positions.begin())][1] > p.uvSets[0][size_t(hi - p.positions.begin())][1]);
    }
}

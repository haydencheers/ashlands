// Tests for keyframe animation (spec/nif.md §12).
#include <cmath>
#include <map>

#include "ash/bsa/BsaArchive.h"
#include "ash/nif/NifAnimation.h"
#include "ash/nif/NifFile.h"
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

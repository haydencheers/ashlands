// Keyframe animation: tracks per node, named clips from text keys, and sampling. Reads both .kf files
// (NiSequenceStreamHelper root) and controllers embedded in ordinary NIFs. Spec: spec/nif.md §12.
#pragma once

#include "ash/Export.h"

#include <optional>
#include <string>
#include <vector>

#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"

namespace ash::nif {

struct AnimTrack {
    std::string node;  // target node name
    uint32_t rotationType = 0;
    std::vector<Key<Vec4>> rotations;  // quaternion (w, x, y, z) keys
    KeyGroup<Vec3> translations;
    KeyGroup<float> scales;
    float startTime = 0, stopTime = 0;  // controller range
    bool empty() const { return rotations.empty() && translations.keys.empty() && scales.keys.empty(); }
};

// One "Group: Event" line of a text key (keys may hold several lines).
struct AnimEvent {
    float time = 0;
    std::string group;  // e.g. "Idle", "SoundGen", "Sound"
    std::string event;  // e.g. "Start", "Loop Start", "Hit", "Left"
};

struct AnimClip {
    std::string name;        // group name as written (first occurrence's case)
    float start = 0, stop = 0;
    float loopStart = -1, loopStop = -1;  // -1: no loop markers (the whole clip loops, I)
};

struct ASH_API Animation {
    std::vector<AnimTrack> tracks;
    std::vector<AnimEvent> events;  // time order
    std::vector<AnimClip> clips;    // groups with both Start and Stop, in order of Start
    const AnimTrack* findTrack(const std::string& node) const;  // case-insensitive
    const AnimClip* findClip(const std::string& name) const;    // case-insensitive
};

// .kf: the root's i-th NiStringExtraData names the target of the root's i-th controller (spec §12.1).
// .nif: every node's NiKeyframeController; text keys from the first root's extra data.
ASH_API Animation extractAnimation(const NifFile& nif);

// Loop range of a clip: [loopStart, loopStop] when it has loop markers, else [start, stop].
ASH_API void clipLoopRange(const AnimClip& clip, float& t0, float& t1);

// Root motion (spec §12.4): the bone carrying it is the shallowest skeleton bone whose track has translation
// keys (Bip01 for humanoids). Returns its index in `bones` (parent indices, -1 = root), or -1.
ASH_API int rootMotionBone(const Animation& anim, const std::vector<std::string>& boneNames, const std::vector<int>& boneParents);

// Translation of a track between two times (local space of its parent).
ASH_API Vec3 trackDisplacement(const AnimTrack& track, float t0, float t1);

// "SoundGen: <kind> [volume [pitch]]" (spec §12.1): kind is case-insensitive, stray punctuation ignored.
// Kind indices match SNDG types (spec/esm.md §4.9): 0 Left, 1 Right, 2 SwimLeft, 3 SwimRight, 4 Moan, 5 Roar,
// 6 Scream, 7 Land. The numbers are read as volume and pitch multipliers (I).
struct SoundGenEvent {
    int type = -1;
    float volume = 1, pitch = 1;
};
ASH_API std::optional<SoundGenEvent> parseSoundGenEvent(const AnimEvent& e);

// Standard rotation matrix (applied as M · v, spec §8) of a unit quaternion (w, x, y, z).
ASH_API Mat3 quatToMatrix(const Vec4& q);

// Local transform of a track at time t. Channels without keys keep the values of `rest` (the node's stored
// local transform). Interpolation (spec §12.2): linear, quadratic (Hermite with stored tangents) and TBC
// (Kochanek-Bartels) for positions and scales; rotations use spherical linear interpolation for all types (I).
ASH_API Transform sampleTrack(const AnimTrack& track, float t, const Transform& rest);

}  // namespace ash::nif

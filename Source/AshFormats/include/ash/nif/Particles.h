// Flames, smoke, sparks and steam: what a model's particle controllers ask for, in a form a renderer can work from
// without keeping any state. Layout: spec/nif.md §7; what the fields mean: §7.1 (I, checked by eye).
#pragma once

#include "ash/Export.h"
#include "ash/nif/NifScene.h"

#include <array>
#include <vector>

namespace ash::nif {

struct ParticleSystem {
    Transform emitter;              // the emitter's place in the model: particles leave from its middle, along its axes
    int count = 0;                  // alive at once
    float speed = 0, speedRandom = 0;                  // units a second, and how much of it is chance (full width)
    float tilt = 0, tiltSpread = 0;                    // radians from the emitter's up, plus or minus
    float turn = 0, turnSpread = 0;                    // radians about it, plus or minus
    float life = 1, lifeRandom = 0;                    // seconds, full width
    Vec3 box{};                                        // where they start: full widths
    float size = 1;                                    // half a particle's width
    float grow = 0, fade = 0;                          // seconds in which it grows and shrinks
    Vec3 pull{};                                       // units a second a second, in the model's axes
    std::array<Vec4, 4> colours{{{1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}}};  // at 0, 1/3, 2/3 and all of its life
    bool adds = false;                                 // light added to what is behind, as fire; else drawn over it, as smoke
    MeshMaterial material;
    int32_t shape = -1, from = -1;                     // the blocks of the particles and of what they leave from
    float begin = 0, end = 0, rate = 0;                // seconds between which they leave, and how many a second (0: as many as there is room for)
    int room = 0;                                      // the most the file lets live at once
};

ASH_API std::vector<ParticleSystem> extractParticles(const NifFile& nif, const ExtractOptions& options = {});

struct ParticleStart {
    Vec3 at{}, direction{};         // in the model
    float speed = 0, life = 1, phase = 0;  // phase: how far through its life it is at time nought, 0 to 1
};
// The particles of a system, the same ones every time.
ASH_API std::vector<ParticleStart> particleStarts(const ParticleSystem& system);

}  // namespace ash::nif

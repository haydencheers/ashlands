// A model that is a performance, as the looks of spells are: clouds of particles that leave a moving point, flashes that swell and shrink,
// and shells whose picture slides over them. Worked out once into lists that a renderer can play from the time alone. spec/nif.md §7.2.
#pragma once

#include "ash/Export.h"
#include "ash/nif/NifScene.h"

#include <array>
#include <vector>

namespace ash::nif {

struct Mote {
    Vec3 at{}, speed{};                    // where it is born, in the model; units a second
    float birth = 0, life = 1;             // seconds after the start
    float size = 1, grow = 0, fade = 0;    // half its width; seconds in which it grows and shrinks
};

struct Cloud {
    MeshMaterial material;
    bool adds = false;                     // light added to what is behind; else drawn over it
    bool flash = false;                    // made of flat squares of the model that swell, not of particles: these keep their own picture
    std::array<Vec4, 4> colours{{{1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}}};  // at 0, 1/3, 2/3 and all of a mote's life
    Vec3 pull{};
    std::vector<Mote> motes;
};

struct Shell {
    MeshPart part;                         // its points about its own middle, as large as it ever gets
    std::vector<Transform> way;            // where it is, kShowRate times a second; one: it never moves
    std::vector<float> alpha;              // the same for how much of it is seen; empty: all the while
    float slideU = 0, slideV = 0;          // of the picture, widths a second
    bool faces = false;                    // turned to the eye
};

constexpr float kShowRate = 15.f;

struct Show {
    float length = 1;                      // seconds, once through
    float reach = 0;                       // the furthest anything gets from the model's middle
    std::vector<Cloud> clouds;
    std::vector<Shell> shells;
    bool empty() const { return clouds.empty() && shells.empty(); }
};

// `most` motes to a cloud, of the many some files ask for: the picture is as dense with fewer.
ASH_API Show extractShow(const NifFile& nif, int most = 64);

}  // namespace ash::nif

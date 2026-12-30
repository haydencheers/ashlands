// Scattering (docs/packs-and-mods.md, "Scatter"): grass and small clutter that a pack lets grow on ground pictures. Reading the
// lists of pack.json, and choosing the places in one outdoor cell. The same cell always gives the same places. No engine here.
#pragma once

#include "ash/Export.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ash::esm { class WorldDatabase; struct GroundMesh; struct LandTexture; }
namespace ash::nif { class NifFile; }

namespace ash::scatter {

constexpr float kMetre = 1.f / 0.0132f;  // original units in a metre (docs/units.md)

struct Model {
    std::vector<std::string> lods;  // whole paths on disk, nearest first
    int share = 1;
};
// Metres kept free around each of these.
struct Clear { float doors = 2, paths = 1, objects = 0.2f, harvest = 0.6f; };

struct Entry {
    std::string id;
    std::vector<std::string> on;       // ground pictures, as pack::textureKey
    std::vector<std::string> regions;  // lower case; empty: everywhere
    std::vector<Model> models;
    float perSquareMetre = 1;          // inside a patch
    float patchSize = 4, cover = 1;    // metres; share of the ground that is covered
    float smallest = 1, largest = 1;   // scale
    float sink = 0;                    // metres
    float followSlope = 0.5f;          // 0 upright, 1 along the ground
    float maxSlope = 35;               // degrees
    float lowest = 0.1f, highest = 1000;  // metres above the water
    Clear clear;
    float fadeFrom = 35, fadeTo = 50;  // metres from the eye
    float tint = 0.6f, wind = 0.4f;
    bool floats = false;               // lies on the water, level, over ground as deep as `lowest` to `highest` say
    bool shadow = false;
    bool beside = false;               // grows along with what other packs have on these pictures, and takes nothing from them
};
// One of the pack's models at places of its own ("places"). Looks only, unless it brings a shape to walk against.
struct Spot { std::array<float, 3> at{}, turn{}; float scale = 1; };  // original units; radians, as a placed object's
struct Piece {
    std::string id;
    std::vector<std::string> lods;     // whole paths on disk, nearest first
    std::string shape;                 // likewise; empty: one walks through it
    std::vector<Spot> spots;
    bool shadow = true;
};
struct List {
    std::string pack;
    std::vector<Entry> entries;
    std::vector<Piece> pieces;
    std::vector<std::string> notes;  // what was left out, and why
};

// The "scatter" and "places" of a pack.json whose files are in `folder`. An unknown field is passed over and an entry that cannot be used is
// left out, each with a note. False, with the reason, only if the text is no pack at all.
ASH_API bool readScatter(std::string_view json, const std::string& folder, List& out, std::string& err);

struct Place {
    std::array<float, 3> at{};      // original units, already sunk
    std::array<float, 3> up{0, 0, 1};
    std::array<float, 3> shade{1, 1, 1};  // the land's own vertex colour here
    float yaw = 0, scale = 1;
    float rank = 0;                 // 0 to 1, evenly spread: showing those below 0.5 shows half of them
    const esm::LandTexture* ground = nullptr;  // null: the default ground
    uint16_t list = 0, entry = 0, model = 0;
};

// The triangles of a model as placed objects stand in the world, or null. Called for each object, so the caller remembers them.
using Shapes = std::function<std::shared_ptr<const esm::GroundMesh>(const std::string& model)>;
// What of a model can be seen, for Shapes.
ASH_API std::shared_ptr<const esm::GroundMesh> shapeOf(const nif::NifFile& file);

// Every place in one outdoor cell, for packs in order: the highest that names a ground picture (in that region) decides what
// grows on it. Only those with a rank below `most`.
ASH_API std::vector<Place> scatterCell(const esm::WorldDatabase& db, const std::vector<List>& lists, int x, int y, const Shapes& shapes, float most = 1);

}  // namespace ash::scatter

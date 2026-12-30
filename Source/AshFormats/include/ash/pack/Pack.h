// Art packs (docs/packs-and-mods.md, "Art packs"): reading pack.json, and which pack wins for an original.
#pragma once

#include "ash/Export.h"

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ash::pack {

// File names are whole paths on disk; empty when the pack does not give one.
struct PackMaterial {
    std::string name, type;  // type: opaque, masked, translucent, foliage or glow
    std::string baseColor, normal, orm;
    std::string height;      // of ground: how high each point stands, in red
};
struct PackMesh {
    std::string original;           // "meshes/...", as the file system names it
    std::vector<std::string> lods;  // nearest first
    bool ownCollision = false;       // with a shape of its own: `shape`
    std::string shape;
};
// How open water looks in some regions. Red, green, blue; how much is lost on the way through one centimetre.
struct PackWater {
    std::vector<std::string> regions;  // ids, lower case
    std::array<float, 3> absorption{}, scattering{};
    float roughness = 0.08f, swell = 1.f;  // as the game's own water has them
};
// How a pack's own ground looks near water and close by. All of it off is as before.
struct PackGround {
    float wetEdge = 0;  // metres above still water up to which the ground is wet
    float damp = 0;     // 0 to 1: damp places on low ground beyond that
    float relief = 0;   // metres between the lowest and the highest point of a height picture, seen near by
};
// The air of some regions, as factors on the game's own.
struct PackAir {
    std::vector<std::string> regions;  // ids, lower case
    float haze = 1, mist = 1, mistHeight = 1, warmth = 1, sky = 1;
    float lasting = 0;                 // how much of the thickest mist over water stays all day
};
struct Pack {
    std::string id, name, version, folder;
    std::map<std::string, PackMaterial, std::less<>> materials;
    std::map<std::string, std::string, std::less<>> textures;  // original texture, without its extension -> material
    std::map<std::string, PackMesh, std::less<>> meshes;
    std::vector<PackWater> water;
    std::vector<PackAir> air;
    PackGround ground;
    bool hasGround = false;
    std::vector<std::string> notes;  // entries left out, and why
};
// False, with a reason, if the pack cannot be used at all. An entry that cannot be used is left out and noted.
ASH_API bool readPack(const std::string& folder, Pack& out, std::string& err);

// A file a pack names, as a whole path on disk. False, with the reason, if it is not inside the pack or not there.
ASH_API bool packFile(const std::string& folder, const std::string& name, std::string& to, std::string& why);

// The key of a texture in Pack::textures: normalised, no extension (the game's files name .tga and .bmp for .dds files).
ASH_API std::string textureKey(std::string_view path);

// Packs in order, the first with an entry wins.
class ASH_API PackSet {
public:
    // Every pack in `folder` that its order.txt does not switch off. order.txt has one pack id a line, highest priority
    // first, "-id" for off; packs it does not name follow by name, those whose id begins with "ashlands-" last.
    void open(const std::string& folder, std::vector<std::string>& log);
    void add(Pack pack) { packs_.push_back(std::move(pack)); }
    const std::vector<Pack>& packs() const { return packs_; }
    const PackMaterial* texture(std::string_view original) const;
    // The mesh entry and, in `from`, the pack whose materials it names.
    const PackMesh* mesh(std::string_view original, const Pack*& from) const;
    // The water of a region: of the highest pack that names it, its first entry that does. Null: the game's own.
    const PackWater* water(std::string_view region) const;
    const PackAir* air(std::string_view region) const;  // likewise
    const PackGround* ground() const;                   // of the highest pack that says anything about it

private:
    std::vector<Pack> packs_;
};

}  // namespace ash::pack

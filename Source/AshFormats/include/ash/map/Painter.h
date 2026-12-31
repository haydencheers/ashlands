// Paints the world as seen from straight above, from the player's own files: the ground with its textures and shading,
// the water over it, and everything that stands on it (buildings, rocks, trees, docks). For the map in the game.
// Nothing here is a picture from the game; how it is lit and how the water is tinted are our own choices (I).
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ash/esm/WorldDatabase.h"
#include "ash/image/Image.h"
#include "ash/vfs/FileSystem.h"

namespace ash::world { class MadeLand; }

namespace ash::map {

// A door seen from outdoors, with the name of the place behind it.
struct Doorway {
    std::string place;
    float x = 0, y = 0, z = 0;
};

class ASH_API Painter {
public:
    // Both must outlive the painter.
    Painter(const esm::WorldDatabase& db, const vfs::FileSystem& files);
    ~Painter();
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // Beyond the cut land of plugins: made-up country (it must outlive the painter too). Without it there is sea.
    void setMade(const world::MadeLand* made) { made_ = made; }

    // One outdoor cell, pixels x pixels, north up, opaque. Several threads may paint at once.
    // Things smaller across than `smallest` units are left out.
    // hidden: says which placed things are not there (taken away by the game's scripts).
    using Hidden = std::function<bool(const esm::PlacedRef&)>;
    image::Image paint(int32_t cellX, int32_t cellY, int pixels, float smallest = 100.f, const Hidden& hidden = {}) const;

private:
    struct Model;
    struct Texture;
    struct Store;
    std::shared_ptr<const Model> model(const std::string& name) const;
    std::shared_ptr<const Texture> texture(const std::string& path) const;

    const esm::WorldDatabase& db_;
    const vfs::FileSystem& files_;
    std::unique_ptr<Store> store_;
    const world::MadeLand* made_ = nullptr;
};

// Every outdoor door that leads to a named place indoors.
ASH_API std::vector<Doorway> doorways(const esm::WorldDatabase& db);

}  // namespace ash::map

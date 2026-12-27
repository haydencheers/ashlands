// BC7 and BC5 blocks (the formats of art packs, docs/packs-and-mods.md). Layout from the public Direct3D 11 format
// documentation; the partition and anchor tables were read off, and the decoder checked against, Windows' own decoder.
#pragma once

#include "ash/Export.h"

#include <cstdint>

namespace ash::image {

// One 16-byte block to 16 RGBA pixels, row by row. An invalid block gives transparent black.
ASH_API void decodeBc7Block(const uint8_t* block, uint8_t* rgba);
// Two channels: red and green; blue is 0, alpha 255.
ASH_API void decodeBc5Block(const uint8_t* block, uint8_t* rgba);

}  // namespace ash::image

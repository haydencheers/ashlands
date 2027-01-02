// Packing pictures we make on the player's own computer (docs/plan-enhancements.md) the way graphics cards read them: BC7 for colour, BC5 for the lie of a
// surface. Quick and plain: one of BC7's eight ways (the sixth: two end colours with alpha, sixteen steps between), which suits soft pictures; the formats
// are public (Khronos Data Format Specification).
#pragma once

#include "ash/Export.h"
#include "ash/image/Image.h"

#include <cstdint>
#include <vector>

namespace ash::image {

// 4 x 4 points, RGBA, rows from the top.
ASH_API void encodeBc7Block(const uint8_t px[64], uint8_t out[16]);
// Red and green alone.
ASH_API void encodeBc5Block(const uint8_t px[64], uint8_t out[16]);

enum class Packed { Bc7, Bc5 };
// A whole DDS with all its smaller copies. For Bc5 the picture is a map of normals: the copies are made from the directions, each of full length again.
// Sides must be powers of two. Empty if they are not.
ASH_API std::vector<uint8_t> encodeDds(const Image& picture, Packed how);

// Twice or four times as large, soft: for the alpha of a picture whose colours came larger from elsewhere. `times`: 2 or 4. The edge goes on as it is.
ASH_API std::vector<uint8_t> largerAlpha(const Image& from, uint32_t times);

}  // namespace ash::image

// Texture decoding: DDS (DXT1, DXT3, DXT5, uncompressed 32/24-bit) and TGA (types 2, 3, 10, 11).
// Spec: spec/textures.md. Output is always 8-bit RGBA, top row first.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ash::image {

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // width * height * 4, rows top to bottom
    bool hasAlpha = false;      // any pixel with alpha < 255
};

enum class DdsFormat { Unknown, DXT1, DXT3, DXT5, BGRA32, BGR24 };

struct DdsInfo {
    uint32_t width = 0, height = 0;
    uint32_t mipCount = 1;  // header value 0 is treated as 1 (spec §1)
    DdsFormat format = DdsFormat::Unknown;
    size_t dataOffset = 128;
};

ASH_API bool readDdsInfo(const uint8_t* data, size_t size, DdsInfo& info, std::string& err);
// Decodes mip level `mip` (0 = full size).
ASH_API bool decodeDds(const uint8_t* data, size_t size, Image& out, std::string& err, uint32_t mip = 0);
ASH_API bool decodeTga(const uint8_t* data, size_t size, Image& out, std::string& err);
// Picks the decoder by signature (DDS magic) or file extension.
ASH_API bool decodeTexture(const std::string& path, const uint8_t* data, size_t size, Image& out, std::string& err);

ASH_API const char* ddsFormatName(DdsFormat f);

}  // namespace ash::image

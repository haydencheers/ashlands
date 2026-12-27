// Texture decoding: DDS (DXT1, DXT3, DXT5, BC5, BC7, uncompressed 32/24-bit) and TGA (types 2, 3, 10, 11).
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

enum class DdsFormat { Unknown, DXT1, DXT3, DXT5, BGRA32, BGR24, BC5, BC7 };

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

// An uncompressed PNG, for looking at a texture in other programs.
ASH_API std::vector<uint8_t> encodePng(const Image& img);
ASH_API const char* ddsFormatName(DdsFormat f);

// One stored mip level: where its blocks or pixels are in the file.
struct DdsMip {
    uint32_t width = 0, height = 0;
    size_t offset = 0, size = 0;
};
// Every stored mip level, largest first. A chain cut short by the end of the file stops at the last whole level
// (spec/textures.md). False if not even level 0 fits.
ASH_API bool ddsMips(const uint8_t* data, size_t size, DdsInfo& info, std::vector<DdsMip>& mips, std::string& err);

// Hard-edged alpha (leaves, grass, railings): at most maxMidFraction of the pixels are partly transparent (alpha
// between 25 and 230). Blended materials on such textures render as cut-outs (docs/importer.md "Materials").
ASH_API bool isHardAlpha(const Image& img, double maxMidFraction = 0.1);

// Half-size box-filtered copy (each side halved, at least 1), for mip chains of uncompressed textures.
ASH_API void downsample(const Image& in, Image& out);

}  // namespace ash::image

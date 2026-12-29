// The original's own fonts, Data Files/Fonts: a .fnt with where each letter is, and a .tex with the picture.
// Layout worked out from the files themselves (little endian):
//   .fnt  float size, int32 1, int32 1, char name[284] (of the .tex, without its ending), then 256 letters of 14 floats:
//         0, the corners' places in the picture (0-1: top left, top right, bottom left, bottom right, x and y each),
//         width and height in dots, 0, what is added to the width before the next letter, and the height above the line.
//   .tex  uint32 width, uint32 height, RGBA.
// A letter the font lacks has no width or height, only the space it takes.
#pragma once

#include "ash/Export.h"
#include "ash/image/Image.h"

#include <array>
#include <string>
#include <vector>

namespace ash::text {

struct Glyph {
    float left = 0, top = 0, right = 0, bottom = 0;  // in the picture, 0-1
    float width = 0, height = 0, advance = 0, ascent = 0;
    bool drawn() const { return width > 0 && height > 0; }
};

struct FontFile {
    float size = 0;
    std::string picture;  // the .tex, without folder or ending
    std::array<Glyph, 256> glyphs;
    ASH_API float width(const std::string& text) const;  // dots, at its own size
};

ASH_API bool readFont(const std::vector<uint8_t>& bytes, FontFile& out, std::string& err);
ASH_API bool readFontPicture(const std::vector<uint8_t>& bytes, image::Image& out, std::string& err);

}  // namespace ash::text

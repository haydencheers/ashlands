#include "ash/text/FontFile.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ash::text {

namespace {
constexpr size_t kName = 12, kGlyphs = 296, kGlyph = 14 * 4;
}

float FontFile::width(const std::string& text) const {
    float sum = 0;
    for (const char c : text) sum += glyphs[uint8_t(c)].advance;
    return sum;
}

bool readFont(const std::vector<uint8_t>& bytes, FontFile& out, std::string& err) {
    if (bytes.size() < kGlyphs + 256 * kGlyph) {
        err = "the font file is too short";
        return false;
    }
    std::memcpy(&out.size, bytes.data(), 4);
    const char* name = reinterpret_cast<const char*>(bytes.data()) + kName;
    out.picture.assign(name, std::find(name, name + (kGlyphs - kName), '\0'));
    for (size_t i = 0; i < 256; ++i) {
        float f[14];
        std::memcpy(f, bytes.data() + kGlyphs + i * kGlyph, sizeof f);
        for (const float v : f)
            if (!std::isfinite(v) || std::abs(v) > 4096.f) {
                err = "the font file makes no sense";
                return false;
            }
        Glyph& g = out.glyphs[i];
        g.left = f[1];
        g.top = f[2];
        g.right = f[7];
        g.bottom = f[8];
        g.width = f[9];
        g.height = f[10];
        g.advance = std::max(0.f, f[9] + f[12]);
        g.ascent = f[13];
    }
    if (!(out.size > 0) || out.picture.empty()) {
        err = "the font file names no picture";
        return false;
    }
    return true;
}

bool readFontPicture(const std::vector<uint8_t>& bytes, image::Image& out, std::string& err) {
    uint32_t side[2] = {0, 0};
    if (bytes.size() >= 8) std::memcpy(side, bytes.data(), 8);
    if (!side[0] || !side[1] || side[0] > 4096 || side[1] > 4096 || bytes.size() < 8 + size_t(side[0]) * side[1] * 4) {
        err = "the font's picture is cut short";
        return false;
    }
    out.width = side[0];
    out.height = side[1];
    out.hasAlpha = true;
    out.rgba.assign(bytes.begin() + 8, bytes.begin() + 8 + ptrdiff_t(size_t(side[0]) * side[1] * 4));
    return true;
}

}  // namespace ash::text

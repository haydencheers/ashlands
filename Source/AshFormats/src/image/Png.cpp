#include "ash/image/Image.h"

#include <algorithm>
#include <array>

namespace ash::image {
namespace {
void put32(std::vector<uint8_t>& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back(uint8_t(v >> s)); }

void chunk(std::vector<uint8_t>& o, const char* type, const std::vector<uint8_t>& data) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    put32(o, uint32_t(data.size()));
    const size_t from = o.size();
    for (int i = 0; i < 4; ++i) o.push_back(uint8_t(type[i]));
    o.insert(o.end(), data.begin(), data.end());
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = from; i < o.size(); ++i) crc = table[(crc ^ o[i]) & 255] ^ (crc >> 8);
    put32(o, ~crc);
}
}  // namespace

std::vector<uint8_t> encodePng(const Image& img) {
    std::vector<uint8_t> raw;  // each row after its filter byte (none)
    raw.reserve((size_t(img.width) * 4 + 1) * img.height);
    for (uint32_t y = 0; y < img.height; ++y) {
        raw.push_back(0);
        const uint8_t* row = img.rgba.data() + size_t(y) * img.width * 4;
        raw.insert(raw.end(), row, row + size_t(img.width) * 4);
    }
    std::vector<uint8_t> z{0x78, 0x01};  // zlib, stored blocks
    for (size_t at = 0; at < raw.size();) {
        const size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size());
        for (const size_t v : {n, ~n}) { z.push_back(uint8_t(v)); z.push_back(uint8_t(v >> 8)); }
        z.insert(z.end(), raw.begin() + ptrdiff_t(at), raw.begin() + ptrdiff_t(at + n));
        at += n;
    }
    uint32_t a = 1, b = 0;
    for (const uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    put32(z, b << 16 | a);
    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', 13, 10, 26, 10}, head;
    put32(head, img.width);
    put32(head, img.height);
    for (const int v : {8, 6, 0, 0, 0}) head.push_back(uint8_t(v));
    chunk(out, "IHDR", head);
    chunk(out, "IDAT", z);
    chunk(out, "IEND", {});
    return out;
}
}  // namespace ash::image

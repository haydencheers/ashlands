#include "ash/image/Image.h"
#include "ash/image/Bc7.h"

#include <algorithm>
#include <cstring>

namespace ash::image {

namespace {
uint32_t rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
uint16_t rd16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
// RGB565 → RGB888 with bit replication.
void unpack565(uint16_t c, uint8_t out[3]) {
    uint8_t r = uint8_t((c >> 11) & 31), g = uint8_t((c >> 5) & 63), b = uint8_t(c & 31);
    out[0] = uint8_t((r << 3) | (r >> 2));
    out[1] = uint8_t((g << 2) | (g >> 4));
    out[2] = uint8_t((b << 3) | (b >> 2));
}
// Decodes one 4x4 colour block (8 bytes) into 16 RGBA pixels. `dxt1Alpha` enables the
// 3-colour + transparent mode when c0 <= c1 (DXT1 only).
void decodeColorBlock(const uint8_t* b, uint8_t px[16][4], bool dxt1Alpha) {
    uint16_t c0 = rd16(b), c1 = rd16(b + 2);
    uint8_t pal[4][4];
    unpack565(c0, pal[0]);
    unpack565(c1, pal[1]);
    pal[0][3] = pal[1][3] = 255;
    if (c0 > c1 || !dxt1Alpha) {
        for (int i = 0; i < 3; ++i) {
            pal[2][i] = uint8_t((2 * pal[0][i] + pal[1][i] + 1) / 3);
            pal[3][i] = uint8_t((pal[0][i] + 2 * pal[1][i] + 1) / 3);
        }
        pal[2][3] = pal[3][3] = 255;
    } else {
        for (int i = 0; i < 3; ++i) {
            pal[2][i] = uint8_t((pal[0][i] + pal[1][i]) / 2);
            pal[3][i] = 0;
        }
        pal[2][3] = 255;
        pal[3][3] = 0;
    }
    uint32_t idx = rd32(b + 4);
    for (int i = 0; i < 16; ++i) std::memcpy(px[i], pal[(idx >> (2 * i)) & 3], 4);
}
size_t mipSize(DdsFormat f, uint32_t w, uint32_t h) {
    w = std::max(1u, w);
    h = std::max(1u, h);
    switch (f) {
        case DdsFormat::DXT1: return size_t((w + 3) / 4) * ((h + 3) / 4) * 8;
        case DdsFormat::DXT3:
        case DdsFormat::BC5:
        case DdsFormat::BC7:
        case DdsFormat::DXT5: return size_t((w + 3) / 4) * ((h + 3) / 4) * 16;
        case DdsFormat::BGRA32: return size_t(w) * h * 4;
        case DdsFormat::BGR24: return size_t(w) * h * 3;
        default: return 0;
    }
}
}  // namespace

const char* ddsFormatName(DdsFormat f) {
    switch (f) {
        case DdsFormat::DXT1: return "DXT1";
        case DdsFormat::DXT3: return "DXT3";
        case DdsFormat::DXT5: return "DXT5";
        case DdsFormat::BGRA32: return "BGRA32";
        case DdsFormat::BGR24: return "BGR24";
        case DdsFormat::BC5: return "BC5";
        case DdsFormat::BC7: return "BC7";
        default: return "Unknown";
    }
}

bool readDdsInfo(const uint8_t* d, size_t n, DdsInfo& info, std::string& err) {
    if (n < 128 || std::memcmp(d, "DDS ", 4) != 0 || rd32(d + 4) != 124) {
        err = "not a DDS file";
        return false;
    }
    info = {};
    info.height = rd32(d + 12);
    info.width = rd32(d + 16);
    info.mipCount = std::max(1u, rd32(d + 28));
    uint32_t pfFlags = rd32(d + 80);
    if (pfFlags & 0x4) {  // DDPF_FOURCC
        if (std::memcmp(d + 84, "DXT1", 4) == 0) info.format = DdsFormat::DXT1;
        else if (std::memcmp(d + 84, "DXT3", 4) == 0) info.format = DdsFormat::DXT3;
        else if (std::memcmp(d + 84, "DXT5", 4) == 0) info.format = DdsFormat::DXT5;
        else if (std::memcmp(d + 84, "DX10", 4) == 0 && n >= 148) {  // art packs: BC7 (98, sRGB 99) and BC5 (83)
            const uint32_t dxgi = rd32(d + 128);
            info.format = dxgi == 98 || dxgi == 99 ? DdsFormat::BC7 : dxgi == 83 ? DdsFormat::BC5 : DdsFormat::Unknown;
            info.dataOffset = 148;
        }
    } else if (pfFlags & 0x40) {  // DDPF_RGB
        uint32_t bits = rd32(d + 88), rMask = rd32(d + 92), gMask = rd32(d + 96), bMask = rd32(d + 100);
        if (bits == 32 && rMask == 0x00ff0000 && gMask == 0x0000ff00 && bMask == 0x000000ff) info.format = DdsFormat::BGRA32;
        else if (bits == 24 && rMask == 0x00ff0000 && gMask == 0x0000ff00 && bMask == 0x000000ff) info.format = DdsFormat::BGR24;
    }
    if (info.format == DdsFormat::Unknown) {
        err = "unsupported DDS pixel format";
        return false;
    }
    if (info.width == 0 || info.height == 0 || info.width > 16384 || info.height > 16384) {
        err = "implausible DDS dimensions";
        return false;
    }
    return true;
}

bool decodeDds(const uint8_t* d, size_t n, Image& out, std::string& err, uint32_t mip) {
    DdsInfo info;
    if (!readDdsInfo(d, n, info, err)) return false;
    if (mip >= info.mipCount) {
        err = "mip level out of range";
        return false;
    }
    size_t off = info.dataOffset;
    uint32_t w = info.width, h = info.height;
    for (uint32_t m = 0; m < mip; ++m) {
        off += mipSize(info.format, w, h);
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    size_t need = mipSize(info.format, w, h);
    if (off + need > n) {
        err = "DDS data truncated";
        return false;
    }
    const uint8_t* src = d + off;
    out.width = w;
    out.height = h;
    out.rgba.assign(size_t(w) * h * 4, 0);
    out.hasAlpha = false;
    auto put = [&](uint32_t x, uint32_t y, const uint8_t px[4]) {
        if (x >= w || y >= h) return;
        std::memcpy(&out.rgba[(size_t(y) * w + x) * 4], px, 4);
        if (px[3] != 255) out.hasAlpha = true;
    };
    switch (info.format) {
        case DdsFormat::BC5:
        case DdsFormat::BC7:
            for (uint32_t by = 0; by < (h + 3) / 4; ++by)
                for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
                    uint8_t px[64];
                    const uint8_t* blk = src + (size_t(by) * ((w + 3) / 4) + bx) * 16;
                    if (info.format == DdsFormat::BC7) decodeBc7Block(blk, px);
                    else decodeBc5Block(blk, px);
                    for (uint32_t i = 0; i < 16; ++i) put(bx * 4 + i % 4, by * 4 + i / 4, px + i * 4);
                }
            break;
        case DdsFormat::DXT1:
        case DdsFormat::DXT3:
        case DdsFormat::DXT5: {
            const size_t blockBytes = info.format == DdsFormat::DXT1 ? 8 : 16;
            const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
            for (uint32_t by = 0; by < bh; ++by)
                for (uint32_t bx = 0; bx < bw; ++bx) {
                    const uint8_t* blk = src + (size_t(by) * bw + bx) * blockBytes;
                    uint8_t px[16][4];
                    if (info.format == DdsFormat::DXT1) {
                        decodeColorBlock(blk, px, true);
                    } else {
                        decodeColorBlock(blk + 8, px, false);
                        if (info.format == DdsFormat::DXT3) {
                            // 16 explicit 4-bit alphas, row-major, low nibble first.
                            for (int i = 0; i < 16; ++i) {
                                uint8_t a4 = uint8_t((blk[i / 2] >> ((i & 1) * 4)) & 0xf);
                                px[i][3] = uint8_t(a4 * 17);
                            }
                        } else {
                            // DXT5: two endpoints + 16 3-bit indices (48 bits).
                            uint8_t a0 = blk[0], a1 = blk[1], pal[8];
                            pal[0] = a0;
                            pal[1] = a1;
                            if (a0 > a1)
                                for (int i = 1; i < 7; ++i) pal[i + 1] = uint8_t(((7 - i) * a0 + i * a1 + 3) / 7);
                            else {
                                for (int i = 1; i < 5; ++i) pal[i + 1] = uint8_t(((5 - i) * a0 + i * a1 + 2) / 5);
                                pal[6] = 0;
                                pal[7] = 255;
                            }
                            uint64_t bits = 0;
                            for (int i = 0; i < 6; ++i) bits |= uint64_t(blk[2 + i]) << (8 * i);
                            for (int i = 0; i < 16; ++i) px[i][3] = pal[(bits >> (3 * i)) & 7];
                        }
                    }
                    for (int i = 0; i < 16; ++i) put(bx * 4 + uint32_t(i % 4), by * 4 + uint32_t(i / 4), px[i]);
                }
            break;
        }
        case DdsFormat::BGRA32:
            for (uint32_t y = 0; y < h; ++y)
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t* s = src + (size_t(y) * w + x) * 4;
                    uint8_t px[4] = {s[2], s[1], s[0], s[3]};
                    put(x, y, px);
                }
            break;
        case DdsFormat::BGR24:
            for (uint32_t y = 0; y < h; ++y)
                for (uint32_t x = 0; x < w; ++x) {
                    const uint8_t* s = src + (size_t(y) * w + x) * 3;
                    uint8_t px[4] = {s[2], s[1], s[0], 255};
                    put(x, y, px);
                }
            break;
        default: err = "unsupported"; return false;
    }
    return true;
}

bool decodeTga(const uint8_t* d, size_t n, Image& out, std::string& err) {
    if (n < 18) {
        err = "TGA too small";
        return false;
    }
    uint8_t idLen = d[0], cmapType = d[1], type = d[2];
    uint16_t w = rd16(d + 12), h = rd16(d + 14);
    uint8_t bpp = d[16], desc = d[17];
    if (cmapType != 0 || !(type == 2 || type == 3 || type == 10 || type == 11) ||
        !(bpp == 8 || bpp == 24 || bpp == 32) || w == 0 || h == 0) {
        err = "unsupported TGA variant";
        return false;
    }
    const size_t bytesPP = bpp / 8, pixels = size_t(w) * h;
    std::vector<uint8_t> raw(pixels * bytesPP);
    size_t p = 18 + idLen;
    if (type == 2 || type == 3) {
        if (p + raw.size() > n) {
            err = "TGA truncated";
            return false;
        }
        std::memcpy(raw.data(), d + p, raw.size());
    } else {  // RLE
        size_t o = 0;
        while (o < raw.size()) {
            if (p >= n) {
                err = "TGA RLE truncated";
                return false;
            }
            uint8_t hdr = d[p++];
            size_t count = size_t(hdr & 0x7f) + 1;
            if (o + count * bytesPP > raw.size()) {
                err = "TGA RLE overrun";
                return false;
            }
            if (hdr & 0x80) {
                if (p + bytesPP > n) { err = "TGA RLE truncated"; return false; }
                for (size_t i = 0; i < count; ++i) std::memcpy(&raw[o + i * bytesPP], d + p, bytesPP);
                p += bytesPP;
            } else {
                if (p + count * bytesPP > n) { err = "TGA RLE truncated"; return false; }
                std::memcpy(&raw[o], d + p, count * bytesPP);
                p += count * bytesPP;
            }
            o += count * bytesPP;
        }
    }
    out.width = w;
    out.height = h;
    out.rgba.assign(pixels * 4, 255);
    out.hasAlpha = false;
    const bool topOrigin = (desc & 0x20) != 0;
    for (uint32_t y = 0; y < h; ++y) {
        uint32_t srcRow = topOrigin ? y : (h - 1 - y);
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t* s = &raw[(size_t(srcRow) * w + x) * bytesPP];
            uint8_t* t = &out.rgba[(size_t(y) * w + x) * 4];
            if (bytesPP == 1) {
                t[0] = t[1] = t[2] = s[0];
            } else {
                t[0] = s[2];
                t[1] = s[1];
                t[2] = s[0];
                if (bytesPP == 4) {
                    t[3] = s[3];
                    if (s[3] != 255) out.hasAlpha = true;
                }
            }
        }
    }
    return true;
}

bool decodeTexture(const std::string& path, const uint8_t* d, size_t n, Image& out, std::string& err) {
    if (n >= 4 && std::memcmp(d, "DDS ", 4) == 0) return decodeDds(d, n, out, err);
    std::string lower = path;
    for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".tga") == 0) return decodeTga(d, n, out, err);
    err = "unknown texture format: " + path;
    return false;
}

}  // namespace ash::image

namespace ash::image {

bool ddsMips(const uint8_t* d, size_t n, DdsInfo& info, std::vector<DdsMip>& mips, std::string& err) {
    mips.clear();
    if (!readDdsInfo(d, n, info, err)) return false;
    size_t off = info.dataOffset;
    uint32_t w = info.width, h = info.height;
    for (uint32_t m = 0; m < info.mipCount; ++m) {
        const size_t need = mipSize(info.format, w, h);
        if (need == 0 || off + need > n) break;
        mips.push_back({w, h, off, need});
        off += need;
        if (w == 1 && h == 1) break;
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    if (mips.empty()) {
        err = "DDS data truncated";
        return false;
    }
    return true;
}

bool isHardAlpha(const Image& img, double maxMidFraction) {
    if (!img.hasAlpha) return false;
    const size_t count = size_t(img.width) * img.height;
    size_t mid = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t a = img.rgba[i * 4 + 3];
        if (a > 24 && a < 231) ++mid;
    }
    return count && double(mid) / double(count) < maxMidFraction;
}

void downsample(const Image& in, Image& result) {
    Image out;  // built apart, so in and result may be the same image
    out.width = std::max(1u, in.width / 2);
    out.height = std::max(1u, in.height / 2);
    out.rgba.assign(size_t(out.width) * out.height * 4, 0);
    out.hasAlpha = false;
    for (uint32_t y = 0; y < out.height; ++y)
        for (uint32_t x = 0; x < out.width; ++x) {
            uint32_t sum[4] = {0, 0, 0, 0}, taps = 0;
            for (uint32_t dy = 0; dy < 2; ++dy)
                for (uint32_t dx = 0; dx < 2; ++dx) {
                    const uint32_t sx = std::min(in.width - 1, x * 2 + dx), sy = std::min(in.height - 1, y * 2 + dy);
                    const uint8_t* p = &in.rgba[(size_t(sy) * in.width + sx) * 4];
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                    ++taps;
                }
            uint8_t* q = &out.rgba[(size_t(y) * out.width + x) * 4];
            for (int c = 0; c < 4; ++c) q[c] = uint8_t((sum[c] + taps / 2) / taps);
            if (q[3] != 255) out.hasAlpha = true;
        }
    result = std::move(out);
}

}  // namespace ash::image

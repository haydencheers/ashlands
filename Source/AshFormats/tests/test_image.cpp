// Tests for spec/textures.md.
#include <cstring>

#include "ash/bsa/BsaArchive.h"
#include "ash/image/Image.h"
#include "test.h"

using namespace ash::image;

namespace {
std::vector<uint8_t> ddsHeader(uint32_t w, uint32_t h, const char* fourcc, uint32_t mips) {
    std::vector<uint8_t> d(128, 0);
    std::memcpy(d.data(), "DDS ", 4);
    auto put = [&](size_t o, uint32_t v) { std::memcpy(&d[o], &v, 4); };
    put(4, 124);
    put(12, h);
    put(16, w);
    put(28, mips);
    put(76, 32);
    put(80, 4);
    std::memcpy(&d[84], fourcc, 4);
    return d;
}
}  // namespace

// spec §2: a DXT1 block with c0 = pure red (0xF800), c1 = pure blue (0x001F) and indices
// 0,1,2,3 on the first row decodes to red, blue, 2/3 red + 1/3 blue, 1/3 red + 2/3 blue.
TEST(dxt1_block_four_colour_mode) {
    auto d = ddsHeader(4, 4, "DXT1", 1);
    uint8_t blk[8] = {0x00, 0xF8, 0x1F, 0x00, 0b11100100, 0, 0, 0};
    d.insert(d.end(), blk, blk + 8);
    Image img;
    std::string err;
    CHECK(decodeDds(d.data(), d.size(), img, err));
    CHECK_EQ(img.width, 4u);
    auto px = [&](int x, int y, int c) { return int(img.rgba[(size_t(y) * 4 + x) * 4 + c]); };
    CHECK_EQ(px(0, 0, 0), 255);
    CHECK_EQ(px(0, 0, 2), 0);
    CHECK_EQ(px(1, 0, 0), 0);
    CHECK_EQ(px(1, 0, 2), 255);
    CHECK_EQ(px(2, 0, 0), 170);
    CHECK_EQ(px(2, 0, 2), 85);
    CHECK_EQ(px(3, 0, 0), 85);
    CHECK_EQ(px(3, 0, 2), 170);
    CHECK_EQ(px(0, 1, 0), 255);  // index 0 on later rows
    CHECK(!img.hasAlpha);
}

// spec §2: c0 <= c1 selects 3-colour mode where index 3 is transparent black.
TEST(dxt1_block_transparent_mode) {
    auto d = ddsHeader(4, 4, "DXT1", 1);
    uint8_t blk[8] = {0x1F, 0x00, 0x00, 0xF8, 0xFF, 0xFF, 0xFF, 0xFF};
    d.insert(d.end(), blk, blk + 8);
    Image img;
    std::string err;
    CHECK(decodeDds(d.data(), d.size(), img, err));
    CHECK_EQ(int(img.rgba[3]), 0);
    CHECK(img.hasAlpha);
}

// spec §2: DXT3 explicit alpha, low nibble first.
TEST(dxt3_explicit_alpha) {
    auto d = ddsHeader(4, 4, "DXT3", 1);
    uint8_t blk[16] = {0xF0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0};
    d.insert(d.end(), blk, blk + 16);
    Image img;
    std::string err;
    CHECK(decodeDds(d.data(), d.size(), img, err));
    CHECK_EQ(int(img.rgba[3]), 0);    // pixel 0: low nibble 0
    CHECK_EQ(int(img.rgba[7]), 255);  // pixel 1: high nibble F
    CHECK_EQ(int(img.rgba[0]), 255);  // white colour
}

TEST(tga_uncompressed_bottom_up) {
    // 2x2 type-2 24-bit, bottom-left origin: rows stored bottom row first.
    std::vector<uint8_t> t(18, 0);
    t[2] = 2;
    t[12] = 2;
    t[14] = 2;
    t[16] = 24;
    uint8_t px[] = {0, 0, 255, 0, 0, 255,   // bottom row: red red (BGR)
                    255, 0, 0, 255, 0, 0};  // top row: blue blue
    t.insert(t.end(), px, px + sizeof px);
    Image img;
    std::string err;
    CHECK(decodeTga(t.data(), t.size(), img, err));
    CHECK_EQ(int(img.rgba[2]), 255);  // top-left is blue
    CHECK_EQ(int(img.rgba[0]), 0);
    CHECK_EQ(int(img.rgba[8]), 255);  // bottom-left is red
}

TEST(tga_rle) {
    std::vector<uint8_t> t(18, 0);
    t[2] = 10;
    t[12] = 3;
    t[14] = 1;
    t[16] = 32;
    t[17] = 0x28;  // top-left origin, 8 alpha bits
    uint8_t body[] = {0x82, 10, 20, 30, 40};  // run of 3 identical pixels
    t.insert(t.end(), body, body + sizeof body);
    Image img;
    std::string err;
    CHECK(decodeTga(t.data(), t.size(), img, err));
    CHECK_EQ(int(img.rgba[8 + 0]), 30);
    CHECK_EQ(int(img.rgba[8 + 3]), 40);
    CHECK(img.hasAlpha);
}

// spec §1: every archived DDS decodes at every mip level and the mip chain fits the file.
TEST(dds_every_archived_texture_decodes) {
    REQUIRE_DATA();
    std::map<std::string, size_t> formats;
    size_t files = 0, failures = 0, alpha = 0, mipLevels = 0;
    size_t mipListMismatch = 0;
    std::vector<uint8_t> bytes;
    std::string err;
    for (const char* name : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) {
        ash::bsa::BsaArchive a;
        CHECK(a.open(ashtest::dataDir() + "/" + name, err));
        for (auto& e : a.entries()) {
            if (!ash::bsa::BsaArchive::normalize(e.path).ends_with(".dds")) continue;
            if (!a.read(e, bytes, err)) { ++failures; continue; }
            ++files;
            DdsInfo info;
            if (!readDdsInfo(bytes.data(), bytes.size(), info, err)) {
                if (failures++ < 5) std::printf("      %s: %s\n", e.path.c_str(), err.c_str());
                continue;
            }
            formats[ddsFormatName(info.format)]++;
            // The raw mip list (uploaded as-is at runtime) agrees with level-by-level decoding.
            std::vector<DdsMip> mips;
            DdsInfo mipInfo;
            if (!ddsMips(bytes.data(), bytes.size(), mipInfo, mips, err) || mips.size() != info.mipCount) ++mipListMismatch;
            else if (mips.back().offset + mips.back().size > bytes.size()) ++mipListMismatch;
            for (uint32_t m = 0; m < info.mipCount; ++m) {
                Image img;
                if (!decodeDds(bytes.data(), bytes.size(), img, err, m)) {
                    if (failures++ < 5) std::printf("      %s mip %u: %s\n", e.path.c_str(), m, err.c_str());
                    break;
                }
                ++mipLevels;
                if (m == 0 && img.hasAlpha) ++alpha;
            }
        }
    }
    std::printf("    %zu DDS files, %zu mip levels decoded, %zu with alpha, %zu failures\n", files, mipLevels, alpha, failures);
    for (auto& [k, v] : formats) std::printf("      %s: %zu\n", k.c_str(), v);
    CHECK_EQ(failures, size_t(0));
    CHECK_EQ(files, size_t(6319));
    CHECK_EQ(mipListMismatch, size_t(0));
}

// spec §3: the loose splash screens in Data Files\Splash are TGA and must decode.
TEST(tga_loose_textures_decode) {
    REQUIRE_DATA();
    namespace fs = std::filesystem;
    fs::path dir = fs::path(ashtest::dataDir()) / "Splash";
    if (!fs::exists(dir)) { std::printf("    (no Splash folder)\n"); return; }
    size_t files = 0, failures = 0;
    for (auto& f : fs::recursive_directory_iterator(dir)) {
        auto ext = f.path().extension().string();
        for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".tga") continue;
        auto bytes = ashtest::readFile(f.path().string());
        Image img;
        std::string err;
        ++files;
        if (!decodeTga(bytes.data(), bytes.size(), img, err)) {
            if (failures++ < 5) std::printf("      %s: %s\n", f.path().string().c_str(), err.c_str());
        }
    }
    std::printf("    %zu splash TGA files, %zu failures\n", files, failures);
    CHECK_EQ(failures, size_t(0));
}

TEST(image_hard_alpha_and_downsample) {
    Image img;
    img.width = 4;
    img.height = 2;
    img.rgba.assign(4 * 2 * 4, 255);
    CHECK(!isHardAlpha(img));  // no alpha at all
    img.hasAlpha = true;
    for (int i = 0; i < 4; ++i) img.rgba[size_t(i) * 4 + 3] = 0;  // top row clear, bottom solid: a cut-out
    CHECK(isHardAlpha(img));
    img.rgba[4 * 4 + 3] = 128;  // one soft pixel in eight: 12.5% > 10%
    CHECK(!isHardAlpha(img));

    Image half;
    downsample(img, half);
    CHECK_EQ(half.width, 2u);
    CHECK_EQ(half.height, 1u);
    // Left 2x2 block: alphas 0, 0, 128, 255 -> (383 + 2) / 4 = 96.
    CHECK_EQ(int(half.rgba[3]), 96);
    CHECK(half.hasAlpha);
    Image one;
    downsample(half, one);
    const int keep = one.rgba[3];
    downsample(one, one);  // in place: 1x1 stays 1x1 with the same pixel
    CHECK_EQ(int(one.rgba[3]), keep);
    CHECK_EQ(one.width, 1u);
    CHECK_EQ(one.height, 1u);
}

// ---- Packing (ash/image/Encode.h): what goes in comes out of our own decoder, nearly ----
#include "ash/image/Encode.h"
#include <cmath>
namespace {
// A picture of our own: slopes of colour, rings, a little noise, and alpha that falls off.
ash::image::Image drawn(uint32_t w, uint32_t h, bool alpha) {
    ash::image::Image p;
    p.width = w; p.height = h; p.hasAlpha = alpha; p.rgba.resize(size_t(w) * h * 4);
    uint32_t n = 7;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            n = n * 1664525 + 1013904223;
            uint8_t* t = &p.rgba[(size_t(y) * w + x) * 4];
            const double r = std::sqrt(double(x * x + y * y));
            t[0] = uint8_t(128 + 90 * std::sin(r / 9) + (n >> 29)); t[1] = uint8_t(60 + 120.0 * x / w + (n >> 28 & 7)); t[2] = uint8_t(40 + 100.0 * y / h); t[3] = alpha ? uint8_t(255.0 * x / w) : 255;
        }
    return p;
}
double off(const ash::image::Image& a, const ash::image::Image& b, int channels) {
    double s = 0;
    for (size_t i = 0; i < a.rgba.size(); i += 4) for (int k = 0; k < channels; ++k) { const double d = double(a.rgba[i + k]) - b.rgba[i + k]; s += d * d; }
    return std::sqrt(s / (double(a.rgba.size()) / 4 * channels));
}
}  // namespace
TEST(image_packs_bc7_and_reads_it_again) {
    for (const bool alpha : {false, true}) {
        const auto p = drawn(64, 32, alpha);
        const auto d = ash::image::encodeDds(p, ash::image::Packed::Bc7);
        ash::image::DdsInfo i; ash::image::Image q; std::string e;
        CHECK(ash::image::readDdsInfo(d.data(), d.size(), i, e));
        CHECK(i.format == ash::image::DdsFormat::BC7); CHECK_EQ(i.mipCount, 7u); CHECK_EQ(i.width, 64u); CHECK_EQ(i.height, 32u);
        CHECK(ash::image::decodeDds(d.data(), d.size(), q, e));
        const double o = off(p, q, 4);
        std::printf("    off by %.2f of 255\n", o);
        CHECK(o < (alpha ? 6.0 : 4.0));
        CHECK(ash::image::decodeDds(d.data(), d.size(), q, e, 6)); CHECK_EQ(q.width, 1u);
    }
    ash::image::Image one = drawn(4, 4, false);
    for (size_t i = 0; i < one.rgba.size(); i += 4) { one.rgba[i] = 200; one.rgba[i + 1] = 17; one.rgba[i + 2] = 90; }
    const auto d = ash::image::encodeDds(one, ash::image::Packed::Bc7);
    ash::image::Image q; std::string e;
    CHECK(ash::image::decodeDds(d.data(), d.size(), q, e)); CHECK(off(one, q, 4) <= 1.0);  // one colour is that colour
    CHECK(ash::image::encodeDds(drawn(48, 32, false), ash::image::Packed::Bc7).empty());
}
TEST(image_packs_bc5_and_reads_it_again) {
    auto p = drawn(32, 32, false);
    for (size_t i = 0; i < p.rgba.size(); i += 4) { const double a = double(i) / 400, x = 0.4 * std::sin(a), y = 0.3 * std::cos(a / 3); p.rgba[i] = uint8_t(127.5 * (x + 1)); p.rgba[i + 1] = uint8_t(127.5 * (y + 1)); p.rgba[i + 2] = uint8_t(127.5 * (std::sqrt(1 - x * x - y * y) + 1)); }
    const auto d = ash::image::encodeDds(p, ash::image::Packed::Bc5);
    ash::image::Image q; std::string e;
    CHECK(ash::image::decodeDds(d.data(), d.size(), q, e));
    CHECK(off(p, q, 2) < 3.0);
}
TEST(image_alpha_grows_with_its_picture) {
    auto p = drawn(8, 8, true);
    const auto a = ash::image::largerAlpha(p, 4);
    CHECK_EQ(a.size(), size_t(32 * 32));
    for (uint32_t y = 0; y < 8; ++y) for (uint32_t x = 0; x < 8; ++x) { int s = 0; for (int i = 0; i < 16; ++i) s += a[(y * 4 + i / 4) * 32 + x * 4 + i % 4]; CHECK(std::abs(s / 16 - int(p.rgba[(y * 8 + x) * 4 + 3])) < 8); }
}

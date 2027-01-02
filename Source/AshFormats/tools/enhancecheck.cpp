// enhancecheck <Data Files> <folder of finer pictures>: each of them beside the original it was made from (docs/enhancements.md). Names those whose
// colours or holes went somewhere else: the average of the whole, and of each of 8 x 8 fields.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>

#include "ash/bsa/BsaArchive.h"
#include "ash/image/Image.h"

using Field = std::array<double, 4>;
static std::vector<Field> fields(const ash::image::Image& p) {
    std::vector<Field> f(64, Field{});
    for (uint32_t y = 0; y < p.height; ++y)
        for (uint32_t x = 0; x < p.width; ++x)
            for (size_t c = 0; c < 4; ++c) f[size_t(y * 8 / p.height) * 8 + x * 8 / p.width][c] += p.rgba[(size_t(y) * p.width + x) * 4 + c];
    for (Field& v : f) for (double& c : v) c /= double(p.width) * p.height / 64;
    return f;
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: enhancecheck <Data Files> <folder>\n"); return 2; }
    std::string err;
    ash::bsa::ArchiveSet set;
    for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[1]) + "/" + n, err);
    size_t many = 0, far = 0;
    double worst = 0, sum = 0;
    const std::string end = "_bc.dds";
    for (const auto& e : std::filesystem::directory_iterator(argv[2])) {
        const std::string name = e.path().filename().string();
        if (name.size() < end.size() + 9 || !name.ends_with(end)) continue;
        const std::string plain = name.substr(0, name.size() - end.size() - 9);
        std::vector<uint8_t> bytes;
        std::string path = "textures/" + plain + ".dds";
        if (!set.read(path, bytes, err) && !set.read(path = "textures/" + plain + ".tga", bytes, err)) continue;  // a mod's, or in a folder below
        std::ifstream f(e.path(), std::ios::binary);
        const std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
        ash::image::Image was, is;
        if (!ash::image::decodeTexture(path, bytes.data(), bytes.size(), was, err) || !ash::image::decodeDds(reinterpret_cast<const uint8_t*>(b.data()), b.size(), is, err)) { std::printf("%s: cannot be read\n", name.c_str()); ++far; continue; }
        ++many;
        const auto x = fields(was), y = fields(is);
        double most = 0;
        for (size_t i = 0; i < 64; ++i)
            for (size_t c = 0; c < 4; ++c)
                if (c == 3 || x[i][3] > 8) most = std::max(most, std::abs(x[i][c] - y[i][c]));  // what is a hole has no colour
        sum += most;
        worst = std::max(worst, most);
        if (most > 24) { ++far; std::printf("%-44s %4u x %-4u  farthest field %.0f\n", plain.c_str(), was.width, was.height, most); }
    }
    std::printf("%zu pictures, farthest field on average %.1f of 255, at worst %.0f; %zu beyond 24\n", many, many ? sum / double(many) : 0.0, worst, far);
    return 0;
}

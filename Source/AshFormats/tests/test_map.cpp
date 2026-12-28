// The map's painter (ash/map/Painter.h), on the player's own files.
#include <algorithm>
#include <array>
#include <cmath>

#include "ash/map/Painter.h"
#include "ash/vfs/Ownership.h"
#include "test.h"

using namespace ash;

namespace {

struct Files {
    esm::WorldDatabase db;
    vfs::FileSystem files;
    bool ok = false;
    Files() {
        std::string err;
        if (ashtest::dataDir().empty()) return;
        ok = db.addFile(ashtest::dataDir() + "/Morrowind.esm", err) && files.openDataFiles(ashtest::dataDir(), vfs::requiredArchives(), err);
    }
};

std::array<double, 3> mean(const image::Image& img, uint32_t x0, uint32_t x1) {
    std::array<double, 3> sum{};
    for (uint32_t y = 0; y < img.height; ++y)
        for (uint32_t x = x0; x < x1; ++x)
            for (size_t c = 0; c < 3; ++c) sum[c] += img.rgba[(size_t(y) * img.width + x) * 4 + c];
    for (double& s : sum) s /= double(x1 - x0) * img.height;
    return sum;
}

}  // namespace

TEST(map_paints_land_sea_and_buildings) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    const Files f;
    CHECK(f.ok);
    const map::Painter painter(f.db, f.files);

    // Far out at sea: blue, and the same everywhere.
    const image::Image sea = painter.paint(-25, -25, 16);
    CHECK(sea.width == 16 && sea.height == 16 && sea.rgba.size() == 16 * 16 * 4);
    const auto blue = mean(sea, 0, 16);
    CHECK(blue[2] > blue[1] && blue[1] > blue[0] * 1.5);

    // Balmora: its houses and bridges change a good part of the picture, and are lighter than the ground they stand on.
    const image::Image town = painter.paint(-3, -2, 128);
    const image::Image bare = painter.paint(-3, -2, 128, 100.f, [](const esm::PlacedRef&) { return true; });
    size_t changed = 0;
    for (size_t i = 0; i < town.rgba.size(); i += 4)
        if (std::abs(int(town.rgba[i]) - int(bare.rgba[i])) > 12) ++changed;
    CHECK(changed > 128 * 128 / 8 && changed < 128 * 128 * 9 / 10);

    // Green in the Grazelands, grey in the ashlands: the ground's own colours, not one colour for all.
    const auto grass = mean(painter.paint(11, 8, 32), 0, 32), ash = mean(painter.paint(2, 8, 32), 0, 32);
    CHECK(grass[1] - grass[2] > 25);
    CHECK(std::abs(ash[1] - ash[2]) < 15);

    // Neighbouring cells meet without a seam.
    const image::Image west = painter.paint(-3, -3, 64), east = painter.paint(-2, -3, 64);
    const auto a = mean(west, 62, 64), b = mean(east, 0, 2);
    for (size_t c = 0; c < 3; ++c) CHECK(std::abs(a[c] - b[c]) < 8);
}

TEST(map_names_the_doors) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    const Files f;
    CHECK(f.ok);
    const std::vector<map::Doorway> doors = map::doorways(f.db);
    CHECK(doors.size() > 500);
    const auto it = std::find_if(doors.begin(), doors.end(), [](const map::Doorway& d) { return d.place == "Balmora, Guild of Mages"; });
    CHECK(it != doors.end());
    if (it != doors.end()) CHECK(std::floor(it->x / esm::kCellSize) == -3 && std::floor(it->y / esm::kCellSize) == -2 - 0);
}

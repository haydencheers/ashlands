// mappaint: paints a block of outdoor cells from above, to look at the map's painter (ash/map/Painter.h).
//   mappaint <Data Files> <x0> <y0> <x1> <y1> <pixels per cell> <out.png>
// The picture shows the game's own art: keep it out of the repository.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "ash/map/Painter.h"
#include "ash/vfs/Ownership.h"

using namespace ash;

int main(int argc, char** argv) {
    if (argc < 8) { std::fprintf(stderr, "mappaint <Data Files> <x0> <y0> <x1> <y1> <pixels per cell> <out.png>\n"); return 2; }
    const std::string data = argv[1];
    const int x0 = std::atoi(argv[2]), y0 = std::atoi(argv[3]), x1 = std::atoi(argv[4]), y1 = std::atoi(argv[5]), n = std::atoi(argv[6]);
    esm::WorldDatabase db;
    vfs::FileSystem files;
    std::string err;
    for (const char* master : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"})
        if (!db.addFile(data + master, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    if (!files.openDataFiles(data, vfs::requiredArchives(), err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    const int across = x1 - x0 + 1, down = y1 - y0 + 1;
    image::Image all;
    all.width = uint32_t(across * n);
    all.height = uint32_t(down * n);
    all.rgba.resize(size_t(all.width) * all.height * 4);
    const auto t0 = std::chrono::steady_clock::now();
    const map::Painter painter(db, files);
    std::atomic<int> next{0};
    std::vector<std::thread> crew;
    for (unsigned t = 0; t < std::max(1u, std::thread::hardware_concurrency() / 2); ++t)
        crew.emplace_back([&] {
            for (int i; (i = next++) < across * down;) {
                const int cx = i % across, cy = i / across;
                const image::Image one = painter.paint(x0 + cx, y1 - cy, n, esm::kCellSize / float(n) * 1.5f);
                for (int y = 0; y < n; ++y)
                    std::copy_n(&one.rgba[size_t(y) * n * 4], size_t(n) * 4, &all.rgba[((size_t(cy) * n + y) * all.width + size_t(cx) * n) * 4]);
            }
        });
    for (std::thread& t : crew) t.join();
    std::printf("%d cells of %d pixels in %.2f s\n", across * down, n, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    const std::vector<uint8_t> png = image::encodePng(all);
    std::FILE* f = std::fopen(argv[7], "wb");
    if (!f) return 1;
    std::fwrite(png.data(), 1, png.size(), f);
    std::fclose(f);
    return 0;
}

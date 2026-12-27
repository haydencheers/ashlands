// leakgate: refuses to let original game material out (docs/leak-gate.md).
//   leakgate <Data Files> <index file> <folder> [--release]
// The index is made on first use (some seconds) and holds material made from the originals: keep it out of repositories.
// Exit code: 0 passed, 1 refused, 2 could not check. Only 0 may be released.
#include <chrono>
#include <cstdio>
#include <string>

#include "ash/pack/LeakGate.h"

using namespace ash::pack;

int main(int argc, char** argv) {
    const bool release = argc == 5 && std::string(argv[4]) == "--release";
    if (argc != 4 && !release) {
        std::fprintf(stderr, "usage: leakgate <Data Files> <index file> <folder> [--release]\n");
        return 2;
    }
    const auto began = std::chrono::steady_clock::now();
    const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(); };
    LeakIndex index;
    std::string err;
    bool built = false;
    if (!buildOrLoad(index, argv[1], argv[2], built, err)) { std::fprintf(stderr, "leak gate: %s\n", err.c_str()); return 2; }
    std::printf("Originals: %zu files, %zu textures, %zu meshes (%s, %.1f s)\n", index.fileCount(), index.textureCount(), index.meshCount(), built ? "read now" : "from the index", seconds());
    GateReport r;
    if (!checkFolder(index, argv[3], release, r, err)) { std::fprintf(stderr, "leak gate: %s\n", err.c_str()); return 2; }
    for (const Verdict v : {Verdict::Refuse, Verdict::Review, Verdict::Note})
        for (const Finding& f : r.findings)
            if (f.verdict == v) std::printf("%s %s %s\n", v == Verdict::Refuse ? "REFUSED" : v == Verdict::Review ? "review " : "note   ", f.file.c_str(), f.message.c_str());
    if (!r.files) { std::fprintf(stderr, "leak gate: nothing to check\n"); return 2; }
    std::printf("%s: %zu files checked, %zu as textures, %zu as meshes (%.1f s)\n", r.passed ? "PASSED" : "NOT PASSED", r.files, r.textures, r.meshes, seconds());
    return r.passed ? 0 : 1;
}

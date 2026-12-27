// The leak gate (docs/leak-gate.md): compares files about to be shared with the original game's, on the machine of
// someone who owns it. It finds copies and near copies. It cannot judge whether something is too alike in law.
#pragma once

#include "ash/Export.h"
#include "ash/image/Image.h"
#include "ash/pack/Glb.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ash::pack {

enum class Verdict { Note, Review, Refuse };
struct Finding {
    Verdict verdict = Verdict::Note;
    std::string file, message;
};

// What is remembered of the originals. It holds small pictures and shapes made from them: never share the index file.
class ASH_API LeakIndex {
public:
    bool build(const std::string& dataDir, std::string& err);
    bool save(const std::string& path) const;
    // False if there is no usable index there for this install.
    bool load(const std::string& path, const std::string& dataDir);

    // Adding originals one by one (build and the tests).
    void addFile(const std::string& path, const uint8_t* data, size_t size);
    void addTexture(const std::string& path, const image::Image& img);
    void addMesh(const std::string& path, const GlbMesh& mesh);
    void finish();

    size_t fileCount() const { return names_.size(); }
    size_t textureCount() const { return thumbs_.size(); }
    size_t meshCount() const { return shapes_.size(); }

    using Thumb = std::array<uint8_t, 32 * 32>;
    struct Shape {
        uint32_t file = 0;
        std::vector<uint32_t> sizes, ratios, points;  // sorted: triangles by side lengths, the same regardless of scale, vertices
    };
    static Shape shapeOf(const GlbMesh& mesh);

    // The whole file, and unless `inside` is false also pieces of originals anywhere in it.
    void checkBytes(const std::string& file, const uint8_t* data, size_t size, std::vector<Finding>& out, bool inside = true) const;
    void checkTexture(const std::string& file, const image::Image& img, std::vector<Finding>& out) const;
    // startedFrom: the pack's own record, "new", "original" or "" if it has none.
    void checkMesh(const std::string& file, const GlbMesh& mesh, const std::string& startedFrom, std::vector<Finding>& out) const;

private:
    uint32_t nameOf(const std::string& path);
    std::vector<std::string> names_;
    std::unordered_map<std::string, uint32_t> hashes_;   // SHA-256 of whole files
    std::unordered_map<uint64_t, uint32_t> windows_;     // 48-byte samples from inside them
    std::vector<uint8_t> maybe_;                         // quick test for windows_
    std::vector<std::pair<uint32_t, Thumb>> thumbs_;
    std::vector<Shape> shapes_;

    // Made from thumbs_ by finish(): each picture whole and trimmed a little, level, and its pattern at 16 x 16.
    struct Ready {
        uint32_t file;
        std::array<float, 32 * 32> whole, fine;
    };
    struct Pattern {
        uint32_t file;
        std::array<float, 32 * 32> thumb;
        std::array<float, 16 * 16> coarse;
        float upper;  // the weight of its first eight rows
    };
    std::vector<Ready> ready_;
    std::vector<Pattern> patterns_;
};

struct GateReport {
    std::vector<Finding> findings;
    size_t files = 0, textures = 0, meshes = 0;
    bool passed = false;  // something was checked and nothing refused
};
// The index kept at `path` if it is of this install, else a new one, kept there.
ASH_API bool buildOrLoad(LeakIndex& index, const std::string& dataDir, const std::string& path, bool& built, std::string& err);

// Every file under a folder. In a pack (release false) only .dds, .glb, .json and plain text may be present, since only
// those can be looked into; for other releases such files are named as not looked into.
ASH_API bool checkFolder(const LeakIndex& index, const std::string& folder, bool release, GateReport& out, std::string& err);

}  // namespace ash::pack

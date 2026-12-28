// The simple solid shapes an art pack may give its models (docs/packs-and-mods.md, "Solid shapes"), and the check that they
// leave ways and doors clear. Lengths are in original units.
#pragma once

#include "ash/Export.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ash::esm { class WorldDatabase; }
namespace ash::vfs { class FileSystem; }

namespace ash::pack {

class PackSet;

constexpr size_t kMaxSolidTriangles = 2000;

struct Solid {
    using P3 = std::array<float, 3>;
    std::vector<P3> points;
    std::vector<std::array<uint32_t, 3>> triangles;
};
// Reads a .glb. False, with a reason, if it is unreadable, empty, over the limit or not closed.
ASH_API bool readSolid(const std::string& file, Solid& out, std::string& err);
// Every edge has a neighbour going the other way, so inside and outside can be told apart.
ASH_API bool isClosed(const Solid& s);
// Does the line from a to b, `radius` thick, touch the surface or lie inside a closed shape?
ASH_API bool blocks(const Solid& s, const Solid::P3& a, const Solid::P3& b, float radius, bool closed = true);

struct SolidFinding {
    bool fails = false;     // a way or an arrival is blocked; otherwise someone stands in it, and will be moved
    std::string model, cell, what;
    Solid::P3 at{};
};
struct SolidReport {
    size_t models = 0, placements = 0, tried = 0;
    std::vector<std::string> notes;       // models whose own shape is not used, and why
    std::vector<SolidFinding> findings;   // one for each placement and kind of trouble
    bool passed() const { for (const auto& f : findings) if (f.fails) return false; return true; }
};
// Every placement of every model with a shape of its own, against path points, the lines between them, the places doors lead to
// and where people stand. Only what the original's shape leaves clear counts.
ASH_API SolidReport checkSolids(const esm::WorldDatabase& db, const vfs::FileSystem& files, const PackSet& packs);

}  // namespace ash::pack

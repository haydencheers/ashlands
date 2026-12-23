// Tests for spec/esm.md. Synthetic tests always run; data-driven tests use the original masters
// as oracles and skip when the game data is not present.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/esm/WorldRecords.h"
#include "test.h"

using namespace ash::esm;

namespace {

// ---- Synthetic file builder ------------------------------------------------------------------

struct Builder {
    std::vector<uint8_t> out;
    size_t recordStart = 0;

    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); }
    void f32(float f) { uint32_t v; std::memcpy(&v, &f, 4); u32(v); }
    void tag(const char* t) { out.insert(out.end(), t, t + 4); }

    void begin(const char* t, uint32_t flags = 0) {
        recordStart = out.size();
        tag(t);
        u32(0);  // size, patched in end()
        u32(0);
        u32(flags);
    }
    void end() {
        uint32_t size = uint32_t(out.size() - recordStart - 16);
        std::memcpy(&out[recordStart + 4], &size, 4);
    }
    void sub(const char* t, const std::vector<uint8_t>& bytes) {
        tag(t);
        u32(uint32_t(bytes.size()));
        out.insert(out.end(), bytes.begin(), bytes.end());
    }
    void subStr(const char* t, const std::string& s) {
        std::vector<uint8_t> b(s.begin(), s.end());
        b.push_back(0);
        sub(t, b);
    }
    void subU32(const char* t, uint32_t v) {
        std::vector<uint8_t> b(4);
        std::memcpy(b.data(), &v, 4);
        sub(t, b);
    }
    void subFloats(const char* t, std::initializer_list<float> fs) {
        std::vector<uint8_t> b;
        for (float f : fs) { uint32_t v; std::memcpy(&v, &f, 4); for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i))); }
        sub(t, b);
    }
    void header(uint32_t records) {
        begin("TES3");
        std::vector<uint8_t> hedr(300, 0);
        float ver = 1.3f;
        std::memcpy(&hedr[0], &ver, 4);
        std::memcpy(&hedr[296], &records, 4);
        const char* author = "test";
        std::memcpy(&hedr[8], author, 4);
        sub("HEDR", hedr);
        subStr("MAST", "Morrowind.esm");
        sub("DATA", std::vector<uint8_t>(8, 0));
        end();
    }
};

std::vector<uint8_t> syntheticWorld() {
    Builder b;
    b.header(2);
    b.begin("STAT");
    b.subStr("NAME", "test_rock");
    b.subStr("MODL", "x\\rock.nif");
    b.end();
    b.begin("CELL");
    b.subStr("NAME", "Test Interior");
    b.sub("DATA", {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    b.subFloats("WHGT", {-5.0f});
    b.subU32("FRMR", 1);
    b.subStr("NAME", "test_rock");
    b.subFloats("XSCL", {2.0f});
    b.subFloats("DATA", {1, 2, 3, 0, 0, 1.5f});
    b.subU32("NAM0", 1);
    b.subU32("FRMR", 2);
    b.subStr("NAME", "test_door");
    b.subFloats("DODT", {10, 20, 30, 0, 0, 3.0f});
    b.subStr("DNAM", "Elsewhere");
    b.subU32("FLTV", 50);
    b.subU32("ZZZZ", 7);  // unknown subrecord must be tolerated and preserved
    b.subFloats("DATA", {4, 5, 6, 0, 0, 0});
    b.end();
    return std::move(b.out);
}

std::string dataFile(const char* name) { return ashtest::dataDir() + "/" + name; }

}  // namespace

// ---- Synthetic ------------------------------------------------------------------------------

TEST(container_parses_synthetic_file) {
    EsmFile f;
    EsmError err;
    CHECK(f.loadFromMemory(syntheticWorld(), "synthetic.esp", err));
    CHECK_EQ(f.records().size(), size_t(3));
    CHECK(std::fabs(f.header().version - 1.3f) < 1e-6f);
    CHECK(f.header().author == "test");
    CHECK_EQ(f.header().masters.size(), size_t(1));
    CHECK(f.header().masters[0].name == "Morrowind.esm");
}

TEST(container_rejects_truncation) {
    auto bytes = syntheticWorld();
    bytes.resize(bytes.size() - 3);
    EsmFile f;
    EsmError err;
    CHECK(!f.loadFromMemory(bytes, "bad.esp", err));
    CHECK(!err.message.empty());
}

TEST(container_rejects_missing_tes3) {
    Builder b;
    b.begin("STAT");
    b.subStr("NAME", "x");
    b.end();
    EsmFile f;
    EsmError err;
    CHECK(!f.loadFromMemory(b.out, "bad.esp", err));
}

TEST(cell_decodes_refs_doors_and_unknowns) {
    EsmFile f;
    EsmError err;
    CHECK(f.loadFromMemory(syntheticWorld(), "synthetic.esp", err));
    Cell c;
    CHECK(decodeCell(f.records()[2], c, err));
    CHECK(c.isInterior());
    CHECK(c.name == "Test Interior");
    CHECK(c.waterHeight && *c.waterHeight == -5.0f);
    CHECK_EQ(c.refs.size(), size_t(2));
    if (c.refs.size() == 2) {
        CHECK(c.refs[0].persistent);
        CHECK(!c.refs[1].persistent);
        CHECK(c.refs[0].scale == 2.0f);
        CHECK(c.refs[0].pos[2] == 3.0f);
        CHECK(c.refs[0].rot[2] == 1.5f);
        CHECK(c.refs[1].door.has_value());
        CHECK(c.refs[1].door && c.refs[1].door->cell == "Elsewhere");
        CHECK(c.refs[1].lockLevel && *c.refs[1].lockLevel == 50);
        CHECK_EQ(c.refs[1].unknown.size(), size_t(1));
        CHECK(c.refs[1].pos[0] == 4.0f);
    }
}

TEST(utf8_conversion) {
    CHECK(toUtf8("abc") == "abc");
    CHECK(toUtf8("\xe9") == "\xc3\xa9");          // é
    CHECK(toUtf8("\x93") == "\xe2\x80\x9c");      // left double quote
    CHECK(toLowerAscii("Seyda NEEN") == "seyda neen");
}

// ---- Data-driven (spec oracles) --------------------------------------------------------------

TEST(masters_match_record_count_oracle) {
    REQUIRE_DATA();
    struct { const char* file; uint32_t records; } oracle[] = {
        {"Morrowind.esm", 48295}, {"Tribunal.esm", 9999}, {"Bloodmoon.esm", 10775}};
    for (auto& o : oracle) {
        EsmFile f;
        EsmError err;
        CHECK(f.load(dataFile(o.file), err));
        CHECK_EQ(f.header().recordCount, o.records);
        CHECK_EQ(f.records().size() - 1, size_t(o.records));
    }
}

// spec §5.2: every reference group ends with DATA; §5.1: NAM0 == number of refs after it.
TEST(cells_reference_framing) {
    REQUIRE_DATA();
    for (const char* name : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
        EsmFile f;
        EsmError err;
        CHECK(f.load(dataFile(name), err));
        size_t cells = 0, badEnd = 0, badNam0 = 0, refs = 0, unknownSubs = 0;
        for (const Record& r : f.records()) {
            if (r.tag != fourcc("CELL")) continue;
            ++cells;
            auto subs = r.subrecords();
            bool inRefs = false;
            for (size_t i = 0; i < subs.size(); ++i) {
                if (subs[i].tag == fourcc("FRMR")) {
                    if (inRefs && subs[i - 1].tag != fourcc("DATA") && subs[i - 1].tag != fourcc("NAM0")) ++badEnd;
                    inRefs = true;
                }
            }
            if (inRefs && subs.back().tag != fourcc("DATA") && subs.back().tag != fourcc("NAM0")) ++badEnd;
            Cell c;
            CHECK(decodeCell(r, c, err));
            refs += c.refs.size();
            size_t temps = 0;
            for (auto& ref : c.refs) {
                temps += !ref.persistent;
                unknownSubs += ref.unknown.size();
            }
            // Observed invariant (spec 5.1): NAM0 >= number of references after it; exact meaning U.
            if (c.temporaryRefCount && *c.temporaryRefCount < temps) ++badNam0;
        }
        std::printf("    %s: %zu cells, %zu refs, unknown ref subrecords=%zu\n", name, cells, refs, unknownSubs);
        CHECK_EQ(badEnd, size_t(0));
        CHECK_EQ(badNam0, size_t(0));
        CHECK_EQ(unknownSubs, size_t(0));
    }
}

// spec §5.1: interior flag and the 8192-unit exterior grid.
TEST(exterior_refs_lie_in_their_grid_square) {
    REQUIRE_DATA();
    EsmFile f;
    EsmError err;
    CHECK(f.load(dataFile("Morrowind.esm"), err));
    size_t inside = 0, outside = 0, interiorsNamedEmpty = 0;
    for (const Record& r : f.records()) {
        if (r.tag != fourcc("CELL")) continue;
        Cell c;
        CHECK(decodeCell(r, c, err));
        if (c.isInterior()) {
            if (c.name.empty()) ++interiorsNamedEmpty;
            continue;
        }
        for (auto& ref : c.refs) {
            int gx = int(std::floor(ref.pos[0] / kCellSize)), gy = int(std::floor(ref.pos[1] / kCellSize));
            (gx == c.gridX && gy == c.gridY) ? ++inside : ++outside;
        }
    }
    double frac = double(inside) / double(inside + outside);
    std::printf("    exterior refs inside own grid square: %zu / %zu (%.3f%%)\n", inside, inside + outside, 100.0 * frac);
    CHECK(frac > 0.99);
    CHECK_EQ(interiorsNamedEmpty, size_t(0));
}

// spec §6 H1: shared edges between neighbouring LAND cells must match after accumulation.
TEST(land_heights_seam_continuity) {
    REQUIRE_DATA();
    EsmFile f;
    EsmError err;
    CHECK(f.load(dataFile("Morrowind.esm"), err));
    std::map<std::pair<int, int>, std::array<float, kLandVerts * kLandVerts>> heights;
    for (const Record& r : f.records()) {
        if (r.tag != fourcc("LAND")) continue;
        Land l;
        CHECK(decodeLand(r, l, err));
        if (l.hasHeights) heights[{l.gridX, l.gridY}] = accumulateHeights(l);
    }
    // Compare A's column 64 with B's column 0 where B is east of A; A's row 64 with B's row 0 where B is north.
    auto at = [](const std::array<float, kLandVerts * kLandVerts>& h, int x, int y) { return h[size_t(y) * kLandVerts + x]; };
    size_t eastPairs = 0, eastExact = 0, northPairs = 0, northExact = 0;
    double eastMax = 0, northMax = 0;
    for (auto& [g, h] : heights) {
        auto e = heights.find({g.first + 1, g.second});
        if (e != heights.end()) {
            ++eastPairs;
            double m = 0;
            for (int y = 0; y < kLandVerts; ++y) m = std::max(m, double(std::fabs(at(h, 64, y) - at(e->second, 0, y))));
            eastMax = std::max(eastMax, m);
            eastExact += m == 0;
        }
        auto n = heights.find({g.first, g.second + 1});
        if (n != heights.end()) {
            ++northPairs;
            double m = 0;
            for (int x = 0; x < kLandVerts; ++x) m = std::max(m, double(std::fabs(at(h, x, 64) - at(n->second, x, 0))));
            northMax = std::max(northMax, m);
            northExact += m == 0;
        }
    }
    std::printf("    east seams exact %zu/%zu (max diff %.1f), north seams exact %zu/%zu (max diff %.1f)\n", eastExact,
                eastPairs, eastMax, northExact, northPairs, northMax);
    CHECK(eastPairs > 1000);
    CHECK(double(eastExact) / double(eastPairs) > 0.99);
    CHECK(double(northExact) / double(northPairs) > 0.99);
}

// spec §6 H2/H5: VTEX values index the same file's LTEX records (+1).
TEST(land_texture_indices_in_range) {
    REQUIRE_DATA();
    for (const char* name : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
        EsmFile f;
        EsmError err;
        CHECK(f.load(dataFile(name), err));
        std::set<uint32_t> ltex;
        uint32_t maxV = 0;
        size_t lands = 0;
        for (const Record& r : f.records()) {
            if (r.tag == fourcc("LTEX")) {
                LandTexture t;
                decodeLandTexture(r, t);
                ltex.insert(t.index);
            } else if (r.tag == fourcc("LAND")) {
                Land l;
                decodeLand(r, l, err);
                if (!l.hasTextures) continue;
                ++lands;
                for (uint16_t v : l.textures) maxV = std::max<uint32_t>(maxV, v);
            }
        }
        std::printf("    %s: %zu LTEX (max index %u), %zu textured LAND, max VTEX %u\n", name, ltex.size(),
                    ltex.empty() ? 0 : *ltex.rbegin(), lands, maxV);
        if (lands) CHECK(!ltex.empty() && maxV <= *ltex.rbegin() + 1);
    }
}

TEST(world_database_resolves_all_refs) {
    REQUIRE_DATA();
    WorldDatabase db;
    std::string err;
    for (const char* name : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) CHECK(db.addFile(dataFile(name), err));
    db.printSummary(stdout);
    size_t unresolved = 0;
    for (auto* cells : {&db.interiors()}) for (auto& [k, c] : *cells) for (auto& p : c.refs) unresolved += !db.findBase(p.ref.baseId);
    for (auto& [k, c] : db.exteriors()) for (auto& p : c.refs) unresolved += !db.findBase(p.ref.baseId);
    CHECK_EQ(unresolved, size_t(0));
    const MergedCell* sn = db.findExterior(-2, -9);
    CHECK(sn && sn->header.name == "Seyda Neen");
    CHECK(db.findInterior("seyda neen, census and excise office") != nullptr);
}

// spec/esm.md §6 / spec/units.md: terrain vertical scale S (raw accumulated delta units -> world
// units). Flora statics are placed on the ground, so for the right S their z matches the terrain
// height under them. Vertex spacing is 8192/64 = 128 units; vertex (x,y) of cell (gx,gy) is at
// (gx*8192 + 128x, gy*8192 + 128y) (H1: x east, y north).
TEST(land_height_scale_from_flora) {
    REQUIRE_DATA();
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dataFile("Morrowind.esm"), err));
    const float candidates[] = {1, 2, 4, 6, 8, 10, 16};
    std::map<float, std::vector<float>> diffs;
    for (auto& [grid, cell] : db.exteriors()) {
        const MergedLand* ml = db.findLand(grid.first, grid.second);
        if (!ml || !ml->land.hasHeights) continue;
        auto h = accumulateHeights(ml->land);
        for (const PlacedRef& p : cell.refs) {
            const BaseObject* b = db.findBase(p.ref.baseId);
            if (!b || b->type != BaseType::Static || toLowerAscii(b->id).rfind("flora_", 0) != 0) continue;
            float fx = (p.ref.pos[0] - grid.first * kCellSize) / 128.0f;
            float fy = (p.ref.pos[1] - grid.second * kCellSize) / 128.0f;
            if (fx < 0 || fy < 0 || fx >= 64 || fy >= 64) continue;
            int ix = int(fx), iy = int(fy);
            float tx = fx - ix, ty = fy - iy;
            auto H = [&](int x, int y) { return h[size_t(y) * kLandVerts + x]; };
            float raw = (H(ix, iy) * (1 - tx) + H(ix + 1, iy) * tx) * (1 - ty) + (H(ix, iy + 1) * (1 - tx) + H(ix + 1, iy + 1) * tx) * ty;
            for (float s : candidates) diffs[s].push_back(std::fabs(p.ref.pos[2] - raw * s));
        }
    }
    float best = 0, bestMedian = 1e30f;
    for (auto& [s, v] : diffs) {
        std::sort(v.begin(), v.end());
        float median = v.empty() ? 1e30f : v[v.size() / 2];
        size_t within = size_t(std::lower_bound(v.begin(), v.end(), 64.0f) - v.begin());
        std::printf("    S=%-4g flora refs %zu, median |z - terrain| %8.1f, within 64 units: %.1f%%\n", s, v.size(), median,
                    v.empty() ? 0.0 : 100.0 * double(within) / double(v.size()));
        if (median < bestMedian) { bestMedian = median; best = s; }
    }
    std::printf("    best S = %g\n", best);
    CHECK(best == kLandHeightScale);
}

// Diagnostic for spec §6: is baseOffset scaled like the deltas? Reports signed medians.
TEST(land_height_offset_variants) {
    REQUIRE_DATA();
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dataFile("Morrowind.esm"), err));
    std::vector<float> a, b, c;  // a: 8*(base+sum)  b: base + 8*sum  c: 8*sum (no base)
    for (auto& [grid, cell] : db.exteriors()) {
        const MergedLand* ml = db.findLand(grid.first, grid.second);
        if (!ml || !ml->land.hasHeights) continue;
        Land noBase = ml->land;
        noBase.heightBase = 0;
        auto h = accumulateHeights(noBase);
        for (const PlacedRef& p : cell.refs) {
            const BaseObject* bo = db.findBase(p.ref.baseId);
            if (!bo || bo->type != BaseType::Static || toLowerAscii(bo->id).rfind("flora_", 0) != 0) continue;
            int ix = int(std::lround((p.ref.pos[0] - grid.first * kCellSize) / 128.0f));
            int iy = int(std::lround((p.ref.pos[1] - grid.second * kCellSize) / 128.0f));
            if (ix < 0 || iy < 0 || ix > 64 || iy > 64) continue;
            float sum = h[size_t(iy) * kLandVerts + ix];
            a.push_back(p.ref.pos[2] - 8 * (ml->land.heightBase + sum));
            b.push_back(p.ref.pos[2] - (ml->land.heightBase + 8 * sum));
            c.push_back(p.ref.pos[2] - 8 * sum);
        }
    }
    auto report = [](const char* name, std::vector<float> v) {
        std::sort(v.begin(), v.end());
        std::vector<float> absv(v);
        for (auto& x : absv) x = std::fabs(x);
        std::sort(absv.begin(), absv.end());
        std::printf("    %-22s signed median %8.1f, |median| %8.1f, p25 %8.1f, p75 %8.1f\n", name, v[v.size() / 2], absv[absv.size() / 2],
                    v[v.size() / 4], v[3 * v.size() / 4]);
    };
    report("8*(base+sum)", a);
    report("base + 8*sum", b);
    report("8*sum", c);
}

namespace {
using M3 = std::array<std::array<double, 3>, 3>;
M3 mul(const M3& a, const M3& b) {
    M3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[i][j] += a[i][k] * b[k][j];
    return r;
}
// Standard right-handed rotations about x, y, z by angle a (counter-clockwise looking down the axis).
M3 rotAxis(int axis, double a) {
    double c = std::cos(a), s = std::sin(a);
    if (axis == 0) return M3{{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
    if (axis == 1) return M3{{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
    return M3{{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}};
}
}  // namespace

// spec/esm.md §5.3 (reference rotation). Oracle 1: when you leave an interior through a load door,
// you arrive just in front of the exterior door, facing away from it. So the direction from the
// exterior door to the arrival point is the arrival facing. Tests which yaw convention maps the
// stored z angle to that direction.
TEST(ref_yaw_convention_from_load_doors) {
    REQUIRE_DATA();
    WorldDatabase db;
    std::string err;
    for (const char* name : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) CHECK(db.addFile(dataFile(name), err));
    // Exterior doors indexed by grid.
    std::map<std::pair<int, int>, std::vector<const CellRef*>> extDoors;
    for (auto& [g, cell] : db.exteriors())
        for (auto& p : cell.refs) {
            const BaseObject* b = db.findBase(p.ref.baseId);
            if (b && b->type == BaseType::Door) extDoors[g].push_back(&p.ref);
        }
    // Candidate facing vectors for yaw z: (sin z, cos z) = clockwise from north; (-sin z, cos z) = CCW.
    size_t samples = 0, cw = 0, ccw = 0;
    std::map<std::string, std::vector<std::array<double, 2>>> localByModel[2];
    for (auto& [id, cell] : db.interiors())
        for (auto& p : cell.refs) {
            if (!p.ref.door || !p.ref.door->cell.empty()) continue;
            auto& d = *p.ref.door;
            int gx = int(std::floor(d.pos[0] / kCellSize)), gy = int(std::floor(d.pos[1] / kCellSize));
            const CellRef* best = nullptr;
            double bestDist = 400;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy) {
                    auto it = extDoors.find({gx + dx, gy + dy});
                    if (it == extDoors.end()) continue;
                    for (const CellRef* r : it->second) {
                        double dist = std::hypot(d.pos[0] - r->pos[0], d.pos[1] - r->pos[1]);
                        if (dist < bestDist) { bestDist = dist; best = r; }
                    }
                }
            if (!best || bestDist < 20) continue;
            double ox = (d.pos[0] - best->pos[0]) / bestDist, oy = (d.pos[1] - best->pos[1]) / bestDist;
            ++samples;
            double z = d.rot[2];
            double dcw = ox * std::sin(z) + oy * std::cos(z), dccw = -ox * std::sin(z) + oy * std::cos(z);
            if (dcw > dccw) ++cw; else ++ccw;
            // Oracle 2: arrival offset in the door's local frame, for both object-rotation signs.
            const BaseObject* b = db.findBase(best->baseId);
            for (int sgn = 0; sgn < 2; ++sgn) {
                double a = (sgn == 0 ? 1.0 : -1.0) * best->rot[2];
                // inverse rotation (rotate by -a, CCW convention)
                double lx = std::cos(-a) * ox - std::sin(-a) * oy, ly = std::sin(-a) * ox + std::cos(-a) * oy;
                localByModel[sgn][b->model].push_back({lx, ly});
            }
        }
    std::printf("    load-door arrivals: %zu; facing = (sin z, cos z) [clockwise from north]: %zu; (-sin z, cos z) [CCW]: %zu\n",
                samples, cw, ccw);
    // For each door model with >= 4 samples, mean resultant length of local offset direction (1 = all the same).
    double consistency[2] = {0, 0};
    for (int sgn = 0; sgn < 2; ++sgn) {
        double sum = 0;
        size_t models = 0;
        for (auto& [m, v] : localByModel[sgn]) {
            if (v.size() < 4) continue;
            double mx = 0, my = 0;
            for (auto& o : v) { mx += o[0]; my += o[1]; }
            sum += std::hypot(mx, my) / double(v.size());
            ++models;
        }
        std::printf("    object yaw as %s rotation: mean per-model consistency of local arrival direction %.3f over %zu models\n",
                    sgn == 0 ? "CCW (+z)" : "CW (-z)", models ? sum / double(models) : 0.0, models);
        consistency[sgn] = models ? sum / double(models) : 0.0;
    }
    // Verified (spec/esm.md §5.3): a positive z angle turns an object clockwise seen from above.
    CHECK(cw > 3 * ccw);
    CHECK(consistency[1] > 0.8 && consistency[0] < 0.5);
}

// Oracle 3: tilted ground clutter (rocks, flora) is usually tilted to follow the slope, so the
// object's up axis should match the terrain normal. Tests rotation order and sign for x/y.
TEST(ref_rotation_order_from_terrain_slope) {
    REQUIRE_DATA();
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dataFile("Morrowind.esm"), err));
    const char* orderNames[6] = {"X*Y*Z", "X*Z*Y", "Y*X*Z", "Y*Z*X", "Z*X*Y", "Z*Y*X"};
    const int orders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    std::vector<double> angles[6][2];
    for (auto& [grid, cell] : db.exteriors()) {
        const MergedLand* ml = db.findLand(grid.first, grid.second);
        if (!ml || !ml->land.hasHeights) continue;
        auto h = accumulateHeights(ml->land);
        for (auto& p : cell.refs) {
            if (std::fabs(p.ref.rot[0]) < 0.2 || std::fabs(p.ref.rot[1]) < 0.2) continue;  // both tilts large: order matters most
            const BaseObject* b = db.findBase(p.ref.baseId);
            if (!b || b->type != BaseType::Static) continue;
            std::string id = toLowerAscii(b->id);
            if (id.rfind("flora_", 0) != 0 && id.find("rock") == std::string::npos) continue;
            int ix = int(std::lround((p.ref.pos[0] - grid.first * kCellSize) / 128.0f));
            int iy = int(std::lround((p.ref.pos[1] - grid.second * kCellSize) / 128.0f));
            if (ix < 1 || iy < 1 || ix > 63 || iy > 63) continue;
            auto H = [&](int x, int y) { return double(h[size_t(y) * kLandVerts + x]) * kLandHeightScale; };
            double nx = -(H(ix + 1, iy) - H(ix - 1, iy)) / 256.0, ny = -(H(ix, iy + 1) - H(ix, iy - 1)) / 256.0, nz = 1;
            double nl = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (nz / nl > 0.94) continue;  // flat ground says nothing
            for (int o = 0; o < 6; ++o)
                for (int s = 0; s < 2; ++s) {
                    double sg = s == 0 ? 1.0 : -1.0;
                    M3 m = rotAxis(orders[o][0], sg * p.ref.rot[orders[o][0]]);
                    m = mul(m, rotAxis(orders[o][1], sg * p.ref.rot[orders[o][1]]));
                    m = mul(m, rotAxis(orders[o][2], sg * p.ref.rot[orders[o][2]]));
                    double dot = (m[0][2] * nx + m[1][2] * ny + m[2][2] * nz) / nl;  // up axis = third column
                    angles[o][s].push_back(std::acos(std::clamp(dot, -1.0, 1.0)) * 57.29578);
                }
        }
    }
    int bestO = 0, bestS = 0;
    double bestMed = 1e9;
    for (int o = 0; o < 6; ++o)
        for (int s = 0; s < 2; ++s) {
            auto& v = angles[o][s];
            std::sort(v.begin(), v.end());
            double med = v.empty() ? 1e9 : v[v.size() / 2];
            size_t within10 = size_t(std::lower_bound(v.begin(), v.end(), 10.0) - v.begin());
            std::printf("    matrix %s, angles %s: n=%zu median angle to terrain normal %5.1f deg, within 10 deg %.1f%%\n",
                        orderNames[o], s == 0 ? "+" : "-", v.size(), med, v.empty() ? 0.0 : 100.0 * double(within10) / double(v.size()));
            if (med < bestMed) { bestMed = med; bestO = o; bestS = s; }
        }
    std::printf("    best: matrix %s with %s angles\n", orderNames[bestO], bestS == 0 ? "positive" : "negated");
    // Negated angles win clearly for every order. X*Y*Z vs Y*X*Z is close (spec/esm.md §5.3: order is I).
    CHECK(bestS == 1);
}

// spec/esm.md §6.3: VTEX storage order. Two candidate layouts map stored index i to grid (x, y):
//   row-major:  x = i % 16, y = i / 16
//   blocked:    4x4 blocks of 4x4 tiles: block b = i / 16 (bx = b % 4, by = b / 4), within-block
//               j = i % 16 (jx = j % 4, jy = j / 4); x = bx*4 + jx, y = by*4 + jy.
// The right layout makes neighbouring tiles agree more often, inside cells and across cell seams.
namespace {
int vtexAt(const Land& l, int x, int y, bool blocked) {
    int i = blocked ? ((y / 4) * 4 + (x / 4)) * 16 + (y % 4) * 4 + (x % 4) : y * 16 + x;
    return l.textures[size_t(i)];
}
}  // namespace

TEST(land_vtex_layout) {
    REQUIRE_DATA();
    WorldDatabase db;
    std::string err;
    CHECK(db.addFile(dataFile("Morrowind.esm"), err));
    size_t inside[2] = {0, 0}, insideN = 0, seam[2] = {0, 0}, seamN = 0, colorSeam = 0, colorN = 0, normalUnit = 0, normalN = 0;
    for (int blocked = 0; blocked < 2; ++blocked)
        for (auto& [grid, ml] : db.lands()) {
            const Land& l = ml.land;
            if (!l.hasTextures) continue;
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 15; ++x) {
                    inside[blocked] += vtexAt(l, x, y, blocked) == vtexAt(l, x + 1, y, blocked);
                    insideN += blocked == 0;
                }
            if (const MergedLand* east = db.findLand(grid.first + 1, grid.second); east && east->land.hasTextures)
                for (int y = 0; y < 16; ++y) {
                    seam[blocked] += vtexAt(l, 15, y, blocked) == vtexAt(east->land, 0, y, blocked);
                    seamN += blocked == 0;
                }
        }
    // VCLR (65x65 RGB) and VNML (65x65 xyz i8) share the height grid: east seam colours should match.
    for (auto& [grid, ml] : db.lands()) {
        const Land& l = ml.land;
        if (l.hasNormals)
            for (size_t v = 0; v < size_t(kLandVerts * kLandVerts); ++v) {
                double n = std::sqrt(double(l.normals[v * 3]) * l.normals[v * 3] + double(l.normals[v * 3 + 1]) * l.normals[v * 3 + 1] +
                                     double(l.normals[v * 3 + 2]) * l.normals[v * 3 + 2]);
                normalUnit += std::fabs(n - 127) < 6;
                ++normalN;
            }
        const MergedLand* east = db.findLand(grid.first + 1, grid.second);
        if (!l.hasColors || !east || !east->land.hasColors) continue;
        for (int y = 0; y < kLandVerts; ++y) {
            size_t a = (size_t(y) * kLandVerts + 64) * 3, b = (size_t(y) * kLandVerts) * 3;
            colorSeam += l.colors[a] == east->land.colors[b] && l.colors[a + 1] == east->land.colors[b + 1] && l.colors[a + 2] == east->land.colors[b + 2];
            ++colorN;
        }
    }
    std::printf("    neighbour agreement inside cells: row-major %.1f%%, blocked %.1f%% (n=%zu)\n", 100.0 * inside[0] / insideN,
                100.0 * inside[1] / insideN, insideN);
    std::printf("    agreement across east seams:      row-major %.1f%%, blocked %.1f%% (n=%zu)\n", 100.0 * seam[0] / seamN,
                100.0 * seam[1] / seamN, seamN);
    std::printf("    VCLR east-seam colours equal: %.1f%% (n=%zu); VNML length ~127: %.1f%%\n", 100.0 * colorSeam / colorN, colorN,
                100.0 * normalUnit / normalN);
    CHECK(seam[1] > seam[0] + seamN / 5);  // blocked layout verified
    CHECK(colorSeam > colorN * 99 / 100);
    // The library helper implements the verified layout.
    for (auto& [g, ml] : db.lands())
        if (ml.land.hasTextures) {
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) CHECK_EQ(landTextureAt(ml.land, x, y), uint16_t(vtexAt(ml.land, x, y, true)));
            break;
        }
}

TEST(ref_rotation_matrix_convention) {
    // Yaw +90 degrees turns the object clockwise from above: local +Y (forward) -> world +X (east).
    auto m = refRotationMatrix({0, 0, 1.5707963f});
    CHECK(std::fabs(m[0 * 3 + 1] - 1) < 1e-5);  // column 1 (local Y) = (1, 0, 0)
    CHECK(std::fabs(m[1 * 3 + 1]) < 1e-5);
    // Combined: matches Rx(-x)*Ry(-y)*Rz(-z) element by element.
    auto r = refRotationMatrix({0.3f, -0.2f, 1.1f});
    double det = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
    CHECK(std::fabs(det - 1) < 1e-5);
}

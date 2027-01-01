#include "ash/map/Painter.h"
#include "ash/world/LandEdges.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <unordered_map>

#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"

namespace ash::map {

namespace {

constexpr float kSeaFloor = -1024.f;  // where there is no land record
constexpr int kKeep = 32;             // textures are kept at most this large

using Colour = std::array<float, 3>;  // as displayed, 0-1

Colour mix(const Colour& a, const Colour& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

// The light comes from the north-west, as on printed maps.
constexpr float kSunX = -0.50f, kSunY = 0.50f, kSunZ = 0.70f;
float lit(float nx, float ny, float nz) {
    const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (length <= 0) return 1;
    const float dot = (nx * kSunX + ny * kSunY + nz * kSunZ) / length;
    return 0.50f + 0.72f * std::max(0.f, dot);
}

}  // namespace

struct Painter::Texture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    Colour average{0.4f, 0.38f, 0.34f};

    // The nearest texel, repeating.
    const uint8_t* at(float u, float v) const {
        const int x = std::min(width - 1, int((u - std::floor(u)) * width)), y = std::min(height - 1, int((v - std::floor(v)) * height));
        return &rgba[(size_t(y) * width + x) * 4];
    }
};

struct Painter::Model {
    struct Part {
        std::vector<nif::Vec3> positions;
        std::vector<nif::Vec2> uvs;
        std::vector<std::array<uint16_t, 3>> triangles;
        std::shared_ptr<const Texture> texture;
        bool cutOut = false;
    };
    std::vector<Part> parts;
    float reach = 0;  // farthest point from the origin
    float across = 0;  // widest side of its bounds
};

struct Painter::Store {
    std::mutex files;  // one reader of the archives at a time
    std::mutex guard;
    std::unordered_map<std::string, std::shared_ptr<const Model>> models;
    std::unordered_map<std::string, std::shared_ptr<const Texture>> textures;
};

Painter::Painter(const esm::WorldDatabase& db, const vfs::FileSystem& files) : db_(db), files_(files), store_(std::make_unique<Store>()) {}
Painter::~Painter() = default;

std::shared_ptr<const Painter::Texture> Painter::texture(const std::string& name) const {
    {
        std::lock_guard<std::mutex> lock(store_->guard);
        if (const auto it = store_->textures.find(name); it != store_->textures.end()) return it->second;
    }
    auto out = std::make_shared<Texture>();
    std::vector<uint8_t> bytes;
    std::string err, path;
    bool read = false;
    {
        std::lock_guard<std::mutex> lock(store_->files);
        path = files_.resolveTexture(name);
        read = !path.empty() && files_.read(path, bytes, err);
    }
    image::Image img;
    image::DdsInfo info;
    std::vector<image::DdsMip> mips;
    if (read && image::ddsMips(bytes.data(), bytes.size(), info, mips, err)) {  // the small one it carries, if any
        uint32_t level = 0;
        while (level + 1 < mips.size() && (mips[level].width > uint32_t(kKeep) || mips[level].height > uint32_t(kKeep))) ++level;
        if (!image::decodeDds(bytes.data(), bytes.size(), img, err, level)) img = {};
    }
    if (read && !img.width && !image::decodeTexture(path, bytes.data(), bytes.size(), img, err)) img = {};
    if (img.width && img.height) {
        while (img.width > uint32_t(kKeep) || img.height > uint32_t(kKeep)) {
            image::Image half;
            image::downsample(img, half);
            img = std::move(half);
        }
        double sum[3] = {0, 0, 0};
        const size_t n = size_t(img.width) * img.height;
        for (size_t i = 0; i < n; ++i)
            for (int c = 0; c < 3; ++c) sum[c] += img.rgba[i * 4 + c];
        for (int c = 0; c < 3; ++c) out->average[c] = float(sum[c] / (255.0 * double(n)));
        out->width = int(img.width);
        out->height = int(img.height);
        out->rgba = std::move(img.rgba);
    }
    std::lock_guard<std::mutex> lock(store_->guard);
    return store_->textures.emplace(name, out).first->second;
}

std::shared_ptr<const Painter::Model> Painter::model(const std::string& name) const {
    {
        std::lock_guard<std::mutex> lock(store_->guard);
        if (const auto it = store_->models.find(name); it != store_->models.end()) return it->second;
    }
    auto out = std::make_shared<Model>();
    std::vector<uint8_t> bytes;
    std::string err;
    bool read = false;
    {
        std::lock_guard<std::mutex> lock(store_->files);
        read = files_.read("meshes/" + name, bytes, err);
    }
    nif::NifFile file;
    nif::NifError bad;
    if (read && file.parse(bytes.data(), bytes.size(), bad)) {
        nif::ExtractOptions options;
        options.includeCollision = false;
        options.ignoreRootNodeTransform = true;
        nif::Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
        for (nif::MeshPart& p : nif::extractMeshes(file, options)) {
            if (p.collision || p.hidden || p.editorMarker || p.triangles.empty()) continue;
            Model::Part part;
            for (const nif::Vec3& v : p.positions) {
                out->reach = std::max(out->reach, std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
                low = {std::min(low[0], v[0]), std::min(low[1], v[1]), std::min(low[2], v[2])};
                high = {std::max(high[0], v[0]), std::max(high[1], v[1]), std::max(high[2], v[2])};
            }
            part.positions = std::move(p.positions);
            if (!p.uvSets.empty() && p.uvSets[0].size() == part.positions.size()) part.uvs = std::move(p.uvSets[0]);
            part.triangles = std::move(p.triangles);
            part.cutOut = p.material.hasAlphaProperty;
            part.texture = texture(p.material.baseTexture);
            out->parts.push_back(std::move(part));
        }
        if (!out->parts.empty()) out->across = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
    }
    std::lock_guard<std::mutex> lock(store_->guard);
    return store_->models.emplace(name, out).first->second;
}

image::Image Painter::paint(int32_t cellX, int32_t cellY, int pixels, float smallest, const Hidden& hidden) const {
    constexpr int kFine = 2;     // painted at twice the size, then halved
    constexpr int kMargin = 32;  // painted beyond the edge, for the shadows that fall in from there
    const int inner = pixels * kFine, side = inner + 2 * kMargin;
    const float unit = esm::kCellSize / float(inner);
    const float left = cellX * esm::kCellSize - kMargin * unit, top = (cellY + 1) * esm::kCellSize + kMargin * unit;

    // The land of this cell and those around it.
    struct Near {
        const esm::MergedLand* land = nullptr;
        std::array<float, esm::kLandVerts * esm::kLandVerts> heights{};
        std::array<std::shared_ptr<const Texture>, esm::kLandTexTiles * esm::kLandTexTiles> tiles;
        float swamp = 0;
    };
    const auto near = std::make_unique<std::array<Near, 9>>();
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x) {
            Near& n = (*near)[size_t(y) * 3 + x];
            const int32_t gx = cellX + x - 1, gy = cellY + y - 1;
            if (const esm::MergedCell* c = db_.findExterior(gx, gy)) n.swamp = c->header.region == "Bitter Coast Region" ? 1.f : 0.f;
            n.land = db_.findLand(gx, gy);
            if (n.land && !n.land->land.hasHeights) n.land = nullptr;
            const bool made = !n.land && made_ && made_->land(gx, gy);
            if (made) n.land = made_->land(gx, gy);
            if (!n.land) continue;
            n.heights = esm::accumulateHeights(n.land->land);
            for (int j = 0; j < esm::kLandTexTiles; ++j)
                for (int i = 0; i < esm::kLandTexTiles; ++i) {
                    const world::GroundLike like = made ? made_->edges().ground(gx, gy, i, j) : world::GroundLike{gx, gy, i, j};
                    const esm::MergedLand* of = made ? db_.findLand(like.x, like.y) : n.land;
                    const uint16_t value = of && of->land.hasTextures ? esm::landTextureAt(of->land, like.tx, like.ty) : uint16_t(0);
                    const esm::LandTexture* t = of ? db_.findLandTexture(of->textureFile, value) : nullptr;
                    n.tiles[size_t(j) * esm::kLandTexTiles + i] = texture(t && !t->texture.empty() ? t->texture : "_land_default.dds");
                }
        }
    const float baseX = (cellX - 1) * esm::kCellSize, baseY = (cellY - 1) * esm::kCellSize;
    const auto cellAt = [&](int& i, int& j, int per) -> const Near& {  // i, j counted from the south-west neighbour
        const int cx = std::clamp(i / per, 0, 2), cy = std::clamp(j / per, 0, 2);
        i = std::clamp(i - cx * per, 0, per);
        j = std::clamp(j - cy * per, 0, per);
        return (*near)[size_t(cy) * 3 + cx];
    };
    const auto height = [&](int i, int j) {
        const Near& n = cellAt(i, j, esm::kLandVerts - 1);
        return n.land ? n.heights[size_t(j) * esm::kLandVerts + i] * esm::kLandHeightScale : kSeaFloor;
    };
    const auto shade = [&](int i, int j) -> Colour {  // painted into the ground's corners
        const Near& n = cellAt(i, j, esm::kLandVerts - 1);
        if (!n.land || !n.land->land.hasColors) return {1, 1, 1};
        const uint8_t* c = &n.land->land.colors[(size_t(j) * esm::kLandVerts + i) * 3];
        return {c[0] / 255.f, c[1] / 255.f, c[2] / 255.f};
    };

    std::vector<float> high(size_t(side) * side);
    std::vector<Colour> colour(size_t(side) * side);
    for (int py = 0; py < side; ++py)
        for (int px = 0; px < side; ++px) {
            const float wx = left + (px + 0.5f) * unit, wy = top - (py + 0.5f) * unit;
            // Height and slope of the ground.
            const float gx = (wx - baseX) / esm::kLandVertexSpacing, gy = (wy - baseY) / esm::kLandVertexSpacing;
            const int i = int(gx), j = int(gy);
            const float u = gx - i, v = gy - j;
            const float a = height(i, j), b = height(i + 1, j), c = height(i, j + 1), d = height(i + 1, j + 1);
            const float z = (a * (1 - u) + b * u) * (1 - v) + (c * (1 - u) + d * u) * v;
            const float dx = ((b - a) * (1 - v) + (d - c) * v) / esm::kLandVertexSpacing, dy = ((c - a) * (1 - u) + (d - b) * u) / esm::kLandVertexSpacing;
            // Its texture runs over into those of the tiles beside it.
            constexpr float kTile = esm::kCellSize / esm::kLandTexTiles;
            const float tx = (wx - baseX) / kTile - 0.5f, ty = (wy - baseY) / kTile - 0.5f;
            const int ti = int(tx), tj = int(ty);
            const float tu = tx - ti, tv = ty - tj;
            Colour ground{0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                int ii = ti + (k & 1), jj = tj + (k >> 1);
                const float w = ((k & 1) ? tu : 1 - tu) * ((k >> 1) ? tv : 1 - tv);
                const Near& n = cellAt(ii, jj, esm::kLandTexTiles);
                const std::shared_ptr<const Texture>& t = n.tiles[size_t(std::min(jj, esm::kLandTexTiles - 1)) * esm::kLandTexTiles + std::min(ii, esm::kLandTexTiles - 1)];
                Colour one{0.33f, 0.30f, 0.24f};
                if (t && t->width) {
                    const uint8_t* s = t->at(wx / kTile, -wy / kTile);
                    one = mix(t->average, {s[0] / 255.f, s[1] / 255.f, s[2] / 255.f}, 0.5f);
                }
                for (int q = 0; q < 3; ++q) ground[q] += one[q] * w;
            }
            const Colour tint = mix(mix(shade(i, j), shade(i + 1, j), u), mix(shade(i, j + 1), shade(i + 1, j + 1), u), v);
            const float light = lit(-dx, -dy, 1);
            const size_t at = size_t(py) * side + px;
            high[at] = z;
            for (int q = 0; q < 3; ++q) colour[at][q] = ground[q] * tint[q] * light;
        }

    // What stands on it: the highest surface over each spot is the one seen.
    for (int cy = cellY - 1; cy <= cellY + 1; ++cy)
        for (int cx = cellX - 1; cx <= cellX + 1; ++cx) {
            const esm::MergedCell* cell = db_.findExterior(cx, cy);
            if (!cell) continue;
            for (const esm::PlacedRef& placed : cell->refs) {
                const esm::CellRef& ref = placed.ref;
                const esm::BaseObject* base = db_.findBase(ref.baseId);
                if (!base || base->model.empty()) continue;
                if (base->type != esm::BaseType::Static && base->type != esm::BaseType::Activator && base->type != esm::BaseType::Door
                    && base->type != esm::BaseType::Container && base->type != esm::BaseType::Light) continue;
                const std::string name = esm::toLowerAscii(base->model);
                if (name.rfind("marker_", 0) == 0) continue;
                const std::shared_ptr<const Model> m = model(name);
                const float reach = m->reach * ref.scale;
                if (m->parts.empty() || m->across * ref.scale < smallest) continue;
                if (ref.pos[0] + reach < left || ref.pos[0] - reach > left + side * unit || ref.pos[1] - reach > top || ref.pos[1] + reach < top - side * unit) continue;
                if (hidden && hidden(placed)) continue;
                const std::array<float, 9> r = esm::refRotationMatrix(ref.rot);
                std::vector<nif::Vec3> points;  // x and y in pixels, z in units
                for (const Model::Part& part : m->parts) {
                    points.clear();
                    for (const nif::Vec3& p : part.positions) {
                        const float x = (r[0] * p[0] + r[1] * p[1] + r[2] * p[2]) * ref.scale + ref.pos[0];
                        const float y = (r[3] * p[0] + r[4] * p[1] + r[5] * p[2]) * ref.scale + ref.pos[1];
                        const float z = (r[6] * p[0] + r[7] * p[1] + r[8] * p[2]) * ref.scale + ref.pos[2];
                        points.push_back({(x - left) / unit - 0.5f, (top - y) / unit - 0.5f, z});
                    }
                    const Texture& t = *part.texture;
                    for (const auto& tri : part.triangles) {
                        if (tri[0] >= points.size() || tri[1] >= points.size() || tri[2] >= points.size()) continue;
                        const nif::Vec3 &a = points[tri[0]], &b = points[tri[1]], &c = points[tri[2]];
                        const float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
                        if (std::fabs(area) < 1e-4f) continue;  // seen edge on
                        const int x0 = std::max(0, int(std::ceil(std::min({a[0], b[0], c[0]})))), x1 = std::min(side - 1, int(std::floor(std::max({a[0], b[0], c[0]}))));
                        const int y0 = std::max(0, int(std::ceil(std::min({a[1], b[1], c[1]})))), y1 = std::min(side - 1, int(std::floor(std::max({a[1], b[1], c[1]}))));
                        if (x0 > x1 || y0 > y1) continue;
                        // Slope east and north from the plane through the corners, for the light.
                        const float ex = b[0] - a[0], ey = b[1] - a[1], ez = b[2] - a[2], fx = c[0] - a[0], fy = c[1] - a[1], fz = c[2] - a[2];
                        const float slopeX = (ez * fy - fz * ey) / area / unit, slopeY = -(ex * fz - fx * ez) / area / unit;
                        const float light = lit(-slopeX, -slopeY, 1);
                        for (int y = y0; y <= y1; ++y)
                            for (int x = x0; x <= x1; ++x) {
                                const float wb = ((x - a[0]) * fy - (y - a[1]) * fx) / area, wc = ((y - a[1]) * ex - (x - a[0]) * ey) / area, wa = 1 - wb - wc;
                                if (wa < -1e-4f || wb < -1e-4f || wc < -1e-4f) continue;
                                const float z = a[2] * wa + b[2] * wb + c[2] * wc;
                                const size_t at = size_t(y) * side + x;
                                if (z <= high[at]) continue;
                                Colour one = t.average;
                                if (t.width && !part.uvs.empty()) {
                                    const nif::Vec2 &ua = part.uvs[tri[0]], &ub = part.uvs[tri[1]], &uc = part.uvs[tri[2]];
                                    const uint8_t* s = t.at(ua[0] * wa + ub[0] * wb + uc[0] * wc, ua[1] * wa + ub[1] * wb + uc[1] * wc);
                                    if (part.cutOut && s[3] < 90) continue;
                                    one = {s[0] / 255.f, s[1] / 255.f, s[2] / 255.f};
                                }
                                high[at] = z;
                                for (int q = 0; q < 3; ++q) colour[at][q] = one[q] * light;
                            }
                    }
                }
            }
        }

    image::Image fine;
    fine.width = fine.height = uint32_t(inner);
    fine.rgba.resize(size_t(inner) * inner * 4);
    const float climb = unit * kSunZ / kSunY;  // how much higher the light is, one pixel across and one up from here
    for (int py = 0; py < inner; ++py)
        for (int px = 0; px < inner; ++px) {
            const int x = px + kMargin, y = py + kMargin;
            const size_t at = size_t(y) * side + x;
            const float z = high[at];
            Colour c = colour[at];
            bool shadow = false;
            for (int k = 1; k <= kMargin && !shadow; ++k) shadow = high[size_t(y - k) * side + x - k] > std::max(z, 0.f) + k * climb + 12.f;
            if (shadow) for (float& q : c) q *= 0.66f;
            // The game's ground is dark, being made for a bright sky.
            for (float& q : c) q = std::pow(std::clamp(q, 0.f, 1.f), 0.76f);
            if (z < 0) {
                // The bottom shows through shallow water. Swamp water is brown and green, the open sea blue.
                const float fx = (float(px) + 0.5f) / inner + 0.5f, fy = 1.5f - (float(py) + 0.5f) / inner;
                const int sx = int(fx), sy = int(fy);
                const float u = fx - sx, v = fy - sy;
                const auto swampAt = [&](int i, int j) { return (*near)[size_t(std::min(j, 2)) * 3 + std::min(i, 2)].swamp; };
                const float swamp = ((swampAt(sx, sy) * (1 - u) + swampAt(sx + 1, sy) * u) * (1 - v) + (swampAt(sx, sy + 1) * (1 - u) + swampAt(sx + 1, sy + 1) * u) * v)
                    * std::exp(z / 320.f);
                const Colour deep = mix({0.11f, 0.24f, 0.31f}, {0.20f, 0.22f, 0.13f}, swamp);
                c = mix(c, deep, 0.30f + 0.70f * (1.f - std::exp(z / 260.f)));
            }
            uint8_t* o = &fine.rgba[(size_t(py) * inner + px) * 4];
            for (int q = 0; q < 3; ++q) o[q] = uint8_t(std::clamp(c[q] * 1.05f, 0.f, 1.f) * 255.f + 0.5f);
            o[3] = 255;
        }
    image::Image out;
    image::downsample(fine, out);
    return out;
}

std::vector<Doorway> doorways(const esm::WorldDatabase& db) {
    std::vector<Doorway> out;
    for (const auto& [grid, cell] : db.exteriors())
        for (const esm::PlacedRef& p : cell.refs)
            if (p.ref.door && !p.ref.door->cell.empty()) out.push_back({p.ref.door->cell, p.ref.pos[0], p.ref.pos[1], p.ref.pos[2]});
    return out;
}

}  // namespace ash::map

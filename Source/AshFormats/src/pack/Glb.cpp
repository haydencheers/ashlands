#include "ash/pack/Glb.h"

#include "ash/pack/Json.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ash::pack {
namespace {
using Matrix = std::array<double, 16>;  // column by column
constexpr Matrix kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

Matrix times(const Matrix& a, const Matrix& b) {
    Matrix m{};
    for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k) m[size_t(c * 4 + r)] += a[size_t(k * 4 + r)] * b[size_t(c * 4 + k)];
    return m;
}

Matrix nodeMatrix(const Json& n) {
    Matrix m = kIdentity;
    if (n["matrix"].items.size() == 16) {
        for (size_t i = 0; i < 16; ++i) m[i] = n["matrix"].at(i).number;
        return m;
    }
    const auto get = [&](const char* k, size_t i, double other) { return n[k].isNull() ? other : n[k].at(i).number; };
    const double x = get("rotation", 0, 0), y = get("rotation", 1, 0), z = get("rotation", 2, 0), w = get("rotation", 3, 1);
    const double r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z),
                         2 * (y * z + x * w), 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    for (size_t c = 0; c < 3; ++c) {
        for (size_t k = 0; k < 3; ++k) m[c * 4 + k] = r[c * 3 + k] * get("scale", c, 1);
        m[12 + c] = get("translation", c, 0);
    }
    return m;
}

struct Glb {
    Json head;
    const uint8_t* bin = nullptr;
    size_t binSize = 0;

    // The numbers of an accessor, `width` for each element.
    bool read(const Json& index, size_t width, std::vector<double>& out, std::string& err) const {
        const Json& a = head["accessors"].at(size_t(index.number));
        const char* types[] = {"", "SCALAR", "VEC2", "VEC3", "VEC4"};
        if (index.isNull() || index.number < 0 || a["type"].text != types[width]) { err = "bad accessor"; return false; }
        const Json& v = head["bufferViews"].at(size_t(a["bufferView"].number));
        if (a["bufferView"].isNull() || !a["sparse"].isNull() || v.isNull() || v["buffer"].number != 0 || !v["extensions"].isNull()) {
            err = "compressed, sparse or external data";
            return false;
        }
        const int kind = int(a["componentType"].number);
        const size_t bytes = kind == 5120 || kind == 5121 ? 1 : kind == 5122 || kind == 5123 ? 2 : kind == 5125 || kind == 5126 ? 4 : 0;
        const double count = a["count"].number, from = v["byteOffset"].number + a["byteOffset"].number;
        const double step = v["byteStride"].isNull() ? double(bytes * width) : v["byteStride"].number;
        if (!bytes || count < 0 || from < 0 || step < 0 || count > 5e7 || (count > 0 && from + step * (count - 1) + double(bytes * width) > double(binSize))) {
            err = "data outside the file";
            return false;
        }
        out.reserve(size_t(count) * width);
        const bool norm = a["normalized"].number != 0;
        for (size_t i = 0; i < size_t(count); ++i)
            for (size_t k = 0; k < width; ++k) {
                const uint8_t* p = bin + size_t(from) + size_t(step) * i + k * bytes;
                double d = 0;
                if (kind == 5126) { float f; std::memcpy(&f, p, 4); d = f; }
                else if (kind == 5125) { uint32_t u; std::memcpy(&u, p, 4); d = u; }
                else if (kind == 5123) { uint16_t u; std::memcpy(&u, p, 2); d = norm ? u / 65535.0 : u; }
                else if (kind == 5122) { int16_t u; std::memcpy(&u, p, 2); d = norm ? std::max(u / 32767.0, -1.0) : u; }
                else if (kind == 5121) d = norm ? *p / 255.0 : *p;
                else d = norm ? std::max(int8_t(*p) / 127.0, -1.0) : int8_t(*p);
                out.push_back(d);
            }
        return true;
    }

    bool addMesh(const Json& mesh, const Matrix& m, GlbMesh& out, std::string& err) const {
        for (const Json& p : mesh["primitives"].items) {
            if (!p["mode"].isNull() && p["mode"].number != 4) { err = "only triangle lists are allowed"; return false; }
            if (!p["extensions"].isNull()) { err = "compressed geometry"; return false; }
            GlbPart part;
            part.material = head["materials"].at(size_t(p["material"].number))["name"].text;
            std::vector<double> pos, nor, tan, uv, idx;
            const Json& at = p["attributes"];
            if (!read(at["POSITION"], 3, pos, err)) return false;
            if (!at["NORMAL"].isNull() && !read(at["NORMAL"], 3, nor, err)) return false;
            if (!at["TANGENT"].isNull() && !read(at["TANGENT"], 4, tan, err)) return false;
            if (!at["TEXCOORD_0"].isNull() && !read(at["TEXCOORD_0"], 2, uv, err)) return false;
            if (!p["indices"].isNull() && !read(p["indices"], 1, idx, err)) return false;
            const size_t n = pos.size() / 3;
            const auto turned = [&](const std::vector<double>& v, size_t i, double w, size_t step = 3) {
                double o[3];
                for (size_t k = 0; k < 3; ++k) o[k] = m[k] * v[i * step] + m[4 + k] * v[i * step + 1] + m[8 + k] * v[i * step + 2] + m[12 + k] * w;
                return std::array<double, 3>{o[0], -o[2], o[1]};
            };
            for (size_t i = 0; i < n; ++i) {
                const auto q = turned(pos, i, 1);
                part.positions.push_back({float(q[0] / kMetresPerUnit), float(q[1] / kMetresPerUnit), float(q[2] / kMetresPerUnit)});
            }
            for (size_t i = 0; i < nor.size() / 3; ++i) {
                const auto q = turned(nor, i, 0);
                part.normals.push_back({float(q[0]), float(q[1]), float(q[2])});
            }
            for (size_t i = 0; i < tan.size() / 4; ++i) {
                const auto q = turned(tan, i, 0, 4);
                part.tangents.push_back({float(q[0]), float(q[1]), float(q[2]), float(tan[i * 4 + 3])});
            }
            for (size_t i = 0; i < uv.size() / 2; ++i) part.uvs.push_back({float(uv[i * 2]), float(uv[i * 2 + 1])});
            if (p["indices"].isNull()) for (size_t i = 0; i < n; ++i) idx.push_back(double(i));
            for (size_t i = 0; i + 2 < idx.size(); i += 3) {
                if (idx[i] >= double(n) || idx[i + 1] >= double(n) || idx[i + 2] >= double(n)) { err = "a triangle names a missing vertex"; return false; }
                part.triangles.push_back({uint32_t(idx[i]), uint32_t(idx[i + 1]), uint32_t(idx[i + 2])});
            }
            out.parts.push_back(std::move(part));
        }
        return true;
    }

    bool addNode(size_t index, const Matrix& parent, GlbMesh& out, std::string& err, std::vector<char>& seen) const {
        if (index >= seen.size() || seen[index]) { err = "bad node tree"; return false; }
        seen[index] = 1;
        const Json& n = head["nodes"].at(index);
        const Matrix m = times(parent, nodeMatrix(n));
        if (!n["mesh"].isNull() && !addMesh(head["meshes"].at(size_t(n["mesh"].number)), m, out, err)) return false;
        for (const Json& c : n["children"].items) if (!addNode(size_t(c.number), m, out, err, seen)) return false;
        return true;
    }
};
uint32_t rd(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
}  // namespace

bool readGlb(const uint8_t* d, size_t size, GlbMesh& out, std::string& err) {
    out = {};
    if (size < 20 || rd(d) != 0x46546C67 || rd(d + 4) != 2 || rd(d + 8) != size || rd(d + 16) != 0x4E4F534A || rd(d + 12) > size - 20) {
        err = "not a complete binary glTF 2.0 file";
        return false;
    }
    Glb g;
    const size_t n = rd(d + 12);
    if (!Json::parse({reinterpret_cast<const char*>(d) + 20, n}, g.head)) { err = "unreadable glTF header"; return false; }
    if (20 + n + 8 <= size) {
        g.binSize = rd(d + 20 + n);
        g.bin = d + 28 + n;
        if (g.binSize > size - 28 - n) { err = "data cut short"; return false; }
    }
    out.images = g.head["images"].items.size();
    // From every root, whichever scene it is in, so nothing in the file goes unseen.
    const size_t nodes = g.head["nodes"].items.size();
    std::vector<char> child(nodes), seen(nodes);
    for (const Json& node : g.head["nodes"].items) for (const Json& c : node["children"].items) if (size_t(c.number) < nodes) child[size_t(c.number)] = 1;
    for (size_t i = 0; i < nodes; ++i) if (!child[i] && !g.addNode(i, kIdentity, out, err, seen)) return false;
    if (std::find(seen.begin(), seen.end(), 0) != seen.end()) { err = "bad node tree"; return false; }
    std::vector<char> used(g.head["meshes"].items.size());
    for (const Json& node : g.head["nodes"].items) if (!node["mesh"].isNull() && size_t(node["mesh"].number) < used.size()) used[size_t(node["mesh"].number)] = 1;
    for (size_t i = 0; i < used.size(); ++i) if (!used[i] && !g.addMesh(g.head["meshes"].at(i), kIdentity, out, err)) return false;
    return true;
}

std::vector<uint8_t> writeGlb(const GlbMesh& mesh, const std::string& name) {
    std::vector<uint8_t> bin;
    std::string views, accessors, prims, materials;
    int views_n = 0;
    std::vector<std::string> names;
    const auto add = [&](const void* data, size_t bytes, size_t count, const char* type, int kind, const std::string& extra) {
        const std::string sep = views_n ? "," : "";
        views += sep + "{\"buffer\":0,\"byteOffset\":" + std::to_string(bin.size()) + ",\"byteLength\":" + std::to_string(bytes) + "}";
        accessors += sep + "{\"bufferView\":" + std::to_string(views_n) + ",\"componentType\":" + std::to_string(kind) + ",\"count\":" + std::to_string(count) +
                     ",\"type\":\"" + type + "\"" + extra + "}";
        const auto* p = static_cast<const uint8_t*>(data);
        bin.insert(bin.end(), p, p + bytes);
        return std::to_string(views_n++);
    };
    for (const GlbPart& part : mesh.parts) {
        if (part.positions.empty() || part.triangles.empty()) continue;
        std::vector<std::array<float, 3>> pos, nor;
        std::array<float, 3> lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        for (const auto& v : part.positions) {
            pos.push_back({v[0] * kMetresPerUnit, v[2] * kMetresPerUnit, -v[1] * kMetresPerUnit});
            for (size_t k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], pos.back()[k]); hi[k] = std::max(hi[k], pos.back()[k]); }
        }
        for (const auto& v : part.normals) {
            const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > 0) nor.push_back({v[0] / l, v[2] / l, -v[1] / l});
            else nor.push_back({0, 1, 0});
        }
        char box[256];
        std::snprintf(box, sizeof box, ",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
        prims += std::string(prims.empty() ? "" : ",") + "{\"attributes\":{\"POSITION\":" + add(pos.data(), pos.size() * 12, pos.size(), "VEC3", 5126, box);
        if (nor.size() == pos.size()) prims += ",\"NORMAL\":" + add(nor.data(), nor.size() * 12, nor.size(), "VEC3", 5126, "");
        if (part.uvs.size() == pos.size()) prims += ",\"TEXCOORD_0\":" + add(part.uvs.data(), pos.size() * 8, pos.size(), "VEC2", 5126, "");
        size_t m = size_t(std::find(names.begin(), names.end(), part.material) - names.begin());
        if (m == names.size()) {
            names.push_back(part.material);
            materials += std::string(m ? "," : "") + "{\"name\":" + jsonString(part.material) + "}";
        }
        prims += "},\"indices\":" + add(part.triangles.data(), part.triangles.size() * 12, part.triangles.size() * 3, "SCALAR", 5125, "") + ",\"material\":" + std::to_string(m) + "}";
    }
    std::string head = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Ashlands\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"name\":" + jsonString(name) +
                       "}],\"meshes\":[{\"primitives\":[" + prims + "]}],\"materials\":[" + materials + "],\"accessors\":[" + accessors + "],\"bufferViews\":[" + views +
                       "],\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}]}";
    while (head.size() % 4) head += ' ';
    std::vector<uint8_t> out;
    const auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); };
    put(0x46546C67); put(2); put(uint32_t(28 + head.size() + bin.size()));
    put(uint32_t(head.size())); put(0x4E4F534A);
    out.insert(out.end(), head.begin(), head.end());
    put(uint32_t(bin.size())); put(0x004E4942);
    out.insert(out.end(), bin.begin(), bin.end());
    return out;
}
}  // namespace ash::pack

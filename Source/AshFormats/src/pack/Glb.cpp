#include "ash/pack/Glb.h"

#include "ash/nif/NifScene.h"
#include "ash/pack/Json.h"

#include <algorithm>
#include <cctype>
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

    // The numbers of an accessor, `width` for each element. A sparse one: zeros or its own numbers, some then replaced.
    bool read(const Json& index, size_t width, std::vector<double>& out, std::string& err, bool maySparse = false) const {
        const Json& a = head["accessors"].at(size_t(index.number));
        if (maySparse && !index.isNull() && index.number >= 0 && !a["sparse"].isNull()) return readSparse(a, width, out, err);
        if (!a["sparse"].isNull()) { err = "sparse data where only a shape key may have it"; return false; }
        return readPlain(index.isNull() || index.number < 0 ? Json() : a, width, out, err);
    }

    bool readSparse(const Json& a, size_t width, std::vector<double>& out, std::string& err) const {
        const Json& s = a["sparse"];
        const double count = a["count"].number;
        if (count < 0 || count > 5e6) { err = "data outside the file"; return false; }
        if (a["bufferView"].isNull()) out.assign(size_t(count) * width, 0.0);
        else if (!readPlain(a, width, out, err)) return false;
        std::vector<double> where, what;
        if (!readRaw(s["indices"], s["count"].number, 1, false, where, err) || !readRaw(s["values"], s["count"].number, width, a["normalized"].number != 0, what, err, int(a["componentType"].number))) return false;
        for (size_t i = 0; i < where.size(); ++i) {
            if (where[i] >= count) { err = "data outside the file"; return false; }
            for (size_t k = 0; k < width; ++k) out[size_t(where[i]) * width + k] = what[i * width + k];
        }
        return true;
    }

    bool readPlain(const Json& a, size_t width, std::vector<double>& out, std::string& err) const {
        const char* types[] = {"", "SCALAR", "VEC2", "VEC3", "VEC4"};
        if (a.isNull() || a["type"].text != types[width]) { err = "bad accessor"; return false; }
        return readRaw(a, a["count"].number, width, a["normalized"].number != 0, out, err);
    }

    bool readRaw(const Json& a, double count, size_t width, bool norm, std::vector<double>& out, std::string& err, int kindGiven = 0) const {
        const Json& v = head["bufferViews"].at(size_t(a["bufferView"].number));
        if (a["bufferView"].isNull() || v.isNull() || v["buffer"].number != 0 || !v["extensions"].isNull()) {
            err = "compressed or external data";
            return false;
        }
        const int kind = kindGiven ? kindGiven : int(a["componentType"].number);
        const size_t bytes = kind == 5120 || kind == 5121 ? 1 : kind == 5122 || kind == 5123 ? 2 : kind == 5125 || kind == 5126 ? 4 : 0;
        const double from = v["byteOffset"].number + a["byteOffset"].number;
        const double step = v["byteStride"].isNull() ? double(bytes * width) : v["byteStride"].number;
        if (!bytes || count < 0 || from < 0 || step < 0 || count > 5e7 || (count > 0 && from + step * (count - 1) + double(bytes * width) > double(binSize))) {
            err = "data outside the file";
            return false;
        }
        out.reserve(size_t(count) * width);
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

    bool addMesh(const Json& mesh, const Matrix& m, GlbMesh& out, std::string& err, const Json& node = Json()) const {
        const Json& skin = node["skin"].isNull() ? node["skin"] : head["skins"].at(size_t(node["skin"].number));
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
            std::vector<double> col;
            const size_t colWidth = head["accessors"].at(size_t(at["COLOR_0"].number))["type"].text == "VEC3" ? 3 : 4;
            if (!at["COLOR_0"].isNull() && !read(at["COLOR_0"], colWidth, col, err)) return false;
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
            for (size_t i = 0; i < col.size() / colWidth; ++i)
                part.colours.push_back({float(col[i * colWidth]), float(col[i * colWidth + 1]), float(col[i * colWidth + 2]), colWidth == 4 ? float(col[i * colWidth + 3]) : 1.f});
            if (p["indices"].isNull()) for (size_t i = 0; i < n; ++i) idx.push_back(double(i));
            for (size_t i = 0; i + 2 < idx.size(); i += 3) {
                if (idx[i] >= double(n) || idx[i + 1] >= double(n) || idx[i + 2] >= double(n)) { err = "a triangle names a missing vertex"; return false; }
                part.triangles.push_back({uint32_t(idx[i]), uint32_t(idx[i + 1]), uint32_t(idx[i + 2])});
            }
            if (!skin.isNull()) {
                part.shape = node["name"].text;
                for (const Json& j : skin["joints"].items) part.bones.push_back(head["nodes"].at(size_t(j.number))["name"].text);
                if (!at["JOINTS_1"].isNull()) { err = "more than four bones for a vertex"; return false; }
                std::vector<double> joint, weight;
                if (!read(at["JOINTS_0"], 4, joint, err) || !read(at["WEIGHTS_0"], 4, weight, err)) { err = "a skin without joints and weights: " + err; return false; }
                if (joint.size() != n * 4 || weight.size() != n * 4) { err = "joints or weights for another number of vertices"; return false; }
                for (size_t i = 0; i < n; ++i) {
                    std::array<std::pair<uint16_t, float>, 4> w{};
                    double sum = 0;
                    for (size_t k = 0; k < 4; ++k) {
                        if (weight[i * 4 + k] < 0 || (weight[i * 4 + k] > 0 && joint[i * 4 + k] >= double(part.bones.size()))) { err = "a weight for a missing bone"; return false; }
                        sum += weight[i * 4 + k];
                    }
                    if (sum < 0.98 || sum > 1.02) { err = sum <= 0 ? "a vertex without any weight" : "weights that do not add up to 1"; return false; }
                    for (size_t k = 0; k < 4; ++k) w[k] = {uint16_t(weight[i * 4 + k] > 0 ? joint[i * 4 + k] : 0), float(weight[i * 4 + k] / sum)};
                    part.weights.push_back(w);
                }
            }
            // Shape keys, named as Blender names them.
            const Json& shapes = p["targets"];
            for (size_t s = 0; s < shapes.items.size(); ++s) {
                std::string name = mesh["extras"]["targetNames"].at(s).text;
                for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
                if (name != "talk" && name != "blink") { err = "a shape key that is neither \"talk\" nor \"blink\": \"" + name + "\""; return false; }
                GlbPart::Shape& into = name == "talk" ? part.talk : part.blink;
                std::vector<double> move, turn;
                if (!shapes.at(s)["POSITION"].isNull() && !read(shapes.at(s)["POSITION"], 3, move, err, true)) return false;
                if (!shapes.at(s)["NORMAL"].isNull() && !read(shapes.at(s)["NORMAL"], 3, turn, err, true)) return false;
                if ((!move.empty() && move.size() != n * 3) || (!turn.empty() && turn.size() != n * 3)) { err = "a shape key of another size than its mesh"; return false; }
                for (size_t i = 0; i < move.size() / 3; ++i) {
                    const auto q = turned(move, i, 0);
                    into.moves.push_back({float(q[0] / kMetresPerUnit), float(q[1] / kMetresPerUnit), float(q[2] / kMetresPerUnit)});
                }
                for (size_t i = 0; i < turn.size() / 3; ++i) {
                    const auto q = turned(turn, i, 0);
                    into.normals.push_back({float(q[0]), float(q[1]), float(q[2])});
                }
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
        if (!n["mesh"].isNull() && !addMesh(head["meshes"].at(size_t(n["mesh"].number)), n["skin"].isNull() ? m : kIdentity, out, err, n)) return false;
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

void takeSkin(const nif::MeshPart& from, GlbPart& to) {
    to.shape = from.name;
    to.bones = from.skin.boneNames;
    to.rests.clear();
    for (const nif::Transform& t : from.skin.boneFromMesh) {
        const nif::Transform r = t.inverse();
        to.rests.push_back({r.rotation[0] * r.scale, r.rotation[1] * r.scale, r.rotation[2] * r.scale, r.translation[0], r.rotation[3] * r.scale, r.rotation[4] * r.scale,
                            r.rotation[5] * r.scale, r.translation[1], r.rotation[6] * r.scale, r.rotation[7] * r.scale, r.rotation[8] * r.scale, r.translation[2]});
    }
    to.weights.clear();
    for (auto all : from.skin.vertexWeights) {
        std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        std::array<std::pair<uint16_t, float>, 4> w{};
        float sum = 0;
        for (size_t k = 0; k < 4 && k < all.size(); ++k) { w[k] = all[k]; sum += all[k].second; }
        if (sum > 0) for (auto& x : w) x.second /= sum;
        else w[0] = {0, 1.f};
        to.weights.push_back(w);
    }
}

void giveSkin(const GlbPart& from, nif::MeshPart& to) {
    if (from.weights.empty()) return;
    to.skinned = true;
    to.name = from.shape;
    to.skin.boneNames = from.bones;
    to.skin.vertexWeights.clear();
    for (const auto& w : from.weights) {
        auto& v = to.skin.vertexWeights.emplace_back();
        for (const auto& [bone, much] : w) if (much > 0) v.push_back({bone, much});
    }
}

std::vector<uint8_t> writeGlb(const GlbMesh& mesh, const std::string& name) {
    std::vector<uint8_t> bin;
    std::string views, accessors, materials;
    int views_n = 0;
    std::vector<std::string> names, shapes, bones;
    std::vector<std::array<float, 12>> rests;
    std::vector<std::string> primsOf;
    for (const GlbPart& part : mesh.parts) {
        if (std::find(shapes.begin(), shapes.end(), part.shape) == shapes.end()) shapes.push_back(part.shape);
        for (size_t b = 0; b < part.bones.size(); ++b)
            if (std::find(bones.begin(), bones.end(), part.bones[b]) == bones.end()) { bones.push_back(part.bones[b]); rests.push_back(b < part.rests.size() ? part.rests[b] : std::array<float, 12>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}); }
    }
    if (shapes.empty()) shapes.push_back({});
    primsOf.resize(shapes.size());
    const auto add = [&](const void* data, size_t bytes, size_t count, const char* type, int kind, const std::string& extra) {
        const std::string sep = views_n ? "," : "";
        views += sep + "{\"buffer\":0,\"byteOffset\":" + std::to_string(bin.size()) + ",\"byteLength\":" + std::to_string(bytes) + "}";
        accessors += sep + "{\"bufferView\":" + std::to_string(views_n) + ",\"componentType\":" + std::to_string(kind) + ",\"count\":" + std::to_string(count) +
                     ",\"type\":\"" + type + "\"" + extra + "}";
        const auto* p = static_cast<const uint8_t*>(data);
        bin.insert(bin.end(), p, p + bytes);
        return std::to_string(views_n++);
    };
    bool shaped = false;  // every part of a mesh has the same shape keys, or none
    for (const GlbPart& part : mesh.parts) shaped = shaped || !part.talk.moves.empty() || !part.blink.moves.empty();
    for (const GlbPart& part : mesh.parts) {
        if (part.positions.empty() || part.triangles.empty()) continue;
        std::string& prims = primsOf[size_t(std::find(shapes.begin(), shapes.end(), part.shape) - shapes.begin())];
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
        if (part.colours.size() == pos.size()) prims += ",\"COLOR_0\":" + add(part.colours.data(), pos.size() * 16, pos.size(), "VEC4", 5126, "");
        if (part.weights.size() == pos.size()) {
            std::vector<std::array<uint16_t, 4>> joint;
            std::vector<std::array<float, 4>> weight;
            for (const auto& w : part.weights) {
                joint.push_back({});
                weight.push_back({});
                for (size_t k = 0; k < 4; ++k) {
                    if (w[k].second > 0) joint.back()[k] = uint16_t(std::find(bones.begin(), bones.end(), part.bones[w[k].first]) - bones.begin());
                    weight.back()[k] = w[k].second;
                }
            }
            prims += ",\"JOINTS_0\":" + add(joint.data(), joint.size() * 8, joint.size(), "VEC4", 5123, "");
            prims += ",\"WEIGHTS_0\":" + add(weight.data(), weight.size() * 16, weight.size(), "VEC4", 5126, "");
        }
        std::string targets;
        for (const GlbPart::Shape* f : {&part.talk, &part.blink}) {
            if (!shaped) break;
            std::vector<std::array<float, 3>> move(pos.size(), {0, 0, 0}), turn;
            if (f->moves.size() == pos.size())
                for (size_t i = 0; i < pos.size(); ++i) move[i] = {f->moves[i][0] * kMetresPerUnit, f->moves[i][2] * kMetresPerUnit, -f->moves[i][1] * kMetresPerUnit};
            std::array<float, 3> least = move[0], most = move[0];
            for (const auto& v : move) for (size_t k = 0; k < 3; ++k) { least[k] = std::min(least[k], v[k]); most[k] = std::max(most[k], v[k]); }
            std::snprintf(box, sizeof box, ",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]", least[0], least[1], least[2], most[0], most[1], most[2]);
            targets += std::string(targets.empty() ? "" : ",") + "{\"POSITION\":" + add(move.data(), move.size() * 12, move.size(), "VEC3", 5126, box) + "}";
        }
        size_t m = size_t(std::find(names.begin(), names.end(), part.material) - names.begin());
        if (m == names.size()) {
            names.push_back(part.material);
            materials += std::string(m ? "," : "") + "{\"name\":" + jsonString(part.material) + "}";
        }
        prims += "},\"indices\":" + add(part.triangles.data(), part.triangles.size() * 12, part.triangles.size() * 3, "SCALAR", 5125, "") + ",\"material\":" + std::to_string(m) + (shaped ? ",\"targets\":[" + targets + "]" : "") + "}";
    }
    std::string nodes, meshes, roots, skins;
    for (size_t s = 0, made = 0; s < shapes.size(); ++s) {
        if (primsOf[s].empty()) continue;
        const std::string sep = made ? "," : "";
        nodes += sep + "{\"mesh\":" + std::to_string(made) + ",\"name\":" + jsonString(shapes[s].empty() ? name : shapes[s]) + (bones.empty() ? "}" : ",\"skin\":0}");
        meshes += sep + "{" + (shaped ? "\"extras\":{\"targetNames\":[\"talk\",\"blink\"]}," : "") + "\"primitives\":[" + primsOf[s] + "]}";
        roots += sep + std::to_string(made++);
    }
    if (!bones.empty()) {
        const size_t first = size_t(std::count(roots.begin(), roots.end(), ',')) + 1;
        std::vector<std::array<float, 16>> inverse;
        std::string joints;
        for (size_t b = 0; b < bones.size(); ++b) {
            // glTF's x, y, z are the original's x, z, -y; each of its matrices is written column by column.
            const auto& r = rests[b];
            static const int axis[3] = {0, 2, 1};
            static const float sign[3] = {1, 1, -1};
            std::array<float, 16> m{};
            for (int c = 0; c < 3; ++c) for (int k = 0; k < 3; ++k) m[size_t(c * 4 + k)] = sign[c] * sign[k] * r[size_t(axis[k] * 4 + axis[c])];
            for (int k = 0; k < 3; ++k) m[size_t(12 + k)] = sign[k] * r[size_t(axis[k] * 4 + 3)] * kMetresPerUnit;
            m[15] = 1;
            char t[400];
            std::snprintf(t, sizeof t, "[%.9g,%.9g,%.9g,0,%.9g,%.9g,%.9g,0,%.9g,%.9g,%.9g,0,%.9g,%.9g,%.9g,1]", m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]);
            nodes += ",{\"name\":" + jsonString(bones[b]) + ",\"matrix\":" + t + "}";
            roots += "," + std::to_string(first + b);
            joints += (b ? "," : "") + std::to_string(first + b);
            // The way back: turned (and shrunk) the other way.
            const float grow = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
            std::array<float, 16> i{};
            for (int c = 0; c < 3; ++c) for (int k = 0; k < 3; ++k) i[size_t(c * 4 + k)] = m[size_t(k * 4 + c)] / grow;
            for (int k = 0; k < 3; ++k) i[size_t(12 + k)] = -(i[size_t(k)] * m[12] + i[size_t(4 + k)] * m[13] + i[size_t(8 + k)] * m[14]);
            i[15] = 1;
            inverse.push_back(i);
        }
        skins = ",\"skins\":[{\"joints\":[" + joints + "],\"inverseBindMatrices\":" + add(inverse.data(), inverse.size() * 64, inverse.size(), "MAT4", 5126, "") + "}]";
    }
    std::string head = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Ashlands\"},\"scene\":0,\"scenes\":[{\"nodes\":[" + roots + "]}],\"nodes\":[" + nodes + "],\"meshes\":[" + meshes + "]" + skins +
                       ",\"materials\":[" + materials + "],\"accessors\":[" + accessors + "],\"bufferViews\":[" + views +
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

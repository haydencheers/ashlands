#include "ash/pack/Pack.h"

#include "ash/pack/Json.h"
#include "ash/vfs/FileSystem.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace ash::pack {
namespace {
fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string toUtf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}
bool readAll(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
std::string lower(std::string_view s) {
    std::string to(s);
    for (char& c : to)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return to;
}
bool startsWith(std::string_view s, std::string_view with) { return s.substr(0, with.size()) == with; }

// A relative path that stays inside the pack.
bool inside(const std::string& p) {
    if (p.empty() || p.find(':') != std::string::npos || p.front() == '/' || p.front() == '\\') return false;
    for (size_t at = 0; at <= p.size();) {
        const size_t end = std::min(p.find_first_of("/\\", at), p.size());
        if (p.compare(at, end - at, "..") == 0) return false;
        at = end + 1;
    }
    return true;
}
}  // namespace

std::string textureKey(std::string_view path) {
    std::string s = vfs::FileSystem::normalize(path);
    const size_t dot = s.rfind('.'), slash = s.rfind('/');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) s.resize(dot);
    return s;
}

bool packFile(const std::string& folder, const std::string& name, std::string& to, std::string& why) {
    std::error_code ec;
    if (!inside(name)) { why = "the path is not inside the pack"; return false; }
    const fs::path p = fromUtf8(folder) / fromUtf8(name);
    if (!fs::is_regular_file(p, ec)) { why = "no file " + name; return false; }
    to = toUtf8(p);
    return true;
}

bool readPack(const std::string& folder, Pack& out, std::string& err) {
    out = {};
    out.folder = folder;
    std::string text;
    Json root;
    if (!readAll(fromUtf8(folder) / "pack.json", text)) { err = "no pack.json"; return false; }
    if (startsWith(text, "\xEF\xBB\xBF")) text.erase(0, 3);
    if (!Json::parse(text, root) || root.type != Json::Type::Object) { err = "pack.json is not valid JSON"; return false; }
    if (root["format"].type != Json::Type::Number || root["format"].number != 1) { err = "made for another version of the game (pack format is not 1)"; return false; }
    out.id = root["id"].text;
    out.name = root["name"].text;
    out.version = root["version"].text;
    if (out.id.empty()) { err = "pack.json has no id"; return false; }

    const auto file = [&](const std::string& what, const Json& v, std::string& to) {
        if (v.isNull()) return true;
        std::string why;
        if (v.type == Json::Type::String && packFile(folder, v.text, to, why)) return true;
        out.notes.push_back(what + ": " + (why.empty() ? "the path is not inside the pack" : why));
        return false;
    };
    for (const auto& [name, m] : root["materials"].fields) {
        PackMaterial pm;
        pm.name = name;
        pm.type = m["type"].text;
        const std::string what = "material " + name;
        if (pm.type != "opaque" && pm.type != "masked" && pm.type != "translucent" && pm.type != "foliage" && pm.type != "glow") {
            out.notes.push_back(what + ": unknown type '" + pm.type + "'");
            continue;
        }
        if (!file(what, m["baseColor"], pm.baseColor) || pm.baseColor.empty()) {
            if (m["baseColor"].isNull()) out.notes.push_back(what + ": no baseColor");
            continue;
        }
        file(what, m["normal"], pm.normal);  // without one it still works, only flatter
        file(what, m["orm"], pm.orm);
        file(what, m["height"], pm.height);
        out.materials[name] = std::move(pm);
    }
    for (const Json& r : root["replaces"].items) {
        const std::string original = vfs::FileSystem::normalize(r["original"].text), kind = r["kind"].text;
        const std::string what = "entry " + original;
        if (kind == "texture") {
            if (!startsWith(original, "textures/")) out.notes.push_back(what + ": not a texture");
            else if (!out.materials.count(r["material"].text)) out.notes.push_back(what + ": no usable material '" + r["material"].text + "'");
            else out.textures[textureKey(original)] = r["material"].text;
        } else if (kind == "mesh") {
            PackMesh m;
            m.original = original;
            m.ownCollision = r["collision"].text == "own";
            bool ok = startsWith(original, "meshes/") && !r["lods"].items.empty() && r["lods"].items.size() <= 8;
            if (!ok) out.notes.push_back(what + ": needs a model under meshes/ and one to eight lods");
            for (const Json& l : r["lods"].items) {
                if (!ok) break;
                ok = file(what, l, m.lods.emplace_back()) && !m.lods.back().empty();
            }
            if (ok && m.ownCollision) {
                file(what, r["shape"], m.shape);
                if (m.shape.empty()) { m.ownCollision = false; out.notes.push_back(what + ": own collision needs a shape; the original's is used"); }
            }
            if (ok) out.meshes[original] = std::move(m);
        } else {
            out.notes.push_back(what + ": this version does not replace '" + kind + "'");
        }
    }
    size_t at = 0;
    for (const Json& w : root["water"].items) {
        const std::string what = "water " + std::to_string(++at);
        PackWater pw;
        for (const Json& r : w["regions"].items)
            if (!r.text.empty()) pw.regions.push_back(lower(r.text));
        // Beyond these limits water is either ink or paint.
        const auto number = [](const Json& v, float most, float& to) {
            if (v.type != Json::Type::Number || !(v.number >= 0 && v.number <= double(most))) return false;
            to = float(v.number);
            return true;
        };
        const auto three = [&](const Json& v, std::array<float, 3>& to) {
            if (v.type != Json::Type::Array || v.items.size() != 3) return false;
            for (size_t i = 0; i < 3; ++i)
                if (!number(v.items[i], 0.2f, to[i])) return false;
            return true;
        };
        if (pw.regions.empty()) out.notes.push_back(what + ": names no region");
        else if (!three(w["absorption"], pw.absorption) || !three(w["scattering"], pw.scattering))
            out.notes.push_back(what + ": absorption and scattering must each be three numbers from 0 to 0.2");
        else if ((!w["roughness"].isNull() && !number(w["roughness"], 0.5f, pw.roughness)) || (!w["swell"].isNull() && !number(w["swell"], 3, pw.swell)))
            out.notes.push_back(what + ": roughness goes from 0 to 0.5 and swell from 0 to 3");
        else out.water.push_back(std::move(pw));
    }
    // A missing number keeps what is there; one out of its range spoils the entry.
    const auto within = [](const Json& v, float least, float most, float& to) {
        if (v.isNull()) return true;
        if (v.type != Json::Type::Number || !(v.number >= double(least) && v.number <= double(most))) return false;
        to = float(v.number);
        return true;
    };
    if (const Json& g = root["ground"]; !g.isNull()) {
        PackGround pg;
        if (within(g["wetEdge"], 0, 1, pg.wetEdge) && within(g["damp"], 0, 1, pg.damp) && within(g["relief"], 0, 0.04f, pg.relief)) { out.ground = pg; out.hasGround = true; }
        else out.notes.push_back("ground: wetEdge and damp go from 0 to 1, relief from 0 to 0.04");
    }
    at = 0;
    for (const Json& j : root["air"].items) {
        const std::string what = "air " + std::to_string(++at);
        PackAir a;
        for (const Json& r : j["regions"].items)
            if (!r.text.empty()) a.regions.push_back(lower(r.text));
        bool ok = true;
        for (const auto& [name, to] : {std::pair<const char*, float*>{"haze", &a.haze}, {"mist", &a.mist}, {"mistHeight", &a.mistHeight}, {"warmth", &a.warmth}, {"sky", &a.sky}}) ok = within(j[name], 0.75f, 1.25f, *to) && ok;
        ok = within(j["lasting"], 0, 0.5f, a.lasting) && ok;
        if (a.regions.empty()) out.notes.push_back(what + ": names no region");
        else if (!ok) out.notes.push_back(what + ": its factors go from 0.75 to 1.25, lasting from 0 to 0.5");
        else out.air.push_back(std::move(a));
    }
    return true;
}

void PackSet::open(const std::string& folder, std::vector<std::string>& log) {
    std::error_code ec;
    std::vector<Pack> found;
    for (fs::directory_iterator it(fromUtf8(folder), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code is;
        if (!it->is_directory(is) || !fs::exists(it->path() / "pack.json", is)) continue;
        Pack p;
        std::string err;
        if (readPack(toUtf8(it->path()), p, err)) found.push_back(std::move(p));
        else log.push_back(toUtf8(it->path().filename()) + " is left out: " + err);
    }
    std::vector<std::string> order;
    std::string text;
    if (readAll(fromUtf8(folder) / "order.txt", text))
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find('\n', at), text.size());
            std::string line = text.substr(at, end - at);
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty()) order.push_back(line);
            at = end + 1;
        }
    const auto place = [&](const Pack& p) {
        const size_t i = size_t(std::find(order.begin(), order.end(), p.id) - order.begin());
        return i < order.size() ? i : order.size() + (startsWith(p.id, "ashlands-") ? 1 : 0);
    };
    std::sort(found.begin(), found.end(), [&](const Pack& a, const Pack& b) {
        const size_t x = place(a), y = place(b);
        return x != y ? x < y : a.id < b.id;
    });
    for (Pack& p : found) {
        if (std::find(order.begin(), order.end(), "-" + p.id) != order.end()) { log.push_back(p.id + " is switched off"); continue; }
        if (std::any_of(packs_.begin(), packs_.end(), [&](const Pack& q) { return q.id == p.id; })) { log.push_back("a second pack called " + p.id + " is left out"); continue; }
        for (const std::string& n : p.notes) log.push_back(p.id + ": " + n);
        packs_.push_back(std::move(p));
    }
}

const PackMaterial* PackSet::texture(std::string_view original) const {
    if (packs_.empty() || original.empty()) return nullptr;
    const std::string key = textureKey(original);
    for (const Pack& p : packs_)
        if (const auto it = p.textures.find(key); it != p.textures.end()) return &p.materials.find(it->second)->second;
    return nullptr;
}

const PackMesh* PackSet::mesh(std::string_view original, const Pack*& from) const {
    if (packs_.empty()) return nullptr;
    const std::string key = vfs::FileSystem::normalize(original);
    for (const Pack& p : packs_)
        if (const auto it = p.meshes.find(key); it != p.meshes.end()) { from = &p; return &it->second; }
    return nullptr;
}

const PackWater* PackSet::water(std::string_view region) const {
    const std::string key = lower(region);
    for (const Pack& p : packs_)
        for (const PackWater& w : p.water)
            if (std::find(w.regions.begin(), w.regions.end(), key) != w.regions.end()) return &w;
    return nullptr;
}

const PackAir* PackSet::air(std::string_view region) const {
    const std::string key = lower(region);
    for (const Pack& p : packs_)
        for (const PackAir& a : p.air)
            if (std::find(a.regions.begin(), a.regions.end(), key) != a.regions.end()) return &a;
    return nullptr;
}

const PackGround* PackSet::ground() const {
    for (const Pack& p : packs_)
        if (p.hasGround) return &p.ground;
    return nullptr;
}
}  // namespace ash::pack

// scattercheck: what the "scatter" lists of one pack do to the whole world (docs/packs-and-mods.md, "Scatter").
//   scattercheck <Data Files> <pack folder>    notes, and for each region its ground pictures and the pieces that would grow
//   scattercheck <Data Files>                  just the regions and their ground pictures (hectares of land above water)
// Exit code: 0 all of it can be used, 1 there are notes, 2 could not check, 3 something solid stands where people go.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifFile.h"
#include "ash/pack/Pack.h"
#include "ash/pack/Solid.h"
#include "ash/scatter/Scatter.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) { std::fprintf(stderr, "usage: scattercheck <Data Files> [pack folder]\n"); return 2; }
    const std::string data = argv[1];
    std::string err;
    ash::esm::WorldDatabase db;
    for (const std::string& m : ash::vfs::requiredMasters())
        if (!db.addFile(data + "/" + m, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
    ash::vfs::FileSystem files;
    if (!files.openDataFiles(data, ash::vfs::requiredArchives(), err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
    std::vector<ash::scatter::List> lists(1);
    if (argc == 3) {
        std::ifstream f(std::string(argv[2]) + "/pack.json", std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(f), {}};
        if (!ash::scatter::readScatter(text, argv[2], lists[0], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 2; }
    }
    std::vector<std::string> notes = lists[0].notes;

    std::map<std::string, std::map<std::string, double>> ground;  // region, picture: m2 above water
    std::map<std::string, bool> pictures;
    constexpr float kMetreHere = 0.0132f;
    for (const auto& [at, l] : db.lands()) {
        if (!l.land.hasHeights || !l.land.hasTextures) continue;
        const auto z = ash::esm::accumulateHeights(l.land);
        const ash::esm::MergedCell* c = db.findExterior(at.first, at.second);
        auto& here = ground[c ? ash::esm::toLowerAscii(c->header.region) : ""];
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const auto* t = db.findLandTexture(l.sourceFile, ash::esm::landTextureAt(l.land, x / 4, y / 4));
                const std::string name = ash::pack::textureKey(t ? "textures/" + t->texture : "textures/_land_default");
                pictures[name] = true;
                if (z[size_t(y * 65 + x)] > 0) here[name] += 128 * kMetreHere * 128 * kMetreHere;
            }
    }
    for (const auto& e : lists[0].entries) {
        for (const std::string& t : e.on) if (!pictures.count(t)) notes.push_back("scatter \"" + e.id + "\": no land has the picture " + t);
        for (const std::string& r : e.regions) if (!db.findRegion(r)) notes.push_back("scatter \"" + e.id + "\": no region \"" + r + "\"");
    }
    // Placed pieces: none before a door, on a way people take, or at something one can pick up. By their middles: how far they reach is for the eye.
    // One that brings a shape is measured by that shape, and may not come nearer than a metre to a way or a metre and a half to a door or to where one leads.
    size_t mustNot = 0;
    std::map<std::pair<int, int>, std::vector<std::array<float, 3>>> arrivals;
    const auto doorsOf = [&](const ash::esm::MergedCell& c) {
        for (const auto& r : c.refs)
            if (r.ref.door && r.ref.door->cell.empty()) arrivals[{int(std::floor(r.ref.door->pos[0] / 8192)), int(std::floor(r.ref.door->pos[1] / 8192))}].push_back(r.ref.door->pos);
    };
    if (std::any_of(lists[0].pieces.begin(), lists[0].pieces.end(), [](const auto& p) { return !p.shape.empty(); })) {
        for (const auto& [k, c] : db.interiors()) doorsOf(c);
        for (const auto& [k, c] : db.exteriors()) doorsOf(c);
    }
    for (const auto& p : lists[0].pieces) {
        ash::pack::Solid solid;
        std::string why;
        if (p.shape.empty() || !ash::pack::readSolid(p.shape, solid, why)) continue;
        for (const auto& s : p.spots) {
            const auto m = ash::esm::refRotationMatrix(s.turn);
            const auto local = [&](const std::array<float, 3>& w, float up) {
                const float d[3] = {w[0] - s.at[0], w[1] - s.at[1], w[2] + up / kMetreHere - s.at[2]};
                return std::array<float, 3>{(m[0] * d[0] + m[3] * d[1] + m[6] * d[2]) / s.scale, (m[1] * d[0] + m[4] * d[1] + m[7] * d[2]) / s.scale, (m[2] * d[0] + m[5] * d[1] + m[8] * d[2]) / s.scale};
            };
            // From the knees to the head: over what is lower one steps.
            const auto near = [&](const std::array<float, 3>& a, const std::array<float, 3>& b, float metres) {
                for (const float up : {0.45f + metres, 1.7f}) if (ash::pack::blocks(solid, local(a, up), local(b, up), metres / (kMetreHere * s.scale))) return true;
                return false;
            };
            const int cx = int(std::floor(s.at[0] / 8192)), cy = int(std::floor(s.at[1] / 8192));
            const auto say = [&](const char* what, const std::array<float, 3>& at) { char q[240]; std::snprintf(q, sizeof q, "MUST NOT BE: solid \"%s\" stands too near %s, about %.0f %.0f %.0f", p.id.c_str(), what, at[0], at[1], at[2]); notes.push_back(q); ++mustNot; };
            for (int y = cy - 1; y <= cy + 1; ++y)
                for (int x = cx - 1; x <= cx + 1; ++x) {
                    if (const auto a = arrivals.find({x, y}); a != arrivals.end()) for (const auto& at : a->second) if (near(at, at, 1.5f)) say("where a door leads", at);
                    if (const auto* c = db.findExterior(x, y))
                        for (const auto& r : c->refs)
                            if (const auto* b = db.findBase(r.ref.baseId); b && b->type == ash::esm::BaseType::Door && near(r.ref.pos, r.ref.pos, 1.5f)) say("a door", r.ref.pos);
                    if (const auto* g = db.findPathGrid(x, y))
                        for (size_t k = 0; k < g->points.size(); ++k) {
                            const auto world = [&](size_t n) { return std::array<float, 3>{float(g->points[n][0]) + float(x) * 8192, float(g->points[n][1]) + float(y) * 8192, float(g->points[n][2])}; };
                            if (near(world(k), world(k), 1)) say("a way people take", world(k));
                            if (k < g->links.size()) for (const uint32_t to : g->links[k]) if (to > k && to < g->points.size() && near(world(k), world(to), 1)) say("a way people take", world(k));
                        }
                }
        }
    }
    for (const auto& p : lists[0].pieces)
        for (const auto& s : p.spots) {
            if (!p.shape.empty()) continue;  // above
            const int cx = int(std::floor(s.at[0] / 8192)), cy = int(std::floor(s.at[1] / 8192));
            const auto say = [&](const char* what, float units) { char t[200]; std::snprintf(t, sizeof t, "places \"%s\" at %.0f %.0f: %.1f m from %s", p.id.c_str(), s.at[0], s.at[1], units * kMetreHere, what); notes.push_back(t); };
            for (int y = cy - 1; y <= cy + 1; ++y)
                for (int x = cx - 1; x <= cx + 1; ++x) {
                    if (const auto* c = db.findExterior(x, y))
                        for (const auto& r : c->refs) {
                            const auto* b = db.findBase(r.ref.baseId);
                            if (!b || std::abs(r.ref.pos[2] - s.at[2]) * kMetreHere > 3) continue;
                            const float d = std::hypot(r.ref.pos[0] - s.at[0], r.ref.pos[1] - s.at[1]);
                            if (b->type == ash::esm::BaseType::Door && d * kMetreHere < 1.5f) say("a door", d);
                            if (b->type == ash::esm::BaseType::Container && d * kMetreHere < 0.6f) say("something one can open or pick", d);
                        }
                    if (const auto* g = db.findPathGrid(x, y))
                        for (size_t i = 0; i < g->points.size(); ++i) {
                            const float ax = g->points[i][0] + float(x) * 8192 - s.at[0], ay = g->points[i][1] + float(y) * 8192 - s.at[1];
                            float d = std::hypot(ax, ay);
                            if (i < g->links.size())
                                for (const uint32_t to : g->links[i])
                                    if (to < g->points.size()) {
                                        const float dx = g->points[to][0] - g->points[i][0], dy = g->points[to][1] - g->points[i][1], l = dx * dx + dy * dy, k = l > 0 ? std::clamp(-(ax * dx + ay * dy) / l, 0.f, 1.f) : 0.f;
                                        d = std::min(d, std::hypot(ax + k * dx, ay + k * dy));
                                    }
                            if (d * kMetreHere < 1.0f && std::abs(g->points[i][2] - s.at[2]) * kMetreHere < 3) { say("a way people take", d); break; }
                        }
                }
        }
    std::map<std::string, std::map<std::string, size_t>> grown;  // region, entry
    std::map<std::string, std::shared_ptr<const ash::esm::GroundMesh>> known;
    std::map<std::string, std::pair<size_t, std::array<float, 3>>> densest;  // and one of the pieces, near the middle
    size_t all = 0, most = 0;
    double longest = 0, seconds = 0;
    int cells = 0;
    if (!lists[0].entries.empty())
        for (const auto& [at, c] : db.exteriors()) {
            const auto t0 = std::chrono::steady_clock::now();
            const auto places = ash::scatter::scatterCell(db, lists, at.first, at.second, [&](const std::string& model) {
                const auto [k, fresh] = known.emplace(ash::vfs::FileSystem::normalize("meshes/" + model), nullptr);
                std::vector<uint8_t> bytes;
                ash::nif::NifFile n;
                ash::nif::NifError e;
                std::string why;
                if (fresh && files.read(k->first, bytes, why) && n.parse(bytes.data(), bytes.size(), e)) k->second = ash::scatter::shapeOf(n);
                return k->second;
            });
            if (places.empty()) continue;
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            seconds += s;
            longest = std::max(longest, s);
            ++cells;
            all += places.size();
            most = std::max(most, places.size());
            auto& d = densest[ash::esm::toLowerAscii(c.header.region)];
            if (places.size() > d.first) {
                const auto off = [&](const ash::scatter::Place& p) { return std::hypot(p.at[0] - (float(at.first) + 0.5f) * 8192, p.at[1] - (float(at.second) + 0.5f) * 8192); };
                d = {places.size(), std::min_element(places.begin(), places.end(), [&](const auto& a, const auto& b) { return off(a) < off(b); })->at};
            }
            for (const auto& p : places) ++grown[ash::esm::toLowerAscii(c.header.region)][lists[0].entries[p.entry].id];
        }
    for (const auto& [region, by] : ground) {
        std::printf("%s\n", region.empty() ? "(no region)" : region.c_str());
        for (const auto& [name, m2] : by) if (m2 > 2000) std::printf("    %7.1f ha  %s\n", m2 / 10000, name.c_str());
        for (const auto& [id, n] : grown[region]) std::printf("    %9zu pieces of %s\n", n, id.c_str());
        if (const auto d = densest.find(region); d != densest.end()) std::printf("    densest: %zu in one cell, about %.0f %.0f %.0f\n", d->second.first, d->second.second[0], d->second.second[1], d->second.second[2]);
    }
    for (const std::string& n : notes) std::printf("NOTE %s\n", n.c_str());
    if (cells) std::printf("%zu pieces in %d cells, at most %zu in one; %.0f ms a cell, at most %.0f\n", all, cells, most, seconds / cells * 1000, longest * 1000);
    return mustNot ? 3 : notes.empty() ? 0 : 1;
}

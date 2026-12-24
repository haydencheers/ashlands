#include "ash/nav/PathGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

#include "ash/esm/EsmFile.h"
#include "ash/esm/WorldDatabase.h"

namespace ash::nav {

namespace {
constexpr float kCellSize = 8192.f;

float distance(const Point& a, const Point& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}
// Height counts for more when picking the nearest point: the floor above is not near.
float nearness(const Point& a, const Point& b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = (a[2] - b[2]) * 3.f;
    return x * x + y * y + z * z;
}
}  // namespace

bool decodePathGrid(const esm::Record& r, PathGrid& out) {
    if (r.tag != esm::fourcc("PGRD")) return false;
    out = {};
    uint16_t count = 0;
    bool haveData = false;
    for (const esm::Subrecord& s : r.subrecords()) {
        if (s.tag == esm::fourcc("DATA") && s.data.size() >= 12) {
            haveData = s.read(out.gridX, 0) && s.read(out.gridY, 4) && s.read(count, 10);
        } else if (s.tag == esm::fourcc("NAME")) {
            out.cell = s.str();
        } else if (s.tag == esm::fourcc("PGRP")) {
            const size_t n = s.data.size() / 16;
            out.points.resize(n);
            out.links.resize(n);
            std::vector<uint8_t> counts(n);
            for (size_t i = 0; i < n; ++i) {
                int32_t x = 0, y = 0, z = 0;
                s.read(x, i * 16);
                s.read(y, i * 16 + 4);
                s.read(z, i * 16 + 8);
                s.read(counts[i], i * 16 + 13);
                out.points[i] = {float(x), float(y), float(z)};
                out.links[i].reserve(counts[i]);
                out.links[i].resize(counts[i], std::numeric_limits<uint32_t>::max());
            }
        } else if (s.tag == esm::fourcc("PGRC")) {
            // Each point's links follow one another, in point order.
            size_t at = 0;
            for (auto& links : out.links)
                for (uint32_t& to : links) {
                    if (at + 4 <= s.data.size()) s.read(to, at);
                    at += 4;
                }
        }
    }
    for (auto& links : out.links)
        links.erase(std::remove_if(links.begin(), links.end(), [&](uint32_t to) { return to >= out.points.size(); }),
                    links.end());
    return haveData;
}

void Graph::add(const PathGrid& g, float offsetX, float offsetY) {
    const uint32_t base = uint32_t(points.size());
    for (size_t i = 0; i < g.points.size(); ++i) {
        points.push_back({g.points[i][0] + offsetX, g.points[i][1] + offsetY, g.points[i][2]});
        links.emplace_back();
        for (const uint32_t to : g.links[i]) links.back().push_back(base + to);
        part_.push_back(parts_);
    }
    ++parts_;
}

void Graph::join(float maxDistance) {
    for (uint32_t a = 0; a < parts_; ++a)
        for (uint32_t b = a + 1; b < parts_; ++b) {
            // The two closest points, and up to two more pairs well apart from those already taken.
            std::vector<std::pair<float, std::pair<uint32_t, uint32_t>>> near;
            for (uint32_t i = 0; i < points.size(); ++i) {
                if (part_[i] != a) continue;
                for (uint32_t j = 0; j < points.size(); ++j)
                    if (part_[j] == b) {
                        const float d = distance(points[i], points[j]);
                        if (d <= maxDistance) near.push_back({d, {i, j}});
                    }
            }
            std::sort(near.begin(), near.end());
            std::vector<uint32_t> taken;
            for (const auto& [d, pair] : near) {
                if (std::any_of(taken.begin(), taken.end(),
                                [&](uint32_t t) { return distance(points[t], points[pair.first]) < maxDistance; }))
                    continue;
                links[pair.first].push_back(pair.second);
                links[pair.second].push_back(pair.first);
                taken.push_back(pair.first);
                if (taken.size() == 3) break;
            }
        }
}

std::vector<Point> Graph::path(const Point& from, const Point& to) const {
    if (points.empty()) return {};
    uint32_t start = 0, goal = 0;
    for (uint32_t i = 1; i < points.size(); ++i) {
        if (nearness(points[i], from) < nearness(points[start], from)) start = i;
        if (nearness(points[i], to) < nearness(points[goal], to)) goal = i;
    }
    // A*.
    constexpr float kNone = std::numeric_limits<float>::max();
    std::vector<float> cost(points.size(), kNone);
    std::vector<uint32_t> came(points.size(), 0);
    using Open = std::pair<float, uint32_t>;
    std::priority_queue<Open, std::vector<Open>, std::greater<Open>> open;
    cost[start] = 0;
    open.push({distance(points[start], points[goal]), start});
    while (!open.empty()) {
        const uint32_t at = open.top().second;
        const float guess = open.top().first;
        open.pop();
        if (at == goal) break;
        if (guess > cost[at] + distance(points[at], points[goal]) + 1.f) continue;  // an older entry
        for (const uint32_t next : links[at]) {
            const float c = cost[at] + distance(points[at], points[next]);
            if (c < cost[next]) {
                cost[next] = c;
                came[next] = at;
                open.push({c + distance(points[next], points[goal]), next});
            }
        }
    }
    if (cost[goal] == kNone) return {};
    std::vector<Point> out{to};
    for (uint32_t at = goal;; at = came[at]) {
        out.push_back(points[at]);
        if (at == start) break;
    }
    std::reverse(out.begin(), out.end());
    // Do not walk back to a first point that lies behind.
    if (out.size() > 1 && distance(from, out[1]) < distance(out[0], out[1])) out.erase(out.begin());
    // Nor past the destination to the last point and back.
    if (out.size() > 2 && distance(out[out.size() - 3], to) < distance(out[out.size() - 3], out[out.size() - 2]))
        out.erase(out.end() - 2);
    return out;
}

Graph graphFor(const esm::WorldDatabase& db, const std::string& interior, const Point& from, const Point& to) {
    Graph g;
    if (!interior.empty()) {
        if (const PathGrid* p = db.findPathGrid(interior)) g.add(*p, 0.f, 0.f);
        return g;
    }
    const auto cell = [](float v) { return int32_t(std::floor(v / kCellSize)); };
    int32_t x0 = std::min(cell(from[0]), cell(to[0])) - 1, x1 = std::max(cell(from[0]), cell(to[0])) + 1;
    int32_t y0 = std::min(cell(from[1]), cell(to[1])) - 1, y1 = std::max(cell(from[1]), cell(to[1])) + 1;
    if ((x1 - x0 + 1) * (y1 - y0 + 1) > 64) return g;  // too far to plan at once
    for (int32_t x = x0; x <= x1; ++x)
        for (int32_t y = y0; y <= y1; ++y)
            if (const PathGrid* p = db.findPathGrid(x, y)) g.add(*p, float(x) * kCellSize, float(y) * kCellSize);
    g.join();
    return g;
}

}  // namespace ash::nav

// Pathgrids (ash/nav), against the masters.
#include <cmath>

#include "ash/esm/WorldDatabase.h"
#include "ash/nav/PathGrid.h"
#include "test.h"

using namespace ash::nav;

TEST(nav_path_follows_the_links) {
    PathGrid g;
    g.points = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
    g.links = {{1}, {0, 2}, {1, 3}, {2}};
    Graph graph;
    graph.add(g, 0, 0);
    const std::vector<Point> p = graph.path({0, 0, 0}, {0, 110, 0});
    CHECK(!p.empty());
    CHECK(p.back()[1] == 110);
    CHECK(p.size() >= 1);
}

TEST(nav_grids_join_across_cells) {
    PathGrid g;
    g.points = {{0, 0, 0}, {100, 0, 0}};
    g.links = {{1}, {0}};
    Graph graph;
    graph.add(g, 0, 0);
    graph.add(g, 600, 0);
    CHECK(graph.path({0, 0, 0}, {700, 0, 0}).empty());
    graph.join();
    CHECK(!graph.path({0, 0, 0}, {700, 0, 0}).empty());
}

TEST(nav_masters_pathgrids) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    CHECK(db.addFile(ashtest::dataDir() + "/Morrowind.esm", err));
    const PathGrid* in = db.findPathGrid("Seyda Neen, Arrille's Tradehouse");
    CHECK(in && in->points.size() == 20);
    const PathGrid* out = db.findPathGrid(-2, -9);
    CHECK(out && out->points.size() == 95);
    // Every link points back: the grid was read in step.
    int oneWay = 0;
    for (size_t i = 0; out && i < out->links.size(); ++i)
        for (const uint32_t j : out->links[i]) {
            bool back = false;
            for (const uint32_t k : out->links[j]) back |= k == i;
            oneWay += !back;
        }
    CHECK_EQ(oneWay, 0);
    // Across two cells of Seyda Neen.
    const Point from{-11000, -70000, 100}, to{-11000, -76000, 100};
    const Graph g = graphFor(db, "", from, to);
    CHECK(g.path(from, to).size() > 2);
}

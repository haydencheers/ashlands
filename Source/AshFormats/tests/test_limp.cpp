// A body gone limp (ash/character/Limp.h).
#include "ash/character/Limp.h"
#include "test.h"

#include <cmath>

using namespace ash::character;

namespace {
// Somebody standing, 180 cm: pelvis, spine, chest, neck, head; arms; legs.
std::vector<LimpBone> somebody() {
    return {{-1, {0, 0, 100}, 9}, {0, {0, 0, 115}, 9}, {1, {0, 0, 140}, 10}, {2, {0, 0, 155}, 6}, {3, {0, 0, 170}, 9},
            {2, {18, 0, 148}, 5}, {5, {18, 0, 118}, 4}, {6, {18, 0, 92}, 4}, {2, {-18, 0, 148}, 5}, {8, {-18, 0, 118}, 4}, {9, {-18, 0, 92}, 4},
            {0, {10, 0, 98}, 7}, {11, {10, 0, 52}, 5}, {12, {10, 0, 10}, 5}, {0, {-10, 0, 98}, 7}, {14, {-10, 0, 52}, 5}, {15, {-10, 0, 10}, 5}};
}
// About to fall: leaning.
std::vector<LimpBone> falling() {
    auto b = somebody();
    for (LimpBone& o : b) { o.at[1] += o.at[2] * 0.25; o.at[0] += o.at[2] * 0.05; }
    return b;
}
// Ground that rises with x.
Limp::Wall ground(double slope) {
    const double l = std::sqrt(1 + slope * slope);
    const Limp::Point up{-slope / l, 0, 1 / l};
    return [=](const Limp::Point&, const Limp::Point& to, double thick, Limp::Point& stop, Limp::Point& out) {
        const double over = (to[2] - slope * to[0]) / l - thick;
        if (over >= 0) return false;
        out = up;
        stop = {to[0] - up[0] * over, to[1], to[2] - up[2] * over};
        return true;
    };
}
double apart(const Limp& l, int a, int b) {
    double s = 0;
    for (int k = 0; k < 3; ++k) s += std::pow(l.at()[size_t(a)][size_t(k)] - l.at()[size_t(b)][size_t(k)], 2);
    return std::sqrt(s);
}
}  // namespace

TEST(limp_falls_and_lies_still) {
    Limp l;
    l.build(falling());
    double t = 0;
    for (; t < 15 && !l.atRest(); t += 1.0 / 60) l.step(1.0 / 60, ground(0));
    std::printf("    lies still after %.1f s, stretched by %.1f %%\n", t, l.stretch() * 100);
    CHECK(l.atRest());
    CHECK(l.stretch() < 0.06);
    double top = 0;
    for (const auto& p : l.at()) {
        CHECK(p[2] > 2);
        top = std::max(top, p[2]);
    }
    CHECK(top < 45);  // it has not stayed standing, or on its knees
    CHECK(apart(l, 5, 8) > 32 && apart(l, 5, 8) < 40);  // the shoulders are as wide as before
}

TEST(limp_comes_along_by_an_arm) {
    Limp l;
    l.build(falling());
    for (int i = 0; i < 400; ++i) l.step(1.0 / 60, ground(0.1));
    const double from = l.at()[7][0];
    double most = 0;
    for (int i = 0; i < 300; ++i) {
        const double x = from + i * 1.5;  // 90 cm/s
        l.hold(7, {x, 0, 0.1 * x + 60});
        l.step(1.0 / 60, ground(0.1));
        most = std::max(most, l.stretch());
        for (const auto& p : l.at())
            for (double v : p) CHECK(std::isfinite(v));
    }
    std::printf("    dragged %.0f cm, stretched by at most %.1f %%\n", l.at()[7][0] - from, most * 100);
    CHECK(l.at()[7][0] - from > 400);
    CHECK(l.at()[0][0] - from > 250);              // the rest follows,
    CHECK(l.at()[13][0] < l.at()[7][0] - 60);      // the feet behind,
    CHECK(l.at()[13][2] - 0.1 * l.at()[13][0] < 25);  // on the ground
    CHECK(most < 0.15);
    l.letGo();
    double t = 0;
    for (; t < 15 && !l.atRest(); t += 1.0 / 60) l.step(1.0 / 60, ground(0.1));
    CHECK(l.atRest());
}

TEST(limp_falls_over_when_pushed) {
    // Standing straight, and pushed the way whoever dies of a blow is.
    for (double way : {0.0, 1.0, 2.5, 4.0}) {
        Limp l;
        l.build(somebody());
        l.push({150 * std::cos(way), 150 * std::sin(way), 0});
        double t = 0, top = 0, feet = 0;
        std::vector<size_t> low;  // what it stands on
        for (size_t i = 0; i < l.at().size(); ++i) if (l.at()[i][2] < 20) low.push_back(i);
        for (; t < 15 && !l.atRest(); t += 1.0 / 60) {
            l.step(1.0 / 60, ground(0));
            for (const size_t i : low) feet = std::max(feet, l.at()[i][2]);
        }
        std::printf("    feet at most %.0f cm up\n", feet);
        CHECK(!low.empty() && feet < 45);  // nobody goes head over heels
        for (const auto& p : l.at()) top = std::max(top, p[2]);
        std::printf("    lies after %.1f s, %.0f cm high, %.0f cm from where it stood\n", t, top, std::hypot(l.at()[0][0], l.at()[0][1]));
        CHECK(l.atRest());
        CHECK(top < 45);
    }
}

TEST(limp_lies_still_on_a_slope) {
    // Thirty degrees down along x.
    const auto slope = [](const Limp::Point&, const Limp::Point& b, double thick, Limp::Point& stop, Limp::Point& out) {
        out = {0.5, 0, 0.866};
        const double deep = thick - (b[0] * out[0] + b[2] * out[2]);
        if (deep <= 0) return false;
        stop = {b[0] + out[0] * deep, b[1], b[2] + out[2] * deep};
        return true;
    };
    Limp l;
    l.build(somebody());
    l.push({150, 0, 0});
    double t = 0;
    for (; t < 12 && !l.atRest(); t += 1.0 / 60) l.step(1.0 / 60, slope);
    std::printf("    lies still on a slope after %.1f s, %.0f cm down it\n", t, std::hypot(l.at()[0][0], l.at()[0][2]));
    CHECK(l.atRest());
    CHECK(t < 7);
}

TEST(limp_is_put_right_without_being_moved) {
    // The bones say each time that all of it belongs 5 cm further on: it stays where it is.
    Limp l;
    l.build(somebody());
    for (int i = 0; i < 60; ++i) l.step(1.0 / 60, ground(0));
    const auto middle = [&] { double x = 0; for (const auto& p : l.at()) x += p[0] / double(l.at().size()); return x; };
    const double before = middle();
    auto with = l.at();
    for (auto& p : with) p[0] += 5;
    l.agree(with, 0.6);
    CHECK(std::abs(middle() - before) < 0.01);
    // Or that all of it is to be turned a little: neither.
    with = l.at();
    double my = 0;
    for (const auto& p : with) my += p[1] / double(with.size());
    const auto was = l.at();
    for (auto& p : with) { const double x = p[0] - before, y = p[1] - my; p[0] = before + x * 0.98 - y * 0.2; p[1] = my + x * 0.2 + y * 0.98; }
    l.agree(with, 0.6);
    double most = 0;
    for (size_t i = 0; i < was.size(); ++i) most = std::max(most, std::hypot(l.at()[i][0] - was[i][0], l.at()[i][1] - was[i][1]));
    CHECK(most < 1.5);
    const double low = l.at()[0][2];
    l.raise(0, 12);
    CHECK(std::abs(l.at()[0][2] - low - 12) < 0.001);
}

TEST(limp_keeps_its_neck_and_its_shape) {
    auto b = falling();
    b[3].folds = b[4].folds = 0.94;
    Limp l;
    l.build(b);
    for (int i = 0; i < 500; ++i) l.step(1.0 / 60, ground(0));
    CHECK(apart(l, 2, 4) > 26);   // of 30: the head is not on the chest
    CHECK(apart(l, 4, 0) > 55);   // nor at the hips
    CHECK(apart(l, 13, 16) > 9);  // one foot is not in the other
}

TEST(limp_takes_odd_bodies) {
    Limp l;
    l.step(0.1, ground(0));  // none at all
    l.build({{-1, {0, 0, 50}, 5}});
    for (int i = 0; i < 200; ++i) l.step(0.05, ground(0));
    CHECK(l.at()[0][2] > 4.9 && l.at()[0][2] < 6);
    l.build({{-1, {0, 0, 50}, 5}, {0, {0, 0, 50}, 5}, {1, {0, 0, 80}, 5}});  // two in one place
    for (int i = 0; i < 200; ++i) l.step(0.05, {});
    for (const auto& p : l.at())
        for (double v : p) CHECK(std::isfinite(v));
}

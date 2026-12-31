#include "ash/character/Limp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ash::character {
namespace {
using P = Limp::Point;
P sub(const P& a, const P& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
P add(const P& a, const P& b, double k = 1) { return {a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k}; }
double dot(const P& a, const P& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
P cross(const P& a, const P& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double size(const P& a) { return std::sqrt(dot(a, a)); }

constexpr double kStep = 1.0 / 90.0;  // s
constexpr double kFall = 980.0;       // cm/s2
constexpr double kFastest = 700.0;    // cm/s
constexpr double kRises = 45.0;       // cm/s
constexpr int kRounds = 14;
}  // namespace

void Limp::build(const std::vector<LimpBone>& bones) {
    bones_ = bones;
    at_.clear();
    ties_.clear();
    for (const LimpBone& b : bones) at_.push_back(b.at);
    was_ = at_;
    touches_.assign(bones.size(), 0);
    held_ = -1;
    still_ = left_ = moved_ = lain_ = tipping_ = down_ = 0;
    const int n = int(bones.size());
    std::vector<std::vector<int>> kids(bones.size());
    std::vector<int> ends(bones.size(), 0);  // tips of limbs further out
    for (int i = n - 1; i >= 0; --i) {
        if (kids[size_t(i)].empty()) ends[size_t(i)] = 1;
        if (const int up = bones[size_t(i)].parent; up >= 0) {
            kids[size_t(up)].push_back(i);
            ends[size_t(up)] += ends[size_t(i)];
        }
    }
    const auto far = [&](int a, int b) { return size(sub(at_[size_t(a)], at_[size_t(b)])); };
    for (int i = 0; i < n; ++i) {
        const int up = bones[size_t(i)].parent;
        if (up < 0) continue;
        const double own = far(up, i);
        ties_.push_back({up, i, own, own, 1});
        // How far a joint folds: the trunk (what still branches further out) hardly, an arm or a leg well past a right angle.
        if (const int upper = bones[size_t(up)].parent; upper >= 0) {
            const double straight = far(upper, up) + own, now = far(upper, i);
            const bool trunk = ends[size_t(i)] > 1 || bones[size_t(i)].folds > 0.9;
            const double least = bones[size_t(i)].folds > 0 ? bones[size_t(i)].folds : trunk ? 0.93 : 0.5;
            ties_.push_back({upper, i, std::min(now, straight * least), straight, trunk ? 0.8 : 0.5});
        }
    }
    // What springs from one bone keeps its shape: two shoulders, two hips.
    std::vector<int> forks;
    for (int i = 0; i < n; ++i) {
        const auto& k = kids[size_t(i)];
        if (k.size() < 2) continue;
        forks.push_back(i);
        for (size_t a = 0; a < k.size(); ++a)
            for (size_t b = a + 1; b < k.size(); ++b) ties_.push_back({k[a], k[b], far(k[a], k[b]) * 0.97, far(k[a], k[b]) * 1.03, 0.9});
    }
    // And from fork to fork the trunk twists only a little.
    for (size_t f = 0; f < forks.size(); ++f)
        for (size_t g = f + 1; g < forks.size(); ++g) {
            bool below = false;
            for (int at = forks[g]; at >= 0; at = bones[size_t(at)].parent) below |= at == forks[f];
            if (!below || ends[size_t(forks[g])] < 2) continue;
            for (int a : kids[size_t(forks[f])])
                for (int b : kids[size_t(forks[g])])
                    if (a != b && a != forks[g]) ties_.push_back({a, b, far(a, b) * 0.85, far(a, b) * 1.12, 0.4});
        }
    keepApart();
}

void Limp::keepApart() {
    // No part goes into another: what is not joined keeps as far off as both are thick, or as it was when that was less.
    const int n = int(bones_.size());
    for (int a = 0; a < n; ++a)
        for (int b = a + 1; b < n; ++b) {
            const int ua = bones_[size_t(a)].parent, ub = bones_[size_t(b)].parent;
            if (ua == b || ub == a || (ua == ub && ua >= 0) || (ub >= 0 && bones_[size_t(ub)].parent == a)) continue;
            const double room = (bones_[size_t(a)].thick + bones_[size_t(b)].thick) * 1.1;
            ties_.push_back({a, b, std::min(room, size(sub(at_[size_t(a)], at_[size_t(b)]))), 1e9, 0.5});
        }
}

void Limp::push(const Point& speed) {
    if (at_.empty()) return;
    double low = at_[0][2], high = low;
    for (const P& p : at_) { low = std::min(low, p[2]); high = std::max(high, p[2]); }
    for (size_t i = 0; i < at_.size(); ++i) was_[i] = add(at_[i], speed, -kStep * (high - low < 1 ? 1 : 0.33 + 0.67 * (at_[i][2] - low) / (high - low)));
    still_ = lain_ = down_ = 0;
    tips_ = speed;
    tipping_ = 1.8;
    tall_ = high - low;
}

void Limp::raise(int joint, double by) {
    if (joint < 0 || size_t(joint) >= at_.size()) return;
    P& at = at_[size_t(joint)];
    P& was = was_[size_t(joint)];
    at[2] += by;
    was[2] = at[2];  // nor does it go on falling
}

void Limp::place(int joint, const Point& at) {
    if (joint < 0 || size_t(joint) >= at_.size()) return;
    was_[size_t(joint)] = add(was_[size_t(joint)], sub(at, at_[size_t(joint)]));
    at_[size_t(joint)] = at;
}

double Limp::stretch() const {
    double most = 0;
    for (const Tie& t : ties_)
        if (t.firm == 1 && t.most > 0.5) most = std::max(most, std::abs(size(sub(at_[size_t(t.a)], at_[size_t(t.b)])) - t.most) / t.most);
    return most;
}

void Limp::step(double seconds, const Wall& wall) {
    left_ = std::min(left_ + seconds, 6 * kStep);  // after a long frame it does not catch up with all of it
    while (left_ >= kStep) {
        left_ -= kStep;
        once(kStep, wall);
    }
}

// What lies on the ground loses its motion: all of it within some two seconds and a half.
double Limp::life() const { return std::clamp(1.0 - (lain_ - 0.8) / 1.8, 0.0, 1.0); }

void Limp::agree(const std::vector<Point>& with, double share) {
    if (atRest()) return;
    // Less the calmer it is: what lies would never come to rest for being put right.
    // (Unless they are far apart: a joint beyond what it can do is brought back all the same.)
    double worst = 0;
    for (size_t i = 0; i < at_.size() && i < with.size(); ++i) worst = std::max(worst, size(sub(with[i], at_[i])));
    share *= std::max(std::min(1.0, moved_ / 1.0), std::clamp((worst - 2.0) / 5.0, 0.0, 1.0) * (held_ >= 0 ? 1.0 : life()));
    if (share < 0.02) return;
    // None of it moves the body as a whole: a cliff racer went fifteen metres like that, uphill.
    P all{};
    size_t of = 0;
    for (size_t i = 0; i < at_.size() && i < with.size(); ++i) if (int(i) != held_) { all = add(all, sub(with[i], at_[i])); ++of; }
    if (!of) return;
    // Nor does it turn it: an ordinator who fell went head over heels, his feet two metres up. The turn that is in the shifts, about the middle:
    P mid{};
    for (size_t i = 0; i < at_.size() && i < with.size(); ++i) if (int(i) != held_) mid = add(mid, at_[i], 1.0 / double(of));
    P spin{};
    double in[3][3] = {};
    for (size_t i = 0; i < at_.size() && i < with.size(); ++i) {
        if (int(i) == held_) continue;
        const P r = sub(at_[i], mid), d = add(sub(with[i], at_[i]), all, -1.0 / double(of));
        spin = add(spin, cross(r, d));
        for (int a = 0; a < 3; ++a) for (int b = 0; b < 3; ++b) in[a][b] += (a == b ? dot(r, r) : 0) - r[size_t(a)] * r[size_t(b)];
    }
    for (int a = 0; a < 3; ++a) in[a][a] += 1;  // (a straight body has none about itself)
    const P u{in[0][0], in[0][1], in[0][2]}, v{in[1][0], in[1][1], in[1][2]}, w{in[2][0], in[2][1], in[2][2]}, vw = cross(v, w), wu = cross(w, u), uv = cross(u, v);
    const double det = dot(u, vw);
    P turn{};
    if (std::abs(det) > 1e-9) for (size_t k = 0; k < 3; ++k) turn[k] = (vw[k] * spin[0] + wu[k] * spin[1] + uv[k] * spin[2]) / det;
    const std::vector<P> was = at_;
    for (size_t i = 0; i < at_.size() && i < with.size(); ++i) {
        if (int(i) == held_) continue;
        const P by = sub(add(sub(with[i], at_[i]), all, -1.0 / double(of)), cross(turn, sub(was[i], mid)));
        at_[i] = add(at_[i], by, share);
        was_[i] = add(was_[i], by, share);
    }
}

void Limp::once(double dt, const Wall& wall) {
    const size_t n = at_.size();
    if (n == 0 || atRest()) return;
    const std::vector<P> began = at_;
    // Going over: what is still high up is carried on the way it was pushed, as its own weight would.
    if (held_ >= 0) tipping_ = 0;
    double low = 0, high = 0;
    if (tipping_ > 0) {
        tipping_ -= dt;
        low = high = at_[0][2];
        for (const P& p : at_) { low = std::min(low, p[2]); high = std::max(high, p[2]); }
        if (high - low < std::max(35.0, 0.4 * tall_)) tipping_ = 0;  // it goes over by itself now; further on it would be the legs that are pushed
    }
    for (size_t i = 0; i < n; ++i) {
        P go = sub(at_[i], was_[i]);
        const double fast = size(go), most = kFastest * dt;
        if (fast > most) go = {go[0] * most / fast, go[1] * most / fast, go[2] * most / fast};
        if (held_ < 0) go[2] = std::min(go[2], kRises * dt);  // the dead throw nothing up
        const double keep = (touches_[i] ? 0.55 : 0.985) * (held_ < 0 ? 0.35 + 0.65 * life() : 1);  // what lies on something rubs on it
        at_[i] = add(at_[i], go, keep);
        at_[i][2] -= kFall * dt * dt;
        if (tipping_ > 0) at_[i] = add(at_[i], {tips_[0], tips_[1], 0}, 2.2 * dt * dt * (began[i][2] - low) / (high - low));
    }
    if (held_ >= 0 && size_t(held_) < n) {
        // Towards the hand no faster than one drags.
        const P to = sub(hand_, began[size_t(held_)]);
        const double way = size(to), most = 420.0 * dt;
        at_[size_t(held_)] = add(began[size_t(held_)], to, way > most ? most / way : 1);
    }
    for (int round = 0; round < kRounds; ++round) {
        for (const Tie& t : ties_) {
            P& a = at_[size_t(t.a)];
            P& b = at_[size_t(t.b)];
            const P way = sub(b, a);
            const double d = size(way);
            if (d < 1e-6) continue;
            const double wrong = d < t.least ? d - t.least : d > t.most ? d - t.most : 0;
            if (wrong == 0) continue;
            const double ma = t.a == held_ ? 0.02 : 1, mb = t.b == held_ ? 0.02 : 1, share = wrong * t.firm / d / (ma + mb);
            a = add(a, way, share * ma);
            b = add(b, way, -share * mb);
        }
    }
    // Last the lengths alone, from the hand (or the hips) outwards, each exactly: what is dragged does not stretch.
    {
        std::vector<int> next{held_ >= 0 && size_t(held_) < n ? held_ : 0};
        std::vector<uint8_t> done(n, 0);
        done[size_t(next[0])] = 1;
        for (size_t k = 0; k < next.size(); ++k)
            for (const Tie& t : ties_) {
                if (t.firm != 1) continue;
                const int to = t.a == next[k] ? t.b : t.b == next[k] ? t.a : -1;
                if (to < 0 || done[size_t(to)]) continue;
                done[size_t(to)] = 1;
                next.push_back(to);
                const P way = sub(at_[size_t(to)], at_[size_t(next[k])]);
                const double d = size(way);
                at_[size_t(to)] = add(at_[size_t(next[k])], way, d > 1e-6 ? t.most / d : 0);
            }
    }
    std::fill(touches_.begin(), touches_.end(), uint8_t(0));
    for (size_t i = 0; i < n; ++i) {
        P stop, out;
        // Twice, so that it slides along what is in its way.
        P from = began[i];
        for (int turn = 0; turn < 2 && wall && wall(from, at_[i], bones_[i].thick, stop, out); ++turn) {
            touches_[i] = 1;
            P rest = sub(at_[i], stop);
            const double into = dot(rest, out);
            if (into < 0) rest = add(rest, out, -into);
            from = stop;
            at_[i] = turn == 0 ? add(stop, rest) : stop;
            // What lies on something and is hardly pulled stays where it is.
            P along = sub(at_[i], began[i]);
            along = add(along, out, -dot(along, out));
            if (out[2] > 0.6 && size(along) < 18.0 * dt) at_[i] = add(at_[i], along, -1);
        }
        was_[i] = began[i];
    }
    // (a sixth of it on the ground, and as a whole it sinks no more: one who is still going down on the knees has not lain down)
    double sinks = 0;
    for (size_t i = 0; i < n; ++i) sinks += (began[i][2] - at_[i][2]) / double(n);
    const auto down = std::count(touches_.begin(), touches_.end(), uint8_t(1));
    down_ = held_ >= 0 ? 0 : down ? down_ + dt : down_;
    // On a slope something always gives: three seconds after it came down it is time to lie still all the same.
    const bool enough = down_ > 3.0 && sinks < 60.0 * dt;
    if (!enough && lain_ < 0.8 && (sinks > 12.0 * dt || tipping_ > 0)) lain_ = 0;
    // Nor has it while an arm is still coming down: it stayed in the air, as if it waved.
    double falls = 0;
    for (size_t i = 0; i < n; ++i) falls = std::max(falls, began[i][2] - at_[i][2]);
    const bool waits = !enough && falls > 14.0 * dt;
    lain_ = held_ >= 0 ? 0 : enough || size_t(down) * 6 >= n ? lain_ + (waits ? 0 : dt) : std::max(0.0, lain_ - dt);
    if (const double slow = life(); held_ < 0 && slow < 1)
        for (size_t i = 0; i < n; ++i) at_[i] = add(began[i], sub(at_[i], began[i]), 0.02 + 0.98 * slow);
    double moved = 0;
    for (size_t i = 0; i < n; ++i) moved = std::max(moved, size(sub(at_[i], began[i])));
    moved_ = moved;
    still_ = moved < 4.0 * dt || life() <= 0 ? still_ + dt : 0;
}

}  // namespace ash::character

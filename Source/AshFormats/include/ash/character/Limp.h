// A body gone limp (ours): its bones as a net of joints that keep their distances and bend only so far; each falls, slides and is stopped by
// itself, and one of them may be held in a hand. It knows nothing of people or beasts: whatever has bones will do.
#pragma once

#include "ash/Export.h"

#include <array>
#include <functional>
#include <vector>

namespace ash::character {

struct LimpBone {
    int parent = -1;                // in the list, before it; -1: the first
    std::array<double, 3> at{};     // cm
    double thick = 5;               // cm: how near its middle comes to a wall
    double folds = 0;               // how near it may come to the bone before last, as a part of lying straight: 1 not at all; 0: as such a bone does
};

class ASH_API Limp {
public:
    using Point = std::array<double, 3>;
    // Whether something is in the way of a ball from one point to another: where the ball stops, and the way out of what stopped it.
    using Wall = std::function<bool(const Point& from, const Point& to, double thick, Point& stop, Point& out)>;

    void build(const std::vector<LimpBone>& bones);
    // Everything gets this speed (cm/s), what stands highest all of it and what is lowest a third: it tips over.
    void push(const Point& speed);
    // Puts one joint higher by this much, without giving it speed.
    void raise(int joint, double by);
    void place(int joint, const Point& at);  // the same, anywhere
    void hold(int bone, const Point& hand) { held_ = bone; hand_ = hand; still_ = 0; }
    void letGo() { held_ = -1; still_ = 0; }
    int held() const { return held_; }
    void step(double seconds, const Wall& wall);
    // Its joints come to these places without gaining speed by it: where bones that cannot bend or turn over put them.
    void agree(const std::vector<Point>& with, double share);

    const std::vector<Point>& at() const { return at_; }
    bool atRest() const { return held_ < 0 && still_ > 0.5; }
    double moved() const { return moved_; }  // the farthest a joint went in the last step (cm)
    double stretch() const;         // how far the worst bone is from its length, as a part of it

private:
    struct Tie { int a, b; double least, most, firm; };  // the distance of two joints stays between these; firm: 0 to 1, how much of a fault goes at once
    void once(double dt, const Wall& wall);
    void keepApart();

    std::vector<LimpBone> bones_;
    std::vector<Point> at_, was_;
    std::vector<Tie> ties_;
    std::vector<uint8_t> touches_;
    int held_ = -1;
    Point hand_{}, tips_{};  // tips_: which way it goes over, for tipping_ seconds more
    double tipping_ = 0, tall_ = 0;  // tall_: how high it stood then
    double down_ = 0;  // s that something of it has touched the ground since it was let go or pushed
    double still_ = 0, left_ = 0, moved_ = 0, lain_ = 0;  // moved_: the farthest a joint went in the last step; lain_: s it has lain on something, let go
    double life() const;
};

}  // namespace ash::character

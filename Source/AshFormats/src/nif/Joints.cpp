#include "ash/nif/Joints.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace ash::nif {

namespace {

std::string lower(std::string s) { for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; }
bool isLimb(const std::string& n) { return n.rfind("bip01", 0) == 0; }
// A joint where the bone of this name begins. (A limb all the same: the upper arm. But it hangs at a right angle to the pose the pieces are made in, and
// shared out over such a turn a shoulder becomes a spike.)
bool bends(const std::string& n) {
    for (const char* k : {"forearm", "upperarm", "hand", "thigh", "calf", "foot", "tail"}) if (n.find(k) != std::string::npos) return true;
    return false;
}
Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Joint { int parent = -1, child = -1; Vec3 at{}, along{}; float reach = 0, most = 1; };

}  // namespace

int softenJoints(SkinnedModel& m, const JointOptions& o) {
    const size_t n = m.bones.size();
    std::vector<std::string> names(n);
    std::vector<int> limb(n, -1);  // the limb each bone hangs on: the nearest above it, or itself
    for (size_t b = 0; b < n; ++b) {
        names[b] = lower(m.bones[b].name);
        limb[b] = isLimb(names[b]) ? int(b) : m.bones[b].parent >= 0 ? limb[size_t(m.bones[b].parent)] : -1;
    }
    const auto place = [&](int b) { return m.bones[size_t(b)].refPose.translation; };
    const auto above = [&](int b) { const int p = m.bones[size_t(b)].parent; return p >= 0 ? limb[size_t(p)] : -1; };
    // Where a limb goes: to the next one that bends, or else on as it came.
    const auto way = [&](int b) -> Vec3 {
        for (size_t c = 0; c < n; ++c) if (limb[c] == int(c) && above(int(c)) == b && bends(names[c])) return sub(place(int(c)), place(b));
        return above(b) >= 0 ? sub(place(b), place(above(b))) : Vec3{};
    };
    std::vector<Joint> joints;
    for (size_t c = 0; c < n; ++c) {
        if (limb[c] != int(c) || !bends(names[c]) || above(int(c)) < 0 || names[c].find("upperarm") != std::string::npos) continue;
        Joint j;
        j.child = int(c);
        j.parent = above(int(c));
        j.at = place(int(c));
        Vec3 d = way(int(c));
        float out = std::sqrt(dot(d, d)), in = out;
        // At an elbow or a knee both bones have a say in where "past the joint" is; a hip or a shoulder goes by the limb alone.
        if (bends(names[size_t(j.parent)])) {
            const Vec3 e = sub(j.at, place(j.parent));
            in = std::sqrt(dot(e, e));
            if (in > 0.01f && out > 0.01f) for (size_t k = 0; k < 3; ++k) d[k] = d[k] / out + e[k] / in;
        }
        const float l = std::sqrt(dot(d, d));
        if (l < 0.01f || out < 0.01f) continue;
        for (float& v : d) v /= l;
        j.along = d;
        if (!bends(names[size_t(j.parent)])) j.most = 0.5f;  // a hip: the trunk's own pieces are not shared, so the leg goes with it only in part
        j.reach = std::min(o.reach, o.share * std::min(in, out));
        if (j.reach > 0.5f) joints.push_back(j);
    }
    int changed = 0;
    for (ModelPart& p : m.parts) {
        if (p.weights.empty() || p.weights.size() != p.mesh.positions.size()) continue;
        const bool stiff = std::all_of(p.weights.begin(), p.weights.end(), [&](const VertexWeights& w) { return w.size() == 1 && w[0].first == p.weights[0][0].first; });
        const int own = stiff ? int(p.weights[0][0].first) : -1, on = own >= 0 ? limb[size_t(own)] : -1;
        if (on < 0) continue;
        bool did = false;
        for (const Joint& j : joints) {
            if (j.child != on && j.parent != on) continue;
            if (!bends(names[size_t(on)])) continue;  // the trunk's own pieces stay
            const int other = j.child == on ? j.parent : j.child;
            for (size_t v = 0; v < p.weights.size(); ++v) {
                const float s = std::clamp(dot(sub(p.mesh.positions[v], j.at), j.along) / j.reach, -1.f, 1.f);
                const float past = 0.5f + 0.25f * s * (3.f - s * s);  // 0 before the joint, 1 past it, level at both ends
                const float give = (j.child == on ? 1.f - past : past) * j.most;
                if (give < 0.01f) continue;
                float& mine = p.weights[v][0].second;
                const float moved = std::min(mine, give);
                mine -= moved;
                p.weights[v].push_back({uint16_t(other), moved});
                did = true;
            }
        }
        changed += did;
    }
    return changed;
}

}  // namespace ash::nif

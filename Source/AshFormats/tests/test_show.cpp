// The looks of spells (ash/nif/Show.h), against the models the magic effects name.
#include <cmath>

#include "ash/bsa/BsaArchive.h"
#include "ash/nif/Show.h"
#include "test.h"

using namespace ash::nif;

namespace {
Show read(const ash::bsa::BsaArchive& a, const char* path, int most = 64) {
    std::vector<uint8_t> bytes;
    std::string err;
    NifFile nif;
    NifError bad;
    const auto* e = a.find(path);
    CHECK(e && a.read(*e, bytes, err) && nif.parse(bytes.data(), bytes.size(), bad));
    return e ? extractShow(nif, most) : Show{};
}
}  // namespace

TEST(shows_masters) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    ash::bsa::BsaArchive a;
    std::string err;
    CHECK(a.open(ashtest::dataDir() + "/Morrowind.bsa", err));
    int shows = 0;
    for (const auto& e : a.entries()) {
        const std::string p = ash::bsa::BsaArchive::normalize(e.path);
        if (p.find("\\magic_") == std::string::npos && p.find("/magic_") == std::string::npos) continue;
        if (p.substr(p.size() - 4) != ".nif") continue;
        const Show s = read(a, e.path.c_str());
        ++shows;
        CHECK(!s.empty());
        CHECK(s.length >= 0.2f && s.length <= 6.f && std::isfinite(s.reach) && s.reach > 1.f && s.reach < 6000.f);
        for (const Cloud& c : s.clouds) {
            CHECK(!c.motes.empty() && c.motes.size() <= 64);
            for (const Mote& m : c.motes) CHECK(m.life > 0 && m.birth >= 0 && m.size > 0 && std::isfinite(m.at[0]) && std::isfinite(m.speed[2]));
        }
        for (const Shell& q : s.shells) for (const Transform& t : q.way) CHECK(std::abs(t.scale) <= 1.0001f);
    }
    std::printf("  %d shows\n", shows);
    CHECK(shows > 30);
}

TEST(a_show_leaves_a_trail) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    ash::bsa::BsaArchive a;
    std::string err;
    CHECK(a.open(ashtest::dataDir() + "/Morrowind.bsa", err));
    // The points that burn while one casts go round the caster: what they leave behind is not all in one place.
    const Show cast = read(a, "meshes\\e\\magic_cast_dst.nif");
    CHECK(cast.clouds.size() >= 3);
    bool flash = false;
    float lo = 1e9f, hi = -1e9f;
    for (const Cloud& c : cast.clouds) {
        flash |= c.flash;
        if (!c.flash) for (const Mote& m : c.motes) { lo = std::min(lo, m.at[0]); hi = std::max(hi, m.at[0]); }
    }
    CHECK(flash);
    CHECK(hi - lo > 20.f);
    // A shield is a shell round the body with sparks about it, and its picture slides.
    const Show shield = read(a, "meshes\\e\\magic_hit_s.nif");
    CHECK_EQ(shield.shells.size(), size_t(1));
    CHECK(std::abs(shield.shells[0].slideU) > 0.1f);
    CHECK_EQ(shield.clouds.size(), size_t(4));
    // As many as asked, and no more.
    for (const Cloud& c : read(a, "meshes\\e\\magic_hit_dst.nif", 20).clouds) CHECK(c.motes.size() <= 20);
}

// What the models' particle controllers ask for (ash/nif/Particles.h).
#include <cmath>
#include <map>

#include "ash/bsa/BsaArchive.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/Particles.h"
#include "test.h"

using namespace ash::nif;

TEST(particle_starts) {
    ParticleSystem s;
    s.count = 40;
    s.speed = 50;
    s.speedRandom = 10;
    s.tiltSpread = 0.2f;
    s.turnSpread = 3.14159f;
    s.life = 2;
    s.lifeRandom = 1;
    s.box = {10, 10, 0};
    s.emitter.translation = {0, 0, 100};
    const auto p = particleStarts(s);
    CHECK(p.size() == 40);
    for (const auto& q : p) {
        CHECK(q.speed >= 45 && q.speed <= 55 && q.life >= 1.5f && q.life <= 2.5f && q.phase >= 0 && q.phase < 1);
        CHECK(std::abs(q.at[0]) <= 5 && std::abs(q.at[1]) <= 5 && q.at[2] == 100);
        CHECK(q.direction[2] > std::cos(0.21f));
    }
}

TEST(particles_masters) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    ash::bsa::BsaArchive a;
    std::string err;
    CHECK(a.open(ashtest::dataDir() + "/Morrowind.bsa", err));
    int models = 0, systems = 0, adds = 0;
    for (const auto& e : a.entries()) {
        if (e.path.size() < 4 || e.path.substr(e.path.size() - 4) != ".nif") continue;
        std::vector<uint8_t> bytes;
        NifFile nif;
        NifError bad;
        if (!a.read(e, bytes, err) || !nif.parse(bytes.data(), bytes.size(), bad)) continue;
        const auto list = extractParticles(nif, {});
        models += !list.empty();
        for (const auto& s : list) {
            ++systems;
            adds += s.adds;
            CHECK(s.count > 0 && s.life > 0 && s.size > 0 && std::isfinite(s.speed));
            const std::string file = e.path.substr(e.path.rfind('\\') + 1);
            if (file == "light_torch_01.nif" || file == "light_fire_300.nif" || file == "light_logpile10.nif" || file == "light_pitfire00.nif" || file.rfind("light_com_torch", 0) == 0)
                std::printf("    %s: %d of %s, %s, speed %.0f+-%.0f, tilt %.2f+-%.2f, life %.2f+-%.2f, size %.1f, box %.0f %.0f %.0f, grow %.2f fade %.2f, pull %.0f %.0f %.0f, at %.0f %.0f %.0f, colour %.2f %.2f %.2f %.2f to %.2f %.2f %.2f %.2f\n",
                    file.c_str(), s.count, s.material.baseTexture.c_str(), s.adds ? "adds" : "over", s.speed, s.speedRandom, s.tilt, s.tiltSpread, s.life, s.lifeRandom, s.size, s.box[0], s.box[1], s.box[2],
                    s.grow, s.fade, s.pull[0], s.pull[1], s.pull[2], s.emitter.translation[0], s.emitter.translation[1], s.emitter.translation[2],
                    s.colours[0][0], s.colours[0][1], s.colours[0][2], s.colours[0][3], s.colours[3][0], s.colours[3][1], s.colours[3][2], s.colours[3][3]);
        }
    }
    std::printf("    %d models with %d systems, %d of them adding light\n", models, systems, adds);
    CHECK(models > 150 && systems > 300);
}

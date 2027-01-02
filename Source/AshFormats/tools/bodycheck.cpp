// bodycheck <Data Files> <person>...: what somebody is put together from, and what soft joints and rounding make of it.
#include <algorithm>
#include <cstdio>

#include "ash/bsa/BsaArchive.h"
#include "ash/esm/Actors.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/Flesh.h"
#include "ash/nif/Joints.h"
#include "ash/nif/NifFile.h"

using namespace ash::nif;

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: bodycheck <Data Files> <person>...\n"); return 2; }
    std::string err;
    ash::esm::WorldDatabase db;
    for (const char* f : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) if (!db.addFile(std::string(argv[1]) + "/" + f, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    ash::bsa::ArchiveSet set;
    for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(std::string(argv[1]) + "/" + n, err);
    const auto load = [&](const std::string& model, NifFile& nif) { std::vector<uint8_t> b; NifError e; return set.read("meshes/" + model, b, err) && nif.parse(b.data(), b.size(), e); };
    for (int a = 2; a < argc; ++a) {
        const ash::esm::BaseObject* who = db.findBase(argv[a]);
        if (!who || !who->actor) { std::printf("%s: nobody of that name\n", argv[a]); continue; }
        const ash::esm::NpcLook look = ash::esm::resolveNpc(db, *who);
        SkinnedModelBuilder builder;
        NifFile bones;
        if (!load(look.skeleton, bones)) continue;
        builder.setSkeleton(bones, look.skeleton);
        for (const auto& part : look.parts) {
            NifFile nif;
            SkinnedModelBuilder::AddOptions o;
            o.attachBone = part.node; o.mirrorX = part.left; o.shapePrefix = std::string("Tri ") + part.node;
            if (load(part.model, nif)) builder.addMeshes(nif, o, part.model);
        }
        SkinnedModel m = builder.build();
        const SkinnedModel was = m;
        const int soft = softenJoints(m);
        roundFlesh(m);
        std::printf("%s: %d pieces with soft joints\n", argv[a], soft);
        for (size_t i = 0; i < m.parts.size(); ++i) {
            const auto &p = was.parts[i].mesh;
            float low = 1e9f, high = -1e9f;
            for (const Vec3& x : p.positions) { low = std::min(low, x[2]); high = std::max(high, x[2]); }
            const auto& w = was.parts[i].weights;
            std::printf("  %-34s on %-16s height %6.1f to %6.1f, %4zu corners, %5zu -> %5zu triangles\n", was.parts[i].source.c_str(), w.empty() || w[0].empty() ? "-" : was.bones[w[0][0].first].name.c_str(), low, high,
                        p.positions.size(), p.triangles.size(), m.parts[i].mesh.triangles.size());
        }
    }
    return 0;
}

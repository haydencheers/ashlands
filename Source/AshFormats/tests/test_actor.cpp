// Tests for actor assembly (spec/nif.md §11): skeletons, skinned models, body part attachment.
#include <cmath>
#include <cstring>
#include <algorithm>
#include <map>
#include <set>

#include "ash/bsa/BsaArchive.h"
#include "ash/esm/Actors.h"
#include "ash/esm/EsmFile.h"
#include "ash/esm/Ground.h"
#include "ash/esm/WorldDatabase.h"
#include "ash/nif/NifFile.h"
#include "ash/nif/NifScene.h"
#include "ash/nif/NifSkeleton.h"
#include "ash/pack/Glb.h"
#include "ash/vfs/FileSystem.h"
#include "test.h"

using namespace ash::nif;
using ash::bsa::BsaArchive;

namespace {

struct Archives {
    std::vector<BsaArchive> list;
    Archives() {
        std::string err;
        for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) {
            BsaArchive a;
            if (a.open(ashtest::dataDir() + "/" + n, err)) list.push_back(std::move(a));
        }
    }
    bool load(const std::string& path, NifFile& out) {
        std::vector<uint8_t> bytes;
        std::string err;
        for (auto& a : list)
            if (const auto* e = a.find(path); e && a.read(*e, bytes, err)) {
                NifError ne;
                return out.parse(bytes.data(), bytes.size(), ne);
            }
        return false;
    }
};

struct BodyPart {
    std::string id, model, race;
    uint8_t part = 0, vampire = 0, flags = 0, type = 0;
};

std::vector<BodyPart> loadBodyParts() {
    std::vector<BodyPart> out;
    for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
        ash::esm::EsmFile f;
        ash::esm::EsmError e;
        if (!f.load(ashtest::dataDir() + "/" + n, e)) continue;
        for (const auto& r : f.records()) {
            if (ash::esm::fourccToString(r.tag) != "BODY") continue;
            BodyPart b;
            b.id = std::string(r.id());
            if (auto s = r.find(ash::esm::fourcc("MODL"))) b.model = std::string(s->str());
            if (auto s = r.find(ash::esm::fourcc("FNAM"))) b.race = std::string(s->str());
            if (auto s = r.find(ash::esm::fourcc("BYDT")); s && s->data.size() >= 4) {
                b.part = s->data[0];
                b.vampire = s->data[1];
                b.flags = s->data[2];
                b.type = s->data[3];
            }
            out.push_back(b);
        }
    }
    return out;
}

int coincident(const std::vector<Vec3>& a, const std::vector<Vec3>& b) {
    int hit = 0;
    for (const auto& p : a)
        for (const auto& q : b) {
            const float dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
            if (dx * dx + dy * dy + dz * dz < 0.0025f) { ++hit; break; }
        }
    return hit;
}

std::vector<Vec3> allPositions(const SkinnedModel& m, const std::string& source) {
    std::vector<Vec3> out;
    for (const auto& p : m.parts)
        if (p.source == source) out.insert(out.end(), p.mesh.positions.begin(), p.mesh.positions.end());
    return out;
}

}  // namespace

// Spec §11.1: body part meshes are modelled for the right side; left attachment mirrors x in the part frame.
// Oracle: forearm and wrist parts share their seam vertices exactly when assembled correctly.
TEST(body_parts_modelled_for_right_side) {
    REQUIRE_DATA();
    Archives ar;
    NifFile human, beast;
    CHECK(ar.load("meshes\\base_anim.nif", human));
    CHECK(ar.load("meshes\\base_animkna.nif", beast));
    const auto parts = loadBodyParts();
    std::map<std::string, std::pair<const BodyPart*, const BodyPart*>> byRace;  // race|sex → (forearm, wrist)
    for (const auto& b : parts) {
        if (b.type != 0 || b.vampire || (b.part != 6 && b.part != 7)) continue;
        auto& slot = byRace[b.race + ((b.flags & 1) ? "|f" : "|m")];
        (b.part == 7 ? slot.first : slot.second) = &b;
    }
    int pairs = 0, rightPlain = 0, rightMirror = 0, leftPlain = 0, leftMirror = 0;
    for (auto& [key, fw] : byRace) {
        if (!fw.first || !fw.second) continue;
        NifFile fa, wr;
        if (!ar.load("meshes\\" + fw.first->model, fa) || !ar.load("meshes\\" + fw.second->model, wr)) continue;
        const bool isBeast = key.starts_with("Argonian") || key.starts_with("Khajiit");
        auto seam = [&](const char* side, bool mirror) {
            SkinnedModelBuilder b;
            b.setSkeleton(isBeast ? beast : human);
            b.addMeshes(fa, {std::string(side) + " Forearm", mirror}, "fa");
            b.addMeshes(wr, {std::string(side) + " Wrist", mirror}, "wr");
            SkinnedModel m = b.build();
            return coincident(allPositions(m, "fa"), allPositions(m, "wr"));
        };
        ++pairs;
        rightPlain += seam("Right", false);
        rightMirror += seam("Right", true);
        leftPlain += seam("Left", false);
        leftMirror += seam("Left", true);
    }
    std::printf("    %d race/sex pairs; seam vertices: right plain %d / mirrored %d, left plain %d / mirrored %d\n", pairs,
                rightPlain, rightMirror, leftPlain, leftMirror);
    CHECK(pairs >= 16);
    CHECK(rightPlain > 5 * (rightMirror + 1));
    CHECK(leftMirror > 5 * (leftPlain + 1));
}

// Spec §11.2: every skinned file builds a model on its own skeleton with every skin bone found. Within one
// skin, frame = refPose[b] · boneFromMesh[b] is the same for all bones fixed by that skin; skins sharing bones
// with an earlier skin of the same file may disagree (reported, not required).
TEST(skinned_models_build_from_own_skeleton) {
    REQUIRE_DATA();
    Archives ar;
    size_t files = 0, parts = 0, unknownBones = 0, inconsistent = 0;
    double worst = 0;
    std::string worstFile;
    for (auto& a : ar.list)
        for (const auto& e : a.entries()) {
            const std::string n = BsaArchive::normalize(e.path);
            if (!n.ends_with(".nif") || n.starts_with("meshes\\b\\")) continue;
            NifFile nif;
            if (!ar.load(n, nif)) continue;
            ExtractOptions eo;
            eo.bakeTransforms = false;
            eo.includeCollision = false;
            const auto raw = extractMeshes(nif, eo);
            bool skinned = false;
            for (auto& p : raw) skinned |= p.skinned;
            if (!skinned) continue;
            ++files;
            SkinnedModelBuilder b;
            b.setSkeleton(nif, n);
            b.addMeshes(nif, {}, n);
            std::vector<std::string> warn;
            SkinnedModel m = b.build(&warn);
            for (auto& w : warn) unknownBones += w.find("skin bone not in skeleton") != std::string::npos;
            // Frame spread per skinned part.
            for (auto& p : raw) {
                if (!p.skinned) continue;
                ++parts;
                Vec3 first{};
                bool have = false;
                double spread = 0;
                for (size_t s = 0; s < p.skin.boneNames.size(); ++s) {
                    const int bi = m.findBone(p.skin.boneNames[s]);
                    if (bi < 0) continue;
                    const Vec3 t = (m.bones[size_t(bi)].refPose * p.skin.boneFromMesh[s]).translation;
                    if (!have) { first = t; have = true; continue; }
                    spread = std::max(spread, double(std::hypot(t[0] - first[0], t[1] - first[1], t[2] - first[2])));
                }
                if (spread > 0.5) ++inconsistent;
                if (spread > worst) { worst = spread; worstFile = n; }
            }
        }
    std::printf("    %zu skinned files, %zu skinned parts, %zu unknown skin bones, %zu parts with frame spread > 0.5 "
                "(worst %.2f in %s)\n", files, parts, unknownBones, inconsistent, worst, worstFile.c_str());
    CHECK(files > 300);
    CHECK_EQ(unknownBones, size_t(0));
}

namespace {
const ash::esm::WorldDatabase& db() {
    static ash::esm::WorldDatabase d = [] {
        ash::esm::WorldDatabase x;
        std::string err;
        for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) x.addFile(ashtest::dataDir() + "/" + n, err);
        return x;
    }();
    return d;
}
}  // namespace

// Spec §4.1: NPC FLAG bit 0 is "female". Oracle: the sex flag of the NPC's head body part (BYDT flags bit 0).
TEST(npc_female_flag_matches_head_part) {
    REQUIRE_DATA();
    int agree = 0, disagree = 0, noHead = 0;
    for (const auto& [k, b] : db().baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc || !b.actor) continue;
        const auto* head = db().findBase(b.actor->head);
        if (!head || !head->body) { ++noHead; continue; }
        ((b.actor->flags & 1) == (head->body->flags & 1) ? agree : disagree)++;
    }
    std::printf("    female flag vs head part: %d agree, %d disagree, %d without head\n", agree, disagree, noHead);
    CHECK(agree > 3000);
    CHECK(disagree < agree / 100);
}

// Spec §4.5: RADT flags bit 1 marks the beast races.
TEST(race_beast_flag) {
    REQUIRE_DATA();
    std::vector<std::string> beasts;
    for (const auto& [k, r] : db().races())
        if (r.flags & ash::esm::kRaceBeast) beasts.push_back(k);
    std::sort(beasts.begin(), beasts.end());
    CHECK_EQ(db().races().size(), size_t(10));
    CHECK(beasts == (std::vector<std::string>{"argonian", "khajiit"}));
}

// Spec §4.4: the equipment slot table. Oracle: each INDX slot's body part has the BYDT part index the table expects.
TEST(wearable_slots_match_body_part_indices) {
    REQUIRE_DATA();
    std::map<int, std::pair<int, int>> perSlot;  // slot → (agree, disagree)
    for (const auto& [k, b] : db().baseObjects()) {
        if (!b.wearable) continue;
        for (const auto& wp : b.wearable->parts)
            for (const std::string* id : {&wp.male, &wp.female}) {
                const auto* bp = id->empty() ? nullptr : db().findBase(*id);
                if (!bp || !bp->body) continue;
                auto& c = perSlot[wp.slot];
                (bp->body->part == ash::esm::slotBodyPart(wp.slot) ? c.first : c.second)++;
            }
    }
    int agree = 0, disagree = 0;
    for (auto& [slot, c] : perSlot) {
        agree += c.first;
        disagree += c.second;
        if (c.second) std::printf("    slot %d (%s): %d agree, %d disagree\n", slot, ash::esm::slotAttachNode(uint8_t(slot)), c.first, c.second);
    }
    std::printf("    %zu slots used; %d agree, %d disagree\n", perSlot.size(), agree, disagree);
    CHECK(agree > 1000);
    CHECK(disagree < agree / 50);
}

// Spec §11: every slot's attach node exists in both shared skeletons.
TEST(npc_slot_nodes_exist_in_skeletons) {
    REQUIRE_DATA();
    Archives ar;
    for (const char* sk : {"meshes\\base_anim.nif", "meshes\\base_animkna.nif"}) {
        NifFile nif;
        CHECK(ar.load(sk, nif));
        SkinnedModelBuilder b;
        b.setSkeleton(nif);
        SkinnedModel m = b.build();
        for (uint8_t s = 0; s < ash::esm::kSlotCount; ++s)
            if (m.findBone(ash::esm::slotAttachNode(s)) < 0) {
                std::printf("    %s: no node '%s' (slot %d)\n", sk, ash::esm::slotAttachNode(s), s);
                CHECK(s == ash::esm::SlotTail && std::string(sk).find("kna") == std::string::npos);
            }
    }
}

// Spec §11.3: every NPC resolves to a skeleton and parts that load and assemble without unknown bones or nodes.
TEST(npcs_resolve_and_assemble) {
    REQUIRE_DATA();
    Archives ar;
    std::map<std::string, std::unique_ptr<NifFile>> cache;
    auto get = [&](const std::string& model) -> const NifFile* {
        const std::string key = BsaArchive::normalize("meshes\\" + model);
        auto it = cache.find(key);
        if (it == cache.end()) {
            auto n = std::make_unique<NifFile>();
            if (!ar.load(key, *n)) n.reset();
            it = cache.emplace(key, std::move(n)).first;
        }
        return it->second.get();
    };
    size_t npcs = 0, parts = 0, missingFiles = 0, resolveWarnings = 0, buildWarnings = 0, emptyModels = 0;
    std::map<std::string, int> warnKinds;
    for (const auto& [k, b] : db().baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc) continue;
        ++npcs;
        std::vector<std::string> w;
        const auto look = ash::esm::resolveNpc(db(), b, &w);
        resolveWarnings += w.size();
        const NifFile* skel = get(look.skeleton);
        if (!skel) { ++missingFiles; continue; }
        SkinnedModelBuilder builder;
        builder.setSkeleton(*skel, look.skeleton);
        for (const auto& p : look.parts) {
            const NifFile* f = get(p.model);
            if (!f) { ++missingFiles; continue; }
            SkinnedModelBuilder::AddOptions o;
            o.attachBone = p.node;
            o.mirrorX = p.left;
            o.shapePrefix = std::string("Tri ") + p.node;
            builder.addMeshes(*f, o, p.model);
            ++parts;
        }
        std::vector<std::string> bw;
        const SkinnedModel m = builder.build(&bw);
        buildWarnings += bw.size();
        for (auto& x : bw) warnKinds[x.substr(x.find(": ") + 2, 24)]++;
        size_t tris = 0;
        for (auto& p : m.parts) tris += p.mesh.triangles.size();
        emptyModels += tris == 0;
    }
    std::printf("    %zu NPCs, %zu parts, %zu missing files, %zu resolve warnings, %zu build warnings, %zu empty models\n",
                npcs, parts, missingFiles, resolveWarnings, buildWarnings, emptyModels);
    for (auto& [kind, n] : warnKinds) std::printf("      %5d x %s...\n", n, kind.c_str());
    CHECK(npcs > 3000);
    CHECK_EQ(emptyModels, size_t(0));
    CHECK(missingFiles < npcs / 100);
}

// A part that bends goes through an art pack's file and back: exported, read, hung on the original's bones, it stands where the
// original does, for every body, robe and boot that people wear.
TEST(pack_parts_that_bend_stand_as_the_originals) {
    REQUIRE_DATA();
    Archives ar;
    std::set<std::string> done;
    size_t shapes = 0, vertices = 0, fails = 0;
    double worst = 0;
    for (const auto& [k, b] : db().baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc || done.size() > 120) continue;
        const auto look = ash::esm::resolveNpc(db(), b);
        NifFile skel;
        for (const auto& p : look.parts) {
            if (!done.insert(p.model + "|" + p.node).second) continue;
            NifFile f;
            if (!ar.load(BsaArchive::normalize("meshes\\" + p.model), f)) continue;
            const auto original = extractMeshes(f);
            std::vector<MeshPart> mine;
            ash::pack::GlbMesh g;
            for (const MeshPart& m : original) {
                if (!m.skinned || m.hidden) continue;
                ash::pack::GlbPart part;
                part.material = "m";
                for (const auto& v : m.positions) part.positions.push_back({v[0], v[1], v[2]});
                for (const auto& v : m.normals) part.normals.push_back({v[0], v[1], v[2]});
                for (const auto& t : m.triangles) part.triangles.push_back({t[0], t[1], t[2]});
                ash::pack::takeSkin(m, part);
                g.parts.push_back(part);
            }
            if (g.parts.empty()) continue;
            const auto file = ash::pack::writeGlb(g, "x");
            ash::pack::GlbMesh back;
            std::string err;
            CHECK(ash::pack::readGlb(file.data(), file.size(), back, err));
            for (const auto& q : back.parts) {
                MeshPart m;
                for (const auto& v : q.positions) m.positions.push_back({v[0], v[1], v[2]});
                for (const auto& v : q.normals) m.normals.push_back({v[0], v[1], v[2]});
                for (const auto& t : q.triangles) m.triangles.push_back({uint16_t(t[0]), uint16_t(t[1]), uint16_t(t[2])});
                ash::pack::giveSkin(q, m);
                if (!bindLike(m, original, err)) { ++fails; std::printf("      %s: %s\n", p.model.c_str(), err.c_str()); continue; }
                mine.push_back(m);
            }
            if (skel.blocks().empty() && !ar.load(BsaArchive::normalize("meshes\\" + look.skeleton), skel)) break;
            SkinnedModelBuilder a, c;
            a.setSkeleton(skel);
            c.setSkeleton(skel);
            SkinnedModelBuilder::AddOptions o;
            o.attachBone = p.node;
            o.shapePrefix = std::string("Tri ") + p.node;
            a.addMeshes(f, o);
            c.addParts(mine, o);
            const SkinnedModel x = a.build(), y = c.build();
            if (x.parts.size() != y.parts.size()) { ++fails; std::printf("      %s: %zu shapes, %zu back\n", p.model.c_str(), x.parts.size(), y.parts.size()); continue; }
            for (size_t i = 0; i < x.parts.size(); ++i) {
                ++shapes;
                for (size_t v = 0; v < x.parts[i].mesh.positions.size() && v < y.parts[i].mesh.positions.size(); ++v, ++vertices)
                    for (int n = 0; n < 3; ++n) worst = std::max(worst, double(std::fabs(x.parts[i].mesh.positions[v][n] - y.parts[i].mesh.positions[v][n])));
            }
        }
    }
    std::printf("    %zu shapes, %zu vertices, furthest off %.3f units, %zu not used\n", shapes, vertices, worst, fails);
    CHECK(shapes > 20);
    CHECK_EQ(fails, size_t(0));
    CHECK(worst < 0.5);
    // A sleeve that is rigid in the original may bend, and on the left side with the left bones.
    NifFile skel;
    CHECK(ar.load(BsaArchive::normalize("meshes\\base_anim.nif"), skel));
    MeshPart sleeve;
    sleeve.positions = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}};
    sleeve.triangles = {{0, 1, 2}};
    sleeve.skinned = true;
    sleeve.skin.boneNames = {"Bip01 R UpperArm", "Bip01 R Forearm"};
    sleeve.skin.vertexWeights = {{{0, 1.f}}, {{0, 0.5f}, {1, 0.5f}}, {{1, 1.f}}};
    std::string err;
    CHECK(bindLike(sleeve, {}, err) && sleeve.skin.hung);
    for (const bool left : {false, true}) {
        SkinnedModelBuilder b;
        b.setSkeleton(skel);
        SkinnedModelBuilder::AddOptions o;
        o.attachBone = left ? "Left Upper Arm" : "Right Upper Arm";
        o.mirrorX = left;
        b.addParts({sleeve}, o);
        const SkinnedModel m = b.build();
        CHECK_EQ(m.parts.size(), size_t(1));
        if (m.parts.empty()) continue;
        CHECK(m.parts[0].weights[1].size() == 2);
        CHECK(m.bones[m.parts[0].weights[2][0].first].name == (left ? "Bip01 L Forearm" : "Bip01 R Forearm"));
    }
}

// First person: only arm slots, and every character gets hands made for it.
TEST(npc_first_person_arms) {
    REQUIRE_DATA();
    Archives ar;
    size_t npcs = 0, noHands = 0, otherSlots = 0, missing = 0, shields = 0;
    std::map<std::string, bool> present;
    for (const auto& [k, b] : db().baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc) continue;
        ++npcs;
        const auto look = ash::esm::resolveFirstPerson(db(), b);
        bool hands = false;
        for (const auto& p : look.parts) {
            const bool arm = p.slot == ash::esm::SlotRightHand || p.slot == ash::esm::SlotLeftHand ||
                             p.slot == ash::esm::SlotRightWrist || p.slot == ash::esm::SlotLeftWrist ||
                             (p.slot >= ash::esm::SlotRightForearm && p.slot <= ash::esm::SlotLeftUpperArm);
            otherSlots += !arm && p.slot != ash::esm::SlotShield;
            shields += p.slot == ash::esm::SlotShield;
            hands |= p.slot == ash::esm::SlotRightHand;
            const std::string key = BsaArchive::normalize("meshes\\" + p.model);
            auto it = present.find(key);
            if (it == present.end()) {
                NifFile n;
                it = present.emplace(key, ar.load(key, n)).first;
            }
            missing += !it->second;
        }
        noHands += !hands;
    }
    std::printf("    %zu NPCs: %zu without hands, %zu missing meshes\n", npcs, noHands, missing);
    CHECK_EQ(otherSlots, size_t(0));
    CHECK(noHands < npcs / 100);
    CHECK(shields > 0);  // on the arm of whoever carries one
    CHECK(missing < npcs / 100);
}

// docs/importer.md "Actors": stored actor heights relative to the terrain under them (exteriors, actors over
// terrain only). Diagnostic for the ground-snapping rule; also checks GroundQuery against a known surface.
TEST(actor_heights_vs_terrain) {
    REQUIRE_DATA();
    ash::esm::GroundQuery g;
    for (const auto& [k, ml] : db().lands()) g.addLand(ml.land);
    std::vector<float> above;
    for (const auto& [k, cell] : db().exteriors())
        for (const auto& pr : cell.refs) {
            const auto* b = db().findBase(pr.ref.baseId);
            if (!b || (b->type != ash::esm::BaseType::Npc && b->type != ash::esm::BaseType::Creature &&
                       b->type != ash::esm::BaseType::LeveledCreature)) continue;
            if (auto t = g.terrainHeight(pr.ref.pos[0], pr.ref.pos[1])) above.push_back(pr.ref.pos[2] - *t);
        }
    std::sort(above.begin(), above.end());
    const auto pct = [&](double p) { return above.empty() ? 0.f : above[size_t(p * double(above.size() - 1))]; };
    std::printf("    %zu actors over terrain; z - terrain: p10 %.1f, median %.1f, p90 %.1f units\n", above.size(), pct(0.1), pct(0.5), pct(0.9));
    CHECK(above.size() > 1000);
    CHECK(pct(0.5) > 0 && pct(0.5) < 100);  // stored slightly above ground; the original drops actors

    // A flat square at z = 10 (two triangles), placed at (1000, 2000, 5), scaled 2, rotated 90° about z.
    auto m = std::make_shared<ash::esm::GroundMesh>();
    m->positions = {{-10, -10, 10}, {10, -10, 10}, {10, 10, 10}, {-10, 10, 10}};
    m->triangles = {{0, 1, 2}, {0, 2, 3}};
    m->computeRadius();
    ash::esm::GroundQuery q;
    q.addInstance(m, {1000, 2000, 5}, ash::esm::refRotationMatrix({0, 0, 1.5707963f}), 2.0f);
    auto hit = q.groundBelow(1015, 2005, 100, 200);
    CHECK(hit && std::fabs(*hit - 25.0f) < 1e-3f);
    CHECK(!q.groundBelow(1025, 2005, 100, 200));  // outside the scaled square
    CHECK(!q.groundBelow(1015, 2005, 20, 200));   // ray starts below the surface
}

// spec/esm.md §4.7: AI_W is 14 bytes: distance i16, duration i16, time of day u8, 8 idle chances u8, 1 byte.
// Plausibility oracle: sizes fixed, idle chances are percentages, distances small and non-negative.
TEST(ai_wander_layout) {
    REQUIRE_DATA();
    size_t count = 0, badSize = 0, badChance = 0, badDistance = 0, zeroDistance = 0, lastByte[2] = {0, 0};
    std::map<int, int> distances;
    for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) {
        ash::esm::EsmFile f;
        ash::esm::EsmError e;
        if (!f.load(ashtest::dataDir() + "/" + n, e)) continue;
        for (const auto& r : f.records()) {
            const std::string tag = ash::esm::fourccToString(r.tag);
            if (tag != "NPC_" && tag != "CREA") continue;
            for (const auto& s : r.subrecords()) {
                if (s.tag != ash::esm::fourcc("AI_W")) continue;
                ++count;
                if (s.data.size() != 14) { ++badSize; continue; }
                int16_t dist;
                std::memcpy(&dist, s.data.data(), 2);
                if (dist < 0 || dist > 20000) ++badDistance;
                zeroDistance += dist == 0;
                distances[dist / 256 * 256]++;
                for (int i = 0; i < 8; ++i) badChance += s.data[size_t(5 + i)] > 100;
                lastByte[s.data[13] != 0]++;
            }
        }
    }
    std::printf("    %zu AI_W: bad size %zu, chance > 100: %zu, distance out of range %zu, zero distance %zu; "
                "last byte zero/nonzero %zu/%zu\n", count, badSize, badChance, badDistance, zeroDistance, lastByte[0], lastByte[1]);
    for (auto& [d, c] : distances) std::printf("      distance %5d-%5d: %d\n", d, d + 255, c);
    CHECK(count > 1000);
    CHECK_EQ(badSize, size_t(0));
    CHECK_EQ(badChance, size_t(0));
    CHECK_EQ(badDistance, size_t(0));
}

// spec/esm.md §4.10-4.11: footstep classes from boots weight and GMST thresholds. Known boots: chitin (6) light,
// imperial steel (19) heavy; every NPC resolves to a footstep SOUN that exists.
TEST(npc_footstep_classes) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) db.addFile(ashtest::dataDir() + "/" + n, err);
    CHECK_EQ(db.gameInt("iBootsWeight", 0), 20);
    CHECK(std::fabs(db.gameFloat("fLightMaxMod", 0) - 0.6f) < 1e-5f);
    CHECK(std::fabs(db.gameFloat("fMedMaxMod", 0) - 0.9f) < 1e-5f);
    const auto* chitin = db.findBase("chitin boots");
    CHECK(chitin && chitin->wearable && std::fabs(chitin->wearable->weight - 6.f) < 1e-4f);
    size_t counts[4] = {0, 0, 0, 0}, missing = 0;
    for (const auto& [id, b] : db.baseObjects()) {
        if (b.type != ash::esm::BaseType::Npc) continue;
        const auto c = ash::esm::npcFootstepClass(db, b);
        counts[int(c)]++;
        missing += !db.findSound(ash::esm::footstepSound(c, true)) || !db.findSound(ash::esm::footstepSound(c, false));
    }
    std::printf("    NPC footsteps: bare %zu, light %zu, medium %zu, heavy %zu; missing sounds %zu\n", counts[0], counts[1], counts[2], counts[3], missing);
    CHECK_EQ(missing, size_t(0));
    CHECK(counts[1] > 0 && counts[2] > 0 && counts[3] > 0);
}

// spec/esm.md §4.12: globals store floats whatever their type letter; starting clock and date.
TEST(globals_start_values) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    db.addFile(ashtest::dataDir() + "/Morrowind.esm", err);
    CHECK(db.globalValue("GameHour", -1.f) == 9.f);
    CHECK(db.globalValue("timescale", -1.f) == 30.f);
    CHECK(db.globalValue("Day", -1.f) == 16.f);
    CHECK(db.globalValue("NoSuchGlobal", -1.f) == -1.f);
}

// spec/esm.md §4.13: DOOR SNAM/ANAM and LIGH SNAM name SOUN records that exist.
TEST(door_and_light_sounds_resolve) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    db.addFile(ashtest::dataDir() + "/Morrowind.esm", err);
    const auto* shack = db.findBase("Ex_De_Shack_Door");
    CHECK(shack && shack->sound == "Door Creaky Open" && shack->closeSound == "Door Creaky Close");
    size_t doors = 0, doorSounds = 0, lights = 0, lightSounds = 0, missing = 0;
    for (const auto& [id, b] : db.baseObjects()) {
        if (b.type == ash::esm::BaseType::Door) {
            ++doors;
            for (const std::string* s : {&b.sound, &b.closeSound})
                if (!s->empty()) { ++doorSounds; missing += !db.findSound(*s); }
        } else if (b.type == ash::esm::BaseType::Light) {
            ++lights;
            if (!b.sound.empty()) { ++lightSounds; missing += !db.findSound(b.sound); }
        }
    }
    std::printf("    doors %zu (sounds %zu), lights %zu (loop sounds %zu), missing %zu\n", doors, doorSounds, lights, lightSounds, missing);
    CHECK_EQ(missing, size_t(0));
    CHECK(doorSounds > 0 && lightSounds > 0);
}

// spec/esm.md §8: REGN weather chances add up to 100 in every region, in the order of ash::esm::Weather, and region
// sounds resolve. Bitter Coast: clear 10, cloudy 60, foggy 10, rain 10, thunder 10.
TEST(region_weather_and_sounds) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* n : {"Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"}) db.addFile(ashtest::dataDir() + "/" + n, err);
    const auto* bc = db.findRegion("bitter coast region");
    CHECK(bc && bc->weatherChances.size() >= 8);
    if (!bc || bc->weatherChances.size() < 8) return;
    using W = ash::esm::Weather;
    CHECK(bc->weatherChances[size_t(W::Cloudy)] == 60 && bc->weatherChances[size_t(W::Rain)] == 10 && bc->weatherChances[size_t(W::Ash)] == 0);
    size_t bad = 0, sounds = 0, missing = 0;
    for (const auto& [id, r] : db.regions()) {
        int sum = 0;
        for (uint8_t c : r.weatherChances) sum += c;
        if (sum != 100) { ++bad; std::printf("    %s: weather sums to %d (%zu bytes)\n", r.id.c_str(), sum, r.weatherChances.size()); }
        for (const auto& s : r.sounds) { ++sounds; missing += !db.findSound(s.sound); }
    }
    std::printf("    regions %zu, region sounds %zu, missing %zu\n", db.regions().size(), sounds, missing);
    CHECK_EQ(bad, size_t(0));
    CHECK_EQ(missing, size_t(0));
}

// spec/esm.md §5.2: lock level (FLTV), key (KNAM) and trap (TNAM) on door and container references. Survey of
// Morrowind.esm: how many are locked, which keys resolve, how many doors are swinging (no DODT) doors.
TEST(locks_keys_and_traps) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    db.addFile(ashtest::dataDir() + "/Morrowind.esm", err);
    size_t loadDoors = 0, swingDoors = 0, lockedDoors = 0, lockedChests = 0, zeroLocks = 0, keyed = 0, keysMissing = 0,
           trapped = 0, trapsMissing = 0, otherLocked = 0;
    int32_t maxLock = 0;
    std::map<int32_t, size_t> levels;
    auto visit = [&](const ash::esm::MergedCell& c) {
        for (const auto& p : c.refs) {
            const auto& r = p.ref;
            const auto* b = db.findBase(r.baseId);
            if (!b) continue;
            if (b->type == ash::esm::BaseType::Door) (r.door ? loadDoors : swingDoors)++;
            if (r.lockLevel) {
                if (*r.lockLevel == 0) ++zeroLocks;
                else if (b->type == ash::esm::BaseType::Door) ++lockedDoors;
                else if (b->type == ash::esm::BaseType::Container) ++lockedChests;
                else ++otherLocked;
                maxLock = std::max(maxLock, *r.lockLevel);
                ++levels[(*r.lockLevel + 9) / 10 * 10];
            }
            if (!r.key.empty()) { ++keyed; keysMissing += !db.findBase(r.key); }
            if (!r.trap.empty()) ++trapped;
        }
    };
    for (const auto& [n, c] : db.interiors()) visit(c);
    for (const auto& [k, c] : db.exteriors()) visit(c);
    std::printf("    doors: load %zu, swing %zu; locked doors %zu, containers %zu, other %zu; FLTV 0: %zu; max %d\n", loadDoors,
                swingDoors, lockedDoors, lockedChests, otherLocked, zeroLocks, maxLock);
    std::printf("    keyed %zu (missing %zu), trapped %zu\n    levels (rounded up to 10):", keyed, keysMissing, trapped);
    for (auto& [l, n] : levels) std::printf(" %d:%zu", l, n);
    std::printf("\n");
    CHECK(lockedDoors > 0 && lockedChests > 0);
    CHECK_EQ(keysMissing, size_t(0));
    CHECK_EQ(otherLocked, size_t(0));
}

// spec/esm.md LAND: do neighbouring cells agree along their shared edge, and are sea cells flat up to the edge?
// (Distant land shows a grid of lines over the sea floor; this checks the data, not the mesh.)
TEST(land_edges_match) {
    REQUIRE_DATA();
    ash::esm::WorldDatabase db;
    std::string err;
    db.addFile(ashtest::dataDir() + "/Morrowind.esm", err);
    constexpr int V = ash::esm::kLandVerts;
    size_t pairs = 0, mismatched = 0;
    double edgeMinusInner = 0;
    size_t seaCells = 0;
    for (const auto& [k, L] : db.lands()) {
        if (!L.land.hasHeights) continue;
        const auto h = ash::esm::accumulateHeights(L.land);
        if (const auto* E = db.findLand(k.first + 1, k.second); E && E->land.hasHeights) {
            const auto he = ash::esm::accumulateHeights(E->land);
            ++pairs;
            float worst = 0;
            for (int y = 0; y < V; ++y) worst = std::max(worst, std::abs(h[y * V + V - 1] - he[y * V]));
            if (worst > 0.5f) ++mismatched;
        }
        // Sea cells (all below 0): edge column/row average minus the next column/row in.
        float maxH = -1e9f;
        for (float v : h) maxH = std::max(maxH, v);
        if (maxH < -100) {
            ++seaCells;
            double e = 0, i = 0;
            for (int t = 0; t < V; ++t) { e += h[t] + h[t * V]; i += h[V + t] + h[t * V + 1]; }
            edgeMinusInner += (e - i) / (2.0 * V);
        }
    }
    std::printf("    edge pairs %zu, mismatched %zu; sea cells %zu, edge - inner %.1f (raw height units)\n", pairs, mismatched,
                seaCells, seaCells ? edgeMinusInner / seaCells : 0.0);
    CHECK_EQ(mismatched, size_t(0));
}

TEST(npc_robes_and_closed_helmets_cover) {
    ash::esm::WorldDatabase db;
    std::string err;
    if (!db.addFile(ashtest::dataDir() + "/Morrowind.esm", err)) return;
    auto has = [&](const char* id, uint8_t slot) {
        const ash::esm::BaseObject* npc = db.findBase(id);
        if (!npc) return false;
        for (const auto& p : ash::esm::resolveNpc(db, *npc).parts)
            if (p.slot == slot) return true;
        return false;
    };
    // A robed mage shows no bare upper arm; a guard in a closed helmet, no hair.
    CHECK(has("estirdalin", ash::esm::SlotHead));
    CHECK(!has("estirdalin", ash::esm::SlotLeftUpperArm));
    CHECK(!has("estirdalin", ash::esm::SlotRightUpperArm));
    CHECK(has("hlaalu guard", ash::esm::SlotHead));
    CHECK(!has("hlaalu guard", ash::esm::SlotHair));
}

// spec/nif.md §13: every head that can be worn has a mouth and eyelids, and they sit in the front of the face.
TEST(heads_have_faces) {
    REQUIRE_DATA();
    Archives a;
    ash::esm::WorldDatabase db;
    std::string err;
    for (const char* m : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) db.addFile(ashtest::dataDir() + m, err);
    size_t people = 0, without = 0, moved = 0;
    std::map<std::string, bool> seen;
    for (const auto& [id, o] : db.baseObjects()) {
        if (o.type != ash::esm::BaseType::Npc) continue;
        for (const auto& p : ash::esm::resolveNpc(db, o).parts) {
            if (p.slot != ash::esm::SlotHead || !p.skin) continue;
            ++people;
            if (seen.count(p.model)) continue;
            NifFile nif;
            if (!a.load(ash::vfs::FileSystem::normalize("meshes/" + p.model), nif)) continue;
            bool face = false;
            for (const auto& m : extractMeshes(nif)) face = face || (m.talk.moves.size() == m.positions.size() && m.blink.moves.size() == m.positions.size() && !m.positions.empty());
            seen[p.model] = face;
            if (!face) { ++without; std::printf("    no face: %s\n", p.model.c_str()); }
        }
    }
    // Body parts whose file stands turned or moved in itself: tools that write them out must keep that.
    for (const auto& [id, o] : db.baseObjects()) if (o.type == ash::esm::BaseType::Npc)
        for (const auto& p : ash::esm::resolveNpc(db, o).parts) {
            NifFile nif;
            if (seen.count("root " + p.model) || !a.load(ash::vfs::FileSystem::normalize("meshes/" + p.model), nif)) continue;
            seen["root " + p.model] = true;
            const auto* r = nif.roots().empty() ? nullptr : dynamic_cast<const NiAVObject*>(nif.block(nif.roots()[0]));
            const Mat3 one{1, 0, 0, 0, 1, 0, 0, 0, 1};
            if (r && (r->translation != Vec3{} || r->rotation != one || r->scale != 1)) ++moved;
        }
    std::printf("    %zu people, %zu head and part files, %zu heads without a face, %zu parts with a root of their own\n", people, seen.size(), without, moved);
    CHECK(people > 2000);
    CHECK_EQ(without, size_t(0));
}

// Soft joints and rounder bodies (ash/nif/Joints.h, Flesh.h) on everybody the game has: where two pieces met and went together they still do.
#include "ash/nif/Flesh.h"
#include "ash/nif/Joints.h"
TEST(bodies_open_nowhere) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    using namespace ash::nif;
    std::string err;
    ash::esm::WorldDatabase all;
    CHECK(all.addFile(ashtest::dataDir() + "/Morrowind.esm", err));
    ash::bsa::ArchiveSet set;
    for (const char* n : {"Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"}) set.add(ashtest::dataDir() + "/" + n, err);
    const auto load = [&](const std::string& model, NifFile& nif) { std::vector<uint8_t> b; NifError e; return set.read("meshes/" + model, b, err) && nif.parse(b.data(), b.size(), e); };
    size_t bodies = 0, torn = 0, people = 0;
    std::set<std::string> seen;
    for (const auto& [key, who] : all.baseObjects()) {
        if (!who.actor) continue;
        SkinnedModelBuilder builder;
        const bool person = who.type == ash::esm::BaseType::Npc;
        NifFile bones;
        if (person) {
            if (++people % 12) continue;  // a twelfth of them
            const ash::esm::NpcLook look = ash::esm::resolveNpc(all, who);
            if (!load(look.skeleton, bones)) continue;
            builder.setSkeleton(bones, look.skeleton);
            for (const auto& part : look.parts) {
                NifFile nif;
                SkinnedModelBuilder::AddOptions o;
                o.attachBone = part.node; o.mirrorX = part.left; o.shapePrefix = std::string("Tri ") + part.node;
                if (load(part.model, nif)) builder.addMeshes(nif, o, part.model);
            }
        } else {
            if (!seen.insert(who.model).second || !load(who.model, bones)) continue;
            builder.setSkeleton(bones, who.model);
            builder.addMeshes(bones, {}, who.model);
        }
        SkinnedModel m = builder.build();
        const SkinnedModel was = m;
        softenJoints(m);
        struct Corner { const VertexWeights *before, *after; };
        std::map<std::array<int, 3>, std::vector<Corner>> places;
        for (size_t i = 0; i < m.parts.size(); ++i)
            for (size_t v = 0; v < m.parts[i].mesh.positions.size(); ++v) {
                const Vec3& p = m.parts[i].mesh.positions[v];
                places[{int(std::lround(p[0] * 32)), int(std::lround(p[1] * 32)), int(std::lround(p[2] * 32))}].push_back({&was.parts[i].weights[v], &m.parts[i].weights[v]});
            }
        const auto apart = [](const VertexWeights& a, const VertexWeights& b) { float d = 0; for (const auto& [k, w] : a) { float o = 0; for (const auto& [l, x] : b) if (k == l) o += x; d += std::abs(w - o); } return d; };
        size_t open = 0;
        for (const auto& [k, c] : places) for (size_t j = 1; j < c.size(); ++j) open += apart(*c[0].before, *c[j].before) < 0.02f && apart(*c[0].after, *c[j].after) > 0.05f;
        ++bodies;
        if (open && ++torn < 8) std::printf("    opens: %s, %zu places\n", key.c_str(), open);
        CHECK(!roundFlesh(m) || m.parts.size() == was.parts.size());
        for (const ModelPart& p : m.parts) for (const Vec3& v : p.mesh.positions) if (!(std::abs(v[0]) < 2000 && std::abs(v[1]) < 2000 && std::abs(v[2]) < 2000)) { CHECK(false); break; }
    }
    std::printf("    %zu bodies, %zu open somewhere\n", bodies, torn);
    CHECK(bodies > 250);
    CHECK_EQ(torn, size_t(0));
}

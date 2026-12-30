#include "ash/esm/WorldRecords.h"

#include <cmath>
#include <cstring>

namespace ash::esm {

namespace {
constexpr FourCC T(const char (&s)[5]) { return fourcc(s); }
}

const char* baseTypeName(BaseType t) {
    switch (t) {
        case BaseType::Static: return "Static";
        case BaseType::Activator: return "Activator";
        case BaseType::Door: return "Door";
        case BaseType::Light: return "Light";
        case BaseType::Container: return "Container";
        case BaseType::Misc: return "Misc";
        case BaseType::Weapon: return "Weapon";
        case BaseType::Armor: return "Armor";
        case BaseType::Clothing: return "Clothing";
        case BaseType::Book: return "Book";
        case BaseType::Potion: return "Potion";
        case BaseType::Ingredient: return "Ingredient";
        case BaseType::Apparatus: return "Apparatus";
        case BaseType::Lockpick: return "Lockpick";
        case BaseType::Probe: return "Probe";
        case BaseType::RepairItem: return "RepairItem";
        case BaseType::Npc: return "Npc";
        case BaseType::Creature: return "Creature";
        case BaseType::LeveledCreature: return "LeveledCreature";
        case BaseType::LeveledItem: return "LeveledItem";
        case BaseType::BodyPart: return "BodyPart";
        default: return "Unknown";
    }
}

std::optional<BaseType> baseTypeForTag(FourCC tag) {
    switch (tag) {
        case T("STAT"): return BaseType::Static;
        case T("ACTI"): return BaseType::Activator;
        case T("DOOR"): return BaseType::Door;
        case T("LIGH"): return BaseType::Light;
        case T("CONT"): return BaseType::Container;
        case T("MISC"): return BaseType::Misc;
        case T("WEAP"): return BaseType::Weapon;
        case T("ARMO"): return BaseType::Armor;
        case T("CLOT"): return BaseType::Clothing;
        case T("BOOK"): return BaseType::Book;
        case T("ALCH"): return BaseType::Potion;
        case T("INGR"): return BaseType::Ingredient;
        case T("APPA"): return BaseType::Apparatus;
        case T("LOCK"): return BaseType::Lockpick;
        case T("PROB"): return BaseType::Probe;
        case T("REPA"): return BaseType::RepairItem;
        case T("NPC_"): return BaseType::Npc;
        case T("CREA"): return BaseType::Creature;
        case T("LEVC"): return BaseType::LeveledCreature;
        case T("LEVI"): return BaseType::LeveledItem;
        case T("BODY"): return BaseType::BodyPart;
        default: return std::nullopt;
    }
}

bool isItemType(BaseType t) {
    switch (t) {
        case BaseType::Misc: case BaseType::Weapon: case BaseType::Armor: case BaseType::Clothing:
        case BaseType::Book: case BaseType::Potion: case BaseType::Ingredient: case BaseType::Apparatus:
        case BaseType::Lockpick: case BaseType::Probe: case BaseType::RepairItem: case BaseType::Light:
            return true;
        default: return false;
    }
}

bool decodeMagicEffect(const Subrecord& s, MagicEffect& out) {
    if (s.data.size() < 24) return false;
    out = {};
    s.read(out.effect, 0);
    s.read(out.skill, 2);
    s.read(out.attribute, 3);
    s.read(out.range, 4);
    s.read(out.area, 8);
    s.read(out.duration, 12);
    s.read(out.magnitudeMin, 16);
    s.read(out.magnitudeMax, 20);
    return true;
}

namespace {

// NPCO (NPC_, CREA, CONT): i32 count, then a 32-byte NUL-padded ID.
std::pair<int32_t, std::string> decodeNpco(const Subrecord& s) {
    int32_t count = s.get<int32_t>(0);
    std::string id(reinterpret_cast<const char*>(s.data.data()) + 4, s.data.size() - 4);
    return {count, id.substr(0, id.find('\0'))};
}

// Item stat subrecords (spec §4.16). Called for every subrecord of an item record.
void decodeItemSubrecord(BaseObject& out, const Subrecord& s) {
    if (!out.item) out.item.emplace();
    ItemData& it = *out.item;
    const BaseType t = out.type;
    const size_t n = s.data.size();
    switch (s.tag) {
        case T("ENAM"):
            if (t == BaseType::Potion) {
                MagicEffect e;
                if (decodeMagicEffect(s, e)) out.potion->effects.push_back(e);
            } else {
                it.enchantment = s.str();
            }
            break;
        case T("TEXT"):
            if (t == BaseType::Book) out.book->text = s.str();
            else if (t == BaseType::Potion) out.icon = s.str();  // ALCH carries its icon in TEXT, not ITEX (O)
            break;
        case T("LHDT"):
            if (n >= 8) { s.read(it.weight, 0); s.read(it.value, 4); }
            break;
        case T("MCDT"):
            if (n >= 12) { s.read(it.weight, 0); s.read(it.value, 4); s.read(out.misc->flags, 8); }
            break;
        case T("WPDT"):
            if (n >= 32) {
                WeaponData& w = *out.weapon;
                s.read(it.weight, 0);
                s.read(it.value, 4);
                s.read(w.type, 8);
                it.health = s.get<uint16_t>(10);
                s.read(w.speed, 12);
                s.read(w.reach, 16);
                it.enchantPoints = s.get<uint16_t>(20);
                for (int i = 0; i < 2; ++i) {
                    w.chop[i] = s.data[size_t(22 + i)];
                    w.slash[i] = s.data[size_t(24 + i)];
                    w.thrust[i] = s.data[size_t(26 + i)];
                }
                s.read(w.flags, 28);
            }
            break;
        case T("AODT"):
            if (n >= 24) {
                s.read(it.weight, 4);
                s.read(it.value, 8);
                s.read(it.health, 12);
                s.read(it.enchantPoints, 16);
                s.read(out.wearable->armorRating, 20);
            }
            break;
        case T("CTDT"):
            if (n >= 12) {
                s.read(it.weight, 4);
                it.value = s.get<uint16_t>(8);
                it.enchantPoints = s.get<uint16_t>(10);
            }
            break;
        case T("BKDT"):
            if (n >= 20) {
                s.read(it.weight, 0);
                s.read(it.value, 4);
                out.book->scroll = s.get<int32_t>(8) != 0;
                s.read(out.book->skill, 12);
                s.read(it.enchantPoints, 16);
            }
            break;
        case T("ALDT"):
            if (n >= 12) {
                s.read(it.weight, 0);
                s.read(it.value, 4);
                out.potion->autoCalc = s.get<int32_t>(8) != 0;
            }
            break;
        case T("IRDT"):
            if (n >= 56) {
                s.read(it.weight, 0);
                s.read(it.value, 4);
                for (size_t i = 0; i < 4; ++i) {
                    s.read(out.ingredient->effects[i], 8 + 4 * i);
                    s.read(out.ingredient->skills[i], 24 + 4 * i);
                    s.read(out.ingredient->attributes[i], 40 + 4 * i);
                }
            }
            break;
        case T("AADT"):
            if (n >= 16) {
                int32_t type = 0;
                s.read(type, 0);
                out.apparatusType = type;
                s.read(it.quality, 4);
                s.read(it.weight, 8);
                s.read(it.value, 12);
            }
            break;
        case T("LKDT"): case T("PBDT"):  // weight, value, quality, uses
            if (n >= 16) { s.read(it.weight, 0); s.read(it.value, 4); s.read(it.quality, 8); s.read(it.uses, 12); }
            break;
        case T("RIDT"):  // weight, value, uses, quality: the last two swapped relative to LKDT/PBDT (O)
            if (n >= 16) { s.read(it.weight, 0); s.read(it.value, 4); s.read(it.uses, 8); s.read(it.quality, 12); }
            break;
        default: break;
    }
}

}  // namespace

bool decodeBaseObject(const Record& r, BaseObject& out) {
    auto type = baseTypeForTag(r.tag);
    if (!type) return false;
    out = {};
    out.type = *type;
    out.tag = r.tag;
    out.recordFlags = r.flags;
    switch (out.type) {
        case BaseType::Weapon: out.weapon.emplace(); break;
        case BaseType::Book: out.book.emplace(); break;
        case BaseType::Potion: out.potion.emplace(); break;
        case BaseType::Ingredient: out.ingredient.emplace(); break;
        case BaseType::Misc: out.misc.emplace(); break;
        case BaseType::Container: out.container.emplace(); break;
        case BaseType::Clothing: case BaseType::Armor: out.wearable.emplace(); break;
        default: break;
    }
    if (isItemType(out.type)) out.item.emplace();
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("MODL"): out.model = s.str(); break;
            case T("FNAM"):
                // NPC_/CREA/BODY use FNAM for the display name too; LEVC/LEVI do not have it.
                out.name = s.str();
                break;
            case T("SCRI"): out.script = s.str(); break;
            case T("ITEX"): out.icon = s.str(); break;
            case T("SNAM"):
                if (out.type == BaseType::Door || out.type == BaseType::Light) out.sound = s.str();
                break;
            case T("ANAM"):
                if (out.type == BaseType::Door) out.closeSound = s.str();
                break;
            case T("LHDT"):
                if (out.type == BaseType::Light && s.data.size() >= 24) {
                    LightData l;
                    s.read(l.weight, 0);
                    s.read(l.value, 4);
                    s.read(l.time, 8);
                    s.read(l.radius, 12);
                    l.r = s.data[16];
                    l.g = s.data[17];
                    l.b = s.data[18];
                    l.a = s.data[19];
                    s.read(l.flags, 20);
                    out.light = l;
                }
                break;
            default: break;
        }
        // Actor, body part, wearable and leveled-list subrecords (spec §4.1-§4.4).
        const BaseType t = out.type;
        if (isItemType(t)) decodeItemSubrecord(out, s);
        if (t == BaseType::Container) {
            ContainerData& c = *out.container;
            switch (s.tag) {
                case T("CNDT"): s.read(c.capacity); break;
                case T("FLAG"): s.read(c.flags); break;
                case T("NPCO"): if (s.data.size() >= 4) c.contents.push_back(decodeNpco(s)); break;
                default: break;
            }
        }
        if (t == BaseType::Npc || t == BaseType::Creature) {
            if (!out.actor) out.actor.emplace();
            ActorData& a = *out.actor;
            switch (s.tag) {
                case T("RNAM"): a.race = s.str(); break;
                case T("BNAM"): a.head = s.str(); break;
                case T("KNAM"): a.hair = s.str(); break;
                case T("CNAM"): a.cls = s.str(); break;
                case T("FLAG"): s.read(a.flags); break;
                case T("XSCL"): s.read(a.scale); break;
                case T("ANAM"): if (t == BaseType::Npc) a.faction = s.str(); break;
                case T("NPDT"):
                    if (t == BaseType::Npc) {
                        NpcStats& st = a.stats;
                        st = {};
                        st.size = uint8_t(s.data.size());
                        if (s.data.size() == 12) {
                            st.autoCalc = true;
                            s.read(st.level, 0);
                            st.disposition = s.data[2];
                            st.reputation = s.data[3];
                            st.rank = s.data[4];
                            s.read(st.gold, 8);
                        } else if (s.data.size() == 52) {
                            s.read(st.level, 0);
                            std::memcpy(st.attributes, s.data.data() + 2, 8);
                            std::memcpy(st.skills, s.data.data() + 10, 27);
                            s.read(st.health, 38);
                            s.read(st.magicka, 40);
                            s.read(st.fatigue, 42);
                            st.disposition = s.data[44];
                            st.reputation = s.data[45];
                            st.rank = s.data[46];
                            s.read(st.gold, 48);
                        }
                    } else if (s.data.size() >= 96) {
                        CreatureStats& c = a.creature.emplace();
                        int32_t v[24];
                        std::memcpy(v, s.data.data(), sizeof v);
                        c.type = v[0];
                        c.level = v[1];
                        for (int i = 0; i < 8; ++i) c.attributes[i] = v[2 + i];
                        c.health = v[10];
                        c.magicka = v[11];
                        c.fatigue = v[12];
                        c.soul = v[13];
                        c.combat = v[14];
                        c.magic = v[15];
                        c.stealth = v[16];
                        for (int i = 0; i < 3; ++i) {
                            c.attacks[i][0] = v[17 + 2 * i];
                            c.attacks[i][1] = v[18 + 2 * i];
                        }
                        c.gold = v[23];
                    }
                    break;
                case T("AIDT"):  // spec §4.1.2
                    if (s.data.size() >= 12) {
                        a.ai.hello = s.data[0];
                        a.ai.fight = s.data[2];
                        a.ai.flee = s.data[3];
                        a.ai.alarm = s.data[4];
                        s.read(a.ai.services, 8);
                    }
                    break;
                case T("DODT"):
                    if (s.data.size() >= 24) {
                        DoorDestination d;
                        for (size_t k = 0; k < 3; ++k) {
                            d.pos[k] = s.get<float>(4 * k);
                            d.rot[k] = s.get<float>(12 + 4 * k);
                        }
                        a.travel.push_back(d);
                    }
                    break;
                case T("DNAM"):
                    if (!a.travel.empty()) a.travel.back().cell = s.str();
                    break;
                case T("AI_T"):
                case T("AI_F"):
                case T("AI_E"):
                    if (s.tag == T("AI_T") && s.data.size() >= 12) a.round.push_back({s.get<float>(0), s.get<float>(4), s.get<float>(8)});
                    if (!a.wanders && !a.package && s.data.size() >= 12) {
                        a.package = s.tag == T("AI_T") ? 'T' : s.tag == T("AI_F") ? 'F' : 'E';
                        for (int i = 0; i < 3; ++i) a.packageTo[size_t(i)] = s.get<float>(size_t(i) * 4);
                        if (a.package != 'T' && s.data.size() >= 46) {
                            a.packageHours = s.get<int16_t>(12);
                            const char* id = reinterpret_cast<const char*>(s.data.data()) + 14;
                            a.packageWho.assign(id, strnlen(id, 32));
                        }
                    }
                    break;
                case T("AI_W"):
                    if (!a.wanders && s.data.size() >= 13) {
                        a.wanders = true;
                        a.wanderDistance = s.get<int16_t>(0);
                        a.wanderDuration = s.get<int16_t>(2);
                        for (int i = 0; i < 8; ++i) a.idleChances[i] = s.data[size_t(5 + i)];
                    }
                    break;
                case T("NPCO"): if (s.data.size() >= 4) a.inventory.push_back(decodeNpco(s)); break;
                case T("NPCS"): {  // spell, power or disease known: 32-byte NUL-padded id (NPC_ and CREA; O)
                    std::string id(reinterpret_cast<const char*>(s.data.data()), s.data.size());
                    a.spells.push_back(id.substr(0, id.find('\0')));
                    break;
                }
                default: break;
            }
        } else if (t == BaseType::BodyPart) {
            if (!out.body) out.body.emplace();
            if (s.tag == T("BYDT") && s.data.size() >= 4) {
                out.body->part = s.data[0];
                out.body->vampire = s.data[1];
                out.body->flags = s.data[2];
                out.body->type = s.data[3];
            } else if (s.tag == T("FNAM")) {
                out.body->race = s.str();
            }
        } else if (t == BaseType::Clothing || t == BaseType::Armor) {
            if (!out.wearable) out.wearable.emplace();
            WearableData& w = *out.wearable;
            w.armor = t == BaseType::Armor;
            switch (s.tag) {
                case T("CTDT"): case T("AODT"):
                    s.read(w.type);
                    if (s.data.size() >= 8) s.read(w.weight, 4);
                    break;
                case T("INDX"):
                    w.parts.emplace_back();
                    w.parts.back().slot = s.data.empty() ? 0 : s.data[0];
                    break;
                case T("BNAM"): if (!w.parts.empty()) w.parts.back().male = s.str(); break;
                case T("CNAM"): if (!w.parts.empty()) w.parts.back().female = s.str(); break;
                default: break;
            }
        } else if (t == BaseType::LeveledCreature || t == BaseType::LeveledItem) {
            if (!out.leveled) out.leveled.emplace();
            LeveledData& l = *out.leveled;
            switch (s.tag) {
                case T("DATA"): s.read(l.flags); break;
                case T("NNAM"): l.chanceNone = s.data.empty() ? 0 : s.data[0]; break;
                case T("CNAM"): case T("INAM"): l.entries.push_back({std::string(s.str()), 0}); break;
                case T("INTV"): if (!l.entries.empty()) s.read(l.entries.back().level); break;
                default: break;
            }
        }
    }
    return !out.id.empty();
}

bool decodeRace(const Record& r, RaceData& out) {
    if (r.tag != T("RACE")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.name = s.str(); break;
            case T("RADT"):
                if (s.data.size() >= 140) {
                    s.read(out.height[0], 120);
                    s.read(out.height[1], 124);
                    s.read(out.weight[0], 128);
                    s.read(out.weight[1], 132);
                    s.read(out.flags, 136);
                    for (size_t i = 0; i < 7; ++i) {
                        const int32_t skill = s.get<int32_t>(i * 8), bonus = s.get<int32_t>(i * 8 + 4);
                        if (skill >= 0) out.skillBonuses.emplace_back(skill, bonus);
                    }
                    for (size_t a = 0; a < 8; ++a) {
                        s.read(out.attributes[a][0], 56 + a * 8);
                        s.read(out.attributes[a][1], 60 + a * 8);
                    }
                }
                break;
            case T("DESC"): out.description = s.str(); break;
            case T("NPCS"): out.spells.emplace_back(s.str()); break;
            default: break;
        }
    }
    return !out.id.empty();
}



bool decodeFaction(const Record& r, FactionData& out) {
    if (r.tag != T("FACT")) return false;
    out = {};
    FactionRank rows[10];
    bool haveFadt = false;
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.name = s.str(); break;
            case T("RNAM"):
                if (out.ranks.size() < 10) out.ranks.push_back({std::string(s.str())});
                break;
            case T("FADT"):
                if (s.data.size() >= 240) {
                    haveFadt = true;
                    s.read(out.attributes[0], 0);
                    s.read(out.attributes[1], 4);
                    for (size_t i = 0; i < 10; ++i) {
                        const size_t o = 8 + i * 20;
                        s.read(rows[i].attribute[0], o);
                        s.read(rows[i].attribute[1], o + 4);
                        s.read(rows[i].skill[0], o + 8);
                        s.read(rows[i].skill[1], o + 12);
                        s.read(rows[i].reputation, o + 16);
                    }
                    for (size_t i = 0; i < 7; ++i) s.read(out.skills[i], 208 + i * 4);
                    s.read(out.flags, 236);
                }
                break;
            case T("ANAM"): out.reactions.push_back({std::string(s.str()), 0}); break;
            case T("INTV"): if (!out.reactions.empty()) s.read(out.reactions.back().reaction); break;
            default: break;
        }
    }
    if (haveFadt)
        for (size_t i = 0; i < out.ranks.size(); ++i) {
            std::string name = std::move(out.ranks[i].name);
            out.ranks[i] = rows[i];
            out.ranks[i].name = std::move(name);
        }
    return !out.id.empty();
}

bool decodeClass(const Record& r, ClassData& out) {
    if (r.tag != T("CLAS")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.name = s.str(); break;
            case T("DESC"): out.description = s.str(); break;
            case T("CLDT"):
                if (s.data.size() >= 60) {
                    s.read(out.attributes[0], 0);
                    s.read(out.attributes[1], 4);
                    s.read(out.specialization, 8);
                    for (size_t i = 0; i < 10; ++i) s.read(out.skills[i], 12 + i * 4);
                    s.read(out.playable, 52);
                    s.read(out.services, 56);
                }
                break;
            default: break;
        }
    }
    return !out.id.empty();
}
std::vector<int32_t> ClassData::majorSkills() const {
    std::vector<int32_t> v;
    for (size_t i = 1; i < 10; i += 2) v.push_back(skills[i]);
    return v;
}
std::vector<int32_t> ClassData::minorSkills() const {
    std::vector<int32_t> v;
    for (size_t i = 0; i < 10; i += 2) v.push_back(skills[i]);
    return v;
}

bool decodeBirthsign(const Record& r, BirthsignData& out) {
    if (r.tag != T("BSGN")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.name = s.str(); break;
            case T("TNAM"): out.texture = s.str(); break;
            case T("DESC"): out.description = s.str(); break;
            case T("NPCS"): out.spells.emplace_back(s.str()); break;
            default: break;
        }
    }
    return !out.id.empty();
}

bool decodeMagicEffectData(const Record& r, MagicEffectData& out) {
    if (r.tag != T("MGEF")) return false;
    out = {};
    bool haveIndex = false;
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("INDX"): haveIndex = s.read(out.index, 0); break;
            case T("MEDT"):
                if (s.data.size() >= 36) {
                    s.read(out.school, 0);
                    s.read(out.baseCost, 4);
                    s.read(out.flags, 8);
                    s.read(out.red, 12);
                    s.read(out.green, 16);
                    s.read(out.blue, 20);
                    s.read(out.speed, 24);
                    s.read(out.size, 28);
                    s.read(out.sizeCap, 32);
                }
                break;
            case T("PTEX"): out.particles = s.str(); break;
            case T("CVFX"): out.castLook = s.str(); break;
            case T("BVFX"): out.boltLook = s.str(); break;
            case T("HVFX"): out.hitLook = s.str(); break;
            case T("AVFX"): out.areaLook = s.str(); break;
            case T("CSND"): out.castSound = s.str(); break;
            case T("BSND"): out.boltSound = s.str(); break;
            case T("HSND"): out.hitSound = s.str(); break;
            case T("ASND"): out.areaSound = s.str(); break;
            case T("ITEX"): out.icon = s.str(); break;
            case T("DESC"): out.description = s.str(); break;
            default: break;
        }
    }
    return haveIndex;
}

bool decodeSkill(const Record& r, SkillData& out) {
    if (r.tag != T("SKIL")) return false;
    out = {};
    bool haveIndex = false;
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("INDX"): haveIndex = s.read(out.index, 0); break;
            case T("SKDT"):
                if (s.data.size() >= 24) {
                    s.read(out.attribute, 0);
                    s.read(out.specialization, 4);
                    for (size_t i = 0; i < 4; ++i) s.read(out.useValues[i], 8 + i * 4);
                }
                break;
            case T("DESC"): out.description = s.str(); break;
            default: break;
        }
    }
    return haveIndex && out.index >= 0;
}

bool decodeSound(const Record& r, SoundData& out) {
    if (r.tag != T("SOUN")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.file = s.str(); break;
            case T("DATA"):
                if (s.data.size() >= 3) {
                    out.volume = s.data[0];
                    out.minRange = s.data[1];
                    out.maxRange = s.data[2];
                }
                break;
            default: break;
        }
    }
    return !out.id.empty();
}

bool decodeSoundGen(const Record& r, SoundGenData& out) {
    if (r.tag != T("SNDG")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("DATA"): if (s.data.size() >= 4) s.read(out.type, 0); break;
            case T("CNAM"): out.creature = s.str(); break;
            case T("SNAM"): out.sound = s.str(); break;
            default: break;
        }
    }
    return !out.id.empty();
}

bool decodeCell(const Record& r, Cell& out, EsmError& err) {
    out = {};
    if (r.tag != T("CELL")) {
        err = {"not a CELL record", r.fileOffset};
        return false;
    }
    bool inRefs = false;     // seen the first FRMR
    bool afterNam0 = false;  // references after NAM0 are temporary (I)
    CellRef* cur = nullptr;
    std::optional<CellRef::Moved> moving;  // said of the reference that comes next
    for (const Subrecord& s : r.subrecords()) {
        if (s.tag == T("MVRF")) {
            inRefs = true;
            moving.emplace();
            cur = nullptr;
            continue;
        }
        if (moving && !cur && (s.tag == T("CNAM") || s.tag == T("CNDT"))) {
            if (s.tag == T("CNAM")) moving->interior = s.str();
            else s.read(moving->gridX, 0), s.read(moving->gridY, 4);
            continue;
        }
        if (s.tag == T("FRMR")) {
            inRefs = true;
            out.refs.emplace_back();
            cur = &out.refs.back();
            s.read(cur->refNum);
            cur->persistent = !afterNam0;
            cur->movedTo = std::move(moving);
            moving.reset();
            continue;
        }
        if (s.tag == T("NAM0")) {
            uint32_t v = 0;
            s.read(v);
            out.temporaryRefCount = v;
            afterNam0 = true;
            cur = nullptr;  // NAM0 terminates the previous reference group
            continue;
        }
        if (!inRefs) {
            switch (s.tag) {
                case T("NAME"): out.name = s.str(); break;
                case T("DATA"):
                    s.read(out.flags, 0);
                    s.read(out.gridX, 4);
                    s.read(out.gridY, 8);
                    break;
                case T("RGNN"): out.region = s.str(); break;
                case T("NAM5"): out.mapColor = s.get<uint32_t>(); break;
                case T("WHGT"): out.waterHeight = s.get<float>(); break;
                case T("INTV"): out.waterHeight = float(s.get<int32_t>()); break;
                case T("AMBI"): {
                    CellAmbient a;
                    s.read(a.ambient, 0);
                    s.read(a.sunlight, 4);
                    s.read(a.fog, 8);
                    s.read(a.fogDensity, 12);
                    out.ambient = a;
                    break;
                }
                default: break;  // unknown header subrecords are ignored
            }
            continue;
        }
        if (!cur) {
            err = {"reference subrecord " + fourccToString(s.tag) + " outside a reference group in cell '" +
                       out.name + "'",
                   s.fileOffset};
            return false;
        }
        switch (s.tag) {
            case T("NAME"): cur->baseId = s.str(); break;
            case T("XSCL"): cur->scale = s.get<float>(0, 1.0f); break;
            case T("DELE"): cur->deleted = true; break;
            case T("ANAM"): cur->owner = s.str(); break;
            case T("BNAM"): cur->ownerGlobal = s.str(); break;
            case T("CNAM"): cur->faction = s.str(); break;
            case T("INDX"): cur->factionRank = s.get<int32_t>(); break;
            case T("XSOL"): cur->soul = s.str(); break;
            case T("XCHG"): cur->charge = s.get<float>(); break;
            case T("INTV"): cur->health = s.get<int32_t>(); break;
            case T("NAM9"): cur->count = s.get<int32_t>(); break;
            case T("DODT"): {
                DoorDestination d;
                for (int i = 0; i < 3; ++i) {
                    s.read(d.pos[i], 4 * i);
                    s.read(d.rot[i], 12 + 4 * i);
                }
                if (cur->door) d.cell = cur->door->cell;
                cur->door = d;
                break;
            }
            case T("DNAM"):
                if (!cur->door) cur->door = DoorDestination{};
                cur->door->cell = s.str();
                break;
            case T("FLTV"): cur->lockLevel = s.get<int32_t>(); break;
            case T("KNAM"): cur->key = s.str(); break;
            case T("TNAM"): cur->trap = s.str(); break;
            case T("UNAM"): cur->unam = s.get<uint8_t>(); break;
            case T("DATA"):
                for (int i = 0; i < 3; ++i) {
                    s.read(cur->pos[i], 4 * i);
                    s.read(cur->rot[i], 12 + 4 * i);
                }
                break;
            default:
                cur->unknown.push_back({s.tag, std::vector<uint8_t>(s.data.begin(), s.data.end())});
                break;
        }
    }
    return true;
}

bool decodeLand(const Record& r, Land& out, EsmError& err) {
    out = Land{};
    if (r.tag != T("LAND")) {
        err = {"not a LAND record", r.fileOffset};
        return false;
    }
    constexpr size_t kN = size_t(kLandVerts) * kLandVerts;
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("INTV"):
                s.read(out.gridX, 0);
                s.read(out.gridY, 4);
                break;
            case T("DATA"): s.read(out.dataFlags); break;
            case T("VHGT"):
                if (s.data.size() < 4 + kN) {
                    err = {"VHGT too small", s.fileOffset};
                    return false;
                }
                s.read(out.heightBase, 0);
                std::memcpy(out.heightDeltas.data(), s.data.data() + 4, kN);
                out.hasHeights = true;
                break;
            case T("VNML"):
                if (s.data.size() >= kN * 3) {
                    std::memcpy(out.normals.data(), s.data.data(), kN * 3);
                    out.hasNormals = true;
                }
                break;
            case T("VCLR"):
                if (s.data.size() >= kN * 3) {
                    std::memcpy(out.colors.data(), s.data.data(), kN * 3);
                    out.hasColors = true;
                }
                break;
            case T("VTEX"):
                if (s.data.size() >= out.textures.size() * 2) {
                    std::memcpy(out.textures.data(), s.data.data(), out.textures.size() * 2);
                    out.hasTextures = true;
                }
                break;
            case T("WNAM"):
                if (s.data.size() >= out.wnam.size()) {
                    std::memcpy(out.wnam.data(), s.data.data(), out.wnam.size());
                    out.hasWnam = true;
                }
                break;
            default: break;
        }
    }
    return true;
}

std::array<float, kLandVerts * kLandVerts> accumulateHeights(const Land& land) {
    std::array<float, kLandVerts * kLandVerts> h{};
    float rowStart = land.heightBase;
    for (int y = 0; y < kLandVerts; ++y) {
        rowStart += float(land.heightDeltas[size_t(y) * kLandVerts]);
        float v = rowStart;
        h[size_t(y) * kLandVerts] = v;
        for (int x = 1; x < kLandVerts; ++x) {
            v += float(land.heightDeltas[size_t(y) * kLandVerts + x]);
            h[size_t(y) * kLandVerts + x] = v;
        }
    }
    return h;
}

bool decodeLandTexture(const Record& r, LandTexture& out) {
    if (r.tag != T("LTEX")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        if (s.tag == T("NAME")) out.id = s.str();
        else if (s.tag == T("INTV")) s.read(out.index);
        else if (s.tag == T("DATA")) out.texture = s.str();
    }
    return true;
}

bool decodeRegion(const Record& r, Region& out) {
    if (r.tag != T("REGN")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.name = s.str(); break;
            case T("WEAT"): out.weatherChances.assign(s.data.begin(), s.data.end()); break;
            case T("BNAM"): out.sleepCreature = s.str(); break;
            case T("CNAM"): s.read(out.mapColor); break;
            case T("SNAM"):
                if (s.data.size() >= 33) {
                    Subrecord name = s;
                    name.data = s.data.subspan(0, 32);
                    out.sounds.push_back({std::string(name.str()), s.data[32]});
                }
                break;
            default: break;
        }
    }
    return true;
}

}  // namespace ash::esm

namespace ash::esm {

uint16_t landTextureAt(const Land& land, int x, int y) {
    int i = ((y / 4) * 4 + (x / 4)) * 16 + (y % 4) * 4 + (x % 4);
    return land.textures[size_t(i)];
}

std::array<float, 9> refRotationMatrix(const std::array<float, 3>& rot) {
    auto axis = [](int a, double ang) {
        double c = std::cos(ang), s = std::sin(ang);
        std::array<double, 9> m{};
        if (a == 0) m = {1, 0, 0, 0, c, -s, 0, s, c};
        else if (a == 1) m = {c, 0, s, 0, 1, 0, -s, 0, c};
        else m = {c, -s, 0, s, c, 0, 0, 0, 1};
        return m;
    };
    auto mul = [](const std::array<double, 9>& a, const std::array<double, 9>& b) {
        std::array<double, 9> r{};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                for (int k = 0; k < 3; ++k) r[size_t(i * 3 + j)] += a[size_t(i * 3 + k)] * b[size_t(k * 3 + j)];
        return r;
    };
    auto m = mul(mul(axis(0, -rot[0]), axis(1, -rot[1])), axis(2, -rot[2]));
    std::array<float, 9> out{};
    for (size_t i = 0; i < 9; ++i) out[i] = float(m[i]);
    return out;
}

}  // namespace ash::esm

namespace ash::esm {

bool decodeEnchantment(const Record& r, EnchantmentData& out) {
    if (r.tag != T("ENCH")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("ENDT"):
                if (s.data.size() >= 16) {
                    s.read(out.type, 0);
                    s.read(out.cost, 4);
                    s.read(out.charge, 8);
                    s.read(out.flags, 12);
                }
                break;
            case T("ENAM"): {
                MagicEffect e;
                if (decodeMagicEffect(s, e)) out.effects.push_back(e);
                break;
            }
            default: break;
        }
    }
    return !out.id.empty();
}

bool decodeSpell(const Record& r, SpellData& out) {
    if (r.tag != T("SPEL")) return false;
    out = {};
    for (const Subrecord& s : r.subrecords()) {
        switch (s.tag) {
            case T("NAME"): out.id = s.str(); break;
            case T("FNAM"): out.name = s.str(); break;
            case T("SPDT"):
                if (s.data.size() >= 12) {
                    s.read(out.type, 0);
                    s.read(out.cost, 4);
                    s.read(out.flags, 8);
                }
                break;
            case T("ENAM"): {
                MagicEffect e;
                if (decodeMagicEffect(s, e)) out.effects.push_back(e);
                break;
            }
            default: break;
        }
    }
    return !out.id.empty();
}

}  // namespace ash::esm

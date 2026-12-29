#include "ash/magic/Making.h"
#include "ash/magic/Alchemy.h"
#include "ash/magic/Magic.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ash::magic {
namespace {

// effect,skill,attribute,range,area,duration,magnitude; and, where it differs, the greatest magnitude after the least
std::string writeEffects(const std::vector<esm::MagicEffect>& effects) {
    std::string out;
    for (const esm::MagicEffect& e : effects) {
        char part[128];
        std::snprintf(part, sizeof part, "%d,%d,%d,%d,%d,%d,%d;", int(e.effect), int(e.skill), int(e.attribute),
                      int(e.range), int(e.area), int(e.duration), int(e.magnitudeMin));
        out += part;
        if (e.magnitudeMax > e.magnitudeMin) {
            out.back() = ',';
            out += std::to_string(int(e.magnitudeMax)) + ";";
        }
    }
    return out;
}

std::string writeName(std::string_view name) {
    static const char* const digit = "0123456789abcdef";
    std::string out;
    if (!name.empty()) out = "~";
    for (const char c : name) { out += digit[uint8_t(c) >> 4]; out += digit[uint8_t(c) & 15]; }
    return out;
}

// Reads count numbers, each followed by a comma but the last by a semicolon.
bool readNumbers(const char*& p, long* v, int count) {
    for (int i = 0; i < count; ++i) {
        char* end = nullptr;
        v[i] = std::strtol(p, &end, 10);
        if (end == p || *end != (i < count - 1 ? ',' : ';')) return false;
        p = end + 1;
    }
    return true;
}

bool readEffects(const char* p, std::vector<esm::MagicEffect>& out) {
    out.clear();
    while (*p && *p != '~') {
        long v[8];
        int n = 1;
        for (const char* q = p; *q && *q != ';'; ++q) n += *q == ',';
        if ((n != 7 && n != 8) || !readNumbers(p, v, n)) return false;
        esm::MagicEffect e;
        e.effect = int16_t(v[0]);
        e.skill = int8_t(v[1]);
        e.attribute = int8_t(v[2]);
        e.range = int32_t(v[3]);
        e.area = int32_t(v[4]);
        e.duration = int32_t(v[5]);
        e.magnitudeMin = int32_t(v[6]);
        e.magnitudeMax = n == 8 ? int32_t(v[7]) : e.magnitudeMin;
        out.push_back(e);
    }
    return !out.empty() && out.size() <= 8;
}

}  // namespace

std::string nameSuffix(std::string_view name) { return writeName(name); }

std::string spellId(const std::vector<esm::MagicEffect>& effects, std::string_view name) { return std::string(kSpellPrefix) + writeEffects(effects) + writeName(name); }

std::string makersName(std::string_view id) {
    if (id.substr(0, kSpellPrefix.size()) != kSpellPrefix && id.substr(0, kEnchantedPrefix.size()) != kEnchantedPrefix &&
        id.substr(0, kPotionPrefix.size()) != kPotionPrefix) return {};
    const size_t at = id.find('~'), end = std::min(id.find('|'), id.size());
    std::string out;
    if (at == std::string_view::npos || at > end) return out;
    const auto value = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0; };
    for (size_t i = at + 1; i + 1 < end; i += 2) out += char(value(id[i]) * 16 + value(id[i + 1]));
    return out;
}

bool spellEffects(std::string_view id, std::vector<esm::MagicEffect>& out) {
    out.clear();
    if (id.substr(0, kSpellPrefix.size()) != kSpellPrefix) return false;
    const std::string rest(id.substr(kSpellPrefix.size()));
    return readEffects(rest.c_str(), out);
}

// ash_ench:<type>,<cost>,<charge>;<effects>|<base>  (the base last: its id may hold anything but a bar)
std::string enchantedId(std::string_view base, const esm::EnchantmentData& en, std::string_view name) {
    char head[64];
    std::snprintf(head, sizeof head, "%d,%d,%d;", int(en.type), int(en.cost), int(en.charge));
    return std::string(kEnchantedPrefix) + head + writeEffects(en.effects) + writeName(name) + "|" + std::string(base);
}

bool enchantedParts(std::string_view id, std::string& base, esm::EnchantmentData& out) {
    if (id.substr(0, kEnchantedPrefix.size()) != kEnchantedPrefix) return false;
    const size_t bar = id.find('|');
    if (bar == std::string_view::npos || bar + 1 >= id.size()) return false;
    const std::string head(id.substr(kEnchantedPrefix.size(), bar - kEnchantedPrefix.size()));
    const char* p = head.c_str();
    long v[3];
    if (!readNumbers(p, v, 3) || !readEffects(p, out.effects)) return false;
    out.id = std::string(id);
    out.type = int32_t(v[0]);
    out.cost = int32_t(v[1]);
    out.charge = int32_t(v[2]);
    out.flags = 0;
    base = std::string(id.substr(bar + 1));
    return true;
}

int32_t enchantCapacity(const esm::ItemData& item) { return item.enchantPoints / 10; }

int32_t enchantCost(const esm::WorldDatabase& db, const esm::EnchantmentData& en) {
    esm::SpellData s;
    s.effects = en.effects;
    if (en.type == 3)
        for (esm::MagicEffect& e : s.effects) e.duration = 100;
    return baseCost(db, s);
}

int32_t soulCapacity(const esm::ItemData& gem) { return gem.value * 3; }

}  // namespace ash::magic

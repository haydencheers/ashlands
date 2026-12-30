#include "ash/combat/Crime.h"

#include <algorithm>
#include <cmath>

#include "ash/esm/WorldDatabase.h"

namespace ash::combat {

int32_t bounty(const esm::WorldDatabase& db, Crime c, int32_t stolenValue) {
    switch (c) {
        case Crime::Trespass: return db.gameInt("iCrimeTresspass", 5);  // sic: the GMST is spelled so
        case Crime::Pickpocket: return db.gameInt("iCrimePickPocket", 25);
        case Crime::Theft:
            if (stolenValue <= 0) return 0;
            return std::max(1, int32_t(std::lround(float(stolenValue) * db.gameFloat("fCrimeStealing", 1.0f))));
        case Crime::Assault: return db.gameInt("iCrimeAttack", 40);
        case Crime::Murder: return db.gameInt("iCrimeKilling", 1000);
    }
    return 0;
}

int32_t fine(const esm::WorldDatabase& /*db*/, int32_t b) { return std::max(0, b); }

int32_t jailDays(const esm::WorldDatabase& db, int32_t b) {
    if (b <= 0) return 0;
    const int32_t mod = std::max(1, db.gameInt("iDaysinPrisonMod", 100));
    return std::max(1, (b + mod - 1) / mod);
}

bool witnessReports(const Stats& witness) { return !witness.creature && witness.ai.alarm >= kWitnessAlarm; }

float noticeLight(float light) { return 0.42f + 0.78f * std::clamp(light, 0.f, 1.f); }

float stepReach(int32_t sneak, bool creeps, bool runs, float armour) {
    const float base = creeps ? 260.f : runs ? 1100.f : 600.f;
    return base * (1.f + 0.5f * std::clamp(armour, 0.f, 1.f)) * (1.f - std::clamp(float(sneak), 0.f, 100.f) / (creeps ? 125.f : 300.f));
}

float noticeRange(int32_t sneak, int32_t agility, bool behind, bool moving, int32_t watcherSneak) {
    const float skill = std::min(float(std::max(sneak, 0)) + float(std::max(agility, 0)) * 0.2f, 120.f);
    float range = 1500.f * (1.f - skill / 140.f);
    if (behind) range *= 0.15f;
    if (!moving) range *= 0.7f;
    range *= std::clamp(0.75f + float(watcherSneak) / 200.f, 0.75f, 1.25f);  // it takes a thief to see one
    return std::max(range, behind ? 50.f : 120.f);
}

bool canLift(int32_t sneak, int32_t agility, int32_t value, float weight) {
    return float(std::max(value, 0)) / 10.f + std::max(weight, 0.f) * 5.f <= float(sneak) + float(agility) / 4.f - 10.f;
}

}  // namespace ash::combat

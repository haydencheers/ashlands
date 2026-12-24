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

}  // namespace ash::combat

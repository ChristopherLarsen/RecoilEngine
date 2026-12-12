/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES
// KT1 AI core: extractor upgrades and the tech path (port 14-075, AI-012 v3). No engine include.
//
// Behaviour in our words (the original's economy-upgrade builders, read for reference): an extractor upgrade in place starts
// when one of a ladder of gates opens. Each gate asks for a mass and energy income averaged over time, a mass and energy
// efficiency (income over spending), sometimes a game time or stored mass, and allows only so many extractors upgrading at
// once. The extractor taken is the lowest tier, then the nearest to home. The tech path (AI-012 R2) is a fixed order:
// second-tier economy, second-tier factory in place, second-tier units, third-tier factory, third-tier units, then a giant.
// Incomes here are per second: the original counts per tick at ten ticks a second, so its values are times ten.

#ifndef KT1_CORE_AI_TECH_H
#define KT1_CORE_AI_TECH_H

#include <vector>

namespace KT1::Core::AI::Tech {

struct Gate {
	int fromTier = 1;                 // the extractors it upgrades
	float massIncome = 0, energyIncome = 0;   // per second, averaged
	float massEff = 0, energyEff = 0;         // 0: not asked
	float afterSeconds = 0;           // 0: not asked
	float massStored = 0;             // 0: not asked
	int maxUpgrading = 1;             // opens only while fewer extractors than this are upgrading
	bool needsPower2 = false;         // a second- or third-tier generator exists
};

// the ladder, gates in the original's order; the first that opens wins
const std::vector<Gate>& Gates();

struct Mex { int unit = -1; int tier = 1; float x = 0, z = 0; bool upgrading = false; bool canUpgrade = true; };

struct Economy {
	float time = 0;
	float massIncome = 0, energyIncome = 0;   // per second, averaged
	float massEff = 0, energyEff = 0;
	float massStored = 0;
	bool power2 = false;
	bool lowPower = false;            // an energy stall: no upgrade
};

// the extractor to upgrade now, -1: none
int PickMexUpgrade(const Economy& e, const std::vector<Mex>& mexes, float homeX, float homeZ,
                   const std::vector<Gate>& gates = Gates());

// AI-012 R2: the next step of the tech path from what the army has
enum class Step { Eco2, Factory2, Units2, Factory3, Units3, Giant, Done };
struct Have { int eco2 = 0, fac2 = 0, units2 = 0, fac3 = 0, units3 = 0, giants = 0; bool giantOffered = false; };
Step NextStep(const Have& h);
// AI-012-D: a unit of a tier may be ordered only once a factory of that tier exists
bool TierAllowed(int unitTier, int topFactoryTier);

} // namespace KT1::Core::AI::Tech

#endif

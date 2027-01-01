/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES
// KT1 AI core: extractor upgrades and the tech path (port 14-075). No engine include.

#include "Game/KT1/Core/AI/AiTech.h"
#include "Game/KT1/Core/Common/EcoScale.h"

namespace KT1::Core::AI::Tech {

const std::vector<Gate>& Gates()
{
	// amounts in the original's mass and energy (Core/Common/EcoScale.h); Opens scales them
	// fields: fromTier, mass/energy income per second, mass/energy efficiency, after seconds, mass stored, max upgrading, power2
	static const std::vector<Gate> gates = {
		{1, 24, 200, 0.9f, 1.2f, 480, 0, 1, false},   // PARITY:14-075 the timed first upgrade
		{1, 0, 0, 0, 0, 540, 600, 1, false},          // PARITY:14-075 the time-limit upgrade on stored mass
		{1, 20, 100, 0.6f, 1.2f, 0, 0, 1, false},     // PARITY:14-075 time-exempt single
		{1, 40, 300, 0.7f, 1.2f, 0, 0, 2, false},     // PARITY:14-075 time-exempt two
		{1, 80, 100, 0.9f, 1.2f, 0, 0, 4, false},     // PARITY:14-075 time-exempt many
		{2, 60, 950, 0.9f, 1.2f, 0, 0, 2, true},      // PARITY:14-075 second to third tier, needs a higher-tier generator
	};
	return gates;
}

namespace {
bool Opens(const Gate& g, const Economy& e, int upgrading)
{
	if (e.lowPower || upgrading >= g.maxUpgrading) return false;
	if (g.needsPower2 && !e.power2) return false;
	if (e.massIncome < Eco().Mass(g.massIncome) || e.energyIncome < Eco().Energy(g.energyIncome)) return false;
	if (g.massEff > 0 && e.massEff < g.massEff) return false;
	if (g.energyEff > 0 && e.energyEff < g.energyEff) return false;
	if (g.afterSeconds > 0 && e.time < g.afterSeconds) return false;
	if (g.massStored > 0 && e.massStored < Eco().Mass(g.massStored)) return false;
	return true;
}
}

int PickMexUpgrade(const Economy& e, const std::vector<Mex>& mexes, float homeX, float homeZ, const std::vector<Gate>& gates)
{
	int upgrading = 0;
	for (const Mex& m : mexes) upgrading += m.upgrading ? 1 : 0;
	for (const Gate& g : gates) {
		if (!Opens(g, e, upgrading)) continue;
		int best = -1;
		float bestD = 0;
		for (const Mex& m : mexes) {
			if (m.upgrading || !m.canUpgrade || m.tier != g.fromTier) continue;
			const float dx = m.x - homeX, dz = m.z - homeZ, d = dx * dx + dz * dz;
			if (best < 0 || d < bestD || (d == bestD && m.unit < best)) { best = m.unit; bestD = d; }
		}
		if (best >= 0) return best;
	}
	return -1;
}

Step NextStep(const Have& h)
{
	if (h.eco2 == 0) return Step::Eco2;
	if (h.fac2 == 0 && h.fac3 == 0) return Step::Factory2;
	if (h.units2 == 0 && h.units3 == 0) return Step::Units2;
	if (h.fac3 == 0) return Step::Factory3;
	if (h.units3 == 0) return Step::Units3;
	if (h.giants == 0 && h.giantOffered) return Step::Giant;
	return Step::Done;
}

bool TierAllowed(int unitTier, int topFactoryTier) { return unitTier <= topFactoryTier; }

} // namespace KT1::Core::AI::Tech

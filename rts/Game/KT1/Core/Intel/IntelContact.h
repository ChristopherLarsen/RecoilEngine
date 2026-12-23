/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: whether an enemy's radar or sonar may make a contact of one unit (12-013 per-unit radar/sonar stealth, 12-027).
// Engine-free. A unit hides from radar when it stands in another army's stealth-radar field or has its own radar stealth
// switched on; a jammer ignores the jam field it stands in the way it always did. Sonar has the same two reasons.
// DESIGN: the personal flag acts like a field around the unit alone; omni and sight are decided apart.

#ifndef KT1_CORE_INTEL_CONTACT_H
#define KT1_CORE_INTEL_CONTACT_H

#include <vector>

namespace KT1::Core::IntelDetect {

// REQ INT-004 v2 R1: each field subtracts from every other army's coverage, including against a third army's units.
inline std::vector<std::vector<int>> FieldOwners(int count, int gaia) {
	std::vector<std::vector<int>> owners(count);
	for (int observer = 0; observer < count; ++observer)
		for (int army = 0; army < count; ++army)
			if (army != observer && army != gaia) owners[observer].push_back(army);
	return owners;
}

// inField: a field subtracts from this observer; selfHidden: own stealth and it is on; jammer: the unit jams; inJam: in a jam field
constexpr bool RadarOk(bool inField, bool selfHidden, bool jammer, bool inJam) { return !inField && !selfHidden && (jammer || !inJam); }
constexpr bool SonarOk(bool inField, bool selfHidden) { return !inField && !selfHidden; }

// The changing inputs for one target at a fixed position. An upgrade can switch stealth independently of unit activation.
struct Target {
	bool submerged, sonarLayer, cloak, radarStealth, sonarStealth;

	constexpr unsigned char MemoBits(bool globalSight = false, bool globalOmni = false) const {
		// DESIGN: one bit per input, internal to the detection cache
		return (submerged ? 1 : 0) | (sonarLayer ? 2 : 0) | (cloak ? 4 : 0) | (radarStealth ? 8 : 0) | (sonarStealth ? 16 : 0)
			| (globalSight ? 32 : 0) | (globalOmni ? 64 : 0);
	}

	// PARITY:IN4 (faf-re CAiReconDBImpl.cpp:1522-1524): where the watcher or an ally has omni, no counter holds: a cloaked unit
	// is seen by whatever ordinary sight reaches it.
	// Fog off supplies direct sight on every layer before counter-intel.
	constexpr bool GlobalVision(bool globalSight, bool inCloak, bool inOmni = false) const { return globalSight && (inOmni || (!cloak && !inCloak)); }

	// REQ INT-002 v3 R3/R8: a diving ship loses both ordinary channels even if its hull is marked as a floater.
	constexpr bool Vision(bool inCloak, bool inOmni = false) const { return !submerged && (inOmni || (!cloak && !inCloak)); }
	constexpr bool WaterVision(bool enabled, bool inOmni = false) const { return submerged && (inOmni || !cloak) && enabled; }
	constexpr bool Radar(bool inField, bool jammer, bool inJam) const { return !submerged && RadarOk(inField, radarStealth, jammer, inJam); }
	constexpr bool Sonar(bool inField) const { return sonarLayer && SonarOk(inField, sonarStealth); }
};

// PARITY:IN4 (faf-re CAiReconDBImpl.cpp:1276-1283, 1580-1595; UserUnit.cpp:2050-2052; CWldSession.cpp:2946-2977): omni, own or
// an ally's alike, gives a contact at the true place: no model, type or health until ordinary sight reaches the unit.
enum class Reveal { None, Contact };
constexpr Reveal OmniReveal(bool own, bool shared) {
	return (own || shared) ? Reveal::Contact : Reveal::None;
}

} // namespace KT1::Core::IntelDetect

#endif

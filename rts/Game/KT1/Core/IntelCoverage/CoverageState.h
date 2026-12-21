/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: what intel coverage keeps (int_coverage.lua): each army's state of each unit, the sources and their counter-field
// circles, the jammers with their fakes and reset countdown (REQ INT-008 v2 R2), spoofing. No engine include.

#ifndef KT1_CORE_INTELCOVERAGE_STATE_H
#define KT1_CORE_INTELCOVERAGE_STATE_H

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Intel/IntelFactsState.h"
#include "Game/KT1/Core/IntelCoverage/CoverageBook.h"
#include "Game/KT1/Core/IntelCoverage/CoveragePlan.h"
#include "Game/KT1/Core/IntelCoverage/FieldReach.h"

namespace KT1::Core::IntelCoverage {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: bump when what Save writes changes

// the source kinds; the last four are the counter fields
enum Kind : uint8_t { VISION, WATER_VISION, RADAR, SONAR, OMNI, STEALTH_RADAR, STEALTH_SONAR, CLOAK_FIELD, JAM_FIELD, KINDS };
constexpr size_t FIELD0 = STEALTH_RADAR, FIELDS = KINDS - FIELD0;
extern const char* const KIND_NAME[KINDS];
// ECO-003 v7 R5 (a): the fields that shrink with the power fraction
constexpr bool FieldScales(size_t field) { return field + FIELD0 != CLOAK_FIELD; }

// a pair's state, as IntelMemory::Seen
enum class Seen : int8_t { Nothing = -1, None = 0, Contact = 1, Sight = 2 };   // DESIGN

// Observer's blip lifetime. A remembered structure persists through a hidden death.
enum class BlipKind { Absent, Remembered, Contact, Sight };
constexpr BlipKind BlipOf(Seen now, bool remembered) {
	if (now == Seen::Sight) return BlipKind::Sight;
	if (now == Seen::Contact) return BlipKind::Contact;
	return remembered ? BlipKind::Remembered : BlipKind::Absent;
}

using BlipKey = std::pair<int, int>;   // observer, unit
struct BlipWatch { int ref; bool gone = false; };
using BlipWatches = std::map<BlipKey, BlipWatch>;

// Detach in army and unit order, before callbacks can issue orders or subscribe again.
template<class View>
std::vector<std::pair<BlipKey, int>> RetireBlips(BlipWatches& watches, View view) {
	std::vector<std::pair<BlipKey, int>> ready;
	for (auto it = watches.begin(); it != watches.end();) {
		const auto& [key, watch] = *it;
		if (!watch.gone && view(key.first, key.second) != BlipKind::Absent) { ++it; continue; }
		ready.emplace_back(key, watch.ref);
		it = watches.erase(it);
	}
	return ready;
}

struct Def {                              // from the gadget's tables, per unit def
	bool floater = false, canMove = false, onoff = false, cloak = false, mayCloak = false, air = false, hover = false;
	bool sonarStealth = false;            // 12-013: the unit hides itself from enemy sonar (customParams int_stealth_sonar_self)
	bool radarStealth = false;            // 12-027: the unit hides itself from enemy radar (INTEL_RadarStealth); data key radarStealth
	float jamRadius = 0;                  // map units; fakes 0: no jammer
	float jamRadiusMin = 0;               // map units; the picked radius is in [min, max)
	int32_t fakes = 0;
	float react = 0;                      // PARITY:12-057 seconds a switched-on source waits before it works (ReactivateTime, 1 when it names none); 0 none
	float spoof = NONE;                   // map units; NONE: the def's spoof is not its own value
	bool spoofs = false, spoofAsJammer = false;   // spoofAsJammer: only with jam_spoof
	std::array<float, KINDS> r{};         // radii, map units; 0 none
};

struct Field {                            // one counter field of a source
	bool has = false;
	float r = 0;
	bool live = false;
	float dr = 0;
	IntelFactsCore::Stamped st;
	IntelFactsCore::Shots sh;
	int32_t drawnFor = NONE;              // the army its circle was drawn for
	IntelFactsCore::Placed pc;            // the circle in the index
};

struct Source {
	std::array<float, KINDS> r{};         // radii of the kinds in has
	std::array<bool, KINDS> has{};
	std::array<Field, FIELDS> field;
	int8_t landed = NONE, under = NONE;   // as the readers see them; NONE: not said yet
	void Resize(Kind kind, float radius) {
		r[kind] = radius > 0 ? radius : 0;
		has[kind] = r[kind] > 0;
		// Water-only sight still uses the vision path to follow layer changes.
		if (kind == VISION || kind == WATER_VISION) has[VISION] = r[VISION] > 0 || has[WATER_VISION];
	}
	float LiveSight(float mu, float landedShare) const {
		const float live = under == 1 && has[WATER_VISION] ? r[WATER_VISION] : r[VISION];
		return live * mu * (landed == 1 ? landedShare : 1.0f);
	}
	bool NeedsFinish() const { for (const Field& f : field) if (f.has) return true; return false; }
	bool Any() const { for (const bool h : has) if (h) return true; return false; }
	// Only stamped circles count. A transfer can leave the previous army's stamp until the next update.
	RingRadii Rings(int owner, const IntelFactsCore::Src* src, float fakeRadius) const {
		const auto sensor = [&](Kind k) {
			if (!src || !src->present || !has[k]) return 0.0f;
			const auto& s = src->sens[k - RADAR]; // facts order: radar, sonar, omni, water vision
			return s.Emitting(owner) ? s.dr : 0.0f;
		};
		const auto counter = [&](Kind k) {
			const Field& f = field[k - FIELD0];
			return f.has && f.live && f.pc.placed && f.pc.a == owner ? f.dr : 0.0f;
		};
		return {sensor(RADAR), sensor(SONAR), sensor(OMNI), counter(STEALTH_RADAR), counter(STEALTH_SONAR),
			counter(CLOAK_FIELD), has[JAM_FIELD] ? counter(JAM_FIELD) : fakeRadius};
	}
};
// DS-000035 (parity: the original's kill step turns off only its intel set, which has no vision or water vision;
// sight stays until the unit is removed). DeathSight keeps the sight kinds of a source and drops every sensor and field.
inline Source DeathSight(const Source& s) {
	Source d;
	d.landed = s.landed;
	d.under = s.under;
	for (Kind k : {VISION, WATER_VISION}) { d.has[k] = s.has[k]; d.r[k] = s.r[k]; }
	return d;
}
// A unit killed while still being built has no death hold, so it keeps no sight.
inline bool HoldsDeathSight(bool beingBuilt, const Source& s) { return !beingBuilt && (s.has[VISION] || s.has[WATER_VISION]); }


struct Army {
	std::vector<Seen> st;                 // by unit
	std::set<int32_t> also, known;        // seen and also a contact; fakes known to be fake
	// REQ INT-008 v2 R1/R4: a false contact is generated for hostile radar. A stealth field hides real units only.
	bool ShowFake(int32_t fake, bool revealed, bool radarHere, bool jammerCovered) {
		if (revealed) known.insert(fake);
		return radarHere && jammerCovered && known.count(fake) == 0;
	}
	Seen Of(int32_t u) const { return u >= 0 && static_cast<size_t>(u) < st.size() ? st[u] : Seen::Nothing; }
	void Set(int32_t u, Seen s) { if (static_cast<size_t>(u) >= st.size()) st.resize(u + 1, Seen::Nothing); st[u] = s; }
};

struct Reset { int32_t n = 0, at = 0; };

// A combined source has an independently switched jammer and counter field. Keep the jammer on its original save key.
enum class ReactSwitch : int32_t { Primary = 0, SeparateField = 1 << 30 };   // DESIGN: above the engine's unit-id range

struct State {
	Values values;
	Plan plan;                            // as of the last pass
	bool planned = false, exact = false, reqRaster = false, cellRule = false;   // the rules the circles were drawn under
	std::vector<Def> defs;
	SlotBook book;
	std::set<int32_t> fresh;              // new or given since the last pass
	std::map<int32_t, Source> sources;
	std::set<int32_t> built;
	std::map<int32_t, Army> armies;
	std::map<int32_t, int32_t> contacts;  // unit -> armies holding it as a contact
	std::map<int32_t, int32_t> fakeOf;    // fake -> its jammer
	std::map<int32_t, std::vector<int32_t>> blips;   // jammer -> its fakes
	std::map<int32_t, std::array<float, 2>> jamOffset;   // fake -> its offset from the jammer, elmos
	std::set<int32_t> jammers, jamming;   // jamming: its fakes are placed
	std::map<int32_t, Reset> jamReset;
	std::map<int32_t, int32_t> reactUntil;   // 12-015/12-057: unit -> the step its reactivate hold ends
	std::set<int32_t> reactOff;           // units last seen switched off (a hold starts when they switch on)
	std::map<int32_t, int32_t> jamGap, jamSlot;   // jamSlot: the slot a jammer's facts were last read in
	std::map<int32_t, std::array<float, 2>> spoof, error;   // error: the radar error last set
	std::map<int32_t, std::string> groupKey;
	bool UpdateGroup(int32_t army, const std::vector<int>& group) {
		if (group.size() <= 1) return groupKey.erase(army) != 0;
		std::string key;
		for (const int member : group) key += (key.empty() ? "" : ",") + std::to_string(member);
		if (groupKey[army] == key) return false;
		groupKey[army] = std::move(key);
		return true;
	}
	std::vector<uint8_t> cloaked;         // by slot, from its last facts read
	int32_t stamp = 0;
	bool started = false;                 // a first pass ran
	std::array<float, FIELD0> indexCell{};   // the cell each engine index was made with (0: not made)
	float fieldCell = 0;

	const Def& DefOf(int32_t def) const { return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[def] : none; }
	Army& ArmyOf(int32_t a) { return armies[a]; }
	// a's state of u changes to now: the contact count; returns what it was
	Seen Change(int32_t a, int32_t u, Seen now);
	// A remembered identity shared by an ally adds no live coverage and never replaces existing coverage.
	Seen Remember(int32_t a, int32_t u);
	// a lost vision or omni of jammer u: its countdown starts over at full length
	void ArmReset(int32_t u, int32_t step, int32_t stepsPerSecond);
	// one jammer's countdown at this step: true when jamming stops now for the gap
	bool ResetStep(int32_t u, int32_t step, int32_t stepsPerSecond);
	// 12-015/12-057: may source u work this step? Switched off it may not; switched back on it waits reactSteps steps
	// (PARITY:12-057 ReactivateTime) for its fields and its jam fakes alike. Same answer for repeat calls in a step.
	bool React(int32_t u, bool switchedOn, int32_t step, int32_t reactSteps, ReactSwitch which = ReactSwitch::Primary);
	// DS-000229: React for a unit that may still be under construction: finishing it starts no wait. on: no reason holds it off
	// (switch, energy, storage, reset gap).
	bool Recharge(int32_t u, bool built, bool on, int32_t step, int32_t reactSteps, ReactSwitch which = ReactSwitch::Primary);
	void UnitGiven(int32_t u);
	void UnitGone(int32_t u);             // after its armies' memories were told

	static const Def none;
};

void Save(const State& s, Registry::Writer& w);
bool Load(State& s, size_t maxUnits, Registry::Reader& r);   // s: freshly started

} // namespace KT1::Core::IntelCoverage

#endif

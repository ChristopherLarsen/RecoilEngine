/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the death, the held wrecks and damage to a wreck (eco_wrecks.lua; the pass is BookStep.cpp).

#include "Book.h"
#include "DeathTiming.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Wrecks {

namespace {

constexpr float HALF = 0.5f;          // DESIGN: round half up, as the Lua's math.floor(x + 0.5)
constexpr float GIANT_TIER = 4;       // REQ ECO-009 R1: the experimental tier
constexpr int BUCKETS = 64;           // DESIGN: due wheel steps held in the ring
constexpr int PER_BUCKET = 32;        // DESIGN: wrecks a step holds before an array grows
constexpr int FAR_ENTRIES = 256;      // DESIGN: wrecks due beyond the ring before the heap grows

template<class List> auto At(List& list, int id) {
	return std::lower_bound(list.begin(), list.end(), id, [](const auto& entry, int key) { return entry.first < key; });
}

} // namespace

const char* Reason(Outcome outcome) {
	switch (outcome) {
		case Outcome::NoFeature: return "no wreck feature";
		case Outcome::Removed: return "removed (capture, upgrade or test)";
		case Outcome::LeavesFalse: return "leaves_wreck false";
		case Outcome::Overkill: return "overkill";
		case Outcome::HalfBuilt: return "less than half built";
		case Outcome::UnfinishedStructure: return "unfinished structure or in its factory";
		case Outcome::UnfinishedGiant: return "unfinished giant unit";
		default: return nullptr;
	}
}

bool Book::Get(const std::vector<uint8_t>& flags, int id) {
	return id >= 0 && static_cast<size_t>(id) < flags.size() && flags[id] != 0;
}

void Book::Set(std::vector<uint8_t>& flags, int id, bool value) {
	if (id < 0) return;
	if (static_cast<size_t>(id) >= flags.size()) {
		if (!value) return;
		flags.resize(static_cast<size_t>(id) + 1, 0);
	}
	flags[id] = value ? 1 : 0;
}

void Book::Reset(const Settings& s, std::vector<DefFacts> facts, bool wreckFeature, int frame) {
	settings = s;
	values = {};
	defs = std::move(facts);
	hasWreckFeature = wreckFeature;
	hits.clear();
	held.clear();
	pending.clear();
	serial = 0;
	StartWheel(frame - 1);
	ours.clear();
	noWreck.clear();
	noOverkill.clear();
	refund = NONE;
	made.clear();
	posed.clear();
	placedAt.clear();
	placeSerial = 0;
	stage = Stage::Done;
	passFrame = 0;
	begun = false;
	passAll = false;
	asked.clear();
	due.clear();
	next = 0;
	current = {};
	creation = {};
}

void Book::StartWheel(int step) { wheel.Init(BUCKETS, PER_BUCKET, FAR_ENTRIES, step); }

int Book::Steps(float seconds) const { return Timing::Steps(seconds, settings.stepsPerSecond); }

// REQ ECO-009 R6, CMB-008 R5: the unit's own delay, else the live combat values', else the economy's
int Book::DeathSteps(const DefFacts& def, const DeathVariants::Played& played, bool airborne) const {
	const float delay = def.deathDelay.value_or(values.landDeathDelay.value_or(values.delay));
	return Steps(Timing::LandSeconds(delay, Timing::BuildingSeconds(
		Timing::LandAnimSeconds(played.seconds, def.naval, def.deathLandS, airborne), def.blastsAfterAnim)));   // death-wreck-timing: after the death animation
}

// REQ ECO-009 R6: a ship's wreck at the sea floor; the unit's own delay is not read here (as the Lua)
int Book::ShipSteps(const DefFacts& def, const DeathVariants::Played& played, const Wreck& w, World& world) const {
	if (values.deathDelay) return 0;
	// death-wreck-timing: when a ship's death animation ends or its hull touches the sea floor; without one, at the sea floor; ship_s only for a def without a size
	if ((def.ship || def.naval) && played.seconds > 0) {
		return Steps(Timing::ClipSeconds(played.seconds, DeathVariants::Touch(def.floorTouch, played), Timing::SinkDepth(w.y, world.Ground(w.x, w.z))));
	}
	if (def.sinkScale > 0) {
		const float blast = world.Random();   // two statements: the order of the draws is fixed
		const float accel = world.Random();
		return Steps(Timing::SinkSeconds(def.sinkScale, Timing::SinkDepth(w.y, world.Ground(w.x, w.z)), blast, accel));
	}
	if (!values.shipDelay) return 0;
	return Steps(*values.shipDelay);
}

// REQ ORD-014: the land death-to-wreck time
int Book::CargoSteps() const {
	float delay = values.delay;
	if (values.deathDelay) delay = *values.deathDelay;
	else if (values.deathTicks) delay = *values.deathTicks * TICK_SECONDS;
	return Steps(delay);
}

// REQ ECO-009 R2, R3, R7: a wreck in water keeps less
void Book::Place(Wreck& w, float x, float z, bool inWater) const {
	const float water = inWater ? values.waterFactor.value_or(1) : 1.0f;
	w.x = x;
	w.z = z;
	w.water = inWater;
	w.metal = w.dryMetal * water;
	w.energy = w.dryEnergy * water;
}

Hit Book::Damaged(int unit, float damage, bool paralyzer, World& world) {
	if (paralyzer || unit < 0) return {};
	const UnitFacts u = world.Unit(unit);
	if (!u.exists) return {};
	if (static_cast<size_t>(unit) >= hits.size()) hits.resize(static_cast<size_t>(unit) + 1);
	hits[unit] = {true, u.health + damage, damage};
	return hits[unit];
}

Outcome Book::Decide(const Death& death, World& world, Result& result) {
	if (!values.eco || !hasWreckFeature) return Outcome::NoFeature;
	if (death.noWreck || Get(noWreck, death.unit)) return Outcome::Removed;
	if (death.def < 0 || static_cast<size_t>(death.def) >= defs.size() || !defs[death.def].leaves) return Outcome::LeavesFalse;
	const DefFacts def = defs[death.def];
	const UnitFacts u = world.Unit(death.unit);
	const bool refunded = refund != NONE && refund == death.unit && u.progress < 1 && !death.inFactory;
	if (refunded && u.progress <= HALF) return Outcome::HalfBuilt;
	const Hit hit = (death.unit >= 0 && static_cast<size_t>(death.unit) < hits.size()) ? hits[death.unit] : Hit{};
	float overkill = 0;
	if (hit.set && u.exists && u.maxHealth > 0) {
		const float over = hit.damage - hit.before;
		overkill = (over > 0 ? over : 0.0f) / u.maxHealth;
	}
	if (refunded || death.noOverkill || Get(noOverkill, death.unit)) {   // PROVISIONAL: reclaimed, a death without overkill
		overkill = 0;
		result.usedNoOverkill = true;
	} else if (def.overkill) {
		overkill = *def.overkill;
	} else if (def.overkillAshore && !u.airborne && !u.sinks) {   // PARITY: URS0201_script.lua:130, by its layer
		overkill = *def.overkillAshore;
	}
	if (overkill > values.overkillLimit) return Outcome::Overkill;
	// PARITY: Unit.lua CreateWreckage makes nothing at an overkill ratio above 1, whatever the limit (recheck 02-081)
	if (overkill > 1.0f) return Outcome::Overkill;
	const float build = u.progress;
	if (!refunded && build < values.minBuilt) return Outcome::HalfBuilt;
	if (!refunded && build < 1 && def.structure) return Outcome::UnfinishedStructure;
	if (!refunded && build < 1 && def.tier >= GIANT_TIER) return Outcome::UnfinishedGiant;
	if (build < 1 && death.inFactory) return Outcome::UnfinishedStructure;   // ECO-009 R1: a product dies in its factory without a wreck (DS-000099)
	// the factor of a whole tier the list holds, else 1
	const float tier = GIANT_TIER < def.tier ? GIANT_TIER : def.tier;
	float tierFactor = 1;
	for (size_t i = 0; i < values.tierFactor.size(); ++i) {
		if (tier == static_cast<float>(i + 1)) tierFactor = values.tierFactor[i];
	}
	const float keep = (1.0f - overkill) * build;
	Wreck& w = result.wreck;
	w.heading = u.heading;
	Cost cost = world.UnitCost(death.def);
	const Cost added = world.AddedCost(death.unit);   // PARITY: upgrades count in the wreck (port 10-093)
	cost.metal += added.metal;
	cost.energy += added.energy;
	w.dryMetal = cost.metal * def.massFactor.value_or(values.massFactor) * tierFactor * keep;  // REQ ECO-009 R2
	w.dryEnergy = cost.energy * def.energyFactor.value_or(values.energyFactor) * keep;         // REQ ECO-009 R3
	// REQ ECO-009 R4, DS-000172 PARITY:fa-lua wreckage: from the blueprint's health, not the live maximum a veteran raised
	w.health = (u.baseHealth > 0 ? u.baseHealth : u.maxHealth) * def.healthFactor.value_or(values.healthFactor);
	w.overkill = overkill;
	w.def = death.def;
	if (refunded) {
		w.dryMetal = cost.metal * build;
		w.dryEnergy = 0;
	}
	Place(w, u.x, u.z, u.wet);   // PARITY: lua/sim/Unit.lua:1795, by its layer: not in the shallows, nor for one killed in the air (02-112)
	result.airborne = u.airborne || u.crashing;
	result.sinks = u.sinks;
	if (refunded) w.metal = w.dryMetal;   // no water loss either
	w.y = u.y;
	// PARITY: lua/sim/Unit.lua CreateWreckageProp: only a finished aircraft or ship is laid on the ground or the sea floor (NAVAL - STRUCTURE). A half-built
	// unit's wreck keeps the unit's height, and so does a building's: a naval factory's floats. On land a building stands on the ground anyway.
	w.keepY = build < 1 || (def.structure && u.wet);
	// PARITY:02-121 keep the resource factor of the original layer. Only axes strictly outside
	// move five map units inward. Explicit cargo contact points take precedence.
	if (const auto b = world.ReturnBounds(death.unit)) {
		constexpr float INSET = 5.0f * 8.0f;   // PARITY:02-121 five map units in elmos
		const auto point = OffMap::NearestPoint(*b, u.x, u.z, INSET);
		if (u.x < b->x0 || u.x > b->x1) w.x = point.x;
		if (u.z < b->z0 || u.z > b->z1) w.z = point.z;
	}
	return Outcome::Pending;
}

Result Book::Died(const Death& death, World& world) {
	Result result;
	const bool reclaimed = death.noOverkill || Get(noOverkill, death.unit);
	const auto forget = [&]() {
		// The next occupant of a recycled id has its own death policy, including after early exits.
		Set(noWreck, death.unit, false);
		Set(noOverkill, death.unit, false);
		refund = NONE;
		if (death.unit >= 0 && static_cast<size_t>(death.unit) < hits.size()) hits[death.unit] = {};
	};
	if (death.cargo.kind == Cargo::Kind::None) {                    // REQ ORD-014 R3, R4
		forget();
		Record(death.unit, Made::None);
		result.outcome = Outcome::Cargo;
		return result;
	}
	result.outcome = Decide(death, world, result);
	forget();
	if (result.outcome != Outcome::Pending) {
		Record(death.unit, Made::None);
		return result;
	}
	Wreck& w = result.wreck;
	w.unit = death.unit;
	w.fxDeathStep = death.frame;
	if (death.cargo.kind == Cargo::Kind::Hold) {                    // REQ ORD-014 R2: placed at the contact
		const auto it = At(held, death.unit);
		if (it != held.end() && it->first == death.unit) it->second = w;
		else held.insert(it, {death.unit, w});
		Record(death.unit, Made::Held);
		result.outcome = Outcome::Held;
		return result;
	}
	if (death.cargo.kind == Cargo::Kind::At) {                      // REQ ORD-014 R7
		Place(w, death.cargo.x, death.cargo.z, world.Ground(death.cargo.x, death.cargo.z) < 0);   // DESIGN: carried, it has no layer of its own
	}
	const DefFacts& def = defs[death.def];
	const auto played = DeathVariants::Of(def.deathVariants, def.deathVariants.empty() ? DeathVariants::Draw{} : world.DeathDraw(death.unit), def.deathAnimS);
	int delay = 0;
	if (death.cargo.kind != Cargo::Kind::Absent) delay = CargoSteps();
	else if (def.ship || result.sinks) delay = ShipSteps(def, played, w, world);   // (recheck 02-082 #2) PARITY: Unit.lua sinks every mobile unit there, AirUnit.lua a plane too
	if (delay == 0) delay = DeathSteps(def, played, result.airborne);
	// PARITY:faf-re CUnitReclaimTask TaskTick: the wreck is made as the unit goes; no death to wait for, no sinking
	if (reclaimed) delay = 1;   // DESIGN: the next step
	w.at = death.frame + delay;
	Add(w);
	Record(death.unit, Made::Unknown);   // a reused unit ID must not report its previous feature
	return result;
}

bool Book::Holds(int unit) const {
	const auto it = At(held, unit);
	return it != held.end() && it->first == unit;
}

bool Book::Release(int unit, float x, float y, float z, int contact, World& world, Wreck& out) {
	const auto it = At(held, unit);
	if (it == held.end() || it->first != unit) return false;
	Wreck w = it->second;
	held.erase(it);
	Place(w, x, z, world.Ground(x, z) < 0 || y < 0);
	w.at = contact + CargoSteps();
	Add(w);
	Record(unit, Made::Unknown);
	out = w;
	return true;
}

bool Book::Drop(int unit) {
	const auto it = At(held, unit);
	if (it == held.end() || it->first != unit) return false;
	held.erase(it);
	Record(unit, Made::None);
	return true;
}

void Book::Record(int unit, Made kind, int feature) {
	if (unit < 0) return;
	if (static_cast<size_t>(unit) >= made.size()) made.resize(static_cast<size_t>(unit) + 1);
	made[unit] = {kind, feature};
}

float Book::RebuildShare(int def, float x, float z, int sourceDef, float wx, float wz,
	float remaining, float maximum, float left, World& world) const {
	if (def != sourceDef || def < 0 || static_cast<size_t>(def) >= defs.size() || x != wx || z != wz) return 0;
	const auto& d = defs[def];
	if (!d.structure) return 0;
	const float full = world.UnitCost(def).metal * d.massFactor.value_or(values.massFactor);
	if (!(full > 0)) return 0;
	// Reclaim writes the remaining metal and the fraction left. Do not discount it twice.
	const float available = std::min(remaining, maximum * left);
	constexpr float SHARE = 0.5f;   // PARITY:09-013 half of the remaining fraction before tech and water losses
	return std::clamp(SHARE * available / full, 0.0f, 1.0f);
}

bool Book::PendingFor(int unit) const {
	return std::any_of(pending.begin(), pending.end(), [unit](const auto& p) { return p.second.unit == unit; });
}

int Book::DueOf(int unit) const {
	const auto it = std::find_if(pending.rbegin(), pending.rend(), [unit](const auto& p) { return p.second.unit == unit; });
	return it != pending.rend() ? it->second.at : NONE;
}

Made Book::MadeOf(int unit, int& feature) const {
	if (unit < 0 || static_cast<size_t>(unit) >= made.size()) return Made::Unknown;
	if (made[unit].kind == Made::Placed) feature = made[unit].feature;
	return made[unit].kind;
}

float Book::FeatureDamaged(int feature, float damage, bool byWeapon, World& world) {
	if (!Ours(feature)) return damage;
	if (byWeapon) damage = damage * settings.damageScale;
	const FeatureFacts f = world.Feature(feature);
	if (!f.valid) return damage;
	const float left = f.health - damage;
	const float health = left > 0 ? left : 0.0f;
	// REQ ECO-009 R5, ECO-008 v4 (damaged or partly reclaimed wreck): the full value times the health left, unless a builder
	// has already taken it below that. PARITY:faf-re CUnitReclaimTask: the lower of the two shares, not their product.
	const float share = f.maxHealth > 0 ? std::min(1.0f, health / f.maxHealth) : 0.0f;
	world.Shrink(feature, std::min(f.metal, f.maxMetal * share), std::min(f.energy, f.maxEnergy * share), f.maxMetal, f.maxEnergy);
	return damage;
}

// port 02-041: over the cap the wreck worth least goes (then the oldest placed), never the one just placed. Worth is the
// metal it was placed with (maxMetal), not what damage has since shrunk it to.
void Book::Cap(int newest, World& world) {
	if (settings.maxWrecks <= 0) return;
	int count = 0;
	for (const uint8_t f : ours) count += f;
	while (count > settings.maxWrecks) {
		int least = NONE;
		float worth = 0;
		int32_t leastAt = 0;
		for (int id = 0; id < static_cast<int>(ours.size()); ++id) {
			if (id == newest || !Ours(id)) continue;
			const FeatureFacts f = world.Feature(id);
			const float metal = f.valid ? f.maxMetal : 0.0f;
			const int32_t at = static_cast<size_t>(id) < placedAt.size() ? placedAt[id] : 0;
			if (least == NONE || metal < worth || (metal == worth && at < leastAt)) {
				least = id;
				worth = metal;
				leastAt = at;
			}
		}
		if (least == NONE) return;
		FeatureDestroyed(least);
		world.Remove(least);
		--count;
	}
}

void Book::FeatureDestroyed(int feature) {
	Set(ours, feature, false);
	if (feature >= 0 && static_cast<size_t>(feature) < placedAt.size()) placedAt[feature] = 0;
	const auto it = std::lower_bound(posed.begin(), posed.end(), feature, [](const Lying& l, int id) { return l.feature < id; });
	if (it != posed.end() && it->feature == feature) posed.erase(it);
}

} // namespace KT1::Core::Wrecks

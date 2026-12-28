/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the synced effect logic, part 2: units, features and the step (the caller side of fx_death_sets,
// fx_build_sets and the synced halves of gfx_criteria_fx, gfx_fog_death_puff, fx_blasts' giant death and fx_core's hit
// confirmation). Order, float arithmetic and synced random draws are the Lua's. No engine include.
//
// Gadget order of one death (by layer): fx_core (-5), gfx_fog_death_puff (0), fx_build_sets and fx_death_sets (5),
// fx_blasts (10), gfx_criteria_fx (11). Of one GameFrame: "FX build sets", "FX death sets" (due sets, then damage
// states), "Criteria effects", "Wreck physics".

#include "Game/KT1/Core/FxEvents/FxLogic.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Fx {

namespace {
constexpr Vec3 UP = {0.0f, 1.0f, 0.0f};   // DESIGN: the Lua's spawn direction
}

bool Mapped(const FxEventsConfig& config, std::string_view on, std::string_view display);   // FxLogic.cpp
void TowardsAttacker(const FxEnv& env, int32_t attacker, const Vec3& from, float& dx, float& dz);   // FxLogic.cpp

namespace {

constexpr float HALF = 0.5f;                         // DESIGN: half, as the Lua's (math.random() - 0.5) spreads
constexpr float SPAN = 2;                            // DESIGN: a draw spread over -1 .. 1, as the Lua's math.random() * 2 - 1
constexpr float LEGACY_XYZ = 0.333f;                 // PARITY: defaultexplosions.lua GetAverageBoundingXYZRadius

float F(int32_t v) { return static_cast<float>(v); }
float Random(const FxEnv& env) { return env.world.random(env.world.ctx); }

const SynUnitDef* UnitDef(const FxEnv& env, int32_t defId) {
	if (defId < 0 || defId >= static_cast<int32_t>(env.defs.units.size())) return nullptr;
	return &env.defs.units[defId];
}

DeathKind KindOf(const FxEnv& env, int32_t defId) {
	const SynUnitDef* d = UnitDef(env, defId);
	return d != nullptr ? d->deathKind : DeathKind::Mobile;
}

void ForgetBuilding(FxState& s, int32_t unit) { s.slot.Apply(s.building.Remove(unit)); }

void ForgetDamaged(FxState& s, int32_t unit) {
	const DenseIndex::Move move = s.damaged.Remove(unit);
	for (Column<int32_t>& next : s.stateNext) next.Apply(move);
}

// ---------------------------------------------------------------- a hit

// fx_core: a short flash on the unit that was hit, at its surface towards the attacker. A weapon with its own unit set has none here:
// that one shows once per strike, from the explosion (FxLogic.cpp HitSet).
void ConfirmHit(const FxEnv& env, const UnitHitIn& in) {
	if (in.weaponDef < 0 || in.weaponDef >= static_cast<int32_t>(env.defs.weapons.size()) || !(in.damage > 0)) return;
	const SynWeapon& w = env.defs.weapons[in.weaponDef];
	const bool confirms = std::any_of(std::begin(w.confirm), std::end(w.confirm),
		[](const EffectRef& r) { return r.effect != NO_EFFECT || r.pooled; });
	if (!confirms || in.unit < 0 || in.unit >= static_cast<int32_t>(env.state.lastConfirm.size())) return;
	int32_t& last = env.state.lastConfirm[in.unit];
	if (last >= 0 && last + Rate::Steps(env.config.core.confirm_gap_s) > env.step) return;
	last = env.step;
	UnitNow hit;
	if (!env.world.unit(env.world.ctx, in.unit, hit)) return;
	const float r = hit.radius;
	float dx = 0, dz = 0;
	TowardsAttacker(env, in.attacker, hit.mid, dx, dz);
	int32_t tier = w.unitHitTier;
	if (tier < 0) {
		const float* limit = env.config.core.confirm_radius;
		tier = static_cast<int32_t>(Tier::Xl);
		for (int32_t t = static_cast<int32_t>(Tier::L); t >= 0; --t)
			if (r <= limit[t]) tier = t;
	}
	tier = std::min(tier, static_cast<int32_t>(Tier::Xl));
	const float share = env.config.core.confirm_surface;
	const Vec3 pos = {hit.mid.x + dx * r * share, hit.mid.y, hit.mid.z + dz * r * share};
	Spawn(env, w.confirm[tier], pos, {dx, env.config.core.confirm_dir_y, dz}, Priority::Hit, 0.0f,
		{in.inAir ? Projectiles::Struck::AirUnit : Projectiles::Struck::GroundUnit, Projectiles::EndCause::Struck});
}

constexpr int32_t NOT_REACHED = -1, DUE_NOW = 0;                          // DESIGN: marks in stateNext, beside a step
constexpr int32_t PASSED_OVER = std::numeric_limits<int32_t>::max();      // DESIGN: never due

// PARITY: lua/sim/Unit.lua ManageDamageEffects: a fall starts only the state next below the health it came from; one that
// the same hit passed over stays without emitters until the unit is repaired above it and falls again. A fall from full
// health starts none (its oldHealth is 1, which no branch there names).
void ReachStates(const FxEnv& env, int32_t slot, uint32_t active, bool fromFull) {
	bool first = !fromFull;
	for (int32_t s = 0; s < DEATH_STATES; ++s) {
		int32_t& next = env.state.stateNext[s][slot];
		if ((active & (1u << s)) == 0) next = NOT_REACHED;
		else if (next == NOT_REACHED) {
			next = first ? DUE_NOW : PASSED_OVER;
			first = false;
		}
	}
}

// fx_death_sets R11: a hit that leaves a unit at or below the highest threshold starts tracking it
void TrackDamage(const FxEnv& env, int32_t unit, float damage) {
	if (!env.config.death.enabled) return;
	UnitNow now;
	if (!env.world.unit(env.world.ctx, unit, now) || !(now.maxHealth > 0)) return;
	const float share = now.health / now.maxHealth;
	if (share > env.defs.death.topFraction) return;
	if (!env.state.damaged.Has(unit)) env.state.damaged.Add(unit);
	// each hit counts, not the scan: two hits between scans are two steps
	constexpr float WHOLE = 0.9999f;                       // DESIGN: full, but for float error
	if (now.build >= 1) ReachStates(env, env.state.damaged.SlotOf(unit), ActiveStates(env.defs.death, DamageClassOf(KindOf(env, now.defId)), share),
		now.health + damage >= now.maxHealth * WHOLE);
}

// ---------------------------------------------------------------- a death

void RaiseDeath(const FxEnv& env, const UnitGoneIn& in) {
	const UnitNow& now = in.now;
	if (!Mapped(env.config, "UnitDestroyed", "Death")) return;
	Death e;
	e.unit = in.unit;
	e.defId = now.defId;
	e.team = now.team;
	e.allyTeam = now.allyTeam;
	e.pos = now.pos;
	e.radius = now.radius;
	e.height = now.height;
	e.finished = now.beingBuilt ? 0 : 1;
	e.quiet = in.quiet ? 1 : 0;
	e.seen = env.world.seen(env.world.ctx, SightPos(now));
	env.out.Raise(e);
}

void RaiseFogDeath(const FxEnv& env, const UnitNow& now) {
	if (now.build < 1 || !Mapped(env.config, "UnitDestroyed", "FogDeath")) return;   // an unfinished site is removed
	FogDeath e;
	e.pos = now.pos;
	e.radius = now.radius;
	e.height = now.height;
	e.allyTeam = now.allyTeam;
	e.seen = env.world.seen(env.world.ctx, SightPos(now));
	env.out.Raise(e);
}

void Later(const FxEnv& env, int32_t at, int32_t set, const UnitGoneIn& in, const Vec3& pos, float scale) {
	env.state.pending.push_back({at, set, in.unit, in.now.defId, pos, scale});
}

// what the criteria effects need to know of the sets queued for a death
struct DeathTimes {
	float bound = 0.0f;               // map units
	int32_t main = -1;                // steps until the main set; negative: not known
	int32_t marks = 1;                // the ordinary marks that come with it
	bool scripted = false;
};

// DS-000189 (the original's sinking effects): a ship or submarine that goes down keeps making effects at random places of
// its hull, in rounds, while it sinks. The hull is taken to go down by its own height over the sink time. A place above the
// water pops, one at the surface ripples, one under it bursts and bubbles. Everything is drawn and queued at the death.
void QueueSinkSets(const FxEnv& env, const UnitGoneIn& in, DeathLayer layer, float sx, float sy, float sz) {
	const DeathConfig& c = env.config.death;
	const DeathPlan& plan = env.defs.death;
	if (layer != DeathLayer::Water && layer != DeathLayer::Sub) return;
	if (KindOf(env, in.now.defId) == DeathKind::Structure) return;
	if (plan.sinkAbove < 0 && plan.sinkSurface < 0 && plan.sinkBurst < 0 && plan.sinkBubble < 0) return;
	const Vec3& p = in.now.pos;
	const float mu = c.map_unit;
	const float size = std::clamp(std::max(sx, sz), c.sink_size_min, c.sink_size_max);
	const int32_t last = env.step + Rate::Steps(c.sink_seconds_per_size * size);
	const float drop = sy * mu;                       // the hull goes down by its own height
	const float floorY = env.world.groundHeight(env.world.ctx, p.x, p.z);
	// PARITY: lua/sim/Unit.lua SinkDestructionEffects: the volume over 20, clamped, sizes a round, times a random half to all of it
	const float full = std::clamp(sx * sy * sz * c.sink_scale_per_volume, c.sink_scale_min, c.sink_scale_max);
	int32_t at = env.step;
	for (int32_t round = 0; round < c.sink_rounds; ++round) {
		const float wait = c.sink_wait_s[0] + Random(env) * (c.sink_wait_s[1] - c.sink_wait_s[0]);
		const int32_t after = Rate::Steps(static_cast<float>(round) * c.sink_round_s + wait);   // the round, then its wait
		const Vec3 spot = {p.x + (Random(env) - HALF) * sx * mu, Random(env) * sy * mu,
			p.z + (Random(env) - HALF) * sz * mu};
		const float scale = c.sink_scale_per_volume > 0.0f
			? full * (c.sink_scale_low + (1.0f - c.sink_scale_low) * Random(env)) : 0.0f;
		if (at > last) break;
		const float gone = last > env.step ? static_cast<float>(at - env.step) / static_cast<float>(last - env.step) : 1.0f;
		const float y = p.y + spot.y - drop * gone;   // where that place of the hull is by then
		if (y < floorY) break;                         // on the sea floor: the sinking is over
		const Vec3 at3 = {spot.x, y, spot.z};
		const float depth = -y / mu;                  // map units under the water
		if (depth < 0.0f) Later(env, at, plan.sinkAbove, in, at3, scale);
		// a boat that died under water washes nothing up: the original asks each bone's height (Unit.lua:1908-1920) and none is this near the
		// surface on a dived hull (faf-fx-ref 184003, death/sub: no wash in eight stills); ours are random places in its whole box
		else if (depth < c.sink_surface_units && layer != DeathLayer::Sub) Later(env, at, plan.sinkSurface, in, at3, scale);
		else {
			Later(env, at, plan.sinkBurst, in, at3, scale);
			Later(env, at, plan.sinkBubble, in, at3, scale);
		}
		at += after;
	}
}

// a unit's own death: every step of its script at its time, those that its depth under water (map units) leaves out aside. Steps
// until the main one, played or not (the last start, if none is marked)
int32_t QueueScript(const FxEnv& env, const UnitGoneIn& in, const std::vector<DeathStep>& script, bool land, float bound,
	float sx, float sy, float sz) {
	const Vec3& p = in.now.pos;
	const float mu = env.config.death.map_unit;
	int32_t main = -1, latest = 0;
	for (const DeathStep& s: script) {
		const int32_t start = Rate::Steps(s.atS);
		if (s.main && main < 0) main = start;
		latest = std::max(latest, start);
		if (!land && s.depth >= 0.0f && (s.depth == 0.0f || -p.y / mu >= s.depth)) continue;
		if (s.mark >= 0) Later(env, env.step + start, MarkAsSet(s.mark), in, p, F(in.now.allyTeam));   // the size number of a mark is its side: a blast's own side sees it in fog
		for (int32_t i = 0; i < s.count && s.set >= 0; ++i) {
			const float x = p.x + (Random(env) - HALF) * s.box * sx * mu;
			const float y = p.y + (s.low + (s.high - s.low) * Random(env)) * sy * mu;
			const float z = p.z + (Random(env) - HALF) * s.box * sz * mu;
			Later(env, env.step + start + Rate::Steps(s.everyS * static_cast<float>(i)), s.set, in, {x, y, z}, bound * s.scale);
		}
	}
	return main < 0 ? latest : main;
}

// fx_death_sets: the wait (one draw), a structure's timed hits (four draws each), then the base and extra sets
DeathTimes QueueDeathSets(const FxEnv& env, const UnitGoneIn& in) {
	const DeathConfig& c = env.config.death;
	DeathTimes times;
	if (!c.enabled) return times;
	const Vec3& p = in.now.pos;
	const float mu = c.map_unit;
	const float sx = in.now.box[0] / mu, sy = in.now.box[1] / mu, sz = in.now.box[2] / mu;
	DeathLayer layer = LayerOf(c, p.y, env.world.groundHeight(env.world.ctx, p.x, p.z));
	// PARITY: a unit that stands on the ground in water is on the original's Land layer in the shallows, on Seabed below its switch
	// depth (faf-re unit/CUnitMotion.cpp:2129, :2141). Seabed has no blast by layer (lua/defaultexplosions.lua:233-315), as Sub here,
	// and neither sinks (lua/sim/Unit.lua:1980-1985)
	const bool stands = in.now.footing != UnitNow::Footing::None && (layer == DeathLayer::Water || layer == DeathLayer::Sub);
	if (stands) layer = in.now.footing == UnitNow::Footing::Land ? DeathLayer::Land : DeathLayer::Sub;
	times.bound = c.bound_xz_factor * (sx + sz);
	const SynUnitDef* def = UnitDef(env, in.now.defId);
	// PARITY: the death threads of UEL0401, URL0402, XRL0403, UAL0401, XSL0401 and the deputies' SCUDeath01 ask for no layer: they play
	// on the sea floor as on land. Nor do these walkers get the sinking effects there: lua/sim/Unit.lua ShallSink takes the Water
	// and Sub layers only, and an amphibious unit under water is on the Seabed layer (faf-re unit/CUnitMotion.cpp:2129, :2141)
	if (layer != DeathLayer::Air && def != nullptr && !in.now.beingBuilt && def->deathScript >= 0 &&
		def->deathScript < static_cast<int32_t>(env.defs.death.scripts.size())) {
		const std::vector<DeathStep>& script = env.defs.death.scripts[def->deathScript];
		times.main = QueueScript(env, in, script, layer == DeathLayer::Land, times.bound, sx, sy, sz);
		for (const DeathStep& s: script)
			if (s.main) times.marks = s.mainMarks;
		// a script of marks alone comes with the ordinary death
		times.scripted = std::any_of(script.begin(), script.end(), [](const DeathStep& s) { return s.set >= 0; });
		if (times.scripted) return times;
	}
	const float legacy = (sx + sz) * HALF;            // PARITY: GetAverageBoundingXZRadius: the timed run's threshold
	const DeathParts parts = PartsOfDeath(c, env.defs.death, KindOf(env, in.now.defId), layer, sx, sz, legacy,
		env.world.randomRange, env.world.ctx);
	const int32_t tick = Rate::Every(c.tick_s);
	int32_t at = env.step + parts.waitTicks * tick;
	if (parts.timed) {
		const int32_t lo = static_cast<int32_t>(c.timed_wait_ticks[0]);
		const int32_t hi = static_cast<int32_t>(c.timed_wait_ticks[1]);
		// PARITY: lua/defaultexplosions.lua:446-451: with a death animation the hits go on until it ends, whatever the size. It starts at
		// the kill, on a unit more than half built (lua/sim/Unit.lua:1575-1577)
		constexpr float MIN_BUILT = 0.5f;
		const bool animated = def != nullptr && def->deathAnimS > 0.0f && (!in.now.beingBuilt || in.now.build > MIN_BUILT);
		const int32_t animEnds = animated ? env.step + Rate::Steps(def->deathAnimS) : 0;
		int32_t n = 0;
		if (animated) {
			// as many as fit
		} else if (c.timed_count_per_legacy[0] > 0) {
			const int32_t low = static_cast<int32_t>(c.timed_count_per_legacy[1]);
			const int32_t roll = env.world.randomRange(env.world.ctx, low, std::max(low, c.timed_count_random_max));
			const float radius = (sx + sy + sz) * LEGACY_XYZ;
			n = static_cast<int32_t>(std::floor(c.timed_count_per_legacy[0] * radius * F(roll))) + 1;
		} else {
			n = std::max(1, static_cast<int32_t>(std::floor(std::max(sx, sz) * c.timed_count_per_legacy[1] + HALF)));
		}
		const float off = c.timed_offset_box_fraction * HALF;
		for (int32_t i = 0; animated ? at < animEnds : i < n; ++i) {
			const float x = p.x + (Random(env) * SPAN - 1) * off * sx * mu;
			const float y = p.y + Random(env) * sy * mu;
			const float z = p.z + (Random(env) * SPAN - 1) * off * sz * mu;
			Later(env, at, env.defs.death.timedSet, in, {x, y, z}, times.bound);
			at += std::max(1, env.world.randomRange(env.world.ctx, lo, hi)) * tick;
		}
		// the original's waits are cut to one tick, so it finds the animation over within one: a longer wait of ours may not carry the
		// blast past the hull, which stands that long (Core/Wrecks/DeathTiming.h BUILDING_BLAST_S)
		if (animated && at > animEnds) at = std::min(at, std::max(animEnds + tick, env.step + parts.waitTicks * tick));
		at += c.timed_pause_ticks * tick;
	}
	const Vec3 middle = {p.x, p.y + sy * mu * HALF, p.z};
	if (parts.base >= 0) Later(env, at, parts.base, in, middle, times.bound);
	if (parts.extra >= 0) Later(env, at, parts.extra, in, middle, times.bound);
	times.main = at - env.step;
	if (!stands) QueueSinkSets(env, in, layer, sx, sy, sz);
	return times;
}

void RingMark(const FxEnv& env, const Vec3& pos) {
	Scorch e;
	e.weaponDef = env.defs.giantScorchWeapon;
	e.pos = pos;
	e.source = ScorchSource::Death;
	env.out.Raise(e);
}

// fx_blasts: a finished experimental's death: the largest core, its blast and a ring of marks
void GiantDeath(const FxEnv& env, const UnitGoneIn& in, const DeathTimes& times) {
	// PARITY: lua/defaultexplosions.lua:233-326: an experimental without a script of its own dies by layer and size as any unit, with one mark
	if (times.scripted || env.config.death.one_timeline) return;   // the sets are the whole death
	const SynUnitDef* d = UnitDef(env, in.now.defId);
	if (d == nullptr || !d->giant || in.now.beingBuilt) return;
	const Vec3& p = in.now.pos;
	const Vec3 high = {p.x, p.y + env.config.blast.giant_lift, p.z};
	Spawn(env, env.defs.giantCore, high, UP, Priority::Death);
	if (Mapped(env.config, "UnitDestroyed", "Blast"))
		ForwardBlast(env, BlastClass::ExperimentalDeath, BlastFamily::Cannon, Faction::Human, high, -1);
	if (env.defs.giantScorchWeapon < 0 || !Mapped(env.config, "UnitDestroyed", "Scorch")) return;
	const float r = env.config.blast.giant_ring;
	RingMark(env, p);
	RingMark(env, {p.x + r, p.y, p.z});
	RingMark(env, {p.x, p.y, p.z + r});
	RingMark(env, {p.x - r, p.y, p.z});
	RingMark(env, {p.x, p.y, p.z - r});
}

// the wreck to come at this place: hidden until `show`, then it smokes when the size is known
void AwaitWreck(const FxEnv& env, const UnitGoneIn& in, const SynUnitDef& d, int32_t show, bool smokes) {
	const CriteriaTimingConfig& c = env.config.criteria;
	HideWait w;
	w.x = in.now.pos.x;
	w.z = in.now.pos.z;
	w.reach = std::max(c.hide_reach_min, d.footprintRadius * c.map_unit * c.hide_reach_per_radius);
	w.show = show;
	w.ends = env.step + Rate::Steps(c.hide_wait_s);
	if (smokes && d.wreckSmokes) {
		const float mu = env.config.death.map_unit;
		w.unit = in.unit;
		w.defId = in.now.defId;
		w.sx = in.now.box[0] / mu;
		w.sy = in.now.box[1] / mu;
		w.sz = in.now.box[2] / mu;
	}
	env.state.hideWaits.push_back(w);
}

// PARITY: lua/sim/Unit.lua:1828 and lua/defaultexplosions.lua:233: a death goes by the unit's layer. One in the shallows, above its
// switch depth, is on Land (faf-re unit/CUnitMotion.cpp:2129), as QueueDeathSets has it
DeathMedium MediumOf(const FxEnv& env, const UnitNow& u) {
	const DeathMedium medium = MediumOfDeath(env.config.criteria, u.pos.y, env.world.groundHeight(env.world.ctx, u.pos.x, u.pos.z));
	return medium == DeathMedium::Water && u.footing == UnitNow::Footing::Land ? DeathMedium::Land : medium;
}

// PARITY: lua/sim/Unit.lua CreateWreckageProp: the wreck a reclaimed unit leaves on land smokes as any other. A captured unit leaves
// none: its wait runs out unused
void QuietWreck(const FxEnv& env, const UnitGoneIn& in) {
	if (!env.config.core.criteria_owns_hits || !env.config.death.one_timeline || in.now.beingBuilt) return;
	const SynUnitDef* d = UnitDef(env, in.now.defId);
	if (d == nullptr || MediumOf(env, in.now) != DeathMedium::Land) return;
	AwaitWreck(env, in, *d, env.step, true);
}

// gfx_criteria_fx: the death for the criteria effects; a land death's wreck waits for the main blast
void CriteriaDeath(const FxEnv& env, const UnitGoneIn& in, const DeathTimes& times) {
	if (!env.config.core.criteria_owns_hits) return;   // crit_fx_off: the gadget is off; port 02-078 #5: a killed construction site still gets the main blast and debris (PARITY: 02-078)
	const CriteriaTimingConfig& c = env.config.criteria;
	const Vec3& p = in.now.pos;
	const DeathMedium medium = MediumOf(env, in.now);
	const bool one = env.config.death.one_timeline && times.main >= 0;
	if (Mapped(env.config, "UnitDestroyed", "CritDeath")) {
		CritDeath e;
		e.defId = in.now.defId;
		e.unit = in.unit;
		e.team = std::max(0, in.now.team);
		e.pos = p;
		e.medium = medium;
		e.heading = in.now.heading;
		// PARITY: lua/defaultexplosions.lua:233-275: a unit on the Land layer marks the ground. So does a shot down aircraft, which is
		// on Land before its impact (faf-re unit/CUnitMotion.cpp:2146-2160)
		e.marks = static_cast<uint8_t>(medium == DeathMedium::Land ? std::clamp(times.marks, 0, 255) : 0);   // DESIGN: the field's range
		if (one) {
			e.bound = times.bound;
			e.mainS = F(times.main) / F(Rate::StepsPerSecond());
			for (int i = 0; i < 3; ++i) e.size[i] = in.now.box[i] / env.config.death.map_unit;   // DESIGN: three axes
		}
		e.seen = env.world.seen(env.world.ctx, SightPos(in.now));
		env.out.Raise(e);
	}
	const SynUnitDef* d = UnitDef(env, in.now.defId);
	if (d == nullptr || medium != DeathMedium::Land) return;
	CriteriaRng rng(in.unit);
	const float mainAt = one ? F(times.main) / F(Rate::StepsPerSecond()) : MainBlastAfterS(c, d->footprintRadius, medium, d->structure, rng);
	AwaitWreck(env, in, *d, env.step + static_cast<int32_t>(std::ceil(mainAt * F(Rate::StepsPerSecond()))) + Rate::Steps(c.hide_after_s),
		one && !in.now.beingBuilt);
}

// ---------------------------------------------------------------- the step

float PoolScale(float start, float progress) {
	if (progress <= start) return 1;
	const float k = (progress - start) / (1 - start);
	return 1 - k * k;
}

// DESIGN: Grey A4 lights live 2.86 s at a 0.2 s cadence. Interleave the three arcs so the bright
// parts of consecutive pulses don't pile up. The original angle draw still jitters each point.
constexpr int32_t GREY_SLOT = 2, GREY_ARCS = 3;          // DATA: slot_letters and build.slots
float GreyPoolTurn(int32_t unit, int32_t pulse, int32_t arc, float draw) {
	constexpr int32_t PULSES = 15, STRIDE = 4;             // coprime stride visits all cells before reuse
	constexpr float JITTER = 0.4f;                          // central 40% of each cell
	const int32_t cell = arc * PULSES + ((pulse % PULSES) * STRIDE + unit % PULSES) % PULSES;
	return (F(cell) + HALF + JITTER * (draw - HALF)) / F(GREY_ARCS * PULSES);
}

// one builder slot's sets at a unit under construction; three draws per set, refused by the budget or not
void BuildAt(const FxEnv& env, int32_t unit, int32_t slot) {
	const BuildSlot& s = env.defs.buildSlots[slot];
	const int32_t period = std::max(1, s.period);
	if (env.step % period != 0) return;
	UnitNow now;
	if (!env.world.unit(env.world.ctx, unit, now) || !(now.build < 1)) return;
	const float h = now.height, mapUnit = env.config.death.map_unit;
	const float wide = now.box[0] / mapUnit, deep = now.box[2] / mapUnit;           // DESIGN: two axes, x and z
	const bool ring = s.sizePerExtent > 0.0f;
	const bool greyPool = slot == GREY_SLOT && s.pool && s.effects.size() == GREY_ARCS;
	int32_t arc = 0;
	const float size = ring ? s.sizePerExtent * (wide + deep) : s.sizeGrowth > 0.0f ? 1.0f + s.sizeGrowth * deep * now.build : 0.0f;
	for (const EffectRef& effect : s.effects) {
		if (s.pool && PoolScale(env.config.build.pool_shrink_progress, now.build) < 1) continue;
		const float a = Random(env), b = Random(env), c = Random(env);
		float x = now.pos.x + (a - HALF) * h, y = now.pos.y + b * h * now.build, z = now.pos.z + (c - HALF) * h;
		if (ring) {
			constexpr float TURN = 6.2831853f, LOW = 0.3f, UNEVEN = 0.1f;       // PARITY: aeon_being_built_ambient_02, _03: heights, the ring's unevenness
			const float r = size * mapUnit * (1.0f + UNEVEN * (c - HALF));
			const float turn = greyPool ? GreyPoolTurn(unit, env.step / period, arc++, a) : a;
			x = now.pos.x + std::cos(turn * TURN) * r;
			y = now.pos.y + b * LOW * mapUnit;
			z = now.pos.z + std::sin(turn * TURN) * r;
		} else if (s.sizeGrowth > 0.0f) {
			constexpr float LOW = 0.5f;                                         // PARITY: seraphim_being_built_ambient_03 to _05: over the unit's middle, 0 to 0.5 up, times the size
			x = now.pos.x;
			y = now.pos.y + b * LOW * size * mapUnit;
			z = now.pos.z;
		}
		if (!Spawn(env, effect, {x, y, z}, UP, Priority::Death, size)) continue;
		BuildSet e;
		e.unit = unit;
		e.defId = now.defId;
		e.slot = slot;
		e.effect = effect.effect;
		e.pos = {x, y, z};
		env.out.Raise(e);
	}
}

void BuildSets(const FxEnv& env) {
	if (!env.config.build.enabled) return;
	for (const int32_t unit : env.state.building.AscendingIds())   // no add or remove inside
		BuildAt(env, unit, env.state.slot[env.state.building.SlotOf(unit)]);
}

// a death or damage-state set at a place; the DeathSet event says what was spawned
void SpawnSet(const FxEnv& env, int32_t set, int32_t unit, int32_t defId, const Vec3& pos, Priority priority, float scale = 0.0f) {
	if (set < 0 || set >= static_cast<int32_t>(env.defs.deathSets.size())) return;
	const EffectRef& effect = env.defs.deathSets[set];
	// PARITY: the original has no effect cap (VFX-001 R10; WVFX-DTH-001 R14): a death's own sets are never dropped
	if (!Spawn(env, effect, pos, UP, priority, scale, {}, priority != Priority::Death)) return;
	DeathSet e;
	e.unit = unit;
	e.defId = defId;
	e.effect = effect.effect;
	e.pos = pos;
	e.priority = priority;
	env.out.Raise(e);
}

// a death script's own mark on the ground, or its large look (its own row asks for it, so the event map does not)
void RaiseGroundMark(const FxEnv& env, int32_t mark, const Vec3& pos, int32_t allyTeam) {
	if (mark >= static_cast<int32_t>(env.defs.death.marks.size())) return;
	const DeathGroundMark& m = env.defs.death.marks[mark];
	if (m.blast != ScriptTree::None) {
		ScriptBlast e;
		e.tree = m.blast;
		e.pos = pos;
		e.allyTeam = allyTeam;
		env.out.Raise(e);
		return;
	}
	if (!Mapped(env.config, "UnitDestroyed", "Scorch")) return;
	const float mu = env.config.death.map_unit;
	Scorch e;
	e.pos = pos;
	e.size = m.width * mu;
	e.lifeS = m.lifeS > 0.0f ? m.lifeS : -1.0f;
	e.cutoff = m.cut * mu;
	e.source = m.burn ? ScorchSource::ScriptScorch : ScorchSource::Script;
	e.seen = env.world.seen(env.world.ctx, pos);
	env.out.Raise(e);
}

// due entries spawn in the order made; the rest close up
void DueSets(const FxEnv& env) {
	std::vector<PendingSet>& pending = env.state.pending;
	size_t kept = 0;
	for (size_t i = 0; i < pending.size(); ++i) {
		const PendingSet p = pending[i];
		if (env.step < p.at) pending[kept++] = p;
		else if (const int32_t mark = MarkOfSet(p.set); mark >= 0) RaiseGroundMark(env, mark, p.pos, static_cast<int32_t>(p.scale));
		else SpawnSet(env, p.set, p.unit, p.defId, p.pos, Priority::Death, p.scale);
	}
	pending.resize(kept);
}

// one due state of a damaged unit: per emitter one alternative, each of its sets at a random place in the box
void StateEmitters(const FxEnv& env, int32_t unit, const UnitNow& now, const DamageState& state, int32_t emitters) {
	const float mu = env.config.death.map_unit;
	const float sx = now.box[0] / mu, sy = now.box[1] / mu, sz = now.box[2] / mu;
	const int32_t choices = static_cast<int32_t>(state.alternatives.size());
	for (int32_t i = 0; i < emitters && choices > 0; ++i) {
		const int32_t pick = env.world.randomRange(env.world.ctx, 1, choices) - 1;
		for (const int32_t set : state.alternatives[pick]) {
			const float x = now.pos.x + (Random(env) - HALF) * sx * mu;
			const float y = now.pos.y + Random(env) * sy * mu;
			const float z = now.pos.z + (Random(env) - HALF) * sz * mu;
			SpawnSet(env, set, unit, now.defId, {x, y, z}, Priority::State);
		}
	}
}

// false: the unit is no longer tracked
bool DamagedUnit(const FxEnv& env, int32_t unit) {
	UnitNow now;
	if (!env.world.unit(env.world.ctx, unit, now)) return false;
	const float share = now.maxHealth > 0 ? now.health / now.maxHealth : 1;
	if (share > env.defs.death.topFraction) return false;   // healed above every threshold
	if (now.build < 1) return true;
	const int32_t cls = DamageClassOf(KindOf(env, now.defId));
	const uint32_t active = ActiveStates(env.defs.death, cls, share);
	if (active == 0) return false;
	const float mu = env.config.death.map_unit;
	const int32_t emitters = DamageEmitters(env.config.death,
		(now.box[0] / mu) * (now.box[1] / mu) * (now.box[2] / mu));
	const std::vector<DamageState>& states = env.defs.death.states[cls];
	const int32_t slot = env.state.damaged.SlotOf(unit);
	ReachStates(env, slot, active, false);                 // repaired, or health lost without a hit
	for (int32_t s = 0; s < DEATH_STATES && s < static_cast<int32_t>(states.size()); ++s) {
		int32_t& next = env.state.stateNext[s][slot];
		if ((active & (1u << s)) == 0 || env.step < next) continue;
		next = env.step + Rate::Every(env.config.death.state_repeat_s);
		StateEmitters(env, unit, now, states[s], emitters);
	}
	return true;
}

void DamageStates(const FxEnv& env) {
	if (!env.config.death.enabled || env.step % Rate::Every(env.config.death.scan_s) != 0) return;
	if (env.state.damaged.Size() == 0) return;
	const auto ascending = env.state.damaged.AscendingIds();
	const std::vector<int32_t> ids(ascending.begin(), ascending.end());   // units leave the index inside the loop
	for (const int32_t unit : ids)
		if (!DamagedUnit(env, unit)) ForgetDamaged(env.state, unit);
}

void ShowWrecks(const FxEnv& env) {
	std::erase_if(env.state.hidden, [&](const HiddenFeature& h) {
		if (env.step < h.show) return false;
		env.out.showFeatures.push_back(h.feature);   // the caller skips a feature that is gone
		return true;
	});
	std::erase_if(env.state.hideWaits, [&](const HideWait& w) { return env.step > w.ends; });
}

} // namespace

void OnUnitDamaged(const FxEnv& env, const UnitHitIn& in) {
	ConfirmHit(env, in);
	TrackDamage(env, in.unit, in.damage);
}

void OnUnitDestroyed(const FxEnv& env, const UnitGoneIn& in) {
	ForgetBeamEffects(env, in.unit);
	if (in.unit >= 0 && in.unit < static_cast<int32_t>(env.state.lastConfirm.size())) env.state.lastConfirm[in.unit] = -1;
	RaiseDeath(env, in);
	ForgetBuilding(env.state, in.unit);
	ForgetDamaged(env.state, in.unit);
	if (in.quiet) {
		QuietWreck(env, in);
		return;
	}
	RaiseFogDeath(env, in.now);
	const DeathTimes times = in.setsLater ? DeathTimes{} : QueueDeathSets(env, in);
	GiantDeath(env, in, times);
	CriteriaDeath(env, in, times);
}

void OnDeathSets(const FxEnv& env, const UnitGoneIn& in) {
	if (!in.quiet) QueueDeathSets(env, in);
}

void OnUnitCreated(const FxEnv& env, int32_t unit, int32_t defId, float build) {
	if (!env.config.build.enabled) return;
	const SynUnitDef* d = UnitDef(env, defId);
	if (d == nullptr || d->buildSlot < 1 || d->buildSlot > BUILD_SLOTS || !(build < 1)) return;
	if (env.defs.buildSlots[d->buildSlot].effects.empty()) return;
	const DenseIndex::Slot slot = env.state.building.Add(unit);
	if (slot != DenseIndex::NONE) env.state.slot[slot] = d->buildSlot;
}

void OnUnitFinished(const FxEnv& env, int32_t unit) { ForgetBuilding(env.state, unit); }

namespace {

// the places of a fresh wreck that smoke, from the moment it shows
void QueueWreckSmoke(const FxEnv& env, const HideWait& w, const Vec3& pos) {
	const DeathConfig& c = env.config.death;
	const int32_t set = env.defs.death.wreckSmoke;
	if (!c.enabled || w.unit < 0 || set < 0) return;
	const int32_t n = static_cast<int32_t>(std::floor(c.wreck_smoke_per_size * (w.sx + w.sy + w.sz))) + 1;
	const float mu = c.map_unit;
	UnitGoneIn in;
	in.unit = w.unit;
	in.now.defId = w.defId;
	for (int32_t i = 0; i < n; ++i) {
		const float x = pos.x + (Random(env) - HALF) * c.wreck_smoke_box * w.sx * mu;
		const float y = pos.y + Random(env) * HALF * w.sy * mu;     // DESIGN: the lower half, where a burnt hull still stands
		const float z = pos.z + (Random(env) - HALF) * c.wreck_smoke_box * w.sz * mu;
		const float scale = c.wreck_smoke_scale[0] + (c.wreck_smoke_scale[1] - c.wreck_smoke_scale[0]) * Random(env);
		Later(env, std::max(w.show, env.step), set, in, {x, y, z}, scale);
	}
}

} // namespace

// gfx_criteria_fx: the newest waiting death near a unit wreck hides it until its main blast
void OnFeatureCreated(const FxEnv& env, int32_t feature, int32_t defId, const Vec3& pos) {
	if (!env.config.core.criteria_owns_hits) return;
	if (defId < 0 || defId >= static_cast<int32_t>(env.defs.features.size()) || !env.defs.features[defId].unitWreck) return;
	std::vector<HideWait>& waits = env.state.hideWaits;
	for (size_t i = waits.size(); i > 0; --i) {
		const HideWait w = waits[i - 1];
		if (!(std::abs(w.x - pos.x) + std::abs(w.z - pos.z) < w.reach)) continue;
		waits.erase(waits.begin() + static_cast<std::ptrdiff_t>(i - 1));
		QueueWreckSmoke(env, w, pos);
		if (w.show > env.step) {
			env.out.hideFeatures.push_back(feature);
			std::erase_if(env.state.hidden, [&](const HiddenFeature& h) { return h.feature == feature; });
			env.state.hidden.push_back({feature, w.show, 1, 1});
		}
		return;
	}
}

void OnFeatureDestroyed(const FxEnv& env, int32_t feature) {
	ForgetWreck(env.state.wrecks, feature, env.out);
	// Keep the original timed show queue. The flag only prevents a save from hiding a recycled id on load.
	for (HiddenFeature& h : env.state.hidden)
		if (h.feature == feature) h.live = h.noDraw = 0;
}

void StepPart(const FxEnv& env, FxPart part) {
	switch (part) {
		case FxPart::Build:
			BuildSets(env);
			break;
		case FxPart::Deaths:
			DueSets(env);
			DamageStates(env);
			break;
		case FxPart::Wrecks:
			if (env.config.wreck.enabled)
				StepWrecks(env.state.wrecks, env.config.wreck, env.defs.wreck, env.step, env.world, env.out);
			break;
	}
}

void StepFx(const FxEnv& env, uint32_t later) {
	for (const FxPart part : {FxPart::Build, FxPart::Deaths})
		if ((later & PartBit(part)) == 0) StepPart(env, part);
	ShowWrecks(env);   // no draw, no spawn: its place among the parts does not matter
	if ((later & PartBit(FxPart::Wrecks)) == 0) StepPart(env, FxPart::Wrecks);
}

} // namespace KT1::Core::Fx

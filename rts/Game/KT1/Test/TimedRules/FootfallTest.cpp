/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core: footfall damage (REQ CMB-017 v2, SPC-014 R4), engine-free. Fixture values are invented
// (DESIGN): a footfaller of amount 100, radius and step 10 elmos, its foot 6 elmos to the side of its body.

#include "../KT1Test.h"

#include "Game/KT1/Core/TimedRules/TimedSave.h"
#include "Game/KT1/Core/TimedRules/TimedState.h"

#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace KT1::Core::TimedRules;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t PLAIN = 0, WALKER = 1, EXPERIMENTAL = 2;     // unit defs

struct FakeUnit {
	int32_t def = PLAIN, team = 0;
	float hp = 100, maxHp = 100;
	float pos[3] = {};
	float midDy = 0;                          // MidPosition above Position (a tall unit's centre sits its radius up)
	float vel[3] = {};
	float radius = 10;
	bool dead = false, neutral = false, air = false, order = false, stunParam = false;
};

struct FakeWorld : TimedWorld {
	std::map<int32_t, FakeUnit> units;
	std::map<int32_t, float> paralyze;
	struct Dam { int32_t unit; float damage; int32_t attacker; };
	std::vector<Dam> damaged;
	std::map<int32_t, float> armour;          // by unit def; unlisted counts 1
	std::vector<std::string> armourTypes;     // every damage type asked about
	bool damageLive = true;                   // the Damage rule is live (DamageActive)
	TimedState* state = nullptr;

	bool ValidUnit(int32_t u) override { return units.count(u) != 0; }
	bool DeadUnit(int32_t u) override { return units.count(u) && units[u].dead; }
	int32_t UnitTeam(int32_t u) override { return units.count(u) ? units[u].team : NONE; }
	int32_t UnitDef(int32_t u) override { return units.count(u) ? units[u].def : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b || (a <= 1 && b <= 1 && a >= 0 && b >= 0); }   // 0 and 1 allied
	bool Neutral(int32_t u) override { return units.count(u) && units[u].neutral; }
	bool Health(int32_t u, float& h, float& m) override { if (!units.count(u)) return false; h = units[u].hp; m = units[u].maxHp; return true; }
	bool Position(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; return true; }
	bool MidPosition(int32_t u, float (&p)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) p[i] = units[u].pos[i]; p[1] += units[u].midDy; return true; }
	bool Velocity(int32_t u, float (&v)[3]) override { if (!units.count(u)) return false; for (int i = 0; i < 3; ++i) v[i] = units[u].vel[i]; return true; }
	float Radius(int32_t u) override { return units.count(u) ? units[u].radius : 0; }
	bool InAirLayer(int32_t u) override { return units.count(u) && units[u].air; }
	bool HasOrder(int32_t u) override { return units.count(u) && units[u].order; }
	void UnitsInSphere(const float (&p)[3], float r, std::vector<int32_t>& out) override {   // as the engine's: by MidPosition, height included
		for (auto it = units.rbegin(); it != units.rend(); ++it) {   // descending: the core must sort
			const float dx = it->second.pos[0] - p[0], dy = it->second.pos[1] + it->second.midDy - p[1], dz = it->second.pos[2] - p[2];
			if (dx * dx + dy * dy + dz * dz <= r * r) out.push_back(it->first);
		}
	}
	void UnitsInCylinder(float x, float z, float r, std::vector<int32_t>& out) override {   // as the engine's after the fix: base XZ, height not pre-filtered
		for (auto& [id, u] : units) { const float dx = u.pos[0] - x, dz = u.pos[2] - z; if (dx * dx + dz * dz <= r * r) out.push_back(id); }
	}
	void SetParalyze(int32_t u, float d) override { paralyze[u] = d; }
	void Destroy(int32_t u, int32_t a) override {
		units.erase(u);
		if (state) TimedUnitDestroyed(*state, u);
		(void)a;
	}
	void DamageUnit(int32_t u, float d, int32_t a) override { damaged.push_back({u, d, a}); }
	struct FeatHit { float x, z, r, damage; int32_t attacker; };
	std::vector<FeatHit> featureHits;
	void DamageFeaturesInBlast(const float (&p)[3], float r, float d, int32_t a) override { featureHits.push_back({p[0], p[2], r, d, a}); }
	void UnitsInBlast(const float (&p)[3], float r, std::vector<int32_t>& out) override {   // as Doors::InBlast: touched by the body, a ball here
		if (!bodies) { TimedWorld::UnitsInBlast(p, r, out); return; }
		for (auto it = units.rbegin(); it != units.rend(); ++it) {
			const FakeUnit& u = it->second;
			const float dx = u.pos[0] - p[0], dy = u.pos[1] - p[1], dz = u.pos[2] - p[2];
			if (std::sqrt(dx * dx + dy * dy + dz * dz) - u.radius <= r) out.push_back(it->first);
		}
	}
	bool bodies = false, seabed = false;
	std::vector<std::array<float, 2>> feet;      // the model's points, in the world
	int32_t FootPoints(int32_t) override { return static_cast<int32_t>(feet.size()); }
	bool FootPoint(int32_t, int32_t i, float (&p)[3]) override { p[0] = feet.at(i)[0]; p[1] = 0; p[2] = feet.at(i)[1]; return true; }
	bool OnSeabed(int32_t) override { return seabed; }
	bool DamageActive() override { return damageLive; }
	float ArmourMult(int32_t def, const char* type) override {
		armourTypes.push_back(type != nullptr ? type : "");
		const auto it = armour.find(def);
		return it == armour.end() ? 1.0f : it->second;
	}
	bool StunParam(int32_t u) override { return units.count(u) && units[u].stunParam; }
	void WriteStunParam(int32_t u, bool on) override { if (units.count(u)) units[u].stunParam = on; }
	void RequestEnergy(int32_t, float, int32_t, int32_t) override {}
	void Show(const ChargeProgress&) override {}
	void Show(const ChargeFired&) override {}
};

TimedDefs Defs() {
	TimedDefs d;
	d.units.resize(3);
	d.units[WALKER].footfallAmount = 100.0f;
	d.units[WALKER].footfallRadiusElmos = 10.0f;
	d.units[WALKER].footfallStepElmos = 10.0f;
	return d;
}

struct Fixture {
	Fixture() : defs(Defs()), params(MakeTimedParams(config, 30)), cx{defs, params} {
		state.Init(64, config);
		world.state = &state;
	}
	void Add(int32_t id, FakeUnit u) { world.units[id] = u; TimedUnitCreated(state, cx, id, u.def); }
	void Run(int32_t& step) { RunFootfall(state, cx, ++step, world); }
	void MoveTo(int32_t id, float x, int32_t& step) { world.units[id].pos[0] = x; Run(step); }
	TimedRulesConfig config;
	TimedDefs defs;
	TimedParams params;
	TimedContext cx;
	TimedState state;
	FakeWorld world;
};

FakeUnit At(float x, float z, int32_t team, int32_t def = PLAIN) {
	FakeUnit u;
	u.pos[0] = x; u.pos[2] = z; u.team = team; u.def = def;
	return u;
}

int Hits(const FakeWorld& w, int32_t unit) {
	int n = 0;
	for (const FakeWorld::Dam& d : w.damaged) if (d.unit == unit) ++n;
	return n;
}

} // namespace

KT1_CASE("TMR-CRUSH-ROSTER", "generated units match built-in foot and tread rules without changing fixture or design codes") {
	const TimedRulesConfig config;
	for (const auto& row : config.footfalls) {
		KT1_CHECK(row.Matches(row.unit_code, false));
		KT1_CHECK(!row.Matches(row.roster_code, false));
		KT1_CHECK(!row.Matches("T4-LAND-MEGA-X", true));   // URL0401 has no footfall weapon
		KT1_CHECK(!row.Matches("T4-LAND-MEGA-A", true));
	}
	KT1_CHECK(config.footfalls.at(0).unit_code == "UAL0401" && config.footfalls.at(0).Matches("T4-LAND-MEGA-Y", true));
	KT1_CHECK(config.footfalls.at(1).unit_code == "URL0402" && config.footfalls.at(1).Matches("T4-LAND-MEGA-B-X", true));
	KT1_CHECK(config.footfalls.at(0).amount == 3500.0f && config.footfalls.at(1).amount == 1500.0f && config.footfalls.at(2).amount == 2500.0f);
	KT1_CHECK(config.footfalls.at(3).amount == 3500.0f && config.footfalls.at(0).radius_mu == 1.0f);
	KT1_CHECK(config.footfalls.at(2).unit_code == "XRL0403" && config.footfalls.at(2).Matches("T4-LAND-MEGA-C-X", true));
	KT1_CHECK(config.footfalls.at(3).unit_code == "XSL0401" && config.footfalls.at(3).Matches("T4-LAND-MEGA-Z", true));
	const auto& tread = config.treadCrushes.at(0);
	KT1_CHECK(tread.Matches("UEL0401", false));
	KT1_CHECK(tread.Matches("T4-LAND-MEGA-A", true));
	KT1_CHECK(!tread.Matches("T4-LAND-MEGA-A", false));
	KT1_CHECK(tread.amount == 400.0f && tread.radius_mu == 1.2f && tread.pulse_s == 0.4f);
	const FootfallConfig explicitRow{"URL0402", 80, 1, 2};
	KT1_CHECK(!explicitRow.Matches("T4-LAND-MEGA-B-X", true));
	KT1_CHECK(!explicitRow.Matches("", true));
}

KT1_CASE("TMR-FOOTFALL-1", "a moving walker damages the enemy under its alternating foot once per step of travel, and nothing while stationary; a jump reseeds") {
	Fixture f;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	f.Add(2, At(10, -6, 2));                 // under the first foot (side -)
	f.Add(3, At(20, 6, 2));                  // under the second foot (side +)
	f.Add(4, At(21, -6, 2));                 // 9 from a foot at (30, -6), 14 from the true foot at (35, -6): hit only if the stationary travel were kept
	f.Add(5, At(35, -6, 2));                 // under the third foot (side -)
	f.Add(6, At(100, 6, 2));                 // a jump's foot if the jump planted one (side +)
	f.Add(7, At(112, 6, 2));                 // under the foot after the jump (side +)
	int32_t step = 0;
	f.Run(step);                             // first sight: seeds, no footfall
	KT1_CHECK(f.world.damaged.empty());
	f.MoveTo(1, 5, step);
	KT1_CHECK(f.world.damaged.empty());      // half a step of travel
	f.MoveTo(1, 10, step);
	KT1_CHECK_EQ(Hits(f.world, 2), 1);
	KT1_CHECK(std::fabs(f.world.damaged[0].damage - 100.0f) < 1e-6f);
	KT1_CHECK_EQ(f.world.damaged[0].attacker, 1);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
	f.MoveTo(1, 15, step);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 1);   // once per step of travel, not per frame
	f.MoveTo(1, 20, step);
	KT1_CHECK_EQ(Hits(f.world, 3), 1);       // the other foot now
	KT1_CHECK_EQ(Hits(f.world, 2), 1);
	f.MoveTo(1, 25, step);                   // half a step of travel...
	f.world.units[1].vel[0] = 0;             // ...then stationary: the travel is forgotten
	f.Run(step);
	f.Run(step);
	f.world.units[1].vel[0] = 1;
	f.MoveTo(1, 30, step);
	KT1_CHECK_EQ(Hits(f.world, 4), 0);       // 5 more travelled, not 10: no footfall at 30
	f.MoveTo(1, 35, step);
	KT1_CHECK_EQ(Hits(f.world, 5), 1);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 3);
	f.MoveTo(1, 100, step);                  // a jump of 65, over twice the step: reseeds, no footfall
	KT1_CHECK_EQ(Hits(f.world, 6), 0);
	f.MoveTo(1, 112, step);
	KT1_CHECK_EQ(Hits(f.world, 7), 1);
	KT1_CHECK_EQ(Hits(f.world, 6), 0);
}

KT1_CASE("TMR-FOOTFALL-2", "at the footfall: the walker itself, allies, the air, the dead, Experimental armour and outside the radius are spared; neutral counts as an enemy and the edge takes full damage") {
	Fixture f;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	f.Add(2, At(20, -6, 2));                 // on the edge of the foot at (10, -6): full damage
	f.Add(3, At(21, -6, 2));                 // outside the radius
	f.Add(4, At(10, -6, 1));                 // allied team, at the foot itself
	FakeUnit air = At(10, -6, 2); air.air = true; f.Add(5, air);
	f.Add(6, At(10, -6, 2, EXPERIMENTAL));   // Experimental armour: immune
	FakeUnit neu = At(10, -6, 0); neu.neutral = true; f.Add(7, neu);
	FakeUnit dead = At(10, -6, 2); dead.dead = true; f.Add(8, dead);
	FakeUnit above = At(10, -6, 2); above.pos[1] = 11; f.Add(9, above);   // over the foot, 11 up: outside in 3-D
	f.world.armour[EXPERIMENTAL] = 0.0f;
	int32_t step = 0;
	f.Run(step);
	f.MoveTo(1, 10, step);                   // the foot lands at (10, -6)
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 2);
	KT1_CHECK_EQ(f.world.damaged[0].unit, 2);          // id order
	KT1_CHECK_EQ(f.world.damaged[1].unit, 7);
	KT1_CHECK(std::fabs(f.world.damaged[0].damage - 100.0f) < 1e-6f);   // the edge: no falloff
	KT1_CHECK(std::fabs(f.world.damaged[1].damage - 100.0f) < 1e-6f);
	KT1_CHECK_EQ(f.world.damaged[0].attacker, 1);
	KT1_CHECK_EQ(Hits(f.world, 1), 0);       // itself
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
	KT1_CHECK_EQ(Hits(f.world, 4), 0);
	KT1_CHECK_EQ(Hits(f.world, 5), 0);
	KT1_CHECK_EQ(Hits(f.world, 6), 0);
	KT1_CHECK_EQ(Hits(f.world, 8), 0);
	KT1_CHECK_EQ(Hits(f.world, 9), 0);
	KT1_CHECK(!f.world.armourTypes.empty());
	KT1_CHECK(f.world.armourTypes.back() == "quake");
}

KT1_CASE("TMR-FOOTFALL-3", "a walker that is no footfaller never fires, and a destroyed footfaller stops firing at once") {
	Fixture f;
	FakeUnit plain = At(0, 100, 0, PLAIN); plain.vel[0] = 1; f.Add(1, plain);   // walks, but is no footfaller
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1; f.Add(2, w);
	f.Add(3, At(10, 94, 2));                 // where the plain walker's foot would land
	f.Add(4, At(10, -6, 2));                 // where the footfaller's foot lands
	int32_t step = 0;
	f.Run(step);
	f.MoveTo(1, 10, step);
	f.MoveTo(2, 10, step);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
	KT1_CHECK_EQ(Hits(f.world, 4), 1);       // the footfaller fires
	KT1_CHECK(f.state.footfallers.Contains(2));
	KT1_CHECK(!f.state.footfallers.Contains(1));
	f.world.units.erase(2);
	TimedUnitDestroyed(f.state, 2);
	KT1_CHECK(!f.state.footfallers.Contains(2));
	f.MoveTo(1, 20, step);
	f.MoveTo(1, 30, step);
	KT1_CHECK_EQ(Hits(f.world, 4), 1);       // never again
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
}

KT1_CASE("TMR-FOOTFALL-4", "a victim whose MidPosition sits far above its base Position is hit at the foot (the test is the base Position, as the original DamageArea's GetPosition), while a base raised above the foot is outside the radius") {
	Fixture f;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	FakeUnit tall = At(10, -6, 2); tall.midDy = 80; f.Add(2, tall);   // centre 80 up: outside any 10-elmo sphere about the foot, its base under it
	FakeUnit raised = At(10, -6, 2); raised.pos[1] = 11; f.Add(3, raised);   // base 11 above the foot: outside the radius in base 3-D
	int32_t step = 0;
	f.Run(step);                             // first sight: seeds, no footfall
	f.MoveTo(1, 10, step);                   // the foot lands at (10, -6)
	KT1_CHECK_EQ(Hits(f.world, 2), 1);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 1);
	KT1_CHECK(std::fabs(f.world.damaged[0].damage - 100.0f) < 1e-6f);
}

KT1_CASE("TMR-FOOTFALL-5", "while the Damage rule is not live the footfall stands down: no damage and no armour lookup (DamageApi would answer the neutral 1.0 and break the Experimental immunity); live again, the next foot hits") {
	Fixture f;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	f.Add(2, At(10, -6, 2));                 // under the first foot (side -)
	f.Add(3, At(20, 6, 2));                  // under the second foot (side +)
	f.Add(4, At(10, -6, 2, EXPERIMENTAL));   // Experimental armour, also under the first foot
	f.world.armour[EXPERIMENTAL] = 0.0f;
	f.world.damageLive = false;
	int32_t step = 0;
	f.Run(step);                             // first sight: seeds, no footfall
	f.MoveTo(1, 10, step);                   // the first foot lands, but Damage is off: nothing, and ArmourMult is never consulted
	KT1_CHECK(f.world.damaged.empty());
	KT1_CHECK(f.world.armourTypes.empty());
	f.world.damageLive = true;
	f.MoveTo(1, 20, step);                   // the other foot now, Damage live again
	KT1_CHECK_EQ(Hits(f.world, 3), 1);
	KT1_CHECK_EQ(Hits(f.world, 2), 0);       // its foot passed while gated
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 1);
	KT1_CHECK(!f.world.armourTypes.empty());
	KT1_CHECK(f.world.armourTypes.back() == "quake");
}

KT1_CASE("TMR-FOOTFALL-BODY", "a foot hits whatever its sphere touches with its body, not only what has its centre in it (moho/sim/CDamage.cpp:855-863)") {
	Fixture f;
	f.world.bodies = true;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	FakeUnit house = At(10, -56, 2); house.radius = 40; f.Add(2, house);    // its side is on the foot's edge at (10, -6)
	FakeUnit beside = At(10, -57, 2); beside.radius = 40; f.Add(3, beside);  // one further
	int32_t step = 0;
	f.Run(step);
	f.MoveTo(1, 10, step);
	KT1_CHECK_EQ(Hits(f.world, 2), 1);
	KT1_CHECK_EQ(Hits(f.world, 3), 0);
}

KT1_CASE("TMR-FOOTFALL-POINTS", "the footfalls go round the model's own points in turn, whatever their number; none on the seabed; the roster's way per footfall is the original's walk cycle over its feet") {
	KT1_CHECK_EQ(NextFootfall(1), -1);
	int32_t side = 1;
	for (int32_t i = 0; i < 2 * FOOTFALLS; ++i) {
		side = NextFootfall(side);
		KT1_CHECK_EQ(FootfallIndex(side), i % FOOTFALLS);
	}
	Fixture f;
	f.world.feet = {{100, 0}, {200, 0}, {300, 0}};
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	f.Add(2, At(100, 0, 2)); f.Add(3, At(200, 0, 2)); f.Add(4, At(300, 0, 2));
	int32_t step = 0;
	f.Run(step);
	for (const float x : {10.0f, 20.0f, 30.0f, 40.0f}) f.MoveTo(1, x, step);
	KT1_CHECK_EQ(Hits(f.world, 2), 2);
	KT1_CHECK_EQ(Hits(f.world, 3), 1);
	KT1_CHECK_EQ(Hits(f.world, 4), 1);
	f.world.seabed = true;
	f.MoveTo(1, 50, step);
	KT1_CHECK_EQ(static_cast<int>(f.world.damaged.size()), 4);
	const TimedRulesConfig config;   // 2.4 x 1.667, 2.5 x 1.207, 2 x 3.241, 2.5 x 2.5 map units
	const float cycle[] = {4.0f, 3.02f, 6.48f, 6.25f};
	for (size_t i = 0; i < 4; ++i) KT1_CHECK_EQ(config.footfalls.at(i).cycle_mu, cycle[i]);
}

KT1_CASE("TMR-FOOTFALL-SAVE", "DS-000256: a save keeps each footfaller's last position, travel and side, so the next foot lands at the step and on the side of the unbroken walk") {
	Fixture f;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	f.Add(2, At(15, -6, 2));
	int32_t step = 0;
	f.Run(step);
	f.MoveTo(1, 5, step);                    // half a step travelled, side still +
	const auto slot = f.state.units.index.SlotOf(1);
	KT1_CHECK(std::fabs(f.state.footfallTravelled[slot] - 5.0f) < 1e-6f);
	Writer out;
	Save(f.state, out);
	const std::string bytes = out.Bytes();

	Fixture g;
	FakeUnit w2 = At(5, 0, 0, WALKER); w2.vel[0] = 1;
	g.Add(1, w2);
	g.Add(2, At(15, -6, 2));
	Reader in(bytes);
	KT1_CHECK(Load(g.state, g.cx, in) && in.Ok() && in.AtEnd());
	KT1_CHECK(g.state.footfallers.Contains(1));
	const auto slot2 = g.state.units.index.SlotOf(1);
	KT1_CHECK_EQ(g.state.footfallSide[slot2], 1);
	KT1_CHECK_EQ(g.state.footfallTravelled[slot2], f.state.footfallTravelled[slot]);
	KT1_CHECK_EQ(g.state.footfallLastX[slot2], 5.0f);
	int32_t step2 = step;
	for (const float x : {10.0f, 15.0f, 20.0f, 25.0f, 30.0f}) {   // three feet, sides -, +, -
		f.MoveTo(1, x, step);
		g.MoveTo(1, x, step2);
		KT1_CHECK_EQ(g.state.footfallSide[slot2], f.state.footfallSide[slot]);
		KT1_CHECK_EQ(g.state.footfallTravelled[slot2], f.state.footfallTravelled[slot]);
		KT1_CHECK_EQ(static_cast<int>(g.world.featureHits.size()), static_cast<int>(f.world.featureHits.size()));
		KT1_CHECK_EQ(Hits(g.world, 2), Hits(f.world, 2));
	}
	KT1_CHECK_EQ(static_cast<int>(g.world.featureHits.size()), 3);
}

KT1_CASE("TMR-FOOTFALL-WRECKS", "each footfall also damages features (wrecks) at the foot with the full amount and the walker as attacker, the original DamageArea hitting props; none while stationary or with Damage off") {
	Fixture f;
	FakeUnit w = At(0, 0, 0, WALKER); w.vel[0] = 1;
	f.Add(1, w);
	int32_t step = 0;
	f.Run(step);
	f.MoveTo(1, 5, step);
	KT1_CHECK(f.world.featureHits.empty());
	f.MoveTo(1, 10, step);
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 1);
	const FakeWorld::FeatHit& h = f.world.featureHits[0];
	KT1_CHECK(std::fabs(h.x - 10.0f) < 1e-4f && std::fabs(h.z + 6.0f) < 1e-4f);   // the foot beside the body
	KT1_CHECK(std::fabs(h.r - 10.0f) < 1e-6f && std::fabs(h.damage - 100.0f) < 1e-6f && h.attacker == 1);
	f.world.damageLive = false;
	f.MoveTo(1, 20, step);
	KT1_CHECK_EQ(static_cast<int>(f.world.featureHits.size()), 1);
}

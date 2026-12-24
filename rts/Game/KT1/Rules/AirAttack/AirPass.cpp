/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AirAttack: break-offs with a random factor per pass (mov_air_pass.lua, REQ MOV-016 R4). Units whose factor the move type draws are not in it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Rules/AirAttack/AirAttackRule.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace AA = Core::AirAttack;

namespace {
constexpr unsigned POINT = 3;          // DESIGN: a point order's parameters
constexpr float STILL = 1e-6f;         // DESIGN (mov_air_pass.lua): no horizontal velocity

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2

struct Front {                         // GetUnitCurrentCommand
	bool any = false, attack = false, point = false;
	int32_t id = 0, tag = 0, unit = AA::NONE;   // unit: an attack's one parameter
	float x = 0, z = 0;
};
Front Look(const CUnit& u) {
	Front out;
	const CCommandQueue& q = Doors::Queue(u);
	if (q.empty()) return out;
	const Command& o = q.front();
	out.any = true;
	out.id = o.GetID();
	out.tag = static_cast<int32_t>(o.GetTag());
	out.attack = out.id == CMD_ATTACK;
	if (o.GetNumParams() == 1) out.unit = static_cast<int32_t>(o.GetParam(0));
	out.point = o.GetNumParams() >= POINT;
	if (out.point) {
		out.x = o.GetParam(0);
		out.z = o.GetParam(2);         // DESIGN: x, y, z
	}
	return out;
}
bool TargetOf(const Front& c, float& x, float& z) {
	if (!c.attack) return false;
	if (c.point) {
		x = c.x;
		z = c.z;
		return true;
	}
	const CUnit* t = c.unit != AA::NONE ? Doors::Unit(c.unit) : nullptr;
	if (t == nullptr) return false;
	x = t->pos.x;
	z = t->pos.z;
	return true;
}
} // namespace

// a target an order may be given back on: there, and no false contact whose jammer nobody finds (IN2)
static bool Stays(int32_t id) {
	const CUnit* t = Doors::Unit(id);
	return t != nullptr && IntelCoverageApi::OrderHolds(t);
}

void AirAttack::PassCreated(int32_t id) {
	const CUnit* u = Doors::Unit(id);
	if (u != nullptr && state.passDefs.count(u->unitDef->id) != 0) state.passes[id] = {};
}
void AirAttack::PassOrdered(int32_t id) {
	if (giving) return;
	const auto it = state.passes.find(id);
	if (it == state.passes.end()) return;
	it->second.hasTag = false;
	it->second.resume = it->second.resumeUntil = AA::NONE;
	it->second.attacked = false;
}

void AirAttack::Resume(CUnit& u, AA::Pass& t, int32_t f) {   // after the leg the attack order goes on
	if (!Stays(t.resume) || (t.resumeUntil != AA::NONE && f > t.resumeUntil)) {
		t.resume = t.resumeUntil = AA::NONE;
		return;
	}
	if (!Doors::Queue(u).empty()) return;
	Give(u, CMD_ATTACK, {static_cast<float>(t.resume)});
	t.resumed = t.resumed + 1;
}

void AirAttack::BreakOff(CUnit& u, AA::Pass& t, const AA::PassDef& d, float tx, float tz, int32_t orderTarget) {
	t.passes = t.passes + 1;
	const float factor = AA::Draw(gsRNG.NextFloat(), d.mult);
	if (factor <= 1 + state.values.minExtra && !d.hold) return;
	const float vx = u.speed.x, vz = u.speed.z, dist = d.swing * factor;
	const float v = math::sqrt(vx * vx + vz * vz);
	if (v < STILL) return;
	const float bx = tx + vx / v * dist, bz = tz + vz / v * dist;
	t.wides = t.wides + 1;
	// internal: not a player's move (the order rules add no waypoint after it)
	Give(u, CMD_INSERT, {0.0f, static_cast<float>(CMD_MOVE), static_cast<float>(INTERNAL_ORDER), bx, CGround::GetHeightReal(bx, bz), bz}, ALT_KEY);
	const Front front = Look(u);
	if (!front.any || front.id != CMD_MOVE) return;
	t.hasTag = true;
	t.tag = front.tag;
	if (orderTarget != AA::NONE) t.resume = orderTarget;
}

void AirAttack::PassStep(CUnit& u, AA::Pass& t, const AA::PassDef& d, int32_t f) {
	const AA::Values& v = state.values;
	if (!t.hasTag && t.resume == AA::NONE && !AA::GivesBack(t, f, v.window)) {
		if (u.id % v.idleEvery != f % v.idleEvery) return;
		if (Doors::Queue(u).empty()) {
			t.hasMin = t.out = false;
			return;
		}
	}
	Front c = Look(u);
	if (t.hasTag && (!c.any || c.tag != t.tag)) {   // the leg ended: done or replaced
		t.hasTag = t.hasMin = false;
		t.out = true;
		t.resumeUntil = f + v.window;
	}
	if (!t.hasTag && t.resume != AA::NONE) {
		Resume(u, t, f);
		c = Look(u);
	}
	if (c.attack) {
		t.attacked = true;
		t.lastAt = f;
		t.lastTarget = c.unit;
	}
	if (!c.any && !t.hasTag && AA::GivesBack(t, f, v.window) && t.lastTarget != AA::NONE && Stays(t.lastTarget)) {
		Give(u, CMD_ATTACK, {static_cast<float>(t.lastTarget)});   // the command AI dropped it on the approach
		c = Look(u);
	}
	if (t.hasTag) return;
	float tx = 0, tz = 0;
	if (!TargetOf(c, tx, tz)) {
		t.hasMin = t.out = false;
		return;
	}
	const float dist = math::sqrt(Sq(u.pos.x - tx) + Sq(u.pos.z - tz));
	if (t.out) {                       // armed again once out of the close zone
		if (dist > d.trigger) t.out = t.hasMin = false;
	} else if (!t.hasMin || dist < t.minD) {
		t.hasMin = true;
		t.minD = dist;
	} else if (AA::Passed(t.minD, dist, d.trigger)) {
		BreakOff(u, t, d, tx, tz, c.unit);
		t.out = true;
	}
}

void AirAttack::PassFrame(int32_t f) {
	std::vector<int32_t> keys;
	for (const auto& [id, t] : state.passes) keys.push_back(id);
	for (const int32_t id : keys) {
		const auto it = state.passes.find(id);
		CUnit* u = Doors::Unit(id);
		if (it == state.passes.end() || u == nullptr) continue;
		const auto d = state.passDefs.find(u->unitDef->id);
		if (d != state.passDefs.end()) PassStep(*u, it->second, d->second, f);
	}
}

} // namespace KT1

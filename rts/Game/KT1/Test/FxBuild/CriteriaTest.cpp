/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild Core tests: the criteria effects (LUA-FREE D15). A death's blast times are the shared plan's
// (Core/FxEvents/FxCriteria.h); the cases ask it and check what happens at those times.

#include <algorithm>
#include <cstring>
#include <vector>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

struct Rig {
	FxBuildConfig c;
	CriteriaState s;
	CriteriaBook book;
	CriteriaEnv env;
	std::vector<DeathMarkAsk> marks;

	Rig() {
		c.criteria.flash_pool.max = c.criteria.core_pool.max = c.criteria.smoke_pool.max = 256;
		c.criteria.spark_pool.max = 1024;
		InitCriteria(s, book, c.criteria);
	}
	const KT1::FxDraw::ParticlePool& P(CriteriaPool p) const { return s.pools[static_cast<int>(p)]; }
	void Step(float now, uint32_t frame = 1) {
		StepCriteria(s, book, c.criteria, c.shake, env, now, frame, marks);
	}
	void Hit(const Fx::WeaponFx* weapon, float now) {
		OnHit(s, c.criteria, c.shake, {100, 10, 200}, weapon, env, now);
	}
	// a finished structure 32 elmos in radius (4 U); returns the time its main blast is due by
	float Die(Fx::DeathMedium medium, float now, int16_t xsize = 0, int16_t zsize = 0) {
		Fx::CritDeath e;
		e.unit = 77;
		e.defId = 5;
		e.team = 2;
		e.heading = 16384;
		e.pos = {500, 20, 600};
		e.medium = medium;
		e.marks = medium == Fx::DeathMedium::Land ? 1 : 0;
		Fx::UnitDefFx def;
		def.radius = 32;
		def.height = 40;
		def.parts = 6;
		def.xsize = xsize;
		def.zsize = zsize;
		OnDeath(s, book, c.criteria, c.timing, e, def, now);
		return now + Plan(medium).delayS + Plan(medium).mainS + 0.001f;
	}
	Fx::DeathChain Plan(Fx::DeathMedium medium) const {
		Fx::CriteriaRng rng(77);
		return Fx::PlanDeathChain(c.timing, 4.0f, medium, true, 0.0f, rng);
	}
};

Fx::WeaponFx Weapon(const char* cls, uint32_t flags = 0) {
	Fx::WeaponFx w;
	std::strncpy(w.fxClass, cls, sizeof(w.fxClass) - 1);
	w.flags = flags;
	return w;
}

} // namespace

KT1_CASE("FXC-BANDS", "a death's band comes of its radius in map units and where it was; debris counts grow with it") {
	const CriteriaConfig c;
	KT1_CHECK(BandOfDeath(c, 0.5f, Fx::DeathMedium::Air) == DeathBand::AirSmall);
	KT1_CHECK(BandOfDeath(c, 3.0f, Fx::DeathMedium::Air) == DeathBand::AirMedium);
	KT1_CHECK(BandOfDeath(c, 8.0f, Fx::DeathMedium::Air) == DeathBand::AirLarge);
	KT1_CHECK(BandOfDeath(c, 1.5f, Fx::DeathMedium::Water) == DeathBand::WaterSmall);
	KT1_CHECK(BandOfDeath(c, 3.0f, Fx::DeathMedium::Water) == DeathBand::WaterMedium);
	KT1_CHECK(BandOfDeath(c, 0.5f, Fx::DeathMedium::Land) == DeathBand::Small);
	KT1_CHECK(BandOfDeath(c, 2.0f, Fx::DeathMedium::Land) == DeathBand::Medium);
	KT1_CHECK(BandOfDeath(c, 4.0f, Fx::DeathMedium::Land) == DeathBand::Large);
	int32_t least = 0, most = 0;
	DebrisRange(c, 1.0f, least, most);
	KT1_CHECK(least == 7 && most == 15);
	DebrisRange(c, 0.1f, least, most);
	KT1_CHECK(least == 1 && most == 1);
}

KT1_CASE("FXC-HIT", "a hit flashes: an orange rim of 3 to 5 map units, a white core of 0.6 of it, two fire puffs") {
	Rig rig;
	rig.Hit(nullptr, 2.0f);
	KT1_CHECK_EQ(rig.P(CriteriaPool::Flash).added, 1u);
	KT1_CHECK_EQ(rig.P(CriteriaPool::Core).added, 1u);
	KT1_CHECK_EQ(rig.P(CriteriaPool::Smoke).added, 2u);
	const auto& rim = rig.P(CriteriaPool::Flash).slots[0];
	const auto& core = rig.P(CriteriaPool::Core).slots[0];
	const float r = rim.shape[0];
	KT1_CHECK(r >= 24.0f && r <= 40.0f);
	KT1_CHECK(Near(rim.shape[1], r * 1.15f) && Near(core.shape[0], r * 0.6f) && Near(core.shape[1], r * 0.65f));
	KT1_CHECK(Near3(rim.color, 1.0f, 0.78f, 0.45f) && Near3(core.color, 1.0f, 1.0f, 0.95f));
	KT1_CHECK(Near3(rim.posBirth, 100, 10 + r * 0.3f, 200) && Near(rim.posBirth[3], 2.0f));
	KT1_CHECK(rim.velLife[3] >= 1.0f && rim.velLife[3] <= 1.5f);
	KT1_CHECK_EQ(rig.s.stats.hits, 1u);
	KT1_CHECK_EQ(rig.s.stats.shakes, 0u);
}

KT1_CASE("FXC-HIT-KINDS", "missiles and shells flash a quarter as wide; a gauss hit shakes, unless the switch is off") {
	Rig rig;
	const Fx::WeaponFx shell = Weapon("shell");
	rig.Hit(&shell, 1.0f);
	const auto& rim = rig.P(CriteriaPool::Flash).slots[0];
	KT1_CHECK(rim.shape[0] >= 6.0f && rim.shape[0] <= 10.0f);
	KT1_CHECK(rim.velLife[3] >= 0.3f && rim.velLife[3] <= 0.45f);
	const Fx::WeaponFx gauss = Weapon("beam", Fx::WeaponFlag::Gauss);
	rig.Hit(&gauss, 1.0f);
	KT1_CHECK(rig.s.shake.has_value() && rig.s.stats.shakes == 1u);
	KT1_CHECK(Near(rig.s.shake->reach, 20) && Near(rig.s.shake->strength, 1));
	rig.env.shakeOn = false;
	rig.Hit(&gauss, 1.0f);
	KT1_CHECK(rig.s.shake.has_value() && rig.s.stats.shakes == 1u);
}

KT1_CASE("FXC-HIT-BALL", "no flash and no fire puffs under water or with the ball off; the shake stays") {
	Rig rig;
	const Fx::WeaponFx plain = Weapon("rail", Fx::WeaponFlag::Gauss);
	const Fx::WeaponFx off = Weapon("rail", Fx::WeaponFlag::Gauss | Fx::WeaponFlag::BallOff);
	const auto drawn = [&] { return rig.P(CriteriaPool::Flash).added + rig.P(CriteriaPool::Core).added + rig.P(CriteriaPool::Smoke).added; };
	rig.Hit(&off, 1.0f);
	KT1_CHECK(drawn() == 0u && rig.s.stats.hits == 1u && rig.s.stats.shakes == 1u);
	rig.env.underWater = true;
	rig.Hit(&plain, 1.0f);
	rig.Hit(nullptr, 1.0f);
	KT1_CHECK(drawn() == 0u && rig.s.stats.hits == 3u && rig.s.stats.shakes == 2u);
	rig.env.underWater = false;
	rig.Hit(&plain, 1.0f);                                // on by default
	KT1_CHECK_EQ(drawn(), 4u);
}

KT1_CASE("FXC-SHAKE", "the shake falls with distance and time and ends; its offset wobbles by the clock") {
	const ShakeConfig c;
	const Shake k{{0, 0, 0}, 20, 1, 1.0f, 10.0f};
	KT1_CHECK(Near(ShakeAmp(c, k, 0, 0), 4.0f) && Near(ShakeAmp(c, k, 80, 0.5f), 2.0f));
	KT1_CHECK(Near(ShakeAmp(c, k, 160, 0), 0) && Near(ShakeAmp(c, k, 0, 1.1f), 0));
	ShakeState s;
	s = k;
	Fx::Vec3 offset;
	KT1_CHECK(CameraOffset(s, c, {0, 0, 0}, 10.5f, offset));
	const float amp = 2.0f, t = 10.5f * 37.0f;
	KT1_CHECK(At(offset, amp * std::sin(t * 1.7f), 0.0f,
		amp * 0.48f * std::sin(t * 1.3f + 2.0f), 0.01f));
	KT1_CHECK(!CameraOffset(s, c, {0, 0, 0}, 11.5f, offset));
	KT1_CHECK(!s);
}

KT1_CASE("FXC-SHAKE-FLOOR", "a shake with a minimum falls in a line to it at the reach and keeps it beyond, until it ends") {
	const ShakeConfig c;
	Shake k{{0, 0, 0}, 20, 1, 1.0f, 10.0f};
	k.floor = 0.5f;
	KT1_CHECK(Near(ShakeAmp(c, k, 0, 0), 4.0f) && Near(ShakeAmp(c, k, 80, 0), 3.0f));
	KT1_CHECK(Near(ShakeAmp(c, k, 160, 0), 2.0f) && Near(ShakeAmp(c, k, 5000, 0), 2.0f));
	KT1_CHECK(Near(ShakeAmp(c, k, 5000, 1.1f), 0));
	ShakeState s;
	s = k;
	Fx::Vec3 offset;
	KT1_CHECK(CameraOffset(s, c, {5000, 0, 0}, 10.1f, offset));
	k.floor = 0.0f;
	ShakeState plain;
	plain = k;
	KT1_CHECK(!CameraOffset(plain, c, {5000, 0, 0}, 10.1f, offset));
}

KT1_CASE("FXC-SHAKE-PAUSED", "a paused game holds the offset: nothing is computed or dropped, even at an earlier time") {
	const ShakeConfig c;
	ShakeState s;
	s = Shake{{0, 0, 0}, 20, 1, 1.0f, 10.0f};     // born at 10 s
	bool shaking = false;
	Fx::Vec3 offset;
	KT1_CHECK(ShakeStep(s, c, {0, 0, 0}, 10.02f, false, shaking, offset) == ShakeWrite::Set && shaking);
	const Fx::Vec3 held = offset;
	// the pause steps the drawn time back to before the shake was born
	KT1_CHECK(ShakeStep(s, c, {0, 0, 0}, 9.99f, true, shaking, offset) == ShakeWrite::Hold);
	KT1_CHECK(shaking && At(offset, held.x, held.y, held.z, 0.0f) && s.has_value());
	KT1_CHECK(ShakeStep(s, c, {0, 0, 0}, 12.0f, true, shaking, offset) == ShakeWrite::Hold && s.has_value());
	KT1_CHECK(ShakeStep(s, c, {0, 0, 0}, 12.0f, false, shaking, offset) == ShakeWrite::End && !shaking);
	KT1_CHECK(ShakeStep(s, c, {0, 0, 0}, 12.1f, false, shaking, offset) == ShakeWrite::Hold);
}

KT1_CASE("FXC-MARKS-WAIT", "death marks wait for the Lua decals up to their cap; past it the oldest goes") {
	std::vector<DeathMarkAsk> waiting;
	const int cap = static_cast<int>(Crit::MARKS_WAITING_MAX);
	for (int i = 0; i < cap + 100; i++) {
		DeathMarkAsk m;
		m.x = static_cast<float>(i);
		KeepMark(waiting, m);
		if (i == 199) KT1_CHECK_EQ(waiting.size(), size_t(200));   // a burst past the old 64 is whole
	}
	KT1_CHECK_EQ(waiting.size(), Crit::MARKS_WAITING_MAX);
	KT1_CHECK(Near(waiting.front().x, 100.0f) && Near(waiting.back().x, static_cast<float>(cap + 99)));
}

KT1_CASE("FXC-DEATH-PLAN", "a death queues the planned blasts and keeps the model until just past the main one") {
	Rig rig;
	const Fx::DeathChain plan = rig.Plan(Fx::DeathMedium::Land);
	rig.Die(Fx::DeathMedium::Land, 3.0f);
	KT1_CHECK_EQ(rig.s.queue.size(), size_t(plan.count) + 1);
	KT1_CHECK_EQ(rig.s.dying.size(), size_t(1));
	const Dying& g = rig.s.dying[0];
	KT1_CHECK(g.unit == 77 && g.defId == 5 && g.team == 2 && g.heading == 16384);
	KT1_CHECK(Near(g.radius, 3 * 32 + 40) && Near(g.until, 3.0f + plan.delayS + plan.mainS + 0.067f));
	KT1_CHECK_EQ(rig.book.arcs.size(), size_t(plan.count > 0 ? 1 : 0));
	KT1_CHECK_EQ(rig.s.stats.deaths, 1u);
}

KT1_CASE("FXC-DEATH-HULL", "no second body while the killed unit's own hull stands, nor after a hull that stood through its death") {
	static bool stands;
	for (const float hull : {0.0f, 0.2f, 0.9f}) {     // removed at once, the land delay, a death animation
		Rig rig;
		rig.env.hull = [](const void*, int32_t unit, int32_t defId) { return stands && unit == 77 && defId == 5; };
		rig.Die(Fx::DeathMedium::Land, 3.0f);
		rig.s.dying[0].until = 5.0f;
		for (int i = 0; i <= 15; i++) {
			const float age = 0.1f * static_cast<float>(i);
			stands = age <= hull && hull > 0.0f;
			rig.Step(3.0f + age, 1 + i);
			if (hull > 0.5f && !stands) KT1_CHECK(rig.s.dying.empty());
			else KT1_CHECK(rig.s.dying.size() == 1 && rig.s.dying[0].hull == stands);
		}
		stands = true;     // another unit of the same kind with its number
		rig.Step(4.6f, 20);
		KT1_CHECK(rig.s.dying.empty() || !rig.s.dying[0].hull);
	}
}

KT1_CASE("FXC-DEATH-MAIN", "the main blast flashes, throws debris, shakes, asks for a mark and leaves a cloud and plumes") {
	Rig rig;
	const Fx::DeathChain plan = rig.Plan(Fx::DeathMedium::Land);
	const float due = rig.Die(Fx::DeathMedium::Land, 3.0f);
	rig.Step(due);
	KT1_CHECK(rig.s.queue.empty());
	KT1_CHECK_EQ(rig.s.stats.chains, static_cast<uint32_t>(plan.count));
	KT1_CHECK_EQ(rig.marks.size(), size_t(1));
	KT1_CHECK(Near(rig.marks[0].x, 500) && Near(rig.marks[0].z, 600) && Near(rig.marks[0].size, 32) &&
		Near(rig.marks[0].alpha, 1.0f));     // PARITY: as FXC-MARK-SIZE
	KT1_CHECK(rig.marks[0].life >= 200 && rig.marks[0].life <= 350);
	const int32_t chainDebris = std::min(400, 8 * plan.count);
	const int32_t own = static_cast<int32_t>(rig.s.stats.debris) - chainDebris;
	KT1_CHECK(own >= 25 && own <= 60);          // 4 U: 25 to 60 pieces
	KT1_CHECK_EQ(rig.s.stats.shakes, static_cast<uint32_t>(plan.count) + 1u);
	const auto& main = rig.s.shake;
	KT1_CHECK(main && Near(main->reach, 120) && Near(main->strength, 4) && Near(main->time, 0.5f));
	KT1_CHECK_EQ(rig.s.plumes.size(), size_t(3));          // the cloud, and 8 U of wreck over 5, plus 1
	KT1_CHECK_EQ(rig.s.stats.plumes, 2u);
	KT1_CHECK(rig.book.plumes.size() == 3 && rig.book.plumes[0].kind == PlumeKind::Cloud &&
		rig.book.plumes[1].kind == PlumeKind::Wisp);
	rig.Step(due + 0.1f, 2);
	KT1_CHECK(rig.s.dying.empty());
	for (int i = 0; i < 200; i++) rig.Step(due + 0.1f * static_cast<float>(i + 2), 3 + i);
	KT1_CHECK(rig.s.plumes.empty() && rig.book.plumes.empty() && rig.book.deaths.empty() && rig.book.arcs.empty());
}

KT1_CASE("FXC-WISP-OWNER", "land smoke waits for placement and retires before its next puff, separately from the cloud") {
	Rig rig;
	const float due = rig.Die(Fx::DeathMedium::Land, 1.0f);
	rig.env.wreck = [](const void*, int32_t step, WispOwner& owner, Fx::Vec3& at) {
		if (owner.unit != 77) return WispState::Lost;
		if (step == 0) return WispState::Waiting;
		owner.feature = 3069;
		at.x += 2.0f;
		if (step == 1) return WispState::Hidden;
		return step == 2 ? WispState::Visible : WispState::Lost;
	};
	rig.env.sourceStep = 0;
	rig.Step(due);
	KT1_CHECK_EQ(rig.book.plumes.size(), size_t(3));
	const float x = rig.s.plumes[1].pos.x;
	const float next = rig.s.plumes[1].next;
	rig.env.sourceStep = 1;
	rig.Step(due + 0.01f, 2);
	KT1_CHECK(!rig.book.plumes[1].owner.shown && rig.s.plumes[1].next == next);
	rig.env.sourceStep = 2;
	rig.Step(due + 0.02f, 3);
	KT1_CHECK(rig.book.plumes[1].owner.shown && Near(rig.s.plumes[1].pos.x, x + 2.0f));
	KT1_CHECK(rig.s.plumes[1].next > due + 0.03f);
	rig.env.sourceStep = 3;
	rig.Step(due + 0.03f, 4);
	KT1_CHECK(rig.s.plumes.size() == 1 && rig.book.plumes.size() == 1 && rig.book.plumes[0].kind == PlumeKind::Cloud);
	rig.env.sourceStep = 2;
	rig.Step(due + 0.25f, 5);
	KT1_CHECK(rig.s.plumes.size() == 1 && rig.book.plumes.size() == 1);
}

KT1_CASE("FXC-DEATH-FOG", "delayed effects expire in fog without a mark, shake or new plume") {
	Rig hidden;
	const float due = hidden.Die(Fx::DeathMedium::Land, 3.0f);
	hidden.env.seen = [](float, float, float) { return false; };
	hidden.Step(due);
	KT1_CHECK(hidden.s.queue.empty() && hidden.s.plumes.empty() && hidden.marks.empty());
	KT1_CHECK_EQ(hidden.s.stats.shakes, 0u);
	KT1_CHECK_EQ(hidden.s.stats.chains, 0u);
	Rig visible;
	const float end = visible.Die(Fx::DeathMedium::Land, 3.0f);
	visible.Step(end);
	const auto smoke = visible.P(CriteriaPool::Smoke).added;
	visible.env.seen = hidden.env.seen;
	visible.Step(end + 0.5f, 2);
	KT1_CHECK_EQ(visible.P(CriteriaPool::Smoke).added, smoke);
	visible.Step(end + 60.0f, 3);
	KT1_CHECK(visible.s.plumes.empty() && visible.book.plumes.empty());
}

KT1_CASE("FXC-DEATH-GUARDED", "while the guard limits a death keeps its flash, mark and shake and loses debris and smoke") {
	Rig rig;
	rig.env.optional = false;
	const float due = rig.Die(Fx::DeathMedium::Land, 3.0f);
	rig.Step(due);
	KT1_CHECK_EQ(rig.s.stats.debris, 0u);
	KT1_CHECK_EQ(rig.s.plumes.size(), size_t(0));
	KT1_CHECK_EQ(rig.marks.size(), size_t(1));
	KT1_CHECK(rig.s.stats.shakes >= 1u && rig.P(CriteriaPool::Flash).added >= 1u);
}

KT1_CASE("FXC-DEATH-MEDIUM", "on water a death leaves foam and no mark; in the air neither, and no model stays") {
	Rig water;
	water.Step(water.Die(Fx::DeathMedium::Water, 1.0f));
	KT1_CHECK(water.marks.empty() && water.s.dying.empty());
	KT1_CHECK(water.book.plumes.size() == 1 && water.book.plumes[0].kind == PlumeKind::Foam);
	KT1_CHECK(Near(water.s.plumes[0].pos.y, 0) && Near(water.s.plumes[0].scale, 48));
	Rig air;
	air.Step(air.Die(Fx::DeathMedium::Air, 1.0f));
	KT1_CHECK(air.marks.empty() && air.s.dying.empty() && air.s.plumes.empty());
}

KT1_CASE("FXC-WATER-SETS", "a ship whose death plays its own sets gets no second foam cloud over them") {
	Rig rig;
	Fx::CritDeath e;
	e.unit = 78;
	e.pos = {500, 0, 600};
	e.medium = Fx::DeathMedium::Water;
	e.bound = 4.0f;
	e.mainS = 0.5f;
	Fx::UnitDefFx def;
	def.radius = 32;
	OnDeath(rig.s, rig.book, rig.c.criteria, rig.c.timing, e, def, 3.0f);
	rig.Step(3.51f);
	KT1_CHECK_EQ(rig.P(CriteriaPool::Flash).added, 1u);
	KT1_CHECK(rig.s.plumes.empty() && rig.book.plumes.empty());
}

KT1_CASE("FXC-DEBRIS-CAP", "at most 400 debris pieces in one drawn frame") {
	Rig rig;
	KT1_CHECK_EQ(Debris(rig.s, rig.c.criteria, rig.c.shake, {0, 0, 0}, 300, 1.0f, 1.0f, 9), 300);
	KT1_CHECK_EQ(Debris(rig.s, rig.c.criteria, rig.c.shake, {0, 0, 0}, 300, 1.0f, 1.0f, 9), 100);
	KT1_CHECK_EQ(Debris(rig.s, rig.c.criteria, rig.c.shake, {0, 0, 0}, 300, 1.0f, 1.0f, 10), 300);
	const auto& piece = rig.P(CriteriaPool::Spark).slots[0];
	KT1_CHECK(Near(piece.shape[2], -220) && Near(piece.shape[0], 2.4f) && Near(piece.color[0], 1.0f) &&
		Near(piece.posBirth[1], 2));
	KT1_CHECK(piece.color[1] >= 0.5f && piece.color[1] <= 0.7f);
}

KT1_CASE("FXC-MARK-FOOTPRINT", "without sets a land death mark is a quarter of footprint width plus depth wide, else its radius; asked as a half side") {
	Rig rig;
	rig.Step(rig.Die(Fx::DeathMedium::Land, 3.0f, 6, 10));
	KT1_CHECK_EQ(rig.marks.size(), size_t(1));
	KT1_CHECK(Near(rig.marks[0].size, 0.25f * 16 * rig.c.shake.map_unit * 0.5f));
	Rig bare;
	bare.Step(bare.Die(Fx::DeathMedium::Land, 3.0f));
	KT1_CHECK_EQ(bare.marks.size(), size_t(1));
	KT1_CHECK(Near(bare.marks[0].size, 32));
}

// PARITY: lua/defaultexplosions.lua:240-275 with engine/Sim.lua:211-224: a Land death's decal is 0.25 x (SizeX + SizeZ) over its
// full width, at full opacity, for 200 + 150 x a draw seconds; no other layer marks the ground
KT1_CASE("FXC-MARK-SIZE", "a death with its sets' size marks the land by that size, not by the footprint, as many times as the event says") {
	for (const int marks : {0, 1, 2}) {
		Rig rig;
		Fx::CritDeath e;
		e.unit = 77;
		e.pos = {500, 20, 600};
		e.medium = Fx::DeathMedium::Land;
		e.bound = 1.5f;                                           // 0.25 x (3 + 3) map units
		e.mainS = 1.0f;
		e.marks = static_cast<uint8_t>(marks);
		Fx::UnitDefFx def;
		def.radius = 32;
		def.xsize = def.zsize = 8;                                // not used
		OnDeath(rig.s, rig.book, rig.c.criteria, rig.c.timing, e, def, 3.0f);
		rig.Step(4.01f);
		KT1_CHECK_EQ(rig.P(CriteriaPool::Flash).added, 1u);       // its blast is drawn either way
		KT1_CHECK_EQ(rig.marks.size(), size_t(marks));
		if (marks == 0) continue;
		KT1_CHECK(Near(rig.marks[0].size, 1.5f * rig.c.shake.map_unit * 0.5f));
		KT1_CHECK(Near(rig.marks[0].alpha, 1.0f));
		KT1_CHECK(rig.marks[0].life >= 200.0f && rig.marks[0].life <= 350.0f);
	}
}

KT1_CASE("FXC-MARK-COUNT", "a death lays as many ordinary marks as its event says (its script's main_marks), in the shallows too: the synced side knows the layer") {
	for (const int marks : {0, 1, 2}) {
		for (const Fx::DeathMedium medium : {Fx::DeathMedium::Land, Fx::DeathMedium::Water}) {
			Rig rig;
			Fx::CritDeath e;
			e.pos = {500, 0, 600};
			e.medium = medium;
			e.bound = e.mainS = 1.0f;
			e.marks = static_cast<uint8_t>(marks);
			OnDeath(rig.s, rig.book, rig.c.criteria, rig.c.timing, e, {}, 3.0f);
			rig.Step(4.01f);
			KT1_CHECK_EQ(rig.marks.size(), size_t(marks));     // PARITY: the shallows are Land (faf-re unit/CUnitMotion.cpp:2129)
		}
	}
}

KT1_CASE("FXC-SHALLOWS", "a death in the shallows is one on land: its body stands until the blast and its wreck smokes; only the debris under water is left out") {
	for (const float y : {0.0f, -4.0f}) {
		Rig rig;
		rig.c.criteria.debris_cap = 100;
		Fx::CritDeath e;
		e.unit = 77;
		e.pos = {500, y, 600};
		e.medium = Fx::DeathMedium::Land;
		e.bound = e.mainS = 1.0f;
		OnDeath(rig.s, rig.book, rig.c.criteria, rig.c.timing, e, {}, 3.0f);
		KT1_CHECK_EQ(rig.s.dying.size(), size_t(1));
		rig.Step(4.01f);
		KT1_CHECK(rig.s.stats.plumes > 0u);
		KT1_CHECK_EQ(rig.s.stats.debris > 0u, y >= 0.0f);
	}
}

KT1_CASE("FXC-ONE-TIMELINE", "a death with its sets' size and time makes one blast then, of that size, and none before; under water the flash without debris") {
	for (const bool deep : {false, true}) {
		Rig rig;
		Fx::CritDeath e;
		e.unit = 77;
		e.pos = {500, 20, 600};
		e.medium = deep ? Fx::DeathMedium::Water : Fx::DeathMedium::Land;
		e.bound = 0.5f;
		e.mainS = 1.0f;
		if (deep) e.pos.y = -20;
		rig.c.criteria.debris_cap = 100;
		Fx::UnitDefFx def;
		def.radius = 32;                                          // 4 map units: not used
		OnDeath(rig.s, rig.book, rig.c.criteria, rig.c.timing, e, def, 3.0f);
		KT1_CHECK_EQ(rig.s.queue.size(), size_t(1));
		KT1_CHECK(rig.book.arcs.empty());
		rig.Step(3.9f);
		KT1_CHECK_EQ(rig.P(CriteriaPool::Flash).added, 0u);
		rig.Step(4.01f);
		KT1_CHECK_EQ(rig.P(CriteriaPool::Flash).added, 1u);
		KT1_CHECK(rig.P(CriteriaPool::Flash).slots[0].shape[0] <= 3.0f * 0.5f * 8.0f);
		KT1_CHECK_EQ(rig.s.stats.debris > 0u, !deep);
	}
}

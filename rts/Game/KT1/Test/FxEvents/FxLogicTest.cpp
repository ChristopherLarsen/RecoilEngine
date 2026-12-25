/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/FxEvents/FxLogic.h: explosions, hits, projectiles and the relays, engine-free.

#include "../KT1Test.h"

#include "FxTestWorld.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/Common/EvenCone.h"

using namespace KT1::Test::Fx;
using KT1::Core::Rate;
using KT1::Core::Projectiles::EndCause;
using KT1::Core::Projectiles::Struck;

namespace {

// weapon 1 has every explosion part at once
void FullWeapon(Rig& r) {
	r.defs.weapons.resize(8);
	SynWeapon& w = r.defs.weapons[1];
	w.hit = Ref(10);
	w.decal = true;
	w.decalSize = 30.0f;
	w.decalLife = 9.0f;
	w.decalCut = 2000.0f;
	w.gated.on = true;
	w.gated.gate = 2.0f;                 // always
	w.gated.radius = 40.0f;
	w.gated.puff = Ref(11);
	w.depthTier = 3;
	w.blastClass = BlastClass::Artillery;
	w.blastFamily = BlastFamily::Missile;
	w.faction = Faction::Grey;
	w.blastCore = Ref(12);
	w.scorchWatched = true;
	w.script = ScriptTree::ClsA;
}

} // namespace

KT1_RATE_CASE("FXEV-EXPLOSION-ORDER", "an explosion's spawns and events come in the Lua gadgets' order") {
	Rig r;
	r.AllRows();
	FullWeapon(r);
	r.world.units[3].allyTeam = 1;
	r.Init();
	OnExplosion(r.Env(7), {1, 3, {100.0f, 20.0f, 200.0f}});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 10);
	KT1_CHECK_EQ(r.out.spawns[1].effect, 11);
	KT1_CHECK_EQ(r.out.spawns[1].pos.y, 10.0f);          // the puff lies on the ground
	KT1_CHECK_EQ(r.out.spawns[2].effect, 12);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<Scorch>(), Kind<DepthHit>(), Kind<Blast>(), Kind<Scorch>(),
		Kind<ScriptBlast>(), Kind<Impact>()}));
	const Scorch decal = r.Get<Scorch>(0), mark = r.Get<Scorch>(1);
	KT1_CHECK_EQ(decal.size, 30.0f);
	KT1_CHECK_EQ(decal.lifeS, 9.0f);
	KT1_CHECK_EQ(decal.cutoff, 2000.0f);
	KT1_CHECK_EQ(decal.pos.y, 0.0f);
	KT1_CHECK(decal.source == ScorchSource::Parity);
	KT1_CHECK(mark.source == ScorchSource::Explosion);
	KT1_CHECK_EQ(mark.pos.y, 20.0f);
	KT1_CHECK_EQ(mark.size, 0.0f);
	KT1_CHECK_EQ(r.Get<DepthHit>().tier, 3);
	KT1_CHECK_EQ(r.Get<DepthHit>().seen, 5u);
	KT1_CHECK(r.Get<Blast>().cls == BlastClass::Artillery && r.Get<Blast>().faction == Faction::Grey);
	KT1_CHECK_EQ(r.Get<Blast>().weaponDef, 1);
	KT1_CHECK(r.Get<ScriptBlast>().tree == ScriptTree::ClsA);
	KT1_CHECK_EQ(r.Get<ScriptBlast>().allyTeam, 1);
	KT1_CHECK_EQ(r.Get<Impact>().owner, 3);
}

KT1_RATE_CASE("FXEV-HIT-END", "the hit and blast effects are told what the shot struck and why it ended; a shot that is struck raises no dust") {
	Rig r;
	FullWeapon(r);
	r.Init();
	OnExplosion(r.Env(7), {1, 3, {100.0f, 20.0f, 200.0f}, false, -1, {Struck::Shot, EndCause::Struck}});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 10);
	KT1_CHECK_EQ(r.out.spawns[1].effect, 12);
	for (const auto& spawn : r.out.spawns)
		KT1_CHECK(spawn.end.struck == Struck::Shot && spawn.end.cause == EndCause::Struck);
	r.out.Clear();
	OnExplosion(r.Env(8), {1, 3, {100.0f, 20.0f, 200.0f}});   // not told
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	KT1_CHECK(r.out.spawns[0].end.struck == Struck::Nothing && r.out.spawns[0].end.cause == EndCause::Unknown);
}

KT1_RATE_CASE("FXEV-SCORCH-GROUND", "a shot marks the ground it hits and the ground under a unit on it; a shield, an air unit, a prop or a shot leaves none") {
	Rig r;
	r.AllRows();
	FullWeapon(r);
	r.defs.weapons[1].decal = false;          // the class's own mark is another matter
	r.Init();
	int32_t step = 6;
	const auto marks = [&](Struck struck, EndCause cause) {
		r.out.Clear();
		OnExplosion(r.Env(++step), {1, 3, {100.0f, 20.0f, 200.0f}, false, -1, {struck, cause}});
		return std::ranges::count(r.Types(), Kind<Scorch>());
	};
	KT1_CHECK_EQ(marks(Struck::Nothing, EndCause::Surface), 1);
	KT1_CHECK_EQ(marks(Struck::GroundUnit, EndCause::Struck), 1);
	KT1_CHECK_EQ(marks(Struck::Nothing, EndCause::InPlace), 0);       // flak bursting over the ground
	for (const Struck struck : {Struck::Shield, Struck::AirUnit, Struck::Feature, Struck::Shot})
		KT1_CHECK_EQ(marks(struck, EndCause::Struck), 0);
}

KT1_RATE_CASE("FXEV-SHOT-REMOVED", "a shot shot down without an explosion shows its hit effect as removed, and nothing else") {
	Rig r;
	r.AllRows();
	FullWeapon(r);
	r.Init();
	OnShotRemoved(r.Env(7), 1, {100.0f, 90.0f, 200.0f});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 10);
	KT1_CHECK_EQ(r.out.spawns[0].pos.y, 90.0f);
	KT1_CHECK(r.out.spawns[0].end.struck == Struck::Nothing && r.out.spawns[0].end.cause == EndCause::Removed);
	KT1_CHECK(r.out.events.empty());
	OnShotRemoved(r.Env(7), -1, {});
	OnShotRemoved(r.Env(7), 8, {});
	OnShotRemoved(r.Env(7), 2, {});                      // no hit effect
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
}

KT1_RATE_CASE("FXEV-MAP", "without a row a sim event raises nothing, and the spawns stay") {
	Rig r;
	FullWeapon(r);
	r.Init();
	OnExplosion(r.Env(1), {1, -1, {100.0f, 20.0f, 200.0f}});
	OnExplosion(r.Env(1), {-1, -1, {}});
	KT1_CHECK(r.out.events.empty());
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	r.Row("Explosion", "DepthHit");
	r.config.events.back().weapon = "some_weapon";       // Core cannot read a filtered row
	OnExplosion(r.Env(1), {1, -1, {100.0f, 20.0f, 200.0f}});
	KT1_CHECK(r.out.events.empty());
}

KT1_RATE_CASE("FXEV-GATE", "a gated puff needs land, no air burst, and its hash or distance gate") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(8);
	GatedPuff& g = r.defs.weapons[2].gated;
	g.on = true;
	g.gate = -1.0f;                                      // the hash never opens it
	g.radius = 40.0f;
	g.puff = Ref(11);
	r.Init();
	OnExplosion(r.Env(1), {2, -1, {100.0f, 20.0f, 100.0f}});   // the first
	OnExplosion(r.Env(2), {2, -1, {110.0f, 20.0f, 100.0f}});   // near the last: shut
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	OnExplosion(r.Env(3), {2, -1, {141.0f, 20.0f, 100.0f}});   // far from the last
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	OnExplosion(r.Env(4), {2, -1, {500.0f, 66.0f, 100.0f}});   // radius + 16 above the ground: air
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	r.world.ground = 0.0f;
	OnExplosion(r.Env(5), {2, -1, {900.0f, 1.0f, 100.0f}});    // not land
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
}

KT1_RATE_CASE("FXEV-GATE-DUST", "only a shot that meets the ground raises dust; one that strikes a unit or building on land only asks for its mark") {
	const auto Hit = [](Struck struck, EndCause cause) {
		Rig r;
		r.AllRows();
		r.defs.weapons.resize(8);
		r.defs.weapons[2].scorchWatched = true;
		GatedPuff& g = r.defs.weapons[2].gated;
		g.on = true;
		g.gate = 2.0f;                                   // always open
		g.radius = 40.0f;
		g.puff = Ref(11);
		r.Init();
		ExplosionIn in = {2, -1, {100.0f, 20.0f, 100.0f}};
		in.end = {struck, cause};
		OnExplosion(r.Env(1), in);
		return std::pair<size_t, int>(r.out.spawns.size(), r.Count<Scorch>());
	};
	KT1_CHECK((Hit(Struck::Nothing, EndCause::Surface) == std::pair<size_t, int>(1, 1)));
	KT1_CHECK((Hit(Struck::GroundUnit, EndCause::Struck) == std::pair<size_t, int>(0, 1)));   // film L21721: a tank under fire stood in a cloud
	KT1_CHECK((Hit(Struck::Feature, EndCause::Struck).first == 0) && (Hit(Struck::Nothing, EndCause::InPlace).first == 0));
}

KT1_RATE_CASE("FXEV-BEAM", "a beam's blast comes once per cell in its gap; its hit sets once per shooter in theirs") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(8);
	SynWeapon& w = r.defs.weapons[1];
	w.blastClass = BlastClass::SmallArms;
	w.beamBlast = true;
	w.blastCore = Ref(12);
	SynWeapon& c = r.defs.weapons[2];
	c.hit = Ref(10);
	c.contactSteps = 3;
	r.Init();
	const int gap = Rate::Every(0.333f);
	KT1_CHECK_EQ(gap, testCase.StepsPerSecond() == 30 ? 10 : 3);
	const Vec3 at = {100.0f, 0.0f, 100.0f};
	OnExplosion(r.Env(5), {1, -1, at});
	OnExplosion(r.Env(5 + gap - 1), {1, -1, at});
	KT1_CHECK_EQ(r.Count<Blast>(), 1);
	OnExplosion(r.Env(5 + gap - 1), {1, -1, {400.0f, 0.0f, 100.0f}});   // another cell
	OnExplosion(r.Env(5 + gap), {1, -1, at});
	KT1_CHECK_EQ(r.Count<Blast>(), 3);
	r.out.Clear();
	OnExplosion(r.Env(100), {2, 4, at});
	OnExplosion(r.Env(102), {2, 4, at});
	OnExplosion(r.Env(102), {2, 5, at});
	OnExplosion(r.Env(103), {2, 4, at});
	OnExplosion(r.Env(103), {2, -1, at});                // no shooter: never held back
	OnExplosion(r.Env(103), {2, -1, at});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(5));
}

KT1_RATE_CASE("FXEV-STEP-LIMITS", "scorch, script and blast requests stop at their step limits and open next step") {
	Rig r;
	r.AllRows();
	r.config.relay.scorch_a_step = 2;
	r.config.relay.script_blasts_a_step = 1;
	r.config.relay.blasts_a_step = 3;
	r.defs.weapons.resize(8);
	SynWeapon& w = r.defs.weapons[1];
	w.scorchWatched = true;
	w.script = ScriptTree::NukDq;
	w.blastClass = BlastClass::TankShell;
	r.Init();
	for (int i = 0; i < 5; ++i) OnExplosion(r.Env(9), {1, -1, {}});
	KT1_CHECK_EQ(r.Count<Scorch>(), 2);
	KT1_CHECK_EQ(r.Count<ScriptBlast>(), 1);
	KT1_CHECK_EQ(r.Count<Blast>(), 3);
	KT1_CHECK(!ForwardBlast(r.Env(9), BlastClass::TankShell, BlastFamily::Cannon, Faction::Human, {}, -1));
	KT1_CHECK(ForwardBlast(r.Env(10), BlastClass::TankShell, BlastFamily::Cannon, Faction::Human, {}, -1));
	OnExplosion(r.Env(10), {1, -1, {}});
	KT1_CHECK_EQ(r.Count<Scorch>(), 3);
}

KT1_RATE_CASE("FXEV-UNIT-HIT", "a unit at the explosion takes the unit set, and the confirmation follows at its gap") {
	Rig r;
	r.defs.weapons.resize(8);
	SynWeapon& w = r.defs.weapons[1];
	w.hit = Ref(10);
	w.unitHitTier = 1;
	for (int t = 0; t < 4; ++t) w.confirm[t] = Ref(20 + t);
	r.Init();
	r.world.near = true;
	OnExplosion(r.Env(1), {1, -1, {}});
	KT1_CHECK(r.out.spawns.empty());
	UnitNow target;
	target.pos = {100.0f, 0.0f, 100.0f};
	target.mid = {100.0f, 8.0f, 100.0f};
	target.radius = 40.0f;
	UnitNow shooter;
	shooter.pos = {200.0f, 0.0f, 100.0f};
	r.world.units[3] = target;
	r.world.units[4] = shooter;
	const int gap = Rate::Steps(0.2f);
	KT1_CHECK_EQ(gap, testCase.StepsPerSecond() == 30 ? 6 : 2);
	OnUnitDamaged(r.Env(50), {3, 4, 1, 5.0f});
	OnUnitDamaged(r.Env(50 + gap - 1), {3, 4, 1, 5.0f});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 21);            // the weapon's unit tier, not the radius'
	KT1_CHECK_EQ(r.out.spawns[0].pos.x, 100.0f + 1.0f * 40.0f * 0.8f);
	KT1_CHECK_EQ(r.out.spawns[0].pos.y, 8.0f);
	KT1_CHECK_EQ(r.out.spawns[0].dir.x, 1.0f);
	KT1_CHECK_EQ(r.out.spawns[0].dir.y, 0.3f);
	r.defs.weapons[1].unitHitTier = -1;
	OnUnitDamaged(r.Env(50 + gap), {3, -1, 1, 5.0f});
	KT1_CHECK_EQ(r.out.spawns[1].effect, 22);            // radius 40: tier L
	KT1_CHECK_EQ(r.out.spawns[1].dir.x, 0.0f);
	OnUnitDamaged(r.Env(200), {3, -1, 1, 0.0f});         // no damage
	OnUnitDamaged(r.Env(200), {3, -1, 2, 5.0f});         // no confirmation
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
}

namespace {

// weapon 1 has a ground hit (10) and a unit set of its own (30); units 3 .. 6 stand around the strike, unit 7 shoots
void OwnSetWeapon(Rig& r) {
	r.defs.weapons.resize(8);
	r.defs.weapons[1].hit = Ref(10);
	r.defs.weapons[1].unitSet = Ref(30);
	r.defs.weapons[1].unitHitTier = 1;
	r.Init();
	r.world.near = true;
	for (const int unit : {3, 4, 5, 6}) r.world.units[unit].mid = {100.0f + 20.0f * unit, 8.0f, 100.0f};
	r.world.units[7].pos = {500.0f, 0.0f, 100.0f};
}

constexpr KT1::Core::Projectiles::HitEnd ON_UNIT = {Struck::GroundUnit, EndCause::Struck};
constexpr Vec3 STRIKE = {100.0f, 8.0f, 100.0f};

} // namespace

KT1_RATE_CASE("FXEV-OWN-UNIT-SET", "a direct hit shows the weapon's own unit set once, at the strike, however many units its blast damages") {
	Rig r;
	OwnSetWeapon(r);
	OnExplosion(r.Env(50), {1, 7, STRIKE, true, 42, ON_UNIT});
	for (const int unit : {3, 4, 5, 6}) OnUnitDamaged(r.Env(50), {unit, 7, 1, 5.0f});   // the one struck and three splashed
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	KT1_CHECK_EQ(r.out.spawns[0].effect, 30);
	KT1_CHECK(r.out.spawns[0].pos.x == STRIKE.x && r.out.spawns[0].pos.y == STRIKE.y && r.out.spawns[0].pos.z == STRIKE.z);
	KT1_CHECK_EQ(r.out.spawns[0].dir.x, 1.0f);           // towards the shooter
	KT1_CHECK(r.out.spawns[0].end.struck == Struck::GroundUnit && r.out.spawns[0].end.cause == EndCause::Struck);
	OnExplosion(r.Env(50), {1, 7, STRIKE, true, 43, ON_UNIT});   // a second shot in the same step is a strike of its own
	OnExplosion(r.Env(51), {1, 7, STRIKE, false, 44, {Struck::AirUnit, EndCause::Struck}});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	KT1_CHECK(r.out.spawns[1].effect == 30 && r.out.spawns[2].effect == 30 && r.out.spawns[2].end.struck == Struck::AirUnit);
}

KT1_RATE_CASE("FXEV-OWN-GROUND", "a shot that meets the ground, a wreck or a shield shows the hit set alone, though it damages units beside it") {
	Rig r;
	OwnSetWeapon(r);
	const Struck others[] = {Struck::Nothing, Struck::Feature, Struck::Shield};
	for (const Struck struck : others) {
		OnExplosion(r.Env(50), {1, 7, STRIKE, false, -1, {struck, struck == Struck::Nothing ? EndCause::Surface : EndCause::Struck}});
		for (const int unit : {3, 4, 5}) OnUnitDamaged(r.Env(50), {unit, 7, 1, 5.0f});
	}
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	for (const auto& s : r.out.spawns) KT1_CHECK_EQ(s.effect, 10);
}

KT1_RATE_CASE("FXEV-SHIELD-SET", "a shield that stops a shot shows the weapon's own shield set and nothing else; a weapon without one shows nothing") {
	Rig r;
	r.AllRows();
	OwnSetWeapon(r);
	r.defs.weapons[1].shieldSet = Ref(40);
	r.defs.weapons[1].decal = true;
	r.defs.weapons[2].hit = Ref(10);                     // no set for shields
	OnShieldStruck(r.Env(50), {1, 7, STRIKE, {-1.0f, 0.0f, 0.0f}});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	KT1_CHECK(r.out.spawns[0].effect == 40 && r.out.spawns[0].pos.x == STRIKE.x && r.out.spawns[0].pos.y == STRIKE.y);
	KT1_CHECK(r.out.spawns[0].dir.x > 0.0f && r.out.spawns[0].end.struck == Struck::Shield && r.out.spawns[0].end.cause == EndCause::Struck);
	KT1_CHECK(r.out.events.empty());                     // no mark, no blast
	OnShieldStruck(r.Env(50), {2, 7, STRIKE, {}});
	OnShieldStruck(r.Env(50), {-1, 7, STRIKE, {}});
	OnShieldStruck(r.Env(50), {8, 7, STRIKE, {}});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	OnShieldStruck(r.Env(51), {1, 7, STRIKE, {}});         // the flight is not told: straight up
	KT1_CHECK(r.out.spawns.size() == 2 && r.out.spawns[1].dir.y == 1.0f);
	OnExplosion(r.Env(52), {1, 7, STRIKE, false, -1, {Struck::Shield, EndCause::Struck}});   // an engine shield explodes the shot
	KT1_CHECK(r.out.spawns.size() == 3 && r.out.spawns[2].effect == 40);
	OnExplosion(r.Env(53), {1, 7, STRIKE, true, 42, ON_UNIT});
	KT1_CHECK(r.out.spawns.size() == 4 && r.out.spawns[3].effect == 30);   // units keep theirs
}

KT1_RATE_CASE("FXEV-SHIELD-BEAM", "a beam held on a shield shows its shield set at the rate of its hit") {
	Rig r;
	OwnSetWeapon(r);
	r.defs.weapons[1].shieldSet = Ref(40);
	r.defs.weapons[1].contactSteps = 3;
	for (int step = 50; step < 56; ++step) OnShieldStruck(r.Env(step), {1, 7, STRIKE, {-1.0f, 0.0f, 0.0f}});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
}

KT1_RATE_CASE("FXEV-OWN-WATER", "a unit struck under water shows the hit set, whose underwater layers are the original's") {
	Rig r;
	OwnSetWeapon(r);
	OnExplosion(r.Env(50), {1, 7, {100.0f, -5.0f, 100.0f}, false, 42, ON_UNIT});
	OnExplosion(r.Env(50), {1, 7, {100.0f, -4.0f, 100.0f}, false, 43, ON_UNIT});   // at the waterline
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK(r.out.spawns[0].effect == 10 && r.out.spawns[1].effect == 30);
}

KT1_RATE_CASE("FXEV-OWN-NO-DAMAGE", "a strike without damage shows the unit set, and so does a weapon without a ground hit") {
	Rig r;
	OwnSetWeapon(r);
	OnExplosion(r.Env(50), {1, 7, STRIKE, true, 42, ON_UNIT});
	OnUnitDamaged(r.Env(50), {3, 7, 1, 0.0f});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(1));
	r.defs.weapons[1].hit = {};
	OnExplosion(r.Env(51), {1, 7, STRIKE, true, 43, ON_UNIT});
	OnExplosion(r.Env(51), {1, 7, STRIKE});               // the ground: nothing to show
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK(r.out.spawns[0].effect == 30 && r.out.spawns[1].effect == 30);
}

KT1_RATE_CASE("FXEV-OWN-BEAM", "a beam held on a unit shows its set at its gap, for each shooter; one with a contact gap shares it with the ground") {
	Rig r;
	OwnSetWeapon(r);
	const int gap = 6;
	r.defs.weapons[1].unitSetSteps = gap;
	for (int step = 50; step <= 50 + gap; ++step) {
		OnExplosion(r.Env(step), {1, 7, STRIKE, true, -1, ON_UNIT});
		for (const int unit : {3, 4}) OnUnitDamaged(r.Env(step), {unit, 7, 1, 5.0f});
	}
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));         // the first step and the one a gap later
	OnExplosion(r.Env(51 + gap), {1, 6, STRIKE, true, -1, ON_UNIT});   // another shooter
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(3));
	for (const auto& s : r.out.spawns) KT1_CHECK_EQ(s.effect, 30);
	r.out.Clear();
	r.defs.weapons[1].unitSetSteps = 0;
	r.defs.weapons[1].contactSteps = gap;
	OnExplosion(r.Env(200), {1, 7, STRIKE, true, -1, ON_UNIT});
	OnExplosion(r.Env(201), {1, 7, STRIKE});              // it slips off the unit inside the gap
	OnExplosion(r.Env(200 + gap), {1, 7, STRIKE});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK(r.out.spawns[0].effect == 30 && r.out.spawns[1].effect == 10);
}

namespace {

float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
bool Is(const Vec3& a, float x, float y, float z) { return Near(a.x, x) && Near(a.y, y) && Near(a.z, z); }

// weapon 1 throws: a hit, a blast core; unit 7 shoots from the west, the ground is 10 high
void ThrowWeapon(Rig& r) {
	r.defs.weapons.resize(8);
	r.defs.weapons[1].hit = Ref(10);
	r.defs.weapons[1].blastClass = BlastClass::TankShell;
	r.defs.weapons[1].blastCore = Ref(12);
	r.defs.weapons[1].throws = true;
	r.Init();
	r.world.units[7].pos = {-500.0f, 0.0f, 100.0f};
}
// a flight of `speed` east, `down` degrees below level
Vec3 East(float down, float speed = 7.0f) {
	const float a = down * 3.14159265f / 180.0f;
	return {std::cos(a) * speed, -std::sin(a) * speed, 0.0f};
}
constexpr Vec3 SOIL = {100.0f, 10.0f, 100.0f};
constexpr KT1::Core::Projectiles::HitEnd ON_SOIL = {Struck::Nothing, EndCause::Surface};

Vec3 Thrown(KT1::Test::Case& testCase, Rig& r, const Vec3& pos, const Vec3& flight, KT1::Core::Projectiles::HitEnd end = ON_SOIL, int owner = 7) {
	r.out.Clear();
	OnExplosion(r.Env(50), {1, owner, pos, false, -1, end, flight});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	const Vec3 d = r.out.spawns[0].dir, core = r.out.spawns[1].dir;
	KT1_CHECK(Is(core, d.x, d.y, d.z));                  // the blast core goes the same way
	KT1_CHECK(Near(Dot(d, d), 1.0f));
	return d;
}

} // namespace

KT1_RATE_CASE("FXEV-THROW-GROUND", "a flat shot throws onward and up, a steep one up; the speed does not matter") {
	Rig r;
	ThrowWeapon(r);
	const Vec3 flat = Thrown(testCase, r, SOIL, East(2.0f));
	KT1_CHECK(flat.x > 0.8f && flat.y > 0.45f && Near(flat.z, 0.0f));
	const Vec3 fast = Thrown(testCase, r, SOIL, East(2.0f, 90.0f));
	KT1_CHECK(Is(fast, flat.x, flat.y, flat.z));
	const Vec3 mid = Thrown(testCase, r, SOIL, East(45.0f)), steep = Thrown(testCase, r, SOIL, East(80.0f));
	KT1_CHECK(mid.y > flat.y && steep.y > mid.y);
	KT1_CHECK(steep.y > 0.95f && steep.x > 0.0f);
	KT1_CHECK(Is(Thrown(testCase, r, SOIL, {0.0f, -9.0f, 0.0f}), 0.0f, 1.0f, 0.0f));
}

KT1_RATE_CASE("FXEV-THROW-SLOPE", "on a slope a hit goes along the slope and never into it, from any side and height") {
	Rig r;
	ThrowWeapon(r);
	const auto facingWest = [](void*, float, float, Vec3& n) { n = {-0.5f, 0.8660254f, 0.0f}; };     // rises 30 degrees to the east
	r.query.groundNormal = facingWest;
	const Vec3 n = {-0.5f, 0.8660254f, 0.0f};
	const Vec3 up = Thrown(testCase, r, SOIL, East(0.0f));
	KT1_CHECK(up.x > 0.0f && up.y > 0.8f);               // level flight into the slope: up along it
	KT1_CHECK(Is(Thrown(testCase, r, SOIL, {0.5f, -0.8660254f, 0.0f}), n.x, n.y, n.z));     // square on: straight off it
	for (int turn = 0; turn < 12; ++turn) {
		for (int down = 0; down <= 90; down += 15) {
			const float a = turn * 0.5235988f, b = down * 0.0174533f;
			const Vec3 d = Thrown(testCase, r, SOIL, {std::cos(a) * std::cos(b), -std::sin(b), std::sin(a) * std::cos(b)});
			KT1_CHECK(Dot(d, n) > 0.5f);
		}
	}
}

KT1_RATE_CASE("FXEV-THROW-WATER", "water and the open air are level, whatever the sea floor or the hill below") {
	Rig r;
	ThrowWeapon(r);
	r.query.groundNormal = [](void*, float, float, Vec3& n) { n = {-1.0f, 0.0f, 0.0f}; };     // a wall: any use of it shows
	const Vec3 air = Thrown(testCase, r, {100.0f, 200.0f, 100.0f}, East(0.0f), {Struck::Nothing, EndCause::InPlace});
	KT1_CHECK(air.x > 0.8f && air.y > 0.5f);
	r.world.ground = -60.0f;
	const Vec3 sea = Thrown(testCase, r, {100.0f, 0.0f, 100.0f}, East(0.0f));
	KT1_CHECK(Is(sea, air.x, air.y, air.z));
	KT1_CHECK(Is(Thrown(testCase, r, {100.0f, 0.0f, 100.0f}, {0.0f, -9.0f, 0.0f}), 0.0f, 1.0f, 0.0f));
	const Vec3 deep = Thrown(testCase, r, {100.0f, -20.0f, 100.0f}, East(0.0f), ON_UNIT);     // a hull under water: no armour rule
	KT1_CHECK(Is(deep, sea.x, sea.y, sea.z));
}

KT1_RATE_CASE("FXEV-THROW-ARMOUR", "armour throws back towards the shooter, less so the steeper the shot; an aircraft, back along the flight") {
	Rig r;
	ThrowWeapon(r);
	for (const Struck struck : {Struck::GroundUnit, Struck::Feature, Struck::Shield}) {
		const Vec3 d = Thrown(testCase, r, STRIKE, East(2.0f), {struck, EndCause::Struck});
		KT1_CHECK(d.x < -0.9f && d.y > 0.2f);
	}
	const Vec3 steep = Thrown(testCase, r, STRIKE, East(88.0f), ON_UNIT);
	KT1_CHECK(steep.y > 0.98f);
	r.world.units[7].pos = {100.0f, 0.0f, 900.0f};       // a guided shot came round: still towards the shooter
	KT1_CHECK(Thrown(testCase, r, STRIKE, East(2.0f), ON_UNIT).z > 0.9f);
	const Vec3 gone = Thrown(testCase, r, STRIKE, East(2.0f), ON_UNIT, -1);
	KT1_CHECK(gone.x < -0.9f && gone.y > 0.2f);
	const Vec3 plane = Thrown(testCase, r, {100.0f, 300.0f, 100.0f}, {3.0f, 4.0f, 0.0f}, {Struck::AirUnit, EndCause::Struck});
	KT1_CHECK(Is(plane, -0.6f, -0.8f, 0.0f));
	r.defs.weapons[1].unitSet = Ref(30);                 // a unit set of its own goes the same way
	const Vec3 own = Thrown(testCase, r, STRIKE, East(2.0f), ON_UNIT, -1);
	KT1_CHECK_EQ(r.out.spawns[0].effect, 30);
	KT1_CHECK(Is(own, gone.x, gone.y, gone.z));
}

KT1_RATE_CASE("FXEV-THROW-OPT-IN", "without fx_hit_throw every direction is the old one, told or not; with it an untold flight is upright") {
	Rig r;
	ThrowWeapon(r);
	r.query.groundNormal = [](void*, float, float, Vec3& n) { n = {-1.0f, 0.0f, 0.0f}; };
	KT1_CHECK(Is(Thrown(testCase, r, SOIL, {}), 0.0f, 1.0f, 0.0f));
	r.defs.weapons[1].throws = false;
	for (const Vec3& flight : {Vec3{}, East(2.0f), East(80.0f)}) {
		r.out.Clear();
		r.defs.weapons[1].unitSet = {};
		OnExplosion(r.Env(50), {1, 7, SOIL, false, -1, ON_SOIL, flight});
		KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
		for (const auto& s : r.out.spawns) KT1_CHECK(s.dir.x == 0.0f && s.dir.y == 1.0f && s.dir.z == 0.0f);
		r.defs.weapons[1].unitSet = Ref(30);
		OnExplosion(r.Env(50), {1, 7, STRIKE, true, 42, ON_UNIT, flight});
		const Vec3 unit = r.out.spawns[2].dir;
		KT1_CHECK(unit.x == -1.0f && unit.y == r.config.core.confirm_dir_y && unit.z == 0.0f);
	}
}

KT1_CASE("FXEV-EVEN-CONE", "the even spread's axes are square and full length every way; upright they are the old ones") {
	Vec3 right, forward;
	KT1::Core::EvenCone(Vec3{0.0f, 1.0f, 0.0f}, right, forward);
	KT1_CHECK(right.x == 0.0f && right.y == 0.0f && right.z == -1.0f);
	KT1_CHECK(forward.x == -1.0f && forward.y == 0.0f && forward.z == 0.0f);
	const float k = 0.57735027f;                         // (-k, k, -k): the old axes have no length here
	for (const Vec3& up : {Vec3{-k, k, -k}, Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1.0f}, Vec3{0.95f, 0.31f, 0.0f}, Vec3{0.0f, 2.0f, 0.0f}}) {
		KT1::Core::EvenCone(up, right, forward);
		KT1_CHECK(std::fabs(Dot(up, right)) < 1e-4f && std::fabs(Dot(up, forward)) < 1e-4f && std::fabs(Dot(right, forward)) < 1e-4f);
		KT1_CHECK(std::fabs(Dot(right, right) - Dot(up, up)) < 1e-3f && std::fabs(Dot(forward, forward) - Dot(up, up)) < 1e-3f);
	}
	KT1::Core::EvenCone(Vec3{}, right, forward);
	KT1_CHECK(Dot(right, right) == 0.0f && Dot(forward, forward) == 0.0f);
}

KT1_RATE_CASE("FXEV-CONFIRM-END", "the confirmation is told whether the unit it struck flies") {
	Rig r;
	r.defs.weapons.resize(8);
	r.defs.weapons[1].confirm[1] = Ref(21);
	r.defs.weapons[1].unitHitTier = 1;
	r.Init();
	r.world.units[3] = UnitNow{};
	OnUnitDamaged(r.Env(50), {3, -1, 1, 5.0f});
	OnUnitDamaged(r.Env(200), {3, -1, 1, 5.0f, true});
	KT1_CHECK_EQ(r.out.spawns.size(), size_t(2));
	KT1_CHECK(r.out.spawns[0].end.struck == Struck::GroundUnit && r.out.spawns[0].end.cause == EndCause::Struck);
	KT1_CHECK(r.out.spawns[1].end.struck == Struck::AirUnit && r.out.spawns[1].end.cause == EndCause::Struck);
}

KT1_RATE_CASE("FXEV-SHOTS", "a projectile's start, depth launch and end, and the counter-shot") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(8);
	r.defs.weapons[1].depthLaunch = true;
	r.Init();
	const ProjectileIn p = {42, 1, 3, {1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}};
	OnProjectileCreated(r.Env(1), p);
	OnProjectileDestroyed(r.Env(2), p);
	OnProjectileCreated(r.Env(2), {43, -1, 3, {}, {}});
	KT1_CHECK((r.Types() == std::vector<int>{Kind<ShotStart>(), Kind<DepthLaunch>(), Kind<ShotEnd>()}));
	KT1_CHECK_EQ(r.Get<ShotStart>().vel.z, 6.0f);
	KT1_CHECK_EQ(r.Get<DepthLaunch>().projectile, 42);
	r.out.Clear();
	const Vec3 from = {7.0f, 8.0f, 9.0f};
	KT1_CHECK(Intercept(r.Env(3), {1.0f, 1.0f, 1.0f}, &from));
	KT1_CHECK(Intercept(r.Env(3), {2.0f, 2.0f, 2.0f}, nullptr));
	KT1_CHECK_EQ(r.Get<DepthIntercept>(0).hasFrom, 1);
	KT1_CHECK_EQ(r.Get<DepthIntercept>(1).hasFrom, 0);
	KT1_CHECK_EQ(r.state.intercepts, 2u);
}

KT1_RATE_CASE("FXEV-DS110-HIT-POINT", "DS-000110: a shot that struck a unit or feature ends at the hit, not where its step began; others end where they are") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(8);
	r.Init();
	const Vec3 start = {10.0f, 5.0f, 0.0f}, hit = {16.0f, 5.0f, 0.0f}, other = {90.0f, 5.0f, 0.0f};
	OnExplosion(r.Env(5), {1, 3, hit, false, 42});
	OnExplosion(r.Env(5), {1, 3, other, false, 44});
	OnExplosion(r.Env(5), {1, 3, other});                         // ground: no shot is named
	r.out.Clear();
	OnProjectileDestroyed(r.Env(5), {42, 1, 3, start, {10.0f, 0.0f, 0.0f}});
	OnProjectileDestroyed(r.Env(5), {43, 1, 3, start, {10.0f, 0.0f, 0.0f}, false, EndCause::InPlace});
	OnProjectileDestroyed(r.Env(6), {44, 1, 3, start, {10.0f, 0.0f, 0.0f}});     // its hit was a step ago: it flew on
	KT1_CHECK_EQ(r.Get<ShotEnd>(0).pos.x, 16.0f);
	KT1_CHECK_EQ(r.Get<ShotEnd>(0).vel.x, 10.0f);
	KT1_CHECK_EQ(r.Get<ShotEnd>(1).pos.x, 10.0f);
	KT1_CHECK(r.Get<ShotEnd>(0).cause == EndCause::Unknown && r.Get<ShotEnd>(1).cause == EndCause::InPlace);
	KT1_CHECK_EQ(r.Get<ShotEnd>(2).pos.x, 10.0f);
	OnExplosion(r.Env(7), {1, 3, hit, false, 45});
	KT1_CHECK_EQ(r.state.objectHits.size(), size_t(1));
}

KT1_RATE_CASE("FXEV-RELAY", "the ability relays fill what they must and share the step's limit") {
	Rig r;
	r.config.relay.ability_events_a_step = 4;
	r.Init();
	UnitNow site;
	site.pos = {50.0f, 1.0f, 60.0f};
	site.radius = 20.0f;
	site.height = 30.0f;
	site.defId = 6;
	site.allyTeam = 1;
	r.world.units[9] = site;
	Teleport t;
	t.kind = TeleportKind::Jump;
	t.unit = 9;
	t.value = 64.0f;
	KT1_CHECK(RelayTeleport(r.Env(1), t));
	KT1_CHECK(RelayCrash(r.Env(1), 9));
	KT1_CHECK(RelayRemnant(r.Env(1), 9, {}));
	Sacrifice s;
	s.site = 9;
	KT1_CHECK(RelaySacrifice(r.Env(1), s));
	KT1_CHECK(!RelayCrash(r.Env(1), 9));
	KT1_CHECK(RelayCrash(r.Env(2), 9));
	KT1_CHECK_EQ(r.Get<Teleport>().from.y, 10.0f);
	KT1_CHECK_EQ(r.Get<Teleport>().allyTeam, 1);
	KT1_CHECK_EQ(r.Get<Teleport>().seenTo, 5u);
	KT1_CHECK_EQ(r.Get<Crash>().defId, 6);
	KT1_CHECK_EQ(r.Get<Sacrifice>().siteRadius, 20.0f);
	KT1_CHECK_EQ(r.Get<Sacrifice>().sitePos.z, 60.0f);
}

KT1_RATE_CASE("FXEV-REMNANT-BEAM", "a remnant's strike keeps its two ends, is seen from either and shares the step's limit") {
	Rig r;
	r.config.relay.ability_events_a_step = 1;
	r.Init();
	const Vec3 from{10.0f, 20.0f, 30.0f}, to{110.0f, 5.0f, 60.0f};
	KT1_CHECK(RelayRemnantBeam(r.Env(1), 9, from, to));
	KT1_CHECK(!RelayRemnantBeam(r.Env(1), 9, from, to));
	const FxEnv env = r.Env(2);
	KT1_CHECK_EQ(r.Get<RemnantBeam>().unit, 9);
	KT1_CHECK_EQ(r.Get<RemnantBeam>().from.y, 20.0f);
	KT1_CHECK_EQ(r.Get<RemnantBeam>().to.x, 110.0f);
	KT1_CHECK_EQ(r.Get<RemnantBeam>().seen, env.world.seen(env.world.ctx, from) | env.world.seen(env.world.ctx, to));
}

KT1_RATE_CASE("FXEV-SCALE", "the effect option is sent once a second") {
	Rig r;
	r.Init(0.5f);
	const int sps = testCase.StepsPerSecond();
	for (int step = 1; step <= sps * 3; ++step) StartStep(r.Env(step));
	KT1_CHECK_EQ(r.Count<Scale>(), 3);
	KT1_CHECK_EQ(r.Get<Scale>().scale, 0.5f);
}

// WVFX-BEAM-001 case H: the beam end leaves a mark at the class's interval, only after it moved the class's distance; none in the air
KT1_RATE_CASE("FXEV-BEAM-SCORCH", "a beam's end drops marks by interval and distance, none in the air or without a row") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(8);
	SynWeapon& w = r.defs.weapons[2];
	w.beamScorch.on = true;
	w.beamScorch.everySteps = 8;              // 0.25 s at 30 Hz
	w.beamScorch.moveMin = 2.0f;
	w.beamScorch.size = 12.0f;
	w.beamScorch.sizePlus = 12.0f;
	w.beamScorch.lifeS = 20.0f;
	r.Init();
	auto Count = [&] { const std::vector<int> types = r.Types(); return std::count(types.begin(), types.end(), Kind<Scorch>()); };
	OnExplosion(r.Env(10), {2, 3, {100.0f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 1);                                    // the first mark
	KT1_CHECK(r.Get<Scorch>(0).source == ScorchSource::Parity && r.Get<Scorch>(0).lifeS == 20.0f);
	KT1_CHECK(r.Get<Scorch>(0).size >= 6.0f && r.Get<Scorch>(0).size <= 12.0f);     // PARITY:lua MicrowaveLaserCollisionBeam01.lua:44: the row is the whole width
	OnExplosion(r.Env(12), {2, 3, {110.0f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 1);                                    // moved, but inside the interval
	OnExplosion(r.Env(19), {2, 3, {100.5f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 1);                                    // past the interval, but the end has not moved
	OnExplosion(r.Env(19), {2, 3, {110.0f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 2);                                    // both
	OnExplosion(r.Env(40), {2, 3, {130.0f, 300.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 2);                                    // an air end (a shield, an air unit)
	OnExplosion(r.Env(40), {2, 4, {150.0f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 3);                                    // another shooter has its own last mark
	OnExplosion(r.Env(60), {1, 3, {170.0f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 3);                                    // a weapon without the row
	r.world.ground = -10.0f;
	OnExplosion(r.Env(61), {2, 3, {170.0f, 0.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 3);                                    // water, even at its surface
	r.world.ground = 10.0f;
	OnUnitDestroyed(r.Env(62), {3, {}});
	KT1_CHECK_EQ(r.state.beamMark.size(), size_t(1));
	OnExplosion(r.Env(63), {2, 3, {110.0f, 10.0f, 200.0f}});
	OnExplosion(r.Env(63), {2, 4, {150.0f, 10.0f, 200.0f}});
	KT1_CHECK_EQ(Count(), 4);                                    // reused id starts fresh, its neighbour still held
}

KT1_RATE_CASE("FXEV-BEAM-CELLS", "adjacent cells remain distinct at high definition ids and expire even on quiet steps") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(101);
	SynWeapon& w = r.defs.weapons[100];
	w.blastClass = BlastClass::SmallArms;
	w.beamBlast = true;
	r.Init();
	OnExplosion(r.Env(5), {100, -1, {0.0f, 10.0f, 0.0f}});
	OnExplosion(r.Env(5), {100, -1, {0.0f, 10.0f, 64.0f}});
	KT1_CHECK_EQ(r.Count<Blast>(), 2);
	StartStep(r.Env(testCase.StepsPerSecond() * 10));
	KT1_CHECK(r.state.beamBlast.empty());
}

KT1_RATE_CASE("FXEV-CONTACT-REUSE", "separate high owner ids and contact effects are forgotten when their owner disappears") {
	Rig r;
	r.AllRows();
	r.defs.weapons.resize(8);
	for (int i : {1, 2}) {
		r.defs.weapons[i].hit = Ref(i);
		r.defs.weapons[i].contactSteps = 3;
	}
	r.Init();
	OnExplosion(r.Env(5), {1, 8192, {}});
	OnExplosion(r.Env(5), {2, 8192, {}});
	KT1_CHECK_EQ(r.state.contact.size(), size_t(2));
	ForgetBeamEffects(r.Env(5), 8192);
	KT1_CHECK(r.state.contact.empty());
}

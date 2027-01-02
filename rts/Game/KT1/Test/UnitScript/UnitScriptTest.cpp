/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the descriptor (pm/anim.lua Parse) and the shot rules (m3_unit.lua, pm/aim.lua).
#include "Game/KT1/Core/UnitScript/Crawler.h"
#include "Game/KT1/Core/UnitScript/Desc.h"
#include "Game/KT1/Core/UnitScript/Locomotion.h"
#include "Game/KT1/Core/UnitScript/PieceParams.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Core/UnitScript/WalkClips.h"
#include "Game/KT1/Test/KT1Test.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace KT1::Core::UnitScript;

KT1_CASE("UNITSCRIPT-PIECE-SPIN", "legacy piece setters and the combined API preserve other fields and the animation flag") {
	struct Piece {
		float spinAngle = 7, spinSpeed = 8;
		struct { float x = 1, y = 2, z = 3; } spinVec;
	} piece;
	const auto arg = [](int index, float fallback) { return index == 3 ? fallback : float(index * 10); };
	UpdatePieceSpin(piece, PieceSpin::Vector, arg);
	KT1_CHECK(piece.spinVec.x == 20 && piece.spinVec.y == 0 && piece.spinVec.z == 40);
	KT1_CHECK(piece.spinAngle == 7 && piece.spinSpeed == 8);
	UpdatePieceSpin(piece, PieceSpin::Angle, arg);
	KT1_CHECK(piece.spinAngle == 20 && piece.spinSpeed == 8);
	UpdatePieceSpin(piece, PieceSpin::Speed, [](int, float fallback) { return fallback; });
	KT1_CHECK(piece.spinAngle == 20 && piece.spinSpeed == 0 && piece.spinVec.z == 40);
	UpdatePieceSpin(piece, PieceSpin::Combined, arg);
	KT1_CHECK(piece.spinAngle == 20 && piece.spinSpeed == 40);
	KT1_CHECK(piece.spinVec.x == 50 && piece.spinVec.y == 60 && piece.spinVec.z == 70);
	KT1_CHECK(PieceFlags(9, 2, 8) == 10 && PieceFlags(1, 10, 8) == 2);
}

namespace {
struct World final : ShotWorld {
	bool charge = false, full = true, rich = true;
	float wound = -1, paid = 0;
	int fired = 0;
	bool HasCharge() override { return charge; }
	void Wind(float p) override { wound = p; }
	bool Ready() override { ++asked; return full; }
	int asked = 0;
	bool Fire() override { fired += full ? 1 : 0; return full; }
	float speed = 1;
	float Speed() override { return speed; }
	bool Pay(float e) override { if (rich) paid += e; return rich; }
};
} // namespace

KT1_CASE("UNITSCRIPT-01", "the descriptor: values, spinners, weapon rows, lists") {
	const Desc d = Parse("loco=tracked;l=12.5;tilt=x:30;spin2=z:-90;spin1=y:45;a_trail=dust|spray;a_wl=-;a_t1=aim:traverse_only,barrels:2,barrel_order:alternate,recoil:small;a_open=none");
	KT1_CHECK_EQ(d.Str("loco"), std::string("tracked"));
	KT1_CHECK_EQ(d.Num("l", 0), 12.5f);
	KT1_CHECK_EQ(d.Str("tilt"), std::string("x:30"));
	KT1_CHECK_EQ(d.spins.size(), size_t(2));
	KT1_CHECK(d.spins[0].name == "spin1" && d.spins[0].axis == 1 && d.spins[0].dps == 45);
	KT1_CHECK(d.spins[1].axis == 2 && d.spins[1].dps == -90);
	KT1_CHECK_EQ(d.trail.size(), size_t(2));
	KT1_CHECK(d.wl.empty());
	const auto it = d.turrets.find(1);
	KT1_CHECK(it != d.turrets.end() && it->second.aim == "traverse_only" && it->second.barrels == 2 && it->second.order == "alternate" && it->second.recoil == "small");
	KT1_CHECK(!d.Other("a_open") && d.Other("loco") && !d.Other("gone"));
	float v = 0;
	KT1_CHECK(ToNumber("1.5 ", v) && v == 1.5f && !ToNumber("x1", v) && !ToNumber("1x", v));
}

KT1_CASE("MOV-009-TRANSFORM-06", "the baked surface alternate folds walkers and tracked engineers, preserving explicit overrides and seabed motion") {
	using namespace KT1::Core::UnitAnim;
	UnitState u;
	bool submarine = true;
	ReadLocomotion(Parse("a_loco=legs;a_alt=wake"), u, submarine);
	KT1_CHECK(!submarine && u.loco == L_LEGS && u.locoWater == L_WAKE);
	KT1_CHECK(u.transDeg == 58 && u.transTime == Transform::DEFAULT_TIME);
	ReadLocomotion(Parse("a_loco=treads;a_alt=wake"), u, submarine);
	KT1_CHECK(u.loco == L_TREADS && u.locoWater == L_WAKE && u.transDeg == 58);
	ReadLocomotion(Parse("a_loco=legs;a_alt=seabed"), u, submarine);
	KT1_CHECK(u.locoWater == L_LEGS && u.transDeg == 0);
	ReadLocomotion(Parse("a_loco=legs;a_alt=wake;a_loco_water=hover;a_trans_deg=22;a_trans_time=2"), u, submarine);
	KT1_CHECK(u.locoWater == L_HOVER && u.transDeg == 22 && u.transTime == 2);
	ReadLocomotion(Parse("a_loco=legs;a_alt=wake;a_trans_deg=0"), u, submarine);
	KT1_CHECK(u.locoWater == L_WAKE && u.transDeg == 0);
	ReadLocomotion(Parse("a_loco=submarine;a_alt=-"), u, submarine);
	KT1_CHECK(submarine && u.loco == L_WAKE && u.locoWater == L_WAKE && u.transDeg == 0);
}

KT1_CASE("MOV-009-TRANSFORM-07", "land gait fades into the surface pose, then a stopped hull finishes unfolding before it sleeps") {
	using namespace KT1::Core::UnitAnim;
	UnitState u;
	bool submarine = false;
	ReadLocomotion(Parse("a_loco=legs;a_alt=wake"), u, submarine);
	u.transWant = true; u.dt = u.transTime / 2; u.speed = u.vs = 12; u.stride = 6;
	const auto half = StepLandCycle(u, true, false, false, 1);
	KT1_CHECK(half.effective == L_LEGS && half.gaitWeight == 0.5f && u.rate == 2 && TransformPending(u));
	const auto wet = StepLandCycle(u, true, false, false, 1);
	KT1_CHECK(wet.effective == L_WAKE && wet.stopped && wet.gaitWeight == 0 && u.rate == 0 && !TransformPending(u));
	u.transWant = false;
	const auto back = StepLandCycle(u, false, false, false, 1);
	KT1_CHECK(back.effective == L_LEGS && back.gaitWeight == 0 && TransformPending(u));
	const auto dry = StepLandCycle(u, false, false, false, 1);
	KT1_CHECK(dry.finishUnfold && !TransformPending(u) && u.transP == 0);
	KT1_CHECK(!StepLandCycle(u, false, false, false, 1).finishUnfold);
}

KT1_CASE("ANM-001-WALK-STOP", "a backward walk drives the forward clip and sends one rest update even at phase zero") {
	using namespace KT1::Core::UnitAnim;
	UnitState u;
	bool submarine = false;
	ReadLocomotion(Parse("a_loco=legs;a_alt=-"), u, submarine);
	u.speed = 8; u.vs = -8; u.stride = 4;
	const auto walk = StepLandCycle(u, true, false, false, 1);
	KT1_CHECK(walk.gaitWeight == 1 && u.rate == 2 && u.phase == 0);
	u.walksBack = true;   // PARITY: URL0402 and XRL0403, SetDirectionalAnim(true)
	StepLandCycle(u, true, false, false, 1);
	KT1_CHECK(u.rate == -2);
	u.vs = 8;
	StepLandCycle(u, true, false, false, 1);
	KT1_CHECK(u.rate == 2);
	u.vs = -8;
	u.walksBack = false;
	const auto stop = StepLandCycle(u, false, false, false, 1);
	KT1_CHECK(stop.stopped && stop.gaitWeight == 0 && u.rate == 0);
	KT1_CHECK(!StepLandCycle(u, false, false, false, 1).stopped);
	ReadLocomotion(Parse("a_loco=treads;a_alt=wake"), u, submarine);
	StepLandCycle(u, true, false, false, 1);
	KT1_CHECK(u.sl == -2 && u.sr == -2);
	KT1_CHECK(StepLandCycle(u, true, false, true, 1).stopped && u.sl == 0 && u.sr == 0);
}

KT1_CASE("UNITSCRIPT-CARRIED-GAIT", "22-005 pickup holds the gait and invalidates the ground sample until release") {
	using namespace KT1::Core::UnitAnim;
	UnitState u;
	u.sensed = u.ghSet = true;
	u.speed = u.vs = u.vsPrev = u.turn = u.acc = 3;
	u.rate = u.sl = u.sr = 1;
	u.phase = 0.5f;
	HoldCarriedMotion(u);
	KT1_CHECK(!u.sensed && !u.ghSet && u.phase == 0.5f);
	KT1_CHECK(u.rate == 0 && u.sl == 0 && u.sr == 0);
	KT1_CHECK(u.speed == 0 && u.vs == 0 && u.vsPrev == 0 && u.acc == 0 && u.turn == 0);
}

KT1_CASE("UNITSCRIPT-02", "a charge runs once per target, or before every salvo") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShotDef d; d.charge = 0.5f;
	ShotState s;
	World w; w.charge = true;
	KT1_CHECK(BlockSalvo(d, s, 7, 100, 10, w) && w.wound == 0.0f);
	KT1_CHECK(BlockSalvo(d, s, 7, 104, 10, w) && w.wound > 0.7f);
	KT1_CHECK(!BlockSalvo(d, s, 7, 105, 10, w) && w.wound == 1.0f);
	KT1_CHECK(!BlockSalvo(d, s, 7, 106, 10, w));
	KT1_CHECK(BlockSalvo(d, s, 8, 107, 10, w));       // another target
	KT1_CHECK(!BlockSalvo(d, s, 8, 112, 10, w));
	d.again = true;
	KT1_CHECK(!BlockSalvo(d, s, 8, 113, 10, w));      // it goes, and the next one charges
	KT1_CHECK(BlockSalvo(d, s, 8, 114, 10, w));
}

KT1_CASE("UNITSCRIPT-CHARGE-EVERY-SALVO", "every charged weapon charges again before each salvo; one without a charge never waits") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(ChargeEverySalvo(1.5f));
	KT1_CHECK(ChargeEverySalvo(0.5f));
	KT1_CHECK(!ChargeEverySalvo(0.0f));
	ShotDef d; d.charge = 1.5f; d.again = ChargeEverySalvo(d.charge);
	ShotState s;
	World w; w.charge = false;
	KT1_CHECK(BlockSalvo(d, s, 7, 100, 10, w));       // charging: 15 frames
	KT1_CHECK(!BlockSalvo(d, s, 7, 115, 10, w));      // the salvo goes
	KT1_CHECK(BlockSalvo(d, s, 7, 230, 10, w));       // after the reload, the same target charges again
	KT1_CHECK(BlockSalvo(d, s, 7, 244, 10, w));
	KT1_CHECK(!BlockSalvo(d, s, 7, 245, 10, w));
}

namespace {
// one weapon, a frame at a time, as the engine asks it: CKT1UnitScript::PollCharges, then CWeapon CanFire and UpdateFire
struct ChargeGun {
	static constexpr int GONE = -2, DYING = -3, UNSEEN = -4, FPS = 30;   // UNSEEN: as GONE, but the gun has not looked since. No target at all; one the gun still has and may not shoot at (CWeapon::TryTarget). NO_TARGET is a ground point
	struct Change { int frame, target; };
	ShotDef d;
	ShotState s;
	World w;
	int reload = 0, reloadStatus = 0, target = GONE;
	std::vector<Change> shots;                  // the frame of every shot and whom it went to

	ChargeGun(float rack, float muzzle, int cycle, bool keep) {
		d.charge = rack + muzzle; d.muzzle = muzzle; d.aimCharge = rack; d.again = true; d.keepCharge = keep;
		w.charge = true;
		reload = cycle - Frames(d.charge, FPS);
	}
	void Frame(int f) {
		if (target == GONE || target == UNSEEN) {
			const int next = LoseTarget(d, s, f, reload, FPS, target == GONE);
			if (next != UNSET) reloadStatus = std::max(reloadStatus, next);
			return;
		}
		if (target == DYING || reloadStatus > f || BlockAim(d, s, target, f) || BlockSalvo(d, s, target, f, FPS, w)) return;
		shots.push_back({f, target});
		reloadStatus = f + reload;
	}
	// plays up to a frame, with target 7 from frame 0 and the changes on top
	ChargeGun& Play(int until, const std::vector<Change>& changes) {
		target = 7;
		for (int f = 0; f < until; ++f) {
			for (const Change& c : changes) if (c.frame == f) target = c.target;
			Frame(f);
		}
		return *this;
	}
	bool Fired(const std::vector<Change>& want) const {
		return shots.size() == want.size() && std::equal(shots.begin(), shots.end(), want.begin(),
			[](const Change& a, const Change& b) { return a.frame == b.frame && a.target == b.target; });
	}
	bool NoneTooSoon(int cycle) const {         // no doubled shot
		for (size_t i = 1; i < shots.size(); ++i) if (shots[i].frame - shots[i - 1].frame < cycle) return false;
		return true;
	}
	float Elapsed() const { return w.wound; }   // the part of the charge gone by
};
constexpr int GONE = ChargeGun::GONE, DYING = ChargeGun::DYING;
bool Near(float a, float b) { return std::abs(a - b) < 1e-4f; }
} // namespace

// The weapons' values, from the original's blueprints (units.nx2): t2_arty_z_w1 = XSB2303 MainGun, a shot in 20 s, muzzle charge 1 s;
// t3_arty_y_w1 = UAB2302 MainGun, 20 s and 2.5 s; t3_arty_z_w1 = XSB2302 MainGun, 10.4 s and 0.5 s. No rack charge, no rack reload.
KT1_CASE("UNITSCRIPT-CHARGE-TARGET-REPLACED", "parity: another target before, during, at the end of and after a charge: the shot keeps its time and goes to the new one") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	struct Row { float muzzle; int cycle; } rows[] = {{1, 600}, {2.5f, 600}, {0.5f, 312}};   // t2_arty_z_w1, t3_arty_y_w1, t3_arty_z_w1
	for (const Row& r : rows) {
		const int charge = Frames(r.muzzle, 30), end = charge + r.cycle, begin = end - charge;
		for (const int at : {begin - 10, begin, begin + 5, end - 1, end}) {
			const ChargeGun gun = ChargeGun(0, r.muzzle, r.cycle, true).Play(end + r.cycle + 1, {{at, 8}});
			KT1_CHECK(gun.Fired({{charge, 7}, {end, 8}, {end + r.cycle, 8}}) && gun.NoneTooSoon(r.cycle));
		}
		const ChargeGun after = ChargeGun(0, r.muzzle, r.cycle, true).Play(end + r.cycle + 1, {{end + 1, 8}});
		KT1_CHECK(after.Fired({{charge, 7}, {end, 7}, {end + r.cycle, 8}}));
		const ChargeGun ground = ChargeGun(0, r.muzzle, r.cycle, true).Play(end + 1, {{begin + 5, NO_TARGET}});
		KT1_CHECK(ground.Fired({{charge, 7}, {end, NO_TARGET}}));
		// the charge gone by, in the frame the target changes, and the cooldown the shot leaves
		const ChargeGun half = ChargeGun(0, r.muzzle, r.cycle, true).Play(begin + 6, {{begin + 5, 8}});
		KT1_CHECK(Near(half.Elapsed(), 5.0f / charge) && half.s.readyAt == end && half.reloadStatus == begin);
		const ChargeGun shot = ChargeGun(0, r.muzzle, r.cycle, true).Play(end + 1, {{begin + 5, 8}});
		KT1_CHECK(shot.reloadStatus == end + r.cycle - charge && shot.s.readyAt == UNSET);
	}
}

KT1_CASE("UNITSCRIPT-CHARGE-LONG-LOST", "parity: no target left, muzzle charge over 0.5 s: no early and no unaimed shot, the period is spent") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	for (const float muzzle : {1.0f, 2.5f}) {   // t2_arty_z_w1, t3_arty_y_w1: the same rule, another charge
		const int charge = Frames(muzzle, 30), end = charge + 600;   // the charge runs from 600 to end
		const auto play = [&](int lost, int back, int target) {
			return ChargeGun(0, muzzle, 600, true).Play(end + 1201, {{lost, GONE}, {back, target}});
		};
		KT1_CHECK(play(580, 595, 8).Fired({{charge, 7}, {end, 8}, {end + 600, 8}, {end + 1200, 8}}));       // before, back in time: no effect
		KT1_CHECK(play(580, 620, 8).Fired({{charge, 7}, {end + 20, 8}, {end + 620, 8}}));                   // before, back late: a whole charge then
		for (const int lost : {600 + 1, 600 + 10, end - 1, end}) {
			for (const int target : {7, 8}) {   // the same one again, or another
				const ChargeGun gun = play(lost, lost + 5, target);
				KT1_CHECK(gun.Fired({{charge, 7}, {end + 600, target}, {end + 1200, target}}) && gun.NoneTooSoon(600));
			}
			const ChargeGun gone = ChargeGun(0, muzzle, 600, true).Play(lost + 1, {{lost, GONE}});
			KT1_CHECK(gone.s.readyAt == UNSET && gone.reloadStatus == 1200);                                 // the period from the charge's first frame
			KT1_CHECK(ChargeGun(0, muzzle, 600, true).Play(3000, {{lost, GONE}}).shots.size() == 1);        // nothing leaves without a target
		}
		KT1_CHECK(play(end + 1, end + 20, 8).Fired({{charge, 7}, {end, 7}, {end + 600, 8}, {end + 1200, 8}}));   // after the shot: nothing to lose
		const ChargeGun anew = ChargeGun(0, muzzle, 600, true).Play(1200 + 6, {{610, GONE}, {615, 8}});
		KT1_CHECK(Near(anew.Elapsed(), 5.0f / charge));                                                     // from nothing, not from where it stood
	}
}

KT1_CASE("UNITSCRIPT-CHARGE-SHORT-LOST", "parity: no target left, muzzle charge up to 0.5 s: it runs on, for a target back in time or for nobody") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const auto play = [](int lost, int back) {   // t3_arty_z_w1: charges from 312 to 327
		return ChargeGun(0, 0.5f, 312, true).Play(952, {{lost, GONE}, {back, 8}});
	};
	KT1_CHECK(play(300, 305).Fired({{15, 7}, {327, 8}, {639, 8}, {951, 8}}));   // before
	KT1_CHECK(play(318, 323).Fired({{15, 7}, {327, 8}, {639, 8}, {951, 8}}));   // during, back in time
	KT1_CHECK(play(326, 327).Fired({{15, 7}, {327, 8}, {639, 8}, {951, 8}}));   // back in the last frame
	for (const int lost : {313, 318, 326, 327}) {
		const ChargeGun gun = play(lost, 340);                                  // back too late: that shot is spent, the turn too
		KT1_CHECK(gun.Fired({{15, 7}, {639, 8}, {951, 8}}) && gun.NoneTooSoon(312));
		KT1_CHECK(ChargeGun(0, 0.5f, 312, true).Play(2000, {{lost, GONE}}).shots.size() == 1);
	}
	KT1_CHECK(play(328, 340).Fired({{15, 7}, {327, 7}, {639, 8}, {951, 8}}));   // after
	const ChargeGun on = ChargeGun(0, 0.5f, 312, true).Play(324, {{318, GONE}, {323, 8}});
	KT1_CHECK(Near(on.Elapsed(), 11.0f / 15) && on.s.readyAt == 327);           // the clock ran while nobody was there
	const ChargeGun spent = ChargeGun(0, 0.5f, 312, true).Play(328, {{318, GONE}});
	KT1_CHECK(spent.s.readyAt == UNSET && spent.reloadStatus == 624);
}

KT1_CASE("UNITSCRIPT-CHARGE-LOSS-UNSEEN", "parity: a lost target is a loss at the gun's next look only (CAcquireTargetTask.cpp:360-372): an enemy that look finds gets the shot in time") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	constexpr int UNSEEN = ChargeGun::UNSEEN;
	const auto play = [](float rack, float muzzle, int cycle, int until, const std::vector<ChargeGun::Change>& changes) { return ChargeGun(rack, muzzle, cycle, true).Play(until, changes); };
	// t2_pd_y_w1: a shot in 4 s, a charge of 1 s, from 120 to 150
	KT1_CHECK(play(0, 1, 120, 391, {{130, UNSEEN}, {140, 8}}).Fired({{30, 7}, {150, 8}, {270, 8}, {390, 8}}));                // found by the look
	KT1_CHECK(play(0, 1, 120, 391, {{149, UNSEEN}, {150, 8}}).Fired({{30, 7}, {150, 8}, {270, 8}, {390, 8}}));                // in the last frame
	KT1_CHECK(play(0, 1, 120, 391, {{110, UNSEEN}, {130, 8}}).Fired({{30, 7}, {160, 8}, {280, 8}}));                          // lost before it: a whole charge
	KT1_CHECK(play(0, 1, 120, 391, {{130, UNSEEN}, {140, ChargeGun::GONE}, {145, 8}}).Fired({{30, 7}, {270, 8}, {390, 8}}));  // the look finds nobody: dropped
	const ChargeGun late = play(0, 1, 120, 391, {{130, UNSEEN}, {160, 8}});                                                   // the look after the charge: spent
	KT1_CHECK(late.Fired({{30, 7}, {270, 8}, {390, 8}}) && late.NoneTooSoon(120));
	KT1_CHECK(play(0, 1, 120, 2000, {{130, UNSEEN}}).shots.size() == 1);                                                      // nothing leaves without a target
	KT1_CHECK(play(0, 0.5f, 312, 952, {{318, UNSEEN}, {323, 8}}).Fired({{15, 7}, {327, 8}, {639, 8}, {951, 8}}));             // t3_arty_z_w1: as before
	// a rack charge from 150 to 180 waits ready for the look's target; its glow does not start again
	const ChargeGun rack = play(1, 0, 150, 351, {{160, UNSEEN}, {200, 8}});
	KT1_CHECK(rack.Fired({{30, 7}, {200, 8}, {350, 8}}));
	const ChargeGun glow = play(1, 0, 150, 179, {{155, UNSEEN}, {175, 8}});
	KT1_CHECK(glow.s.readyAt == 180 && glow.s.cstart == 150);
	KT1_CHECK(play(1, 0, 150, 261, {{160, UNSEEN}, {200, ChargeGun::GONE}, {210, 8}}).Fired({{30, 7}, {240, 8}}));
}

// PARITY:faf-re CAcquireTargetTask: a dead target counts as the weapon's until the next look for one, which takes the best enemy in
// its place (SetTarget, no loss) or none; ours is CWeapon::SlowUpdate, HoldIfTargetInvalid and AutoTarget in one call
KT1_CASE("UNITSCRIPT-CHARGE-TARGET-DYING", "parity: nothing is fired at a dying target; the next one gets the shot, or the loss counts from when the gun lets go") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const auto play = [](const std::vector<ChargeGun::Change>& changes) { return ChargeGun(0, 1, 600, true).Play(1241, changes); };   // t2_arty_z_w1
	KT1_CHECK(play({{610, DYING}, {620, 8}}).Fired({{30, 7}, {630, 8}, {1230, 8}}));
	KT1_CHECK(play({{620, DYING}, {640, 8}}).Fired({{30, 7}, {640, 8}, {1240, 8}}));
	KT1_CHECK(play({{620, DYING}, {640, GONE}, {650, 8}}).Fired({{30, 7}, {1230, 8}}));
}

KT1_CASE("UNITSCRIPT-CHARGE-RACK-LOST", "parity: a rack charge without a target is idle again, no period is spent; with a muzzle charge behind it the fire call decides") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	// DESIGN: test values, a shot in 5 s after a rack charge of 1 s; it charges from 150 to 180
	const auto play = [](int lost, int back) { return ChargeGun(1, 0, 150, true).Play(331, {{lost, GONE}, {back, 7}}); };
	KT1_CHECK(play(160, 165).Fired({{30, 7}, {195, 7}}));
	KT1_CHECK(play(181, 185).Fired({{30, 7}, {180, 7}, {330, 7}}));
	const ChargeGun gone = ChargeGun(1, 0, 150, true).Play(161, {{160, GONE}});
	KT1_CHECK(gone.s.readyAt == UNSET && gone.s.cstart == UNSET && gone.reloadStatus == 150);
	ShotDef d; d.charge = 3; d.muzzle = 1; d.again = d.keepCharge = true;
	ShotState s;
	World w;
	KT1_CHECK(BlockSalvo(d, s, 7, 100, 30, w) && LoseTarget(d, s, 159, 10, 30) == UNSET && s.readyAt == UNSET);   // still the rack's
	KT1_CHECK(BlockSalvo(d, s, 7, 200, 30, w) && LoseTarget(d, s, 260, 10, 30) == 300 && LoseTarget(d, s, 261, 10, 30) == UNSET);
}

KT1_CASE("UNITSCRIPT-CHARGE-BONUS", "parity: a rate bonus shortens the period and leaves the charge") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	// the cycle in steps of 0.1 s at each share of the period, as the original (units.nx2, game repository docs/parity/fire-clock-charged.tsv)
	constexpr float SHARES[] = {1, 0.96f, 0.9f, 0.75f, 0.6f, 0.5f};
	struct Row { float period, muzzle; int steps[6]; } rows[] = {
		{20, 1, {200, 192, 180, 150, 120, 100}},      // t2_arty_z_w1, XSB2303
		{20, 2.5f, {200, 192, 180, 150, 120, 100}},   // t3_arty_y_w1, UAB2302
		{10.4f, 0.5f, {104, 100, 94, 78, 62, 52}},    // t3_arty_z_w1, XSB2302
		{3.1f, 0.2f, {31, 30, 28, 23, 19, 16}},       // t4_mega_y_w1, XAB2307
	};
	for (const Row& r : rows) for (int i = 0; i < 6; ++i) {
		const int want = r.steps[i] * 3, charge = Frames(r.muzzle, 30);
		const float speed = 1.0f / SHARES[i];
		ChargeGun gun(0, r.muzzle, want, true);
		gun.reload = LiveReload(ReloadBase(ChargedReload(r.period, r.muzzle, SHARES[i], 30), speed, 30), speed, 30);   // as CWeapon::UpdateFire
		KT1_CHECK(gun.reload == want - charge);
		KT1_CHECK(gun.Play(charge + 2 * want + 1, {}).Fired({{charge, 7}, {charge + want, 7}, {charge + 2 * want, 7}}));
	}
	KT1_CHECK(ChargedReload(0.5f, 1, 0.1f, 30) == 3);   // never sooner than the first step past the charge
}

KT1_CASE("UNITSCRIPT-CHARGE-UPGRADE", "pr-roster-16: the Hadean commander's gun, 0.4 s of charge in a period of 1 s, fires twice a second with its upgrade") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	// XSL0001_unit.bp:739, 759 MuzzleChargeDelay 0.4, RateOfFire 10/10; :429 NewRateOfFire 2; XSL0001_script.lua:532-534 ChangeRateOfFire alone
	KT1_CHECK(ChargedReload(1, 0.4f, 1, 30) == 18 && ChargedReload(1, 0.4f, 0.5f, 30) == 3);
	ChargeGun gun(0, 0.4f, 15, true);
	gun.reload = ChargedReload(1, 0.4f, 0.5f, 30);
	KT1_CHECK(gun.Play(43, {}).Fired({{12, 7}, {27, 7}, {42, 7}}));   // 15 frames apart; the reload halved alone gave 9 + 12 = 21
}

KT1_CASE("UNITSCRIPT-CHARGE-ENERGY-KEPT", "a charge that outlives a change of target has been granted its energy: it is not asked for again") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShotDef d;   // T3-ARTY-Y, the parity set
	d.charge = d.muzzle = 2.5f;
	d.clock = 20;
	d.cost = 17000;
	d.again = d.energyFirst = d.keepCharge = true;
	ShotState s;
	World w;
	w.charge = true;
	KT1_CHECK(BlockSalvo(d, s, 1, 100, 30, w) && w.asked == 1 && s.readyAt == 175);
	KT1_CHECK(BlockSalvo(d, s, 2, 140, 30, w) && w.asked == 1 && s.readyAt == 175);
	KT1_CHECK(!BlockSalvo(d, s, 2, 175, 30, w) && w.fired == 1);
	KT1_CHECK(BlockSalvo(d, s, 2, 700, 30, w) && w.asked == 2);                                // the next one asks again
	KT1_CHECK(LoseTarget(d, s, 710, 525, 30) == 775 + 525 && s.readyAt == UNSET);              // dropped: the whole period, and the next asks anew
	KT1_CHECK(BlockSalvo(d, s, 3, 1300, 30, w) && w.asked == 3);
}

KT1_CASE("UNITSCRIPT-CHARGE-DESIGN", "the design set plays as before: another target charges again, a lost one costs nothing") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ChargeGun plain(0, 1, 600, false);
	KT1_CHECK(!ShotDef().keepCharge && LoseTarget(plain.d, plain.s, 5, 570, 30) == UNSET);
	KT1_CHECK(plain.Play(1231, {}).Fired({{30, 7}, {630, 7}, {1230, 7}}));
	KT1_CHECK(ChargeGun(0, 1, 600, false).Play(700, {{615, 8}}).Fired({{30, 7}, {645, 8}}));               // anew from 615
	KT1_CHECK(ChargeGun(0, 1, 600, false).Play(700, {{610, GONE}, {620, 7}}).Fired({{30, 7}, {630, 7}}));   // the same one: as if never gone
	KT1_CHECK(ChargeGun(0, 1, 600, false).Play(700, {{610, GONE}, {620, 8}}).Fired({{30, 7}, {650, 8}}));
	const ChargeGun gone = ChargeGun(0, 1, 600, false).Play(700, {{610, GONE}});
	KT1_CHECK(gone.shots.size() == 1 && gone.s.readyAt == 630 && gone.reloadStatus == 600);                // its state is not touched
}

KT1_CASE("UNITSCRIPT-03", "a shot's energy: the charge rule, or the store; a pulse pays once a period") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShotDef d; d.cost = 10;
	ShotState s;
	World w;
	KT1_CHECK(!Block(d, s, 1, 0, 10, w) && w.paid == 10);
	w.rich = false;
	KT1_CHECK(Block(d, s, 1, 1, 10, w));
	w.charge = true; w.full = false;
	KT1_CHECK(Block(d, s, 1, 2, 10, w));
	w.full = true;
	KT1_CHECK(!Block(d, s, 1, 3, 10, w) && w.fired == 1);
	d.pulse = 0.5f; d.period = 2;
	KT1_CHECK(!Block(d, s, 1, 10, 10, w) && w.fired == 2);
	KT1_CHECK(!Block(d, s, 1, 14, 10, w) && w.fired == 2);   // the same cycle
	KT1_CHECK(Block(d, s, 1, 15, 10, w) && Block(d, s, 1, 29, 10, w));
	KT1_CHECK(!Block(d, s, 1, 30, 10, w) && w.fired == 3);
}

KT1_CASE("UNITSCRIPT-PERIOD", "06-023: scripted clocks round to the same simulation frame on load and after a buff") {
	for (const int fps : {10, 30}) {
		for (float seconds : {0.25f, 0.8333333f, 1.25f, 1.0f}) {
			KT1_CHECK(PeriodFrames(seconds * fps, true, fps) == Frames(seconds, fps));
		}
	}
	KT1_CHECK(PeriodFrames(37.5f, true, 30) == 38);
	KT1_CHECK(PeriodFrames(37.5f, false, 30) == 37);
	KT1_CHECK(PeriodFrames(0.0f, true, 30) == 1);
}

KT1_CASE("UNITSCRIPT-RELOAD-CLOCK", "22-007/06-018: the animation clock and HUD follow modified frame deadlines") {
	float done = -1.0f;
	KT1_CHECK(ReloadProgress(24, 31, 1.25f, done, 30) && done == 0.0f);
	KT1_CHECK(ReloadProgress(12, 31, 1.25f, done, 30) && done == 0.5f);
	KT1_CHECK(ReloadProgress(30, 30, 0.5f, done, 30) && done == 0.5f);
	KT1_CHECK(ReloadProgress(60, 30, 1.0f, done, 30) && done == 0.0f);
	KT1_CHECK(!ReloadProgress(0, 30, 1.0f, done, 30));
	KT1_CHECK(!ReloadProgress(1, 30, 0.0f, done, 30));
}

KT1_CASE("UNITSCRIPT-ENERGY-CYCLE", "06-010: a pulse pays once, whatever it turns to; one that cannot pay waits a whole period") {
	ShotDef d;
	d.pulse = 0.5f;
	d.period = d.clock = 2;
	d.cost = 5;
	ShotState s;
	World w;
	KT1_CHECK(!Block(d, s, 1, 10, 10, w) && w.paid == 5);
	KT1_CHECK(!Block(d, s, 1, 11, 10, w) && w.paid == 5);
	w.rich = false;
	KT1_CHECK(!Block(d, s, 2, 12, 10, w) && w.paid == 5);      // the burning beam turns to another target: no new shot
	KT1_CHECK(Block(d, s, 2, 15, 10, w) && Block(d, s, 2, 29, 10, w));
	KT1_CHECK(Block(d, s, 2, 30, 10, w) && w.paid == 5);       // due, and the store is empty
	w.rich = true;
	KT1_CHECK(Block(d, s, 2, 31, 10, w) && Block(d, s, 2, 49, 10, w) && w.paid == 5);   // the refused call took a turn of the clock
	KT1_CHECK(!Block(d, s, 2, 50, 10, w) && w.paid == 10);
	KT1_CHECK(Block(d, s, 2, 69, 10, w) && w.paid == 10);
	w.charge = true;
	w.full = false;
	KT1_CHECK(Block(d, s, 3, 70, 10, w) && w.fired == 0);
	w.full = true;
	KT1_CHECK(Block(d, s, 3, 89, 10, w) && w.fired == 0);
	KT1_CHECK(!Block(d, s, 3, 90, 10, w) && w.fired == 1);
	KT1_CHECK(!Block(d, s, 4, 91, 10, w) && w.fired == 1);
	KT1_CHECK(Block(d, s, 4, 109, 10, w) && !Block(d, s, 4, 110, 10, w) && w.fired == 2);
}

KT1_CASE("UNITSCRIPT-ENERGY-REFUSED", "a gun asked before its energy is complete is asked again one turn of its fire clock later") {
	ShotDef d;
	d.cost = 16000;   // T3-ARTY-A: 399 frames a turn
	d.clock = 13.3f;
	ShotState s;
	World w;
	w.charge = true;
	KT1_CHECK(!Block(d, s, 1, 100, 30, w) && w.fired == 1);
	w.full = false;
	KT1_CHECK(Block(d, s, 1, 499, 30, w) && Block(d, s, 1, 898, 30, w));
	w.full = true;                                                            // complete 32 s after the shot
	KT1_CHECK(Block(d, s, 1, 1060, 30, w) && Block(d, s, 2, 1296, 30, w) && w.fired == 1);
	KT1_CHECK(!Block(d, s, 2, 1297, 30, w) && w.fired == 2);                  // 39.9 s
	w.full = false;
	w.speed = 2;                                                              // a rate of fire bonus shortens the turn
	KT1_CHECK(Block(d, s, 2, 1496, 30, w));
	w.full = true;
	KT1_CHECK(Block(d, s, 2, 1694, 30, w) && !Block(d, s, 2, 1695, 30, w));
}

KT1_CASE("UNITSCRIPT-ENERGY-MUZZLE", "a gun with a muzzle charge is asked for its energy before that charge, and charges only once it has it") {
	ShotDef d;   // T3-ARTY-Y: 2.5 s of muzzle charge, a turn of 20 s; its reload is the turn less the charge
	d.charge = 2.5f;
	d.clock = 20;
	d.cost = 17000;
	d.again = d.energyFirst = true;
	ShotState s;
	World w;
	w.charge = true;
	KT1_CHECK(BlockSalvo(d, s, 1, 925, 30, w) && w.asked == 1 && s.readyAt == 1000);
	KT1_CHECK(BlockSalvo(d, s, 1, 999, 30, w) && w.asked == 1 && w.fired == 0);   // asked once, used with the shot
	KT1_CHECK(!BlockSalvo(d, s, 1, 1000, 30, w) && w.fired == 1);
	w.full = false;
	w.wound = -1;
	KT1_CHECK(BlockSalvo(d, s, 1, 1525, 30, w) && w.asked == 2);                  // the next call: not complete
	KT1_CHECK(s.readyAt == UNSET && w.wound == -1);                               // no charge runs, so the unit is not busy
	w.full = true;                                                               // complete 19 s after the shot, inside what was the charge
	KT1_CHECK(BlockSalvo(d, s, 1, 1600, 30, w) && BlockSalvo(d, s, 2, 2124, 30, w) && w.asked == 2 && w.fired == 1);
	KT1_CHECK(BlockSalvo(d, s, 2, 2125, 30, w) && w.asked == 3 && w.wound == 0);
	KT1_CHECK(BlockSalvo(d, s, 2, 2199, 30, w) && !BlockSalvo(d, s, 2, 2200, 30, w) && w.fired == 2);   // 40 s after the first
	d.energyFirst = false;                                                       // a rack charge runs first and is asked after it
	s = ShotState();
	w.full = false;
	KT1_CHECK(BlockSalvo(d, s, 1, 3000, 30, w) && s.readyAt == 3075 && w.asked == 3);
}

KT1_CASE("UNITSCRIPT-BEAM-TARGET", "a new target does not restart a pulsed beam's period") {
	ShotDef d;
	d.pulse = 1.1f;   // T2-NAV-DEST-Z
	d.period = 4;
	ShotState s;
	World w;
	KT1_CHECK(!Block(d, s, 1, 100, 30, w));
	KT1_CHECK(!Block(d, s, 2, 110, 30, w) && Block(d, s, 2, 133, 30, w));   // on for its 33 frames in all
	KT1_CHECK(Block(d, s, 3, 160, 30, w) && Block(d, s, NO_TARGET, 219, 30, w));
	KT1_CHECK(!Block(d, s, 4, 220, 30, w));
	KT1_CHECK(Block(d, s, 1, 339, 30, w) && !Block(d, s, 1, 340, 30, w));
}

KT1_CASE("UNITSCRIPT-BEAM-HELD", "a beam that another weapon's salvo held up fires as soon as it may, and its period runs from there") {
	// T3-NAV-BATT-B-A, run L21407: the beam's period is 201 frames, the torpedo tube's salvo holds the unit from 702 to 774
	ShotDef d;
	d.pulse = 1.1f;
	d.period = 6.7f;
	ShotState s;
	World w;
	KT1_CHECK(!Block(d, s, 1, 303, 30, w) && Block(d, s, 1, 336, 30, w));   // on for 33 frames
	KT1_CHECK(Block(d, s, 1, 503, 30, w) && !Block(d, s, 1, 504, 30, w));
	KT1_CHECK(!Block(d, s, 1, 775, 30, w));                                 // ready at 705, free at 775: at once, not at 906
	KT1_CHECK(Block(d, s, 1, 808, 30, w) && Block(d, s, 1, 975, 30, w));
	KT1_CHECK(!Block(d, s, 1, 976, 30, w));                                 // a whole period after the held shot
}

KT1_CASE("UNITSCRIPT-04", "pm/aim.lua: an unpacking weapon and a charge at a ground point") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShotDef d; d.unpack = true;
	ShotState s;
	KT1_CHECK(BlockAim(d, s, 3, 0));
	s.deploy = 1;
	KT1_CHECK(!BlockAim(d, s, 3, 0));
	d.aimCharge = 1;
	KT1_CHECK(!BlockAim(d, s, 3, 0) && s.cstart == 0);
	KT1_CHECK(!BlockAim(d, s, NO_TARGET, 5) && s.cstart == 5);    // a ground point too: the combat script's charge
	KT1_CHECK(!ChargeExpired(s, 20) && ChargeExpired(s, 21));
	KT1_CHECK(!BlockAim(d, s, NO_TARGET, 21) && s.cstart == 21);   // not asked for 16 frames: again
	KT1_CHECK(!ChargeExpired(s, 21));
}

KT1_CASE("UNITSCRIPT-GROUND-CHARGE", "DS-000149: a charged shot at a ground point waits for its charge and pays its energy") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShotDef d; d.aimCharge = d.charge = 1; d.cost = 50; d.again = true;
	ShotState s;
	World w;
	const auto blocked = [&](int f) { return BlockAim(d, s, NO_TARGET, f) || BlockSalvo(d, s, NO_TARGET, f, 10, w); };
	KT1_CHECK(blocked(0) && blocked(9) && w.paid == 0);
	KT1_CHECK(!blocked(10) && w.paid == 50);
	KT1_CHECK(blocked(11) && blocked(20) && w.paid == 50);   // the next salvo charges again
	KT1_CHECK(blocked(40) && blocked(49));                   // left alone past the gap: a whole new charge
	w.rich = false;
	KT1_CHECK(blocked(50) && w.paid == 50);                  // charged, but the store cannot pay
	w.rich = true;
	KT1_CHECK(!blocked(51) && w.paid == 100);
}

KT1_CASE("UNITSCRIPT-MANUAL-HOLD", "DS-000074: hold fire stops a gun but not a shot fired by its own order") {
	KT1_CHECK(FireHeld(true, false, false) && !FireHeld(false, false, false));
	KT1_CHECK(!FireHeld(true, false, true) && !FireHeld(true, true, false));
}

KT1_CASE("UNITSCRIPT-MIN-RANGE", "DS-000080: the minimum range is horizontal and closed at its edge") {
	KT1_CHECK(TooClose(40, 24, 31) && TooClose(40, 0, 0));
	KT1_CHECK(!TooClose(40, 24, 32) && !TooClose(40, -41, 0));
	KT1_CHECK(!TooClose(0, 0, 0));   // no minimum range
}

KT1_CASE("UNITSCRIPT-05", "the barrels that kick, the tick length, the sleep") {
	const std::vector<int> pieces{11, 17, -1};
	KT1_CHECK(EmissionPiece(7, {}, 0) == 7);
	KT1_CHECK(EmissionPiece(7, pieces, 0) == 11 && EmissionPiece(7, pieces, 1) == 17);
	KT1_CHECK(EmissionPiece(7, pieces, 2) == 7 && EmissionPiece(7, pieces, 3) == 11);
	std::vector<int> k;
	Kicked(BarrelOrder::Together, 3, 1, k);
	KT1_CHECK_EQ(k.size(), size_t(3));
	Kicked(BarrelOrder::Alternate, 2, 3, k);
	KT1_CHECK(k.size() == 1 && k[0] == 0);
	Kicked(BarrelOrder::Alternate, 2, 4, k);
	KT1_CHECK(k[0] == 1);
	KT1_CHECK(TickMs(100, 200, 400) == 100 && TickMs(400, 200, 400) == 200 && TickMs(4000, 200, 400) == 400);
	KT1_CHECK(SleepFrames(1, 10) == 1 && SleepFrames(250, 10) == 2 && SleepFrames(100, 30) == 3);
}

KT1_CASE("UNITSCRIPT-DS114", "DS-000114: a rack's flash, kick and projectile use the same barrel for each shot") {
	const std::vector<int> muzzles{11, 12, 13, 14};
	ShotState s;
	std::vector<int> k;
	for (int shot = 0; shot < 5; ++shot) {
		const int f = 100 + 10 * shot, barrel = shot % 4;
		KT1_CHECK_EQ(EmissionPiece(7, muzzles, ShotSlot(s, f - 1)), muzzles[barrel]);   // it aims with the barrel that fires next
		KT1_CHECK(CountShot(s, f));                                                     // the shot leaves
		KT1_CHECK_EQ(EmissionPiece(7, muzzles, ShotSlot(s, f)), muzzles[barrel]);
		Kicked(BarrelOrder::Alternate, 4, s.shots, k);
		KT1_CHECK(k.size() == 1 && k[0] == barrel);
		KT1_CHECK_EQ(EmissionPiece(7, muzzles, ShotSlot(s, f + 1)), muzzles[(barrel + 1) % 4]);
	}
	s = {};
	s.shotFrame = 3;
	KT1_CHECK_EQ(ShotSlot(s, 3), 0);
}

KT1_CASE("UNITSCRIPT-DS071", "DS-000071: each shot of a salvo is counted once, however many projectiles it has") {
	ShotState s;
	int flashes = 0;
	for (int shot = 0; shot < 3; ++shot)
		for (int projectile = 0; projectile < 2; ++projectile) flashes += CountShot(s, 50 + 3 * shot);
	KT1_CHECK_EQ(flashes, 3);
	KT1_CHECK_EQ(s.shots, 3);
	KT1_CHECK_EQ(s.shotFrame, 56);
}

KT1_CASE("UNITSCRIPT-DS152", "DS-000152: two barrels that fire in turn use their own muzzles") {
	const std::vector<int> pair = DualMuzzles(true, 2, 5, 6, -1, -1);
	KT1_CHECK(pair == std::vector<int>({5, 6}));
	KT1_CHECK(DualMuzzles(true, 2, 5, -1, 8, 9) == std::vector<int>({8, 9}));   // named by their side
	KT1_CHECK(DualMuzzles(true, 2, 5, -1, -1, -1).empty());                     // one muzzle in the model
	KT1_CHECK(DualMuzzles(false, 2, 5, 6, 8, 9).empty());                       // no order in the row, or no pair
	KT1_CHECK(DualMuzzles(true, 1, 5, 6, 8, 9).empty());
	ShotState s;
	std::vector<int> k;
	for (int shot = 0; shot < 4; ++shot) {
		CountShot(s, 20 + shot);
		Kicked(BarrelOrder::Alternate, 2, s.shots, k);
		KT1_CHECK_EQ(EmissionPiece(5, pair, ShotSlot(s, 20 + shot)), pair[k[0]]);
	}
	KT1_CHECK_EQ(EmissionPiece(5, {}, ShotSlot(s, 23)), 5);
}

KT1_CASE("UNITSCRIPT-LOOKOUT", "pr-roster-37: a ship's deck launcher looks out from its muzzle, a torpedo tube from the unit's centre") {
	constexpr int BASE = 0, TURRET = 3, MUZZLE = 7;
	KT1_CHECK_EQ(LookoutPiece(BASE, BASE, MUZZLE, true, false), MUZZLE);     // T2-NAV-CRUISER-A's missiles
	KT1_CHECK_EQ(LookoutPiece(BASE, BASE, MUZZLE, true, true), BASE);        // T4-NAV-MEGA-A's torpedoes
	KT1_CHECK_EQ(LookoutPiece(TURRET, BASE, MUZZLE, true, false), TURRET);   // a gun on its turret
	KT1_CHECK_EQ(LookoutPiece(BASE, BASE, MUZZLE, false, false), BASE);      // not on the water
}

KT1_CASE("UNITSCRIPT-DS193", "DS-000193: a mount's own barrels that fire in turn use their own muzzles") {
	const auto model = [](int pieces) { return [pieces](int k) { return k <= pieces ? 10 + k : -1; }; };   // muzzle1_<k>; muzzle1 is 11
	const std::vector<int> four = MountMuzzles(true, 4, 11, model(4));
	KT1_CHECK(four == std::vector<int>({11, 12, 13, 14}));
	KT1_CHECK(MountMuzzles(true, 2, 11, model(4)) == std::vector<int>({11, 12}));   // no more than the row's barrels
	KT1_CHECK(MountMuzzles(true, 6, 11, model(2)) == std::vector<int>({11, 12}));   // nor than the model's
	KT1_CHECK(MountMuzzles(true, 4, 11, model(1)).empty());                         // one muzzle in the model
	KT1_CHECK(MountMuzzles(true, 4, -1, model(4)).empty());                         // no muzzle: the weapon's fallback piece
	KT1_CHECK(MountMuzzles(false, 4, 11, model(4)).empty());                        // no order in the row, or a single barrel
	KT1_CHECK(MountMuzzles(true, 1, 11, model(4)).empty());
	ShotState s;
	std::vector<int> k;
	for (int shot = 0; shot < 8; ++shot) {   // two salvos of four, some frames apart: each shot its own muzzle, the one of its kick
		const int f = 30 + 3 * shot;
		KT1_CHECK(CountShot(s, f));
		Kicked(BarrelOrder::Alternate, 4, s.shots, k);
		KT1_CHECK_EQ(EmissionPiece(11, four, ShotSlot(s, f)), 11 + shot % 4);
		KT1_CHECK_EQ(EmissionPiece(11, four, ShotSlot(s, f)), four[k[0]]);
	}
}

KT1_CASE("UNITSCRIPT-SIDES", "DS-000193: a two-sided launcher fires a whole salvo from one side, the next from the other") {
	const std::vector<float> x{4, -4, 4, -4};   // the T2 and T3 launchers: the numbers go right, left, right, left
	KT1_CHECK(SideOrder(x, 2) == std::vector<int>({0, 2, 1, 3}));
	KT1_CHECK(SideOrder(x, 4) == std::vector<int>({0, 2, 0, 2, 1, 3, 1, 3}));             // more shots than barrels on a side
	KT1_CHECK(SideOrder({9, 1, 9, 1}, 2) == std::vector<int>({0, 2, 1, 3}));              // a mount off the model's middle
	KT1_CHECK(SideOrder({-4, -4, 4, 4}, 2) == std::vector<int>({0, 1, 2, 3}));
	KT1_CHECK(SideOrder(x, 1).empty());                                                   // no salvo: in turn as before
	KT1_CHECK(SideOrder({4, -4}, 2).empty());                                             // one barrel a side
	KT1_CHECK(SideOrder({0, 0, 0, 0}, 2).empty());                                        // no sides
	KT1_CHECK(SideOrder({4, 4, 4, -4}, 2).empty());
	KT1_CHECK(SideOrder({}, 2).empty());
	KT1_CHECK(SalvoInTurn(2, 0.1f, 1, 30));     // the T2 anti-air launcher
	KT1_CHECK(!SalvoInTurn(4, 0.0f, 1, 30));    // T3-LAND-MSL-X: no delay in the original, all four missiles from one rack
	KT1_CHECK(!SalvoInTurn(4, 0.05f, 1, 30));
	KT1_CHECK(!SalvoInTurn(1, 0.3f, 1, 30));
	KT1_CHECK(!SalvoInTurn(4, 0.3f, 2, 30));
	const std::vector<int> order = SideOrder(x, 4);
	const int barrels = static_cast<int>(order.size());
	ShotState s;
	std::vector<int> k;
	for (int shot = 0; shot < 16; ++shot) {
		const int f = 30 + 12 * shot;
		KT1_CHECK(CountShot(s, f));
		const int fired = EmissionPiece(-1, order, ShotSlot(s, f));
		KT1_CHECK_EQ(x[fired] > 0, shot / 4 % 2 == 0);   // the side changes with the salvo only
		Kicked(BarrelOrder::Alternate, barrels, s.shots, k);
		KT1_CHECK(k.size() == 1 && order[k[0]] == fired);
	}
}

KT1_CASE("UNITSCRIPT-TOGETHER", "barrels that fire together: each projectile of a salvo leaves from its own muzzle, from the first in every salvo") {
	constexpr int SIZE = 4;
	const std::vector<int> pair{11, 12}, three{11, 12, 13};
	ShotState s;
	std::vector<int> k;
	const auto at = [&s](const std::vector<int>& muzzles, int f, int size, int left, int perShot) {
		return EmissionPiece(11, muzzles, SalvoSlot(s, f, size, left, perShot));
	};
	for (int salvo = 0; salvo < 2; ++salvo) {   // four shots some frames apart from two barrels
		const int start = 100 + 50 * salvo;
		KT1_CHECK_EQ(at(pair, start - 1, SIZE, 0, 1), 11);   // it aims with the first muzzle
		for (int shot = 0; shot < SIZE; ++shot) {
			const int f = start + 3 * shot, left = SIZE - 1 - shot;
			KT1_CHECK_EQ(at(pair, f - 1, SIZE, shot == 0 ? 0 : left + 1, 1), 11 + shot % 2);
			KT1_CHECK(CountShot(s, f));
			KT1_CHECK(Flashes(pair.size(), s));
			KT1_CHECK_EQ(at(pair, f, SIZE, left, 1), 11 + shot % 2);
			Kicked(BarrelOrder::Together, 2, s.shots, k);
			KT1_CHECK(k == std::vector<int>({0, 1}));   // all barrels kick
		}
	}
	for (int salvo = 0; salvo < 2; ++salvo) {   // three barrels, four shots: the next salvo is back at the first
		for (int shot = 0; shot < SIZE; ++shot) {
			CountShot(s, 300 + 50 * salvo + shot);
			KT1_CHECK_EQ(at(three, 300 + 50 * salvo + shot, SIZE, SIZE - 1 - shot, 1), 11 + shot % 3);
		}
	}
	for (int f = 400; f < 403; ++f) {   // a single projectile for all barrels: always the first muzzle, as before
		CountShot(s, f);
		KT1_CHECK_EQ(at(three, f, 1, 0, 1), 11);
	}
	int counted = 0, flashes = 0;
	for (int projectile = 0; projectile < 4; ++projectile) {   // four projectiles in one frame: a flash a muzzle, one kick
		counted += CountShot(s, 500);
		flashes += Flashes(three.size(), s);
		KT1_CHECK_EQ(at(three, 500, 1, 0, 4), 11 + projectile % 3);
	}
	KT1_CHECK(counted == 1 && flashes == 3);
	KT1_CHECK_EQ(EmissionPiece(7, {}, SalvoSlot(s, 500, 1, 0, 4)), 7);   // no list: the one muzzle
	KT1_CHECK(!Flashes(0, s));                                           // and the one flash
}

KT1_CASE("UNITSCRIPT-PELLET-BARRELS", "barrels in turn: projectiles leaving in one step each take their own barrel, and the next shot goes on after them") {
	constexpr int PER_SHOT = 2;
	const std::vector<int> four{11, 12, 13, 14}, three{11, 12, 13};
	ShotState s;
	std::vector<int> k;
	for (int shot = 0; shot < 4; ++shot) {
		const int f = 100 + 10 * shot, from = shot % 2 * PER_SHOT;
		KT1_CHECK_EQ(EmissionPiece(7, four, ShotSlot(s, f - 1, PER_SHOT)), four[from]);   // it aims with the barrel that fires next
		int flashes = 0;
		for (int projectile = 0; projectile < PER_SHOT; ++projectile) {
			KT1_CHECK(CountShot(s, f) == (projectile == 0));
			flashes += Flashes(four.size(), s);
			KT1_CHECK_EQ(EmissionPiece(7, four, ShotSlot(s, f, PER_SHOT)), four[from + projectile]);
		}
		KT1_CHECK_EQ(flashes, PER_SHOT);
		Kicked(BarrelOrder::Alternate, 4, s.shots, k, PER_SHOT);
		KT1_CHECK(k == std::vector<int>({from, from + 1}));   // the barrels that fired
	}
	s = {};
	for (int projectile = 0; projectile < 4; ++projectile) {   // more projectiles than barrels: round again
		CountShot(s, 200);
		KT1_CHECK_EQ(EmissionPiece(7, three, ShotSlot(s, 200, 4)), three[projectile % 3]);
	}
	Kicked(BarrelOrder::Alternate, 3, s.shots, k, 4);
	KT1_CHECK(k == std::vector<int>({0, 1, 2}));   // no barrel twice
	KT1_CHECK_EQ(EmissionPiece(7, three, ShotSlot(s, 201, 4)), three[1]);
}

KT1_CASE("UNITSCRIPT-PELLET-NO-ORDER", "no barrel order: the projectiles of a step take the barrels from the first in every firing") {
	const std::vector<int> pair{11, 12};
	ShotState s;
	std::vector<int> k;
	for (int shot = 0; shot < 3; ++shot) {
		for (int projectile = 0; projectile < 2; ++projectile) {
			CountShot(s, 50 + shot);
			KT1_CHECK_EQ(EmissionPiece(7, pair, SalvoSlot(s, 50 + shot, 1, 0, 2)), pair[projectile]);
		}
		Kicked(BarrelOrder::Single, 2, s.shots, k, 2);
		KT1_CHECK(k == std::vector<int>({0, 1}));
	}
	Kicked(BarrelOrder::Single, 2, 3, k);
	KT1_CHECK(k == std::vector<int>({0}));   // one projectile: the first barrel, as before
}

KT1_CASE("UNITSCRIPT-06", "the crawler belt advances by the way gone and wraps at one shoe pitch") {
	const auto near = [](float a, float b) { return a - b < 1e-4f && b - a < 1e-4f; };
	constexpr float STEP = 0.07f;
	KT1_CHECK(near(CRAWLER_PITCH, 0.5335f));
	KT1_CHECK(near(CrawlerPhase(0), 0) && near(CrawlerPhase(0.1f), 0.1f) && near(CrawlerPhase(-0.1f), -0.1f));
	KT1_CHECK(near(CrawlerPhase(0.1f + 3 * CRAWLER_PITCH), 0.1f) && near(CrawlerPhase(-0.1f - 3 * CRAWLER_PITCH), -0.1f));
	float travel = 0;                                      // the Lua wraps at each step: the same place
	for (int i = 1; i <= 100; ++i) {
		travel = CrawlerPhase(travel + STEP);
		KT1_CHECK(travel >= -CRAWLER_PITCH / 2 && travel < CRAWLER_PITCH / 2);
		const float off = CrawlerPhase(travel - CrawlerPhase(i * STEP));
		KT1_CHECK(off < 1e-3f && off > -1e-3f);
	}
}

KT1_CASE("UNITSCRIPT-07", "port 06-001: a heading arc sits on its centre; rear and side turrets cover their own sector") {
	const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
	constexpr float PI = 3.14159265358979f, Q = PI / 2;
	// a bow arc of 90 each side: the old behaviour
	KT1_CHECK(near(ArcYaw(0.5f, 0, Q), 0.5f) && near(ArcYaw(2.0f, 0, Q), Q) && near(ArcYaw(-2.0f, 0, Q), -Q));
	// a rear turret (centre 180, 60 each side): a target astern on either side is inside, one ahead holds at the near edge
	const float H = PI / 3;
	KT1_CHECK(near(ArcYaw(PI - 0.2f, PI, H), PI - 0.2f) && near(ArcYaw(-PI + 0.2f, PI, H), -PI + 0.2f));
	KT1_CHECK(near(ArcYaw(0.3f, PI, H), PI - H) && near(ArcYaw(-0.3f, PI, H), -(PI - H)));
	// a starboard turret (centre -90): a target to port holds at its nearer edge
	KT1_CHECK(near(ArcYaw(-Q, -Q, 0.5f), -Q) && near(ArcYaw(Q - 0.1f, -Q, 0.5f), -Q + 0.5f) && near(ArcYaw(Q + 0.1f, -Q, 0.5f), -Q - 0.5f));
	// all round: any centre turns straight to the bearing
	KT1_CHECK(near(ArcYaw(3.0f, 1.0f, PI), 3.0f) && near(ArcYaw(-3.0f, 0, PI), -3.0f));
	KT1_CHECK(near(WrapAngle(3 * PI), PI) || near(WrapAngle(3 * PI), -PI));
	// two joints: the upper joint takes the arc around the centre, the gun the rest
	const float up = UpperYaw(PI - 0.6f, PI, 0.4f);
	KT1_CHECK(near(up, PI - 0.4f) && near(WrapAngle((PI - 0.6f) - up), -0.2f));
	KT1_CHECK(near(UpperYaw(0.3f, 0, 0.4f), 0.3f));
	// a launcher of 20 degrees each side on a waist: abeam it is out of reach until the waist has turned, then straight ahead of it
	const float A = PI / 9;
	KT1_CHECK(near(ArcYaw(CarriedYaw(Q, 0), 0, A), A));
	KT1_CHECK(near(ArcYaw(CarriedYaw(Q, Q), 0, A), 0));
	KT1_CHECK(near(ArcYaw(CarriedYaw(-PI + 0.1f, PI - 0.1f), 0, A), 0.2f));   // across the stern
}

KT1_CASE("UNITSCRIPT-ARC-MIDDLE", "a gun with a limited arc goes from side to side through the arc's middle, never through its dead sector") {
	constexpr float DEG = 3.14159265358979f / 180;
	// the steps from one bearing to another and the furthest it stood from the arc's middle on the way, degrees
	struct Went { int steps = 0; float furthest = 0, end = 0; };
	const auto go = [&](float from, float to, float centre, float half) {
		Went w;
		float now = from * DEG;
		const float goal = WrapAngle(to * DEG);
		for (; w.steps < 400 && std::fabs(WrapAngle(now - goal)) > 1e-4f; ++w.steps) {
			now = WrapAngle(TurnStep(now, goal, 3 * DEG, ArcWay(now, goal, centre * DEG, half * DEG)));   // 90 degrees a second
			w.furthest = std::max(w.furthest, std::fabs(WrapAngle(now - centre * DEG)) / DEG);
		}
		w.end = now / DEG;
		return w;
	};
	// a bow gun, 140 each side: 280 degrees over the bow, not 80 over the stern
	for (const float side : {1.0f, -1.0f}) {
		const Went w = go(140 * side, -140 * side, 0, 140);
		KT1_CHECK(w.steps == 93 || w.steps == 94);
		KT1_CHECK(w.furthest < 140.1f && std::fabs(w.end + 140 * side) < 0.1f);
	}
	// an aft gun that stands facing the bow in its own angles, and one on the side of the hull
	KT1_CHECK(go(-45, 45, 180, 140).furthest < 140.1f);
	KT1_CHECK(go(45, -45, 180, 140).furthest < 140.1f);
	KT1_CHECK(go(-170, 20, -90, 110).furthest < 110.1f);
	// where the short way lies inside the arc nothing changes, and an all-round gun always takes it
	KT1_CHECK(go(-60, 60, 0, 140).steps == 40);
	KT1_CHECK(go(140, -140, 0, 180).steps == 27);
	KT1_CHECK(ArcWay(140 * DEG, -140 * DEG, 0, 180 * DEG) == 0 && ArcWay(1.0f, -1.0f, 0, 1.0f) == 0);
	// the same step with the side given, just before the goal and on it
	KT1_CHECK(TurnStep(0.5f, 0.51f, 0.1f, 1) == 0.51f && TurnStep(0.51f, 0.51f, 0.1f, 1) == 0.51f);
}

namespace {
// a turret on a crossing target, in the engine's order: the aim (when the bearing has drifted far enough), the shot, the look
// at the waiting aim, then the pieces turn. The share of the last ten seconds in which the weapon may fire
float ReadyShare(float toleranceDeg, float crossingDeg, float turretDeg) {
	constexpr float RAD = 3.14159265358979f / 180, TAU = 2 * 3.14159265358979f;
	constexpr int FPS = 30, RUN = 20 * FPS, COUNTED = 10 * FPS;
	const auto held = [](float a) { return a < 0 ? a + TAU : a; };   // a piece keeps its angle from 0 to a full turn
	const float tolerance = toleranceDeg * RAD, step = turretDeg * RAD / FPS;
	const float drift = std::max(0.1f, toleranceDeg * 0.5f);   // FiringSpread.h ReaimStepSq
	float now = 0, dest = 0, heading = 0, asked = -1000;
	bool ready = false;
	int count = 0;
	for (int f = 0; f < RUN; ++f) {
		const float bearing = 30 + crossingDeg * f / FPS;
		if (bearing - asked >= drift) {
			asked = bearing;
			heading = WrapAngle(bearing * RAD);
			dest = held(heading);
			ready = false;
		}
		const auto look = [&] { return WithinTolerance(std::fabs(WrapAngle(TurnStep(now, dest, step) - heading)), tolerance); };
		ready = ready || look();
		if (f >= RUN - COUNTED && ready) ++count;
		now = held(WrapAngle(TurnStep(now, dest, step)));
	}
	return static_cast<float>(count) / COUNTED;
}
}

KT1_CASE("UNITSCRIPT-AIM-CROSSING", "a tight firing tolerance: a turret that keeps up with a crossing target may fire, one that cannot may not") {
	constexpr float FAST = 120, SLOW = 4;
	for (const float tolerance : {0.0f, 0.1f, 0.5f}) {
		for (const float crossing : {5.0f, 20.0f, 60.0f}) {
			KT1_CHECK(ReadyShare(tolerance, crossing, FAST) > 0.99f);
			KT1_CHECK(ReadyShare(tolerance, crossing, SLOW) < 0.05f);   // it falls behind, and meets the target only as it comes round
		}
	}
}

KT1_CASE("UNITSCRIPT-AIM-COMMAND", "a command unit's gun keeps firing at a crossing target its turret can follow, and never far off it") {
	constexpr float TURRET = 90, RAD = 3.14159265358979f / 180;   // degrees a second
	for (const float crossing : {5.0f, 30.0f, 60.0f, 80.0f}) KT1_CHECK(ReadyShare(COMMAND_TOLERANCE, crossing, TURRET) > 0.99f);
	KT1_CHECK(ReadyShare(COMMAND_TOLERANCE, TURRET, TURRET / 3) < 0.2f);   // it falls behind
	constexpr float TOL = COMMAND_TOLERANCE * RAD, UP = -10 * RAD;
	KT1_CHECK(OnAim(1.9f * RAD, 0, UP, UP, TOL));
	KT1_CHECK(!OnAim(2.1f * RAD, 0, UP, UP, TOL));      // either piece holds the shot
	KT1_CHECK(!OnAim(0, 0, UP + 2.1f * RAD, UP, TOL));
	KT1_CHECK(OnAim(359 * RAD, -0.5f * RAD, 350 * RAD, UP, TOL));   // a piece keeps its angle from 0 to a full turn
}

KT1_CASE("UNITSCRIPT-AIM-STILL", "a firing tolerance of 0 accepts a turret on its target at every bearing, and nothing a step further") {
	constexpr float PI = 3.14159265358979f, TAU = 2 * PI, H = PI / 3;
	constexpr int BEARINGS = 7200;
	int refused = 0, outside = 0, loose = 0;
	for (int i = 0; i < BEARINGS; ++i) {
		const float heading = WrapAngle(-PI + TAU * i / BEARINGS);
		const float piece = heading < 0 ? heading + TAU : heading;
		if (!WithinTolerance(std::fabs(WrapAngle(TurnStep(piece, piece, 0.1f) - heading)), 0)) ++refused;
		if (WithinTolerance(std::fabs(WrapAngle(piece + 0.0002f - heading)), 0)) ++loose;   // a hundredth of a degree
		// a rear arc: a bearing inside it is reached, whichever side of the seam it is on
		if (std::fabs(WrapAngle(heading - PI)) < H - 0.001f && !WithinTolerance(std::fabs(WrapAngle(heading - ArcYaw(heading, PI, H))), 0)) ++outside;
	}
	KT1_CHECK_EQ(refused, 0);
	KT1_CHECK_EQ(outside, 0);
	KT1_CHECK_EQ(loose, 0);
	// the step goes the short way over the seam, and stops on the target
	KT1_CHECK(std::fabs(WrapAngle(TurnStep(0.05f, TAU - 0.05f, 0.02f) - 0.03f)) < 1e-5f);
	KT1_CHECK_EQ(TurnStep(1.0f, 1.01f, 0.02f), 1.01f);
}

KT1_CASE("UNITSCRIPT-AIM-YAW-ONLY", "a gun that is on target by its heading alone reaches a target at any height and never waits for its barrel") {
	constexpr float RAD = 3.14159265358979f / 180, CENTRE = 65 * RAD, TOLERANCE = 2 * RAD;
	const auto reach = [&](float target, float range, bool yawOnly) {   // UnitScriptShots.cpp Reach, its pitch half
		const float pit = std::max(CENTRE - range, std::min(CENTRE + range, target));
		return PitchOnTarget(std::fabs(target - pit), TOLERANCE, yawOnly);
	};
	for (const float target : {-30.0f, 0.0f, 5.0f, 64.0f, 80.0f}) KT1_CHECK(reach(target * RAD, 0, true));
	KT1_CHECK(!reach(0, 0, false));   // the fault: a level target never came to bear
	KT1_CHECK(reach(50 * RAD, 20 * RAD, false) && !reach(0, 20 * RAD, false));   // any other gun keeps its arc
	KT1_CHECK(PitchOnTarget(TOLERANCE, TOLERANCE, false) && !PitchOnTarget(TOLERANCE + 0.001f, TOLERANCE, false));
	KT1_CHECK(PitchOnTarget(CENTRE, TOLERANCE, true));   // its barrel is still on the way up: the heading alone decides
}

KT1_CASE("UNITSCRIPT-AIM-DOWN", "a gun over its target may fire at any bearing; a level one still turns to it first") {
	const auto Bearing = [](float yawError, float pitch) { return BearingError(yawError, pitch, std::cos(pitch)); };
	constexpr float PI = 3.14159265358979f, RAD = PI / 180, FLOOR = 0.02f;   // the script's floor of the pitch tolerance
	for (const float off : {10 * RAD, PI / 2, PI}) {
		KT1_CHECK(SteepAim(-89.9f * RAD) && WithinTolerance(Bearing(off, -89.9f * RAD), FLOOR));
		KT1_CHECK(WithinTolerance(Bearing(off, PI / 2), FLOOR));
		KT1_CHECK(!SteepAim(-45 * RAD) && Bearing(off, -45 * RAD) == off && Bearing(off, 0) == off);
	}
	KT1_CHECK(!WithinTolerance(Bearing(PI / 2, -81 * RAD), FLOOR));   // steep, yet the shot would land well beside it
}

KT1_CASE("UNITSCRIPT-08", "port 06-019: a weapon that must unpack does not fire while its unit moves") {
	KT1_CHECK(MoveBlocks(true, 1.5f));
	KT1_CHECK(!MoveBlocks(true, 0));
	KT1_CHECK(!MoveBlocks(false, 1.5f));
	ShotDef deploys;   // DALK003, DSLK004: WeaponUnpacks, no NeedUnpack
	deploys.unpack = true;
	KT1_CHECK(NeedsStill(deploys));
	deploys.unpacksMoving = true;
	KT1_CHECK(!NeedsStill(deploys));
}

KT1_CASE("US-WALK-TURN-FLOOR", "a turning walker cycles at no less than the original's quarter-scale floor, moving or in place") {
	using namespace KT1::Core::UnitAnim;
	UnitState u;
	bool submarine = false;
	ReadLocomotion(Parse("a_loco=legs"), u, submarine);
	u.dt = 0.1f; u.vmax = 4; u.stride = 2;
	const float floor = KT1::Core::UnitScript::WALK_TURN_FLOOR * 2;
	StepLandCycle(u, false, true, false, 1);
	KT1_CHECK(u.rate == floor && u.sl == floor && u.sr == floor);
	KT1_CHECK(u.rate == 0.5f);   // a quarter of the two cycles a second at MaxSpeed
	u.speed = u.vs = 0.01f;
	StepLandCycle(u, true, true, false, 1);
	KT1_CHECK(u.rate == floor);
	u.speed = u.vs = 4;
	StepLandCycle(u, true, true, false, 1);
	KT1_CHECK(u.rate == 2);
	StepLandCycle(u, false, false, false, 1);
	KT1_CHECK(u.rate == 0);
	StepLandCycle(u, false, true, true, 1);
	KT1_CHECK(u.rate == 0);
}

KT1_CASE("UNITSCRIPT-UNPACK-01", "a weapon's own unpack time opens it, and the same time closes it once unwanted") {
	const ShotDef plain;
	KT1_CHECK(std::fabs((plain.unpackS) - (0.4f)) < 1e-6f);   // no unpack_s: the old fixed time
	KT1_CHECK(std::fabs((plain.repackS) - (8.0f)) < 1e-6f);
	float d = 0;
	int ticks = 0;
	while (d < 1 && ticks < 100) { d = DeployStep(d, true, 0.25f, 1.0f); ++ticks; }
	KT1_CHECK_EQ(ticks, 4);                       // 1 s at 0.25 s a tick
	d = DeployStep(d, false, 0.25f, 1.0f);
	KT1_CHECK(std::fabs((d) - (0.75f)) < 1e-6f);
}

KT1_CASE("UNITSCRIPT-UNPACK-02", "an unpack time of 0 opens and closes at once") {
	KT1_CHECK(std::fabs((DeployStep(0.0f, true, 0.1f, 0.0f)) - (1.0f)) < 1e-6f);
	KT1_CHECK(std::fabs((DeployStep(1.0f, false, 0.1f, 0.0f)) - (0.0f)) < 1e-6f);
}

KT1_CASE("UNITSCRIPT-UNPACK-03", "the repack timeout is per weapon: frames since the last aim against repack_s") {
	ShotDef quick; quick.repackS = 1.5f;
	KT1_CHECK_EQ(Frames(quick.repackS, 30), 45);
	KT1_CHECK_EQ(Frames(ShotDef{}.repackS, 30), 240);
}

KT1_CASE("UNITSCRIPT-UNPACK-04", "a repack timeout of 0 still deploys: the weapon stays wanted past its own aim tick") {
	KT1_CHECK_EQ(RepackFrames(0.0f, 0.25f, 30), 9);   // 0.25 s tick = 7.5 -> 8 frames, held one past
	KT1_CHECK_EQ(RepackFrames(8.0f, 0.25f, 30), 240);
	KT1_CHECK(DeployStep(0.0f, 8 < RepackFrames(0.0f, 0.25f, 30), 0.25f, 0.1f) > 0.0f);
	KT1_CHECK_EQ(RepackFrames(0.0f, 0.1f, 30, 15), 19);   // held over the engine's re-aim gap of 15 frames
	KT1_CHECK_EQ(RepackFrames(8.0f, 0.1f, 30, 15), 240);
}

KT1_CASE("UNITSCRIPT-WALK-CLIPS", "own walk clips only with all three; the walk follows the phase, a turn on the spot the clock, left when the heading rises") {
	namespace WC = KT1::Core::UnitScript::WalkClips;
	WC::Set set;
	for (int c = 0; c < WC::COUNT; ++c) {
		KT1_CHECK(!set.Active());
		set.clips[c].seconds = 2.0f;
		set.clips[c].tracks.push_back({1, 1, true, {{0.0f, 0.0f}, {2.0f, 10.0f}}});
	}
	KT1_CHECK(set.Active());
	KT1_CHECK(WC::Pick(true, true, 1.0f) == WC::WALK);
	KT1_CHECK(WC::Pick(false, true, 1.0f) == WC::TURN_LEFT);
	KT1_CHECK(WC::Pick(false, true, -1.0f) == WC::TURN_RIGHT);
	KT1_CHECK(WC::Pick(false, false, 0.0f) == WC::REST);
	KT1_CHECK(WC::TimeIn(set.clips[WC::WALK], WC::WALK, 0.25f, 9.0f) == 0.5f);
	KT1_CHECK(WC::TimeIn(set.clips[WC::TURN_LEFT], WC::TURN_LEFT, 0.25f, 5.0f) == 1.0f);
}

KT1_CASE("UNITSCRIPT-TURN-WAY", "a joint below rest, kept as an angle near a whole turn, has the short way to go, as one above rest has") {
	using KT1::Core::UnitScript::WalkClips::TurnWay;
	constexpr float TAU = 6.283185307179586f;
	KT1_CHECK(std::fabs(TurnWay(0.3f, 0.1f) - 0.2f) < 1e-5f);
	KT1_CHECK(std::fabs(TurnWay(-0.3f, TAU - 0.1f) - 0.2f) < 1e-5f);
	KT1_CHECK(std::fabs(TurnWay(0.1f, TAU - 0.1f) - 0.2f) < 1e-5f);
	KT1_CHECK(std::fabs(TurnWay(-1.6f, TAU - 1.6f)) < 1e-5f);
	KT1_CHECK(TurnWay(0.0f, 0.0f) == 0.0f);
}

KT1_CASE("UNITSCRIPT-WALK-CLIPS-FINE", "a clip with a rate is posed every frame, from the last tick's phase on, however long its loop; one with no rate, and rest, are not") {
	namespace WC = KT1::Core::UnitScript::WalkClips;
	WC::Set set;
	for (WC::Clip& c : set.clips) c.seconds = 1.12f;   // T1-LAND-TANK-X, rate 8: a loop in 0.14 s
	KT1_CHECK(!set.Fine(WC::WALK));
	set.rate = 8;
	KT1_CHECK(set.Fine(WC::WALK));
	KT1_CHECK(set.Fine(WC::TURN_LEFT));                // at a quarter of the rate: 0.56 s
	KT1_CHECK(!set.Fine(WC::REST));
	set.clips[WC::WALK].seconds = 5.6f;                // 0.7 s: at ten poses a second its feet cut through the ground
	KT1_CHECK(set.Fine(WC::WALK));
	KT1_CHECK(std::fabs(WC::PhaseAfter(0.9f, 6.0f, 1.0f / 30) - 0.1f) < 1e-5f);
	KT1_CHECK(std::fabs(WC::PhaseAfter(0.1f, -6.0f, 1.0f / 30) - 0.9f) < 1e-5f);
}

namespace {
KT1::Core::UnitScript::WalkClips::Set WaterWalker() {
	namespace WC = KT1::Core::UnitScript::WalkClips;
	WC::Set set;
	for (WC::Clip& c : set.clips) {
		c.seconds = 2.0f;
		c.tracks.push_back({1, 0, true, {{0.0f, 10.0f}, {2.0f, 30.0f}}});
	}
	set.clips[WC::WALK].tracks.push_back({3, 1, false, {{0.0f, 4.0f}}});   // only the land walk moves piece 3
	set.afloat[WC::WALK_WATER].seconds = 4.0f;
	set.afloat[WC::WALK_WATER].tracks = {{2, 2, true, {{0.0f, 8.0f}}}, {1, 0, true, {{0.0f, 40.0f}, {4.0f, 80.0f}}}};   // only the water walk moves piece 2
	set.afloat[WC::WATER_POSE].seconds = 1.0f;
	set.afloat[WC::WATER_POSE].tracks.push_back({1, 0, true, {{0.0f, -20.0f}}});
	return set;
}
} // namespace

KT1_CASE("UNITSCRIPT-WALK-WATER-CLIPS", "both water clips or none; afloat it strides moving or turning and stands in the water pose, blended by the share of the change") {
	namespace WC = KT1::Core::UnitScript::WalkClips;
	WC::Set set = WaterWalker();
	KT1_CHECK(set.Active() && !set.HasWater());
	for (int c = 0; c < WC::N_AFLOAT; ++c) {
		WC::Set one = WaterWalker();
		one.afloat[c] = {};
		one.Join();
		KT1_CHECK(one.Active() && !one.HasWater());
	}
	set.Join();
	KT1_CHECK(set.HasWater() && set.joints.size() == 3);
	const auto at = [&](int piece, WC::Which which, float share) {
		for (const WC::Joint& j : set.joints) if (j.piece == piece) return WC::Offset(set, j, which, 1.0f, 0.25f, share);
		return -1000.0f;
	};
	// ashore: the land clips, and rest
	KT1_CHECK(at(1, WC::WALK, 0) == 20 && at(1, WC::TURN_LEFT, 0) == 20 && at(1, WC::REST, 0) == 0);
	// afloat: a quarter into the stride, also in a turn on the spot; still: the pose
	KT1_CHECK(at(1, WC::WALK, 1) == 50 && at(1, WC::TURN_LEFT, 1) == 50 && at(1, WC::TURN_RIGHT, 1) == 50 && at(1, WC::REST, 1) == -20);
	KT1_CHECK(at(1, WC::WALK, 0.5f) == 35 && at(1, WC::REST, 0.5f) == -10);
	// what a clip leaves out goes back to rest: no pose of the other layer stays behind
	KT1_CHECK(at(2, WC::WALK, 1) == 8 && at(2, WC::REST, 1) == 0 && at(2, WC::WALK, 0) == 0);
	KT1_CHECK(at(3, WC::WALK, 0) == 4 && at(3, WC::WALK, 1) == 0 && at(3, WC::TURN_LEFT, 0) == 0);
}

KT1_CASE("UNITSCRIPT-WALK-WATER-CYCLE", "with water clips the stride goes on afloat and the change is over in its time; without them it ends there") {
	using namespace KT1::Core::UnitAnim;
	for (const bool afloat : {true, false}) {
		UnitState u;
		bool submarine = false;
		ReadLocomotion(Parse("a_loco=legs;a_alt=wake"), u, submarine);
		u.transWant = true; u.transTime = 2; u.dt = 1; u.speed = u.vs = 12; u.stride = 6;
		StepLandCycle(u, true, false, false, 1, afloat);
		KT1_CHECK(u.transP == 0.5f && u.rate == 2 && TransformPending(u));
		const auto wet = StepLandCycle(u, true, false, false, 1, afloat);
		KT1_CHECK(wet.effective == L_WAKE && u.transP == 1 && !TransformPending(u));
		KT1_CHECK(u.rate == (afloat ? 2.0f : 0.0f));
		StepLandCycle(u, true, false, true, 1, afloat);   // locked
		KT1_CHECK(u.rate == 0);
	}
}

KT1_CASE("UNITSCRIPT-WALK-CLIPS-RATE", "a named walk rate plays the clip at rate x speed / MaxSpeed, a turn on the spot at a quarter of the rate") {
	namespace WC = KT1::Core::UnitScript::WalkClips;
	WC::Set set;
	set.clips[WC::WALK].seconds = 2.0f;
	KT1_CHECK(set.TurnPace() == 1.0f);
	set.rate = 10.0f;
	// MaxSpeed 40: at full speed 10 clip seconds a second, five loops, so one loop is 8 elmos; half speed is half the loops
	KT1_CHECK(set.Stride(40.0f) == 8.0f);
	KT1_CHECK(40.0f / set.Stride(40.0f) * set.clips[WC::WALK].seconds == 10.0f);
	KT1_CHECK(20.0f / set.Stride(40.0f) * set.clips[WC::WALK].seconds == 5.0f);
	KT1_CHECK(set.TurnPace() == 2.5f);
	set.clips[WC::TURN_LEFT].seconds = 2.0f;
	KT1_CHECK(WC::TimeIn(set.clips[WC::TURN_LEFT], WC::TURN_LEFT, 0.0f, 1.0f, set.TurnPace()) == 0.5f);
}

KT1_CASE("UNITSCRIPT-DIVE-GUNS", "V19 T2-NAV-DEST-Z: the surface guns are off through dive and surfacing, the torpedoes stay on") {
	KT1_CHECK(DiveHeld(true, false, true));     // beam turret, diving, down or surfacing
	KT1_CHECK(!DiveHeld(true, false, false));   // fully up
	KT1_CHECK(!DiveHeld(true, true, true));     // torpedo, anti-torpedo
	KT1_CHECK(!DiveHeld(false, false, true));   // another submarine: as before
}

KT1_RATE_CASE("UNITSCRIPT-GAP-RATE", "RR-27: a charge left alone for half a second starts again; the still speed is one a second, not one a step") {
	const int sps = testCase.StepsPerSecond();
	ShotDef d;
	d.aimCharge = 1;
	ShotState s;
	KT1_CHECK(!BlockAim(d, s, 3, 0));
	KT1_CHECK(!ChargeExpired(s, sps / 2) && ChargeExpired(s, sps / 2 + 1));
	KT1_CHECK(!MoveBlocks(true, 0.29f / static_cast<float>(sps)) && MoveBlocks(true, 0.31f / static_cast<float>(sps)));
	KT1_CHECK(SalvoInTurn(4, 0.1f, 1, sps) && !SalvoInTurn(4, 0.0f, 1, sps));
}

KT1_CASE("US-CHARGE-WATCH", "the step looks at a unit's charges only while a gun may stand charged, and drops each on the same step") {
	using namespace KT1::Core::UnitScript;
	ShotDef d;
	d.keepCharge = true; d.charge = 60; d.muzzle = 2.0f; d.again = true;
	std::vector<ShotState> plain(2), watched(2);
	ChargeWatch watch;
	KT1_CHECK(watch.open);   // a new or loaded unit is looked at once
	int looks = 0;
	for (int f = 0; f < 600; ++f) {
		if (f == 100 || f == 400) {   // an ask winds the second gun up
			plain[1].readyAt = watched[1].readyAt = f + 60;
			watch.Asked();
		}
		for (ShotState& s : plain) LoseTarget(d, s, f, 90, 30, f >= 130);
		if (watch.open) {
			++looks;
			for (ShotState& s : watched) LoseTarget(d, s, f, 90, 30, f >= 130);
			watch.Looked(watched);
		}
		KT1_CHECK(plain[0].readyAt == watched[0].readyAt && plain[1].readyAt == watched[1].readyAt);
	}
	KT1_CHECK(looks < 70 && !ChargeWatch::Charged(watched));
}

KT1_CASE("UNITSCRIPT-RAISED-FLASH", "the flash of a gun modelled raised leaves along its barrel at every bearing, not below it") {
	struct Dir { float x, y, z; };
	constexpr float REST = 0.698f;   // 40 degrees
	for (const float bearing : {0.0f, 1.0f, 2.5f, -2.0f}) {
		for (const float aim : {0.1f, 0.698f, 1.17f, 1.5f}) {
			const float turned = aim - REST;   // what the pitch piece is turned by
			const Dir piece{std::sin(bearing) * std::cos(turned), std::sin(turned), std::cos(bearing) * std::cos(turned)};
			const Dir d = AlongBarrel(piece, std::cos(REST), std::sin(REST));
			KT1_CHECK(std::fabs(d.y - std::sin(aim)) < 1e-5f);
			KT1_CHECK(std::fabs(d.x - std::sin(bearing) * std::cos(aim)) < 1e-5f && std::fabs(d.z - std::cos(bearing) * std::cos(aim)) < 1e-5f);
		}
	}
	const Dir up = AlongBarrel(Dir{0, 1, 0}, std::cos(REST), std::sin(REST));
	KT1_CHECK(up.x == 0 && up.y == 1 && up.z == 0);
}

KT1_CASE("UNITSCRIPT-FLASH-LENGTH", "a muzzle's flash gets its direction at length 1, however far out the model stores it") {
	struct Dir { float x, y, z; };
	for (const Dir way : {Dir{0, 0, 1}, Dir{0, 0, -1}, Dir{0, 1, 0}, Dir{0.6f, 0, 0.8f}, Dir{-0.48f, 0.6f, 0.64f}}) {
		for (const float stored : {0.01f, 0.02f, 0.04f, 0.25f, 0.5f, 1.0f, 3.0f}) {   // 0.01 to 0.5: models in the game
			const Dir d = FlashDir(Dir{way.x * stored, way.y * stored, way.z * stored});
			KT1_CHECK(std::fabs(d.x - way.x) < 1e-5f && std::fabs(d.y - way.y) < 1e-5f && std::fabs(d.z - way.z) < 1e-5f);
		}
	}
	const Dir turned{0.6000001f, 0, 0.8f};   // length 1 but for rounding: kept to the bit
	KT1_CHECK(FlashDir(turned).x == turned.x && FlashDir(turned).z == turned.z);
	const Dir none = FlashDir(Dir{0, 0, 0});
	KT1_CHECK(none.x == 0 && none.y == 0 && none.z == 0);
}

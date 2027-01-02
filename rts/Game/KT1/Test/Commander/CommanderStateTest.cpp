/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: command units, as the unit_cmd gadgets have it.
#include <utility>

#include "Game/KT1/Core/Commander/CommanderState.h"
#include "Game/KT1/Core/Commander/Flight.h"

#include <map>
#include <optional>
#include <string>

#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

namespace CO = KT1::Core::Commander;
namespace Registry = KT1::Core::Registry;

KT1_CASE("COMMANDER-PREBUILT", "prebuilt armies keep starting stores and skip the commander arrival delay") {
	CO::Unit c;
	c.SetArrival(0, true);
	KT1_CHECK(c.atStart && !c.arriving);
	c.SetArrival(0, false);
	KT1_CHECK(c.atStart && c.arriving);
	c.SetArrival(15, false);
	KT1_CHECK(c.born == 15 && !c.atStart && !c.arriving);
}

KT1_CASE("COMMANDER-ARRIVAL-QUEUE", "13-020, 13-095: player zero and the selection bridge share the same arrival lock") {
	CO::Unit c;
	c.SetArrival(0, false);
	KT1_CHECK(!c.AcceptsOrder(9, 10, CO::PlayerOrder(false, 0, false)));
	KT1_CHECK(!c.AcceptsOrder(9, 10, CO::PlayerOrder(false, 2, false)));
	KT1_CHECK(!c.AcceptsOrder(9, 10, CO::PlayerOrder(true, -1, true)));
	KT1_CHECK(c.AcceptsOrder(0, 10, CO::PlayerOrder(false, -1, true)));
	KT1_CHECK(c.AcceptsOrder(10, 10, CO::PlayerOrder(false, 0, false)));
	KT1_CHECK(c.arriving); // a queued order still waits for the pod
	c.SetArrival(0, true);
	KT1_CHECK(c.AcceptsOrder(0, 10, CO::PlayerOrder(false, 0, false)));
}

KT1_CASE("COMMANDER-ARRIVAL-ORDER-LOCK", "CMD-001: player orders stay blocked through the hidden time and the arrival") {
	CO::Arrival v;
	v.hidden = 90;
	v.arrival = 63;
	KT1_CHECK(CO::OrderLock(v) == 153);
	CO::Unit c;
	c.SetArrival(0, false);
	KT1_CHECK(!c.AcceptsOrder(90, CO::OrderLock(v), CO::PlayerOrder(false, 0, false)));
	KT1_CHECK(!c.AcceptsOrder(152, CO::OrderLock(v), CO::PlayerOrder(false, 0, false)));
	KT1_CHECK(c.AcceptsOrder(153, CO::OrderLock(v), CO::PlayerOrder(false, 0, false)));
}

KT1_CASE("COMMANDER-BOX", "CMD-003 R1: each command unit's own hit box; without one, or with a broken one, the shared box on the ground") {
	using Params = std::map<std::string, std::string>;
	CO::Arrival v;
	v.boxX = 9.6f;
	v.boxY = 17.6f;
	v.boxZ = 9.6f;
	const CO::HitBox z = CO::HitBoxOf(Params{{"cmd_box", "8 17.6 9.6 0 8.8 1.6"}}, v);   // PARITY:HIT-VOL XSL0001 (1 x 2.2 x 1.2, CollisionOffsetZ 0.2, x 8)
	KT1_CHECK(z.x == 8.0f && z.y == 17.6f && z.z == 9.6f && z.midX == 0.0f && z.midY == 8.8f && z.midZ == 1.6f);
	const CO::HitBox y = CO::HitBoxOf(Params{{"cmd_box", "9.6 15.2 9.6 0 7.6 0"}}, v);   // PARITY:HIT-VOL UAL0001 (1.2 x 1.9 x 1.2, x 8)
	KT1_CHECK(y.y == 15.2f && y.midY == 7.6f && y.midZ == 0.0f);
	for (const Params& p : {Params{}, Params{{"cmd_box", ""}}, Params{{"cmd_box", "8 17.6 9.6"}}, Params{{"cmd_box", "0 17.6 9.6 0 8.8 0"}}}) {
		const CO::HitBox b = CO::HitBoxOf(p, v);
		KT1_CHECK(b.x == 9.6f && b.y == 17.6f && b.z == 9.6f && b.midX == 0.0f && b.midY == 17.6f / 2.0f && b.midZ == 0.0f);
	}
}

KT1_CASE("COMMANDER-OUT", "the wanted damage leaves sheltered units out") {
	float best = 0;
	KT1_CHECK(!CO::LargestWanted({}, best));
	KT1_CHECK(!CO::LargestWanted({{900, 0, true}}, best));
	KT1_CHECK(CO::LargestWanted({{900, 0, true}, {100, 50, false}, {120, 0, false}}, best));
	KT1_CHECK(best == 150);
}
KT1_CASE("COMMANDER-EXPERIMENTAL", "an experimental near the shell sizes the shot only when bigger and close") {
	KT1_CHECK(CO::ExperimentalCounts(9000, 4000, true, 5, 6, 3));
	KT1_CHECK(!CO::ExperimentalCounts(3000, 4000, true, 5, 6, 3));   // not bigger
	KT1_CHECK(!CO::ExperimentalCounts(9000, 4000, true, 9, 6, 3));   // not within size + radius
	KT1_CHECK(CO::ExperimentalCounts(100, 0, false, 1, 6, 3));       // nothing counted before
	KT1_CHECK(CO::EXPERIMENTAL_REACH > 4.8f && CO::EXPERIMENTAL_REACH < 4.9f);
}
KT1_CASE("COMMANDER-EXPERIMENTAL-SHIELD", "a raised experimental bubble sizes the shot at its max health only when bigger") {
	KT1_CHECK(CO::ShieldCounts(30000, 20000));
	KT1_CHECK(!CO::ShieldCounts(15000, 20000));   // not bigger
	KT1_CHECK(!CO::ShieldCounts(0, 0));           // no bubble up
}
KT1_CASE("COMMANDER-CLAMPS", "a hit splits the energy and clamps") {
	CO::Shot v;
	v.dmgMin = 10; v.dmgMax = 100; v.fraction = 0.5f; v.perDamage = 2; v.minStored = 50;
	KT1_CHECK(CO::HitOf(v, 400, 1, 1000).damage == 100);
	KT1_CHECK(CO::HitOf(v, 400, 2, 1000).damage == 50);
	KT1_CHECK(CO::HitOf(v, 400, 1, 1).damage == 10);
	KT1_CHECK(CO::HitOf(v, 40, 1, 1000).damage == 10);     // below the threshold: what it can pay
	KT1_CHECK(CO::HitOf(v, 20, 1, 1000).cost == 10);
	KT1_CHECK(CO::HitOf(v, 40, 1, 1000, true).damage == v.dmgMin);   // a ground hit below the threshold keeps the minimum
	KT1_CHECK(CO::HitOf(v, 40, 1, 1000, true).cost == v.dmgMin * v.perDamage);
}
KT1_CASE("COMMANDER-ONCE", "a shell is released once") {
	CO::State s;
	KT1_CHECK(s.Begin(7, 1, CO::NONE));
	KT1_CHECK(!s.Begin(7, 2, 99));
	KT1_CHECK(s.Begin(9, 1, 99));
	KT1_CHECK(s.inFlight[1] == 2 && !s.inFlight.contains(2));
	KT1_CHECK_EQ(s.Release(7), 2);
	KT1_CHECK_EQ(s.Release(7), 0);
	KT1_CHECK_EQ(s.Release(8), 0);
	KT1_CHECK(s.inFlight[1] == 1);
	s.ForgetTarget(99);
	KT1_CHECK(s.shells[9].ground && s.shells[9].target == CO::NONE);
	KT1_CHECK_EQ(s.Release(9), 1);
	KT1_CHECK_EQ(s.inFlight[1], 0);
}
KT1_CASE("COMMANDER-DRAIN", "a shell's energy is one 0.1 s tick at 30 steps and at 10: 1 settle at full supply, 13 at 75 %, 25 at 50 %, and all of it drawn") {
	for (const int32_t fps : {30, 10}) {
		for (const auto& [share, settles] : {std::pair{1.0f, 1}, std::pair{0.75f, 13}, std::pair{0.5f, 25}}) {
			CO::Drain d{7, 1, 6000};
			float drawn = 0;
			int32_t n = 0;
			bool paid = false;
			while (!paid && n < 1000) {   // a settle: a tenth of a second of asks, each answered on its own
				int asks = 0;
				for (int k = 0; k < fps / 10; ++k) {
					const float want = CO::Drains::Ask(d, static_cast<float>(fps));
					if (want > 0) { drawn += want * share; ++asks; }
				}
				for (int k = 0; k < asks; ++k) paid = CO::Drains::Grant(d, share, static_cast<float>(fps)) || paid;
				++n;
			}
			KT1_CHECK(paid && n == settles && drawn > 5999 && drawn < 6001);
		}
		CO::Drain dry{7, 1, 6000};
		for (int32_t n = 0; n < 1000; ++n) { CO::Drains::Ask(dry, static_cast<float>(fps)); KT1_CHECK(!CO::Drains::Grant(dry, 0, static_cast<float>(fps))); }
		KT1_CHECK(!CO::Drains::Grant(dry, 1, static_cast<float>(fps)));   // nothing asked: nothing counts
	}
}
KT1_CASE("COMMANDER-DRAIN-LOST", "a killed payer pays until it is gone, one with no record always pays, and a target that died is not killed") {
	CO::Drains owed;
	owed.Add({7, 1, 500, 0, 0, 12});
	owed.Add({CO::NONE, 1, 500});
	KT1_CHECK(owed.Waits(7) && !owed.Waits(8));
	owed.Lost(7, 100);
	owed.Lost(7, 400);                                   // the earlier step stays
	KT1_CHECK(!CO::Drains::Ended(owed.open[1], 99) && CO::Drains::Ended(owed.open[1], 100));
	KT1_CHECK(!CO::Drains::Ended(owed.open[2], 100000));
	owed.ForgetTarget(13);
	KT1_CHECK(owed.open[1].target == 12);
	owed.ForgetTarget(12);
	KT1_CHECK(owed.open[1].target == CO::NONE);
}
KT1_CASE("COMMANDER-SPLIT-UNPAID", "a second shell that lands before the first is paid still shares the store") {
	CO::State s;
	KT1_CHECK(s.Begin(7, 1, CO::NONE) && s.Begin(9, 1, CO::NONE));
	KT1_CHECK_EQ(s.Claim(7), 2);
	KT1_CHECK_EQ(s.Claim(7), 0);
	KT1_CHECK_EQ(s.Claim(9), 2);
	KT1_CHECK_EQ(s.Release(7), 0);         // the landed shell going away changes nothing
	KT1_CHECK_EQ(s.inFlight[1], 2);
	s.Uncount(1);
	s.Uncount(1);
	KT1_CHECK_EQ(s.inFlight[1], 0);
}
KT1_CASE("COMMANDER-WRAP", "heading differences wrap") {
	KT1_CHECK(CO::Wrap(40000) == 40000.0f - 65536.0f);
	KT1_CHECK(CO::Wrap(-40000) == 65536.0f - 40000.0f);
	KT1_CHECK(CO::Wrap(5) == 5);
}
KT1_CASE("COMMANDER-BACK", "saved state comes back") {
	CO::State s, t;
	s.values.shot.radius = 12;
	s.defs[3].command = true;
	s.units[9].regen = 4;
	s.direct[9] = {1, 2, 3, 40};
	s.automatic[9] = 1;
	s.Begin(1, 4, 9);
	s.Begin(2, 4, CO::NONE);
	s.Release(1);
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	KT1_CHECK((b.Ok() && t.values.shot.radius == 12 && t.IsCommand(3) && t.units[9].regen == 4 && t.direct[9].since == 40));
	KT1_CHECK(t.automatic.count(9) == 1);
	KT1_CHECK_EQ(t.Release(1), 0);
	KT1_CHECK_EQ(t.Release(2), 1);
	KT1_CHECK_EQ(t.inFlight[4], 0);
}

KT1_CASE("COMMANDER-HIDDEN-AFTER-LOAD", "a loaded game knows which arriving commanders to hide again, which one walks out, and the pods and ships nobody can click") {
	CO::State s, t;
	const auto unit = [&s](int32_t id, bool arriving, int32_t pod, int32_t ship) {
		CO::Unit& c = s.units[id];
		c.arriving = arriving;
		c.pod = pod;
		c.ship = ship;
	};
	unit(1, true, CO::NONE, CO::NONE);   // before its pod
	unit(2, true, 20, CO::NONE);         // its pod falls: hidden however late
	unit(3, true, 30, 7);                // its dropship is down
	unit(4, false, 40, 7);               // arrived, its ship still takes off
	unit(5, false, CO::NONE, CO::NONE);  // arrived
	unit(6, true, 60, 7);                // killed: its ship went with it, and the id may be another unit's
	s.units[6].dead = true;
	Registry::Writer w;
	Registry::WalkOut a(w);
	a(s);
	Registry::Reader r(w.Bytes());
	Registry::WalkIn b(r);
	b(t);
	KT1_CHECK(b.Ok());
	const auto out = [](int32_t def) { return def == 7 ? 43 : 0; };
	const auto before = t.ArrivalLooks(42, out), after = t.ArrivalLooks(43, out);
	KT1_CHECK(before.size() == 3 && after.size() == 3);
	KT1_CHECK(before[0].unit == 1 && before[0].hidden && before[1].unit == 2 && before[1].hidden && before[2].unit == 3 && before[2].hidden);
	KT1_CHECK(after[0].hidden && after[1].hidden && !after[2].hidden);
	KT1_CHECK(t.Carriers() == std::vector<int32_t>({20, 30, 40}));
}

KT1_CASE("COMMANDER-AUTO-REACH", "auto-shot-range: a gun upgrade reaches the automatic shot of a Commander as of a deputy (UEL0001_script.lua, AutoOverCharge ChangeMaxRadius)") {
	CO::Shot v;
	v.range = 176;
	KT1_CHECK_EQ(CO::AutoReach(v, 240, true, true), 240.0f);
	KT1_CHECK_EQ(CO::AutoReach(v, 240, true, false), 176.0f);   // the switch off: as before
	KT1_CHECK_EQ(CO::AutoReach(v, 240, false, false), 240.0f);  // a deputy's always did
	KT1_CHECK_EQ(CO::AutoReach(v, 176, true, true), 176.0f);
	KT1_CHECK_EQ(CO::AutoReach(v, 0, true, true), 176.0f);
}

KT1_CASE("COMMANDER-BUTTON", "13-040/042/044 manual availability can precede auto, but both wait for energy and activity") {
	CO::Shot v;
	v.period = 50;
	v.minStored = 4000;
	const auto ready = CO::ReadShotStatus(v, 135, 100, 4000, false, false);
	KT1_CHECK(!ready.manualPaused && ready.autoPaused);
	const auto cooldown = CO::ReadShotStatus(v, 150, 100, 4000, false, true);
	KT1_CHECK(cooldown.manualPaused && cooldown.autoPaused);
	const auto stunned = CO::ReadShotStatus(v, 151, 100, 4000, true, false);
	KT1_CHECK(stunned.manualPaused && stunned.autoPaused);
	const auto shortStore = CO::ReadShotStatus(v, 151, 100, 3999, false, false);
	KT1_CHECK(shortStore.manualPaused && shortStore.autoPaused);
	const auto clear = CO::ReadShotStatus(v, 151, 100, 4000, false, false);
	KT1_CHECK(!clear.manualPaused && !clear.autoPaused);
}

KT1_CASE("COMMANDER-PAUSED", "13-044: the special shot is paused during its cooldown and while the store is short") {
	CO::Shot v;
	v.period = 50;
	v.minStored = 4000;
	KT1_CHECK(!CO::ShotPaused(v, 100, CO::NONE, 5000));   // never fired, enough stored
	KT1_CHECK(CO::ShotPaused(v, 100, CO::NONE, 3999));    // short
	KT1_CHECK(CO::ShotPaused(v, 149, 100, 5000));         // cooldown running
	KT1_CHECK(!CO::ShotPaused(v, 150, 100, 5000));        // cooldown over
	KT1_CHECK(CO::ShotPaused(v, 150, 100, 0));            // over, but short
}

KT1_CASE("COMMANDER-SHIP-PLAN", "the dropship lands, opens, lets the commander out at the old release frame, then takes off") {
	const CO::ShipPlan p = CO::ShipPlan::Of(1, 50, 2.0f, 2.1f, 0.8f, 5.0f, 10);
	KT1_CHECK(p.release == 51 && p.land == 22 && p.out == 43 && p.start == 2 && p.takeoff == 72);
	KT1_CHECK(p.Height(2, 600) == 600 && p.Height(12, 600) == 300 && p.Height(22, 600) == 0);
	const CO::ShipPlan early = CO::ShipPlan::Of(0, 5, 2.0f, 2.1f, 0.8f, 5.0f, 10);
	KT1_CHECK(early.start >= 1 && early.land >= early.start && early.out <= early.release);
}

KT1_CASE("COMMANDER-LONG-PLAN", "the long arrival: its beats fall on tenths of a second, the commander is free no later than before, and the ship moves softly") {
	const auto beats = CO::Beats::Of({8.8f, 3.5f, 2.0f, 2.0f, 3.7f, 2.1f, 1.6f, 1.2f, 0.6f, 3.8f, 0.8f});
	KT1_CHECK(beats.has_value());
	KT1_CHECK(!CO::Beats::Of({5.0f, 2.5f}) && !CO::Beats::Of({5.0f, 2.5f, 0.8f, 1.6f, 1.4f, 3.7f, 1.2f, 1.3f, 1.2f, 3.8f}));   // the beats before the polish
	KT1_CHECK(!CO::Beats::Of({8.8f, 9.0f, 2, 2, 3, 2, 2, 1, 1, 4, 1}) && !CO::Beats::Of({8.8f, 3.5f, 2, 3, 3, 2, 2, 1, 1, 4, 1}));   // doors open while it still turns
	const CO::LongPlan p = CO::LongPlan::Of(*beats, 30);
	KT1_CHECK(p.start == 3 && p.brake == 162 && p.level == 207 && p.open == 207 && p.land == 267 && p.idle == 291 && p.clear == 330);
	KT1_CHECK(p.release == 378 && p.shut == 378 && p.spool == 360 && p.takeoff == 396 && p.lifted == 510);
	KT1_CHECK(p.Height(p.start, 600, 600) == 600 && p.Height(p.land, 600, 600) == 0 && p.Height(p.takeoff, 600, 600) == 0);
	KT1_CHECK(std::fabs(p.Height(p.lifted, 600, 600) - 600) < 0.01f);
	float last = 600, fall = 1000;
	for (int32_t f = p.start + 1; f <= p.land; ++f) {
		const float h = p.Height(f, 600, 600);
		KT1_CHECK(h < last && last - h <= fall + 0.01f);   // always down, never faster
		if (f > p.start + 1) KT1_CHECK(fall - (last - h) < 0.06f);   // and never braked with a jerk
		fall = last - h;
		last = h;
	}
	KT1_CHECK(fall < 0.5f);                  // a soft touchdown, elmos a frame
	KT1_CHECK(p.Height(p.level, 600, 600) > 35 && p.Height(p.level, 600, 600) < 80);   // the last two seconds are a way down, too
	float rise = 0;
	for (int32_t f = p.takeoff + 1; f < p.lifted + 30; ++f) {
		const float h = p.Height(f, 600, 600), up = h - p.Height(f - 1, 600, 600);
		KT1_CHECK(up > rise - 0.001f);       // always faster, also past the beat
		rise = up;
	}
}

KT1_CASE("COMMANDER-LONG-DOORS", "the long arrival opens all doors together before touchdown, open at touchdown, and shuts them once the commander is clear") {
	struct Piece { std::vector<CO::Key> keys; };
	const std::vector<Piece> clip = {{{{0, 0}, {0.5f, 0}, {1.8f, 40}, {3.2f, 40}, {4.5f, 0}, {5, 0}}}, {{{0, 1}, {1.9f, 1}, {2.2f, 7}, {2.8f, 7}, {3.1f, 1}, {5, 1}}}, {{{0, 3}, {5, 3}}}};
	float lead = -1, rest = -1;
	CO::OpenSpan(clip, 5, lead, rest);
	KT1_CHECK(lead > 0.4f && lead < 0.53f && rest > 2.15f && rest < 2.25f);
	const CO::LongPlan p = CO::LongPlan::Of(*CO::Beats::Of({8.8f, 3.5f, 2.0f, 2.0f, 3.7f, 2.1f, 1.6f, 1.2f, 0.6f, 3.8f, 0.8f}), 30);
	KT1_CHECK(p.land - p.open == 60);
	KT1_CHECK(std::fabs(p.DoorTime(p.open, 5, lead, rest) - lead) < 1e-4f && std::fabs(p.DoorTime(p.land, 5, lead, rest) - rest) < 1e-4f);
	KT1_CHECK(std::fabs(p.DoorTime(p.clear - 1, 5, lead, rest) - rest) < 1e-4f);
	KT1_CHECK(std::fabs(p.DoorTime(p.clear, 5, lead, rest) - (5 - rest)) < 1e-4f && std::fabs(p.DoorTime(p.shut, 5, lead, rest) - (5 - lead)) < 1e-4f);
	CO::OpenSpan(std::vector<Piece>{}, 5, lead, rest);
	KT1_CHECK(lead == 0 && rest == 2.5f);
	const CO::Ramp r = CO::Ramp::Of(0, 40, 0, 60, 30);
	KT1_CHECK(r.Rise(0, 4) == 4 && std::fabs(r.Rise(0.2f, 4) - 2) < 0.001f && r.Rise(0.4f, 4) == 0 && r.Rise(1, 4) == 0);
	// it waits 10 behind the hinge: level to the hinge, then down; the ship stands where it stood
	const CO::Ramp in = CO::Ramp::Of(0, 40, 0, 60, 30, 10);
	KT1_CHECK(in.bayZ == 30 && in.endZ == r.endZ && in.footZ == r.footZ);
	KT1_CHECK(in.Rise(0, 4, 10) == 4 && std::fabs(in.Rise(10.0f / 60, 4, 10) - 4) < 0.001f && std::fabs(in.Rise(20.0f / 60, 4, 10) - 2) < 0.001f && in.Rise(0.5f, 4, 10) == 0);
}

KT1_CASE("COMMANDER-FLY-IN", "the ship comes from the south-east facing north, nose down, turns left in one banked arc without a jump, and is level over its place") {
	using CO::Flight;
	for (int k = -700; k <= 1400; ++k) {
		const float a = 0.01f * static_cast<float>(k);
		KT1_CHECK(std::fabs(Flight::Sin(a) - std::sin(a)) < 2e-5f && std::fabs(Flight::Cos(a) - std::cos(a)) < 2e-5f);
	}
	constexpr float DEG = 180.0f / Flight::PI;
	KT1_CHECK(std::fabs(Flight::TurnTo(0) * DEG - 180) < 0.01f && std::fabs(Flight::TurnTo(-16384) * DEG - 90) < 0.01f);   // to south; to west
	KT1_CHECK(std::fabs(Flight::TurnTo(-32768)) < 0.01f && std::fabs(Flight::TurnTo(16384) * DEG - 270) < 0.01f && Flight::TurnTo(30000) < 0);
	const CO::LongPlan p = CO::LongPlan::Of(*CO::Beats::Of({8.8f, 3.5f, 2.0f, 2.0f, 3.7f, 2.1f, 1.6f, 1.2f, 0.6f, 3.8f, 0.8f}), 30);
	for (const int32_t heading : {0, -16384, 16384, 30000}) {
		Flight f;
		f.turn = Flight::TurnTo(heading);
		const auto at = [&](int32_t age) { return f.At(Flight::When(p, age)); };
		const Flight::Pose first = at(p.start), end = at(p.level);
		KT1_CHECK(std::fabs(first.heading - Flight::PI) < 1e-4f && std::fabs(first.pitch * DEG - 8) < 0.01f && std::fabs(first.bank) < 1e-4f);
		KT1_CHECK(end.x == 0 && end.z == 0 && end.pitch == 0 && end.bank == 0 && std::fabs(end.heading - Flight::PI - f.turn) < 1e-3f);
		if (heading == 0 || heading == -16384) KT1_CHECK(first.x > 100 && first.x < 350 && first.z > 100 && first.z < 400);   // a little south and east
		float most = 0, turned = 0;
		for (int32_t age = p.start + 2; age <= p.level + 3; ++age) {
			const Flight::Pose a = at(age - 2), b = at(age - 1), c = at(age);
			KT1_CHECK(std::hypot(c.x - 2 * b.x + a.x, c.z - 2 * b.z + a.z) < 0.15f);            // elmos a frame, each frame
			KT1_CHECK(std::fabs(c.heading - 2 * b.heading + a.heading) * DEG < 0.08f);
			KT1_CHECK(std::fabs(c.bank - 2 * b.bank + a.bank) * DEG < 0.03f && std::fabs(c.pitch - 2 * b.pitch + a.pitch) * DEG < 0.02f);
			turned = std::max(turned, std::fabs(c.heading - b.heading) * DEG * 30);
			most = std::max(most, std::fabs(c.bank) * DEG);
			float front[3], right[3];
			CO::PoseDirs(c, front, right);
			KT1_CHECK(std::fabs(front[0] * right[0] + front[1] * right[1] + front[2] * right[2]) < 1e-5f && front[1] <= 0);
			if (c.bank > 0.01f) KT1_CHECK(right[1] > 0);   // left turn: the right side is up
		}
		KT1_CHECK(most <= 15.01f && (heading == 30000 || most > 14.9f));
		if (heading == 0) KT1_CHECK(turned < 42);          // degrees a second
	}
	float front[3], right[3];
	CO::PoseDirs({}, front, right);
	KT1_CHECK(std::fabs(front[2] - 1) < 1e-5f && front[1] == 0 && std::fabs(right[0] + 1) < 1e-5f);
}

KT1_CASE("COMMANDER-FLY-HILL", "a hill in its way makes the ship start higher, a mountain a smaller arc, and it never goes through the ground") {
	using CO::Flight;
	const CO::LongPlan p = CO::LongPlan::Of(*CO::Beats::Of({8.8f, 3.5f, 2.0f, 2.0f, 3.7f, 2.1f, 1.6f, 1.2f, 0.6f, 3.8f, 0.8f}), 30);
	const auto over = [&](const Flight& f, const auto& top) {
		for (int32_t age = p.start; age <= p.level; age += 3) {
			const float u = Flight::When(p, age);
			const Flight::Pose o = f.At(u);
			if (p.Height(age, 600, 600) + f.raise * Flight::Left(u) < top(o.x, o.z) + Flight::CLEAR - 0.01f) return false;
		}
		return true;
	};
	const auto flat = [](float, float) { return 0.0f; };
	const Flight plain = Flight::Over(p, Flight::PI, 600, 3, flat);
	KT1_CHECK(plain.way == Flight::WAY && plain.raise == 0 && over(plain, flat));
	const auto hill = [](float x, float z) { return std::hypot(x, z) > 100 ? 450.0f : 0.0f; };
	const Flight higher = Flight::Over(p, Flight::PI, 600, 3, hill);
	KT1_CHECK(higher.raise > 0 && higher.raise <= Flight::RAISE_MAX && over(higher, hill));
	const auto wall = [](float x, float z) { return std::hypot(x, z) > 60 ? 4000.0f : 0.0f; };
	const Flight down = Flight::Over(p, Flight::PI, 600, 3, wall);
	KT1_CHECK(down.way == 0 && down.raise == 0 && over(down, wall));
}

KT1_CASE("COMMANDER-SHIP-SAMPLE", "a clip's keys are sampled linearly and held at both ends") {
	const std::vector<CO::Key> k = {{0, 10}, {1, 20}, {3, 0}};
	KT1_CHECK(CO::Sample(k, -1) == 10 && CO::Sample(k, 0.5f) == 15 && CO::Sample(k, 2) == 10 && CO::Sample(k, 9) == 0);
	KT1_CHECK(CO::Sample({}, 1) == 0);
}

KT1_CASE("COMMANDER-SHIP-RAMP", "the commander walks from the bay down the ramp to its foot, then on to the start point") {
	const CO::Ramp r = CO::Ramp::Of(0, 10, 0, 30, 20);   // a forward ramp: bay z 10, foot z 30, 20 on
	KT1_CHECK(r.endX == 0 && r.endZ == 50);
	float x = 1, z = 0;
	r.At(0, x, z);    KT1_CHECK(x == 0 && z == 10);
	r.At(0.5f, x, z); KT1_CHECK(x == 0 && z == 30);    // even pace: 20 down the ramp, 20 on
	r.At(1, x, z);    KT1_CHECK(x == 0 && z == 50);
	const CO::Ramp side = CO::Ramp::Of(20, -2, 24.5f, -2, 10);   // a side bay on +x
	KT1_CHECK(std::fabs(side.endX - 34.5f) < 1e-4f && side.endZ == -2);
	const CO::Ramp none = CO::Ramp::Of(0, 0, 0, 30, 10);   // no bay piece: out from the centre
	KT1_CHECK(none.endZ == 40);
	float wx = 0, wz = 0;   // model +x is the unit's left: facing +z, the right is world -x
	CO::ModelToWorld(5, 10, 0, 1, -1, 0, wx, wz);
	KT1_CHECK(wx == 5 && wz == 10);
}

KT1_CASE("COMMANDER-SHIP-SOUTH", "bug 4: each ship is turned so its door points the way the commander walks, south first") {
	const auto out = [](float mx, float mz, float tx, float tz, float& wx, float& wz) {   // the door's world direction
		float fx = 0, fz = 0;
		CO::AimModel(mx, mz, tx, tz, fx, fz);
		CO::ModelToWorld(mx, mz, fx, fz, -fz, fx, wx, wz);
	};
	float fx = 0, fz = 0, wx = 0, wz = 0;
	CO::AimModel(0, 30, 0, 1, fx, fz);   // a nose ramp (X, Y, Z): the ship faces south
	KT1_CHECK(fx == 0 && fz == 1);
	CO::AimModel(4.5f, 0, 0, 1, fx, fz);   // a left side door (A): the ship faces west, its left side south
	KT1_CHECK(fx == -1 && fz == 0);
	out(4.5f, 0, 0, 1, wx, wz);
	KT1_CHECK(std::fabs(wx) < 1e-6f && std::fabs(wz - 4.5f) < 1e-5f);
	out(3, -4, 1, 0, wx, wz);   // any door, any way: it ends up pointing that way, its length kept
	KT1_CHECK(std::fabs(wx - 5) < 1e-5f && std::fabs(wz) < 1e-5f);
	out(-7, 2, -0.6f, -0.8f, wx, wz);
	const float n = std::sqrt(53.0f);
	KT1_CHECK(std::fabs(wx + 0.6f * n) < 1e-4f && std::fabs(wz + 0.8f * n) < 1e-4f);
	const std::vector<int32_t> h = CO::WalkHeadings();
	KT1_CHECK(h.size() == 16 && h[0] == 0 && h[1] == 4096 && h[2] == -4096 && h[15] == -32768);
	KT1_CHECK(CO::PickWalk({0, 0}) == 0);           // south is clear: south
	KT1_CHECK(CO::PickWalk({3, 1, 0, 0}) == 2);     // the first clear way
	KT1_CHECK(CO::PickWalk({3, 2, 2, 5}) == 1);     // none clear: the least blocked, the nearer to south on a tie
	KT1_CHECK(CO::WalkPart(0) == 0 && CO::WalkPart(0.75f) == 1 && CO::WalkPart(1) == 1);
	KT1_CHECK(CO::TurnPart(0.75f) == 0 && CO::TurnPart(1) == 1);
	KT1_CHECK(CO::TurnHeading(0, 16384, 0.5f) == 8192);
	KT1_CHECK(CO::TurnHeading(30000, -30000, 0.5f) == -32768);   // through north (+-32768)
	KT1_CHECK(CO::TurnHeading(30000, -30000, 1) == -30000);   // the short way, through north
	KT1_CHECK(CO::TurnHeading(-100, 100, 0.5f) == 0);
}

KT1_CASE("CMD-005-DEPUTY-OVERCHARGE", "a deputy's overcharge takes its own weapon's numbers, and the Commander's for the rest") {
	CO::Shot base;
	base.weapon = 7;
	base.period = 100;
	base.radius = 20;
	base.detect = 24;
	base.range = 176;
	base.minStored = 5000;
	base.dmgMin = 2500;
	base.dmgMax = 15000;
	base.fraction = 0.9f;
	base.perDamage = 4;
	base.vsStructure = 800;
	base.vsCommand = 400;
	const std::map<std::string, float> own = {{"cmd_shot_radius", 2.5f}, {"cmd_shot_period", 7.5f}, {"cmd_shot_min_stored", 7500.0f}, {"cmd_shot_dmg_min", 1250.0f}};
	const CO::Shot v = CO::ShotOf(base, 42, 200, 8, 10, [&own](const char* key) -> std::optional<float> {
		const auto it = own.find(key);
		return it != own.end() ? std::optional<float>(it->second) : std::nullopt;
	});
	KT1_CHECK(v.weapon == 42 && v.range == 200 && v.radius == 20 && v.period == 75);
	KT1_CHECK(v.minStored == 7500 && v.dmgMin == 1250 && v.dmgMax == 15000 && v.detect == 24);
	KT1_CHECK(v.vsStructure == 800 && v.vsCommand == 400 && v.perDamage == 4);
	KT1_CHECK(CO::HitOf(v, 10000, 1, 100).damage == 1250);      // its own floor, not the Commander's
	KT1_CHECK(CO::ReadShotStatus(v, 200, CO::NONE, 7499, false, false).manualPaused);
	KT1_CHECK(!CO::ReadShotStatus(v, 200, CO::NONE, 7500, false, false).manualPaused);
	KT1_CHECK(CO::ReadShotStatus(v, 200, CO::NONE, 7500, true, false).manualPaused);   // not fitted: given as inactive
}

KT1_CASE("COMMANDER-SAVE-VERSION", "batch 4's def fields come back, and a save from before them is refused unread") {
	CO::Def d, e;
	d.mobile = d.experimental = true;
	d.size = 96;
	d.regen = 3;
	Registry::Writer w;
	Registry::WalkOut out(w);
	out(d);
	int reads = 0;
	const auto read = [&](Registry::Reader& r, uint32_t) {
		++reads;
		Registry::WalkIn in(r);
		in(e);
		return in.Ok();
	};
	KT1_CHECK(Registry::RestoreChunk({{"Commander", 2, w.Bytes()}}, "Commander", CO::SAVE_VERSION, CO::SAVE_VERSION, read) == "Commander: save version 2, this engine reads 3");
	KT1_CHECK(reads == 0 && !e.experimental);
	KT1_CHECK(Registry::RestoreChunk({{"Commander", CO::SAVE_VERSION, w.Bytes()}}, "Commander", CO::SAVE_VERSION, CO::SAVE_VERSION, read).empty());
	KT1_CHECK(reads == 1 && e.experimental && e.mobile && e.size == 96 && e.regen == 3 && e.ship == CO::NONE);
}

KT1_CASE("COMMANDER-SAVE-CUT", "the match clock's start frame and the shooters come back; a save cut off anywhere is refused, one of version 3 or 4 still loads") {
	CO::State s;
	s.units[7].atStart = true;
	s.lastShot[7] = 40;
	int32_t control = 153;
	CO::Shooters fired, back;
	fired.Fired(70, 7);
	fired.Fired(71, 8);
	fired.Lost(8, 900);
	CO::Drains owed, paid;
	owed.Add({7, 1, 500, 500, 250, 12, 3});
	Registry::Writer w, old, clock;
	Registry::WalkOut out(w), outOld(old), outClock(clock);
	out(s);
	out(control);
	out(fired);
	out(owed);
	outOld(s);
	outClock(s);
	outClock(control);
	const auto load = [&back, &paid](const std::string& bytes, uint32_t version, CO::State& t, int32_t& frame) {
		Registry::Reader r(bytes);
		Registry::WalkIn in(r);
		return CO::ReadSaved(in, version, t, frame, back, paid) && r.AtEnd();
	};
	const std::string full = w.Bytes();
	CO::State t;
	int32_t frame = 0;
	KT1_CHECK(load(full, CO::RULE_SAVE_VERSION, t, frame));
	KT1_CHECK(frame == 153 && t.units.size() == 1 && t.units[7].atStart && t.lastShot[7] == 40);
	KT1_CHECK(paid.next == 2 && paid.open[1].unit == 7 && paid.open[1].pending == 250 && paid.open[1].target == 12);
	KT1_CHECK(back.shots.size() == 2 && back.shots[70].unit == 7 && back.shots[70].gone == CO::NONE && back.Counts(71, 899) && !back.Counts(71, 900));
	for (size_t cut = 0; cut < full.size(); ++cut) {
		CO::State u;
		int32_t f = 0;
		KT1_CHECK(!load(full.substr(0, cut), CO::RULE_SAVE_VERSION, u, f));
	}
	CO::State v;
	KT1_CHECK(load(old.Bytes(), CO::SAVE_VERSION, v, frame));
	KT1_CHECK(frame == CO::NONE && v.units.size() == 1 && back.shots.empty());
	KT1_CHECK(load(clock.Bytes(), CO::CLOCK_SAVE_VERSION, v, frame));
	KT1_CHECK(frame == 153 && back.shots.empty() && back.Counts(70, 1000));   // a shot from an older save still hits
	KT1_CHECK(!load(full, CO::RULE_SAVE_VERSION + 1, v, frame));
}

KT1_CASE("COMMANDER-SHOOTER-GONE", "CO19: a special shot counts while its shooter is there, and for the 2 to 2.5 seconds a killed one stays; then it does nothing") {
	CO::Shooters s;
	s.Fired(1, 50);
	s.Fired(2, 50);
	s.Fired(3, 60);
	KT1_CHECK(s.Waits(50) && s.Waits(60) && !s.Waits(70));
	KT1_CHECK(s.Counts(1, 100000) && s.Counts(9, 0));     // it lives; an unknown shot counts
	s.Lost(50, 163);
	KT1_CHECK(s.Counts(1, 162) && !s.Counts(1, 163) && !s.Counts(2, 163) && s.Counts(3, 163));
	s.Lost(50, 400);                                      // another unit with the same id dies later: nothing changes
	KT1_CHECK(!s.Counts(1, 163));
	s.Lost(50, 120);                                      // removed without dying: at once
	KT1_CHECK(!s.Counts(1, 120) && s.Counts(1, 119));
	s.Drop(1);
	s.Drop(2);
	KT1_CHECK(!s.Waits(50) && s.shots.size() == 1);
	s.Fired(3, 50);                                       // the projectile's id is used again
	KT1_CHECK(s.Counts(3, 100000) && s.Waits(50));
	// 20 ticks and a delay of 1 to 5, three steps a tick
	KT1_CHECK_EQ(CO::ShooterStays(0.0f, 30), 63);
	KT1_CHECK_EQ(CO::ShooterStays(0.39f, 30), 63);
	KT1_CHECK_EQ(CO::ShooterStays(0.4f, 30), 66);
	KT1_CHECK_EQ(CO::ShooterStays(0.999f, 30), 72);
	KT1_CHECK_EQ(CO::ShooterStays(0.999f, 10), 24);
}

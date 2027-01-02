/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core cases (LUA-FREE S22): the flights and blasts of cmb_shields.lua, its UnitPreDamaged and the saved state.

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Shields/ShieldSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Shields;

struct P { float x, y, z; int32_t ally; };

class Field final : public ShieldWorld, public ShotWorld {
public:
	std::map<int32_t, P> units, shots;
	std::map<std::string, float> armour;   // "class:type"
	std::vector<int32_t> deleted;
	static bool Get(const std::map<int32_t, P>& m, int32_t id, float (&p)[3]) {
		const auto it = m.find(id);
		if (it == m.end()) return false;
		p[0] = it->second.x; p[1] = it->second.y; p[2] = it->second.z;
		return true;
	}
	bool Position(int32_t u, float (&p)[3]) override { return Get(units, u, p); }
	bool MidPosition(int32_t u, float (&p)[3]) override { return Get(units, u, p); }
	int32_t AllyTeam(int32_t u) override { return units.count(u) ? units[u].ally : NONE; }
	std::set<std::pair<int32_t, int32_t>> friends;   // ally teams of different numbers that are allied
	bool SameSide(int32_t ally, int32_t u) override { return ally == AllyTeam(u) || friends.count({ally, AllyTeam(u)}) > 0; }
	bool TeamsAllied(int32_t a, int32_t b) override { return units[a].ally == units[b].ally; }
	float ArmourMult(const std::string& a, const std::string& t) override {
		auto it = armour.find(a + ":" + t);
		return it == armour.end() ? 1.0f : it->second;
	}
	std::map<int32_t, std::vector<int32_t>> cargo;   // transport -> what it carries
	void Cargo(int32_t u, std::vector<int32_t>& out) override { out.insert(out.end(), cargo[u].begin(), cargo[u].end()); }
	bool ShotPosition(int32_t p, float (&v)[3]) override { return Get(shots, p, v); }
	void DeleteShot(int32_t p) override { deleted.push_back(p); }
	struct Own { float damage, radius; };
	std::map<int32_t, Own> upgraded;   // a shot that carries more than its weapon's def
	bool ShotOwn(int32_t p, float& damage, float& radius, float& blast) override {
		const auto it = upgraded.find(p);
		if (it == upgraded.end()) return false;
		damage = blast = it->second.damage;
		radius = it->second.radius;
		return true;
	}
	std::map<int32_t, float> bursts;   // projectile -> the burst's x
	void BurstShot(int32_t p, const float (&v)[3]) override { bursts[p] = v[0]; }
	struct Strike { int32_t shot, weapon, attacker; float x; bool deleted; };
	std::vector<Strike> strikes;
	void ShotStruck(int32_t p, int32_t weapon, int32_t attacker, const float (&v)[3]) override {
		strikes.push_back({p, weapon, attacker, v[0], std::find(deleted.begin(), deleted.end(), p) != deleted.end()});
	}
	std::function<void(int32_t, const float (&)[3])> split;   // what a shell does where a shield stops it
	void SplitShot(int32_t p, const float (&v)[3]) override { if (split) split(p, v); }
};

constexpr int32_t BUBBLE = 1, PERSONAL = 2, TRANSPORT = 3, PERSONAL_BUBBLE = 4;
constexpr int32_t SHOT = 1, SHELL = 2, BEAM = 3;

ShieldState Make() {
	ShieldState s;
	s.stepsPerSecond = 30;
	s.defs.resize(5);
	s.hasDef.assign(5, true);
	s.defs[BUBBLE].kind = Kind::Bubble;
	s.defs[BUBBLE].max = 1000;
	s.defs[BUBBLE].radius = 100;
	s.defs[PERSONAL].kind = Kind::Personal;
	s.defs[PERSONAL].max = 50;
	s.defs[TRANSPORT].kind = Kind::Transport;
	s.defs[TRANSPORT].max = 50;
	s.defs[PERSONAL_BUBBLE].kind = Kind::PersonalBubble;
	s.defs[PERSONAL_BUBBLE].max = 210;
	s.defs[PERSONAL_BUBBLE].radius = 25;
	s.defs[PERSONAL_BUBBLE].height = 10;
	s.defs[PERSONAL_BUBBLE].regenDelay = 1;
	return s;
}
ShieldBook Book() {
	ShieldBook b;
	b.shots.resize(4);
	b.shots[SHOT] = {true, 40, -1, "kinetic", false, 0, false, false};
	b.shots[SHELL] = {true, 100, -1, "kinetic", true, 30, true, false};
	b.shots[BEAM] = {true, 10, -1, "kinetic", false, 0, false, true};
	return b;
}
std::string Bytes(const ShieldState& s, const ShieldBook& b) {
	KT1::Core::Registry::Writer w;
	SaveShields(s, b, w);
	return w.Bytes();
}
bool Loads(const std::string& bytes, ShieldState& s, ShieldBook& b) {
	KT1::Core::Registry::Reader r(bytes);
	return LoadShields(s, b, 100, r) && r.Ok() && r.AtEnd();
}
} // namespace

KT1_CASE("SHD-CROSS", "CMB-010 R1, R3: an enemy shot crossing in is stopped; one fired from inside and an own one pass") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {150, 0, 0, 0};
	w.shots[11] = {50, 0, 0, 0};
	w.shots[12] = {150, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHOT, w, w);
	b.Created(s, 11, 7, 1, SHOT, w, w);
	b.Created(s, 12, 8, 0, SHOT, w, w);
	b.Crossing(s, 1, w, w);
	KT1_CHECK(w.deleted.empty());
	w.shots[10].x = 90;
	w.shots[12].x = 90;
	b.Crossing(s, 2, w, w);
	KT1_CHECK(w.deleted == std::vector<int32_t>{10} && b.flying.size() == 2 && s.Find(5)->health == 960);
	KT1_CHECK(s.notes.size() == 2 && s.notes[0].kind == NoteKind::Hit && s.notes[1].kind == NoteKind::MsgHit && s.notes[1].weapon == SHOT);
}

KT1_CASE("SHD-CROSS-ALLIED", "teams not locked: a shot of an allied ally team with another number passes the bubble; without the alliance it is stopped") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	for (const bool allied : {true, false}) {
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		if (allied) w.friends.insert({1, 0});
		w.units[5] = {0, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		w.shots[10] = {150, 0, 0, 0};
		b.Created(s, 10, 7, 1, SHOT, w, w);
		b.Crossing(s, 1, w, w);
		w.shots[10].x = 90;
		b.Crossing(s, 2, w, w);
		KT1_CHECK(w.deleted.empty() == allied);
		KT1_CHECK(s.Find(5)->health == (allied ? 1000 : 960));
	}
}

KT1_CASE("SHD-PASS-THROUGH", "DS-000111: a shot that crosses a whole bubble between two steps is stopped at its surface; one whose path misses the sphere passes") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {300, 0, 0, 0};
	w.shots[11] = {300, 0, 120, 0};
	w.shots[12] = {300, 0, 0, 0};
	for (const int32_t pro : {10, 11, 12}) b.Created(s, pro, 7, 1, SHOT, w, w);
	w.shots[10].x = w.shots[11].x = -300;
	w.shots[12].x = 110;   // stops short
	b.Crossing(s, 1, w, w);
	KT1_CHECK(w.deleted == std::vector<int32_t>{10} && s.Find(5)->health == 960);
	KT1_CHECK(s.notes.size() == 2 && s.notes[1].kind == NoteKind::MsgHit && s.notes[1].p[0] == 100);
}

KT1_CASE("SHD-STRUCK-LOOK", "a shot a bubble stops is told once, at the surface and before it is deleted; one that passes is not") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {150, 0, 0, 0};
	w.shots[11] = {150, 0, 0, 0};
	w.shots[12] = {50, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHOT, w, w);
	b.Created(s, 11, 7, 1, SHELL, w, w);
	b.Created(s, 12, 7, 1, SHOT, w, w);   // fired from inside
	b.Crossing(s, 1, w, w);
	KT1_CHECK(w.strikes.empty());
	w.shots[10].x = w.shots[11].x = 90;
	w.shots[12].x = 40;
	b.Crossing(s, 2, w, w);
	b.Crossing(s, 3, w, w);
	KT1_CHECK(w.strikes.size() == 2 && w.strikes[0].shot == 10 && w.strikes[0].weapon == SHOT && w.strikes[0].attacker == 7);
	KT1_CHECK(std::abs(w.strikes[0].x - 100) < 0.01f && w.strikes[1].shot == 11 && w.strikes[1].weapon == SHELL && std::abs(w.strikes[1].x - 100.1f) < 0.01f);
	KT1_CHECK(!w.strikes[0].deleted && !w.strikes[1].deleted);
}

KT1_CASE("SHD-HIT-SAME-STEP", "DS-000111: a direct shot that lands in the step it enters the bubble hits the bubble, once; one from inside hits the unit") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {50, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {300, 0, 0, 0};
	w.shots[11] = {80, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHOT, w, w);
	b.Created(s, 11, 7, 1, SHOT, w, w);
	w.shots[10].x = w.shots[11].x = 50;
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, 10, 7}, 40, 1, stopped, w, w), 0.0f);
	KT1_CHECK(stopped && s.Find(5)->health == 960);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, 10, 7}, 40, 1, stopped, w, w), 0.0f);
	KT1_CHECK(s.Find(5)->health == 960);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, 11, 7}, 40, 1, stopped, w, w), 40.0f);
	KT1_CHECK(!stopped && s.Find(5)->health == 960);
}

KT1_CASE("SHD-UPGRADE-DAMAGE", "shield-upgrade-damage (lua sim/weapon.lua GetDamageTable, shield.lua OnDamage): a bubble loses what the shot carries, its shooter's upgrade included, not the def's damage") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {90, 0, 0, 0};    // under the bubble
	w.units[8] = {110, 0, 0, 0};   // outside
	s.UnitCreated(5, BUBBLE);
	for (const int32_t pro : {10, 11, 12, 13, 14}) {
		w.shots[pro] = {300, 0, 0, 0};
		b.Created(s, pro, 7, 1, SHOT, w, w);
	}
	w.upgraded[11] = w.upgraded[12] = {140, 0};
	w.upgraded[13] = w.upgraded[14] = {240, 30};   // more damage, and a blast its weapon's def has not
	w.shots[10].x = 90;
	b.Crossing(s, 1, w, w);
	KT1_CHECK_EQ(s.Find(5)->health, 960.0f);   // as the def
	w.shots[11].x = 90;
	b.Crossing(s, 2, w, w);
	KT1_CHECK_EQ(s.Find(5)->health, 820.0f);
	bool stopped = false;
	w.shots[12].x = 90;   // lands in the step it enters
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, 12, 7}, 140, 3, stopped, w, w), 0.0f);
	KT1_CHECK_EQ(s.Find(5)->health, 680.0f);
	b.Destroyed(s, 12, 3, w, w);
	w.shots[13].x = 90;   // stopped: bursts at the surface
	b.Crossing(s, 4, w, w);
	KT1_CHECK_EQ(s.Find(5)->health, 440.0f);
	KT1_CHECK_EQ(w.bursts.count(13), 1u);
	KT1_CHECK_EQ(b.PreDamaged(s, {8, NONE, SHOT, 13, 7}, 240, 4, stopped, w, w), 240.0f);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, 13, 7}, 240, 4, stopped, w, w), 0.0f);
	w.shots[14].x = 110;   // bursts outside: the bubble takes the blast once and shelters the unit under it
	KT1_CHECK_EQ(b.PreDamaged(s, {8, NONE, SHOT, 14, 7}, 240, 5, stopped, w, w), 240.0f);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, 14, 7}, 240, 5, stopped, w, w), 0.0f);
	KT1_CHECK_EQ(s.Find(5)->health, 200.0f);
}

KT1_CASE("SHD-OVERLAP-ORDER", "shield-overlap-order: a shot entering two overlapping bubbles in one step hits the one its path touches first, not the lowest id") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {150, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	w.shots[10] = {400, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHOT, w, w);
	w.shots[10].x = 60;   // inside both after one step; the path meets unit 6's sphere at x 250, unit 5's at x 100
	b.Crossing(s, 1, w, w);
	KT1_CHECK(w.deleted == std::vector<int32_t>{10});
	KT1_CHECK(s.Find(6)->health == 960 && s.Find(5)->health > 960);   // 5 takes no direct hit
}

KT1_CASE("SHD-MISSILE-STOP", "silo-tml-bubble: a tactical missile entering an enemy bubble is stopped and the bubble takes its damage; allied, started-inside and down bubbles let it pass") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	KT1_CHECK(!b.MissileStop(s, {300, 0}, {50, 0}, 0, 7, 100, 1, w));   // allied
	KT1_CHECK(!b.MissileStop(s, {40, 0}, {10, 0}, 1, 7, 100, 1, w));    // started inside
	KT1_CHECK(s.Find(5)->health == 1000);
	KT1_CHECK(b.MissileStop(s, {300, 0}, {50, 0}, 1, 7, 100, 1, w));
	KT1_CHECK(s.Find(5)->health == 900);
	KT1_CHECK(b.MissileStop(s, {300, 0}, {-300, 0}, 1, 7, 100, 2, w));   // DS-000111: right through in one step
	KT1_CHECK(!b.MissileStop(s, {300, 120}, {-300, 120}, 1, 7, 100, 2, w));   // its path misses the bubble
	KT1_CHECK(s.Find(5)->health == 800);
	const float over[2] = {150, 150}, into[2] = {150, 0};   // its height where that is known: over the bubble, and down into it
	KT1_CHECK(!b.MissileStop(s, {300, 0}, {-300, 0}, 1, 7, 100, 2, w, over));
	KT1_CHECK(s.Find(5)->health == 800);
	KT1_CHECK(b.MissileStop(s, {300, 0}, {50, 0}, 1, 7, 100, 2, w, into));
	KT1_CHECK(s.Find(5)->health == 700);
	s.Find(5)->up = false;
	KT1_CHECK(!b.MissileStop(s, {300, 0}, {50, 0}, 1, 7, 100, 2, w));   // down
}

KT1_CASE("SHD-RAISED", "one sphere: raised by shd_center_height; a shot below it passes, one inside it at firing passes; overlap in 3D") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	s.defs[BUBBLE].height = 80;
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {120, 190, 0, 0};
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	KT1_CHECK(Inside(s, 5, 0, 170, 0, w) && !Inside(s, 5, 0, -30, 0, w));
	KT1_CHECK(!Overlap(s, 5, 6, w));   // 225 apart in 3D, 120 on the ground
	w.shots[10] = {-200, -30, 0, 0};
	w.shots[11] = {-200, 160, 0, 0};
	w.shots[12] = {0, 170, 0, 0};
	for (const int32_t pro : {10, 11, 12}) b.Created(s, pro, 7, 1, SHOT, w, w);
	w.shots[10].x = w.shots[11].x = -10;
	b.Crossing(s, 1, w, w);
	KT1_CHECK(w.deleted == std::vector<int32_t>{11});
}

KT1_CASE("SHD-KINDS", "CMB-012 R2: anti-artillery stops artillery shots only, area ones too; a bubble stops area shots too; a collapsed one lets all") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {1000, 0, 0, 0};
	s.defs[TRANSPORT].kind = Kind::AntiArtillery;
	s.defs[TRANSPORT].max = 1000;
	s.defs[TRANSPORT].radius = 100;
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, TRANSPORT);
	w.shots[10] = {150, 0, 0, 0};
	w.shots[11] = {1150, 0, 0, 0};
	w.shots[12] = {1150, 0, 0, 0};
	w.shots[13] = {150, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHELL, w, w);
	b.Created(s, 11, 7, 1, SHELL, w, w);
	b.Created(s, 12, 7, 1, SHOT, w, w);
	b.Created(s, 13, 7, 1, SHOT, w, w);   // in flight when the bubble collapses
	KT1_CHECK_EQ(Hit(s, 5, 5000, "kinetic", true, 7, 1, w), 0.0f);
	for (auto& shot : w.shots) shot.second.x -= 60;
	b.Crossing(s, 2, w, w);
	KT1_CHECK(w.deleted == std::vector<int32_t>{11});
	ShieldState s2 = Make();
	ShieldBook b2 = Book();
	s2.UnitCreated(5, BUBBLE);
	w.deleted.clear();
	w.shots[10].x = w.shots[13].x = 150;
	b2.Created(s2, 10, 7, 1, SHELL, w, w);
	b2.Created(s2, 13, 7, 1, SHOT, w, w);
	w.shots[10].x = w.shots[13].x = 90;
	b2.Crossing(s2, 2, w, w);
	KT1_CHECK((w.deleted == std::vector<int32_t>{10, 13}));
}

KT1_CASE("SHD-AREA-BURST", "DS-000094: an area shot stopped by a bubble bursts at its surface: the bubble takes the blast and spills it (lua/shield.lua:637-663), a unit under it is sheltered, one outside is hit") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	s.defs[BUBBLE].spill = 0.5f;
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {90, 0, 0, 0};    // under the bubble, in the blast
	w.units[8] = {110, 0, 0, 0};   // outside, in the blast
	w.units[9] = {-150, 0, 0, 0};  // an overlapping bubble out of the blast's reach
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(9, BUBBLE);
	w.shots[10] = {200, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHELL, w, w);
	w.shots[10].x = 40;
	b.Crossing(s, 1, w, w);
	KT1_CHECK(w.deleted == std::vector<int32_t>{10} && w.bursts.count(10) == 1 && w.bursts[10] >= 100 && w.bursts[10] < 101);
	KT1_CHECK(s.Find(5)->health == 900 && s.Find(9)->health == 950);   // 0.5 of 100
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, 10, 7}, 100, 1, stopped, w, w), 0.0f);
	KT1_CHECK_EQ(b.PreDamaged(s, {8, NONE, SHELL, 10, 7}, 100, 1, stopped, w, w), 100.0f);
}

KT1_CASE("SHD-SPLIT-STOP", "PARITY:faf TIFFragmentationSensorShell01_script.lua:18-68, shield.lua:729-769: a shell a bubble stops splits there; the hit is one piece, the four behind it strike the bubble too: five times the damage, and once only") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {120, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHOT, w, w);
	int splits = 0;
	w.split = [&](int32_t pro, const float (&p)[3]) {
		KT1_CHECK(pro == 10 || splits > 0);
		if (pro != 10) return;                                         // a piece never splits (FRAG-LIGHT-SPLIT)
		KT1_CHECK(w.deleted.empty() && std::fabs(p[0] - 100) < 0.01f);   // at the surface, before the shell goes
		++splits;
		for (int32_t k = 0; k < 4; ++k) {                                // FragmentImpact: a step back, each to its own side
			w.shots[20 + k] = {p[0] + 30, 0, 4.0f * k - 6, 0};
			b.Created(s, 20 + k, 7, 1, SHOT, w, w);
		}
	};
	w.shots[10].x = 90;
	b.Crossing(s, 1, w, w);
	KT1_CHECK(splits == 1 && w.deleted == std::vector<int32_t>{10});
	KT1_CHECK(s.Find(5)->health == 960);
	for (int32_t k = 0; k < 4; ++k) w.shots[20 + k].x = 110;
	b.Crossing(s, 2, w, w);
	KT1_CHECK(s.Find(5)->health == 960);                               // still outside
	for (int32_t k = 0; k < 4; ++k) w.shots[20 + k].x = 90;
	b.Crossing(s, 3, w, w);
	KT1_CHECK(s.Find(5)->health == 800 && splits == 1);
	KT1_CHECK((w.deleted == std::vector<int32_t>{10, 20, 21, 22, 23}));
}

KT1_CASE("SHD-AREA-SAME-STEP", "DS-000094: an area shot that lands under a bubble in the step it enters counts as a blast at the surface; one fired from inside does not") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {40, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {200, 0, 0, 0};
	w.shots[11] = {80, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHELL, w, w);
	b.Created(s, 11, 7, 1, SHELL, w, w);
	const float p[3] = {40, 0, 0};
	bool stopped = false;
	b.Exploded(s, SHELL, p, 7, 1, 10, 1, w);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, 10, 7}, 100, 1, stopped, w, w), 0.0f);
	KT1_CHECK(s.Find(5)->health == 900);
	b.Exploded(s, SHELL, p, 7, 1, 11, 1, w);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, 11, 7}, 100, 1, stopped, w, w), 100.0f);
}

KT1_CASE("SHD-BURST-AT", "a shot that enters a bubble and lands in the same step: its further blasts and pulses are centred where it burst, at the surface, and charge the bubble; one fired from inside stays") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	w.shots[10] = {200, 0, 0, 0};
	w.shots[11] = {80, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHELL, w, w);
	b.Created(s, 11, 7, 1, SHELL, w, w);
	const float p[3] = {40, 0, 0};
	const auto At = [&](int32_t pro, int32_t step) {
		float at[3] = {p[0], p[1], p[2]};
		b.BurstAt(s, pro, step, w, at);
		return at[0];
	};
	const float early = At(10, 1);                                  // asked before the shields saw the explosion
	KT1_CHECK(early >= 100 && early < 101);
	b.Exploded(s, SHELL, p, 7, 1, 10, 1, w);
	KT1_CHECK_EQ(s.Find(5)->health, 900.0f);
	KT1_CHECK_EQ(At(10, 1), early);                                 // and after
	b.Destroyed(s, 10, 1, w, w);
	KT1_CHECK_EQ(At(10, 1), early);                                 // and when the shot is gone
	KT1_CHECK_EQ(At(10, 2), 40.0f);                                 // another step's: an id used again
	KT1_CHECK_EQ(At(11, 1), 40.0f);
	KT1_CHECK_EQ(At(NONE, 1), 40.0f);
	const float at[3] = {early, 0, 0};
	b.NewBlast(s, {BlastKey::Called, 1, 0, 0}, at, 30, 200, "overcharge", 1, 7, 1, w);   // the overcharge's own blast
	KT1_CHECK_EQ(s.Find(5)->health, 700.0f);
	b.FollowUp(s, SHELL, at, 30, 50, 7, 1, 12, w);                  // a later pulse
	KT1_CHECK_EQ(s.Find(5)->health, 650.0f);
}

KT1_CASE("SHD-BOOK-BLAST", "CMB-010 v6 R8: the blast is absorbed once at the explosion and shelters the unit; kept 30 steps") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {90, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	const float p[3] = {110, 0, 0};
	b.Exploded(s, SHELL, p, 7, 1, NONE, 10, w);
	KT1_CHECK(s.Find(5)->health == 900 && b.blasts.size() == 1);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 80, 12, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 80, 41, stopped, w, w), 80.0f);
	b.Expire(40);
	KT1_CHECK(b.blasts.size() == 1);
	b.Expire(41);
	KT1_CHECK(b.blasts.empty() && b.byShooter.empty());
}

KT1_CASE("SHD-BOOK-IDS", "08-032/033: do not borrow shelter from a previous event or a reused ID") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {90, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	const float p[3] = {110, 0, 0};
	b.Exploded(s, SHELL, p, 7, 1, 10, 10, w);
	bool stopped = false;
	KT1_CHECK(b.PreDamaged(s, {6, NONE, SHELL, 10, 7}, 80, 10, stopped, w, w) == 0);
	for (const int id: {11, 10}) {
		w.shots[id] = {90, 0, 0, 1};
		b.Created(s, id, 7, 1, SHELL, w, w);
		KT1_CHECK(b.PreDamaged(s, {6, NONE, SHELL, id, 7}, 80, 10, stopped, w, w) == 80);
		KT1_CHECK(!stopped);
		b.Destroyed(s, id, 10, w, w);
	}
	KT1_CHECK(s.Find(5)->health == 700);   // the two shells burst inside it: 100 each, and nothing under it is spared
}

KT1_CASE("SHD-BOOK-FOLLOWUP", "CMB-006 v5 R6 (CMB-010 R4, R8): a pulse is a blast of its own, by its own amount, not the shot's blast") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {90, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	const float out[3] = {110, 0, 0};
	b.Exploded(s, SHELL, out, 7, 1, NONE, 10, w);                               // the shot: the bubble takes it all
	bool stopped = false;
	const float in[3] = {10, 0, 0};
	b.FollowUp(s, SHELL, in, 30, 50, 7, 1, 12, w);                              // a pulse centred inside: shelters nothing (R4)
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 50, 12, stopped, w, w), 50.0f);
	b.FollowUp(s, SHELL, out, 30, 5000, 7, 1, 13, w);                           // outside, more than the bubble has left (R8)
	const float got = b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 5000, 13, stopped, w, w);
	KT1_CHECK(got > 0 && got < 5000);
	b.FollowUp(s, SHELL, out, 30, 50, 7, 1, 14, w);                             // the bubble is down: the next pulse in full
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 50, 14, stopped, w, w), 50.0f);
}

KT1_CASE("SHD-BEAMSTOP", "CMB-009 v4 R9: a beam stops at the nearest up enemy bubble's surface and pulses it; down, origin-inside and allied bubbles pass") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	{
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		w.units[6] = {-200, 0, 0, 0};   // the victim beyond the bubble
		w.units[7] = {300, 0, 0, 1};
		s.UnitCreated(5, BUBBLE);
		const float from[3] = {300, 0, 0}, dir[3] = {-1, 0, 0};
		ShieldBook::BeamHit hit;
		KT1_CHECK(b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, false, from, dir, 600, 1, w, hit));
		KT1_CHECK_EQ(hit.unit, 5);
		KT1_CHECK_EQ(hit.dist, 200.0f);
		KT1_CHECK(hit.point[0] == 100 && hit.point[1] == 0 && hit.point[2] == 0);
		KT1_CHECK_EQ(s.Find(5)->health, 990.0f);
		KT1_CHECK(!b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, false, from, dir, 200, 1, w, hit));   // entry at the segment's end: no stop
		KT1_CHECK_EQ(s.Find(5)->health, 990.0f);
	}
	{
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		w.units[7] = {300, 0, 0, 1};
		s.UnitCreated(5, BUBBLE);
		const float from[3] = {300, 0, 0}, dir[3] = {-1, 0, 0}, inside[3] = {0, 0, 0};
		ShieldBook::BeamHit hit;
		s.Find(5)->up = false;
		KT1_CHECK(!b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, false, from, dir, 600, 1, w, hit));
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		s.Find(5)->up = true;
		KT1_CHECK(!b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, false, inside, dir, 600, 1, w, hit));
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
	}
	{
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		w.units[8] = {200, 0, 0, 0};
		w.units[7] = {500, 0, 0, 1};
		s.UnitCreated(5, BUBBLE);
		s.UnitCreated(8, BUBBLE);
		const float from[3] = {500, 0, 0}, dir[3] = {-1, 0, 0};
		ShieldBook::BeamHit hit;
		KT1_CHECK(b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, false, from, dir, 600, 1, w, hit));
		KT1_CHECK_EQ(hit.unit, 8);
		KT1_CHECK_EQ(hit.dist, 200.0f);
		KT1_CHECK_EQ(hit.point[0], 300.0f);
		KT1_CHECK_EQ(s.Find(8)->health, 990.0f);
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
	}
	{
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 1};
		w.units[7] = {300, 0, 0, 1};
		s.UnitCreated(5, BUBBLE);
		const float from[3] = {300, 0, 0}, dir[3] = {-1, 0, 0};
		ShieldBook::BeamHit hit;
		KT1_CHECK(!b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, false, from, dir, 600, 1, w, hit));
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		KT1_CHECK(b.BeamStop(s, BEAM, *b.Shot(BEAM), 7, true, from, dir, 600, 1, w, hit));
		KT1_CHECK_EQ(hit.dist, 200.0f);
		KT1_CHECK_EQ(s.Find(5)->health, 990.0f);
	}
}

KT1_CASE("SHD-PREDAMAGED", "CMB-012 R1 the carrier and cargo; CMB-011 the excess and the FAF_AntiShield guard") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[6] = {20, 0, 0, 0};
	w.units[7] = {300, 0, 0, 1};
	w.units[8] = {500, 0, 0, 0};
	w.units[9] = {600, 0, 0, 0};
	s.UnitCreated(8, TRANSPORT);
	s.UnitCreated(9, PERSONAL);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 8, SHOT, NONE, 7}, 25, 1, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {9, NONE, SHOT, NONE, 7}, 60, 1, stopped, w, w), 10.0f);
	KT1_CHECK(stopped && !s.Find(9)->up && s.Find(9)->collapsed);
	KT1_CHECK_EQ(b.PreDamaged(s, {9, NONE, SHOT, NONE, 7}, 60, 2, stopped, w, w), 60.0f);
	KT1_CHECK(!stopped);
	// FAF_AntiShield: an up personal shield collapses with no overkill; with it down (or absent) the hull ignores the hit
	w.units[10] = {700, 0, 0, 0};
	s.UnitCreated(10, PERSONAL);
	b.shots[SHOT].dtype = "FAF_AntiShield";
	KT1_CHECK_EQ(b.PreDamaged(s, {10, NONE, SHOT, NONE, 7}, 60, 3, stopped, w, w), 0.0f);
	KT1_CHECK(stopped && !s.Find(10)->up && s.Find(10)->collapsed);
	KT1_CHECK_EQ(b.PreDamaged(s, {10, NONE, SHOT, NONE, 7}, 60, 4, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {9, NONE, SHOT, NONE, 7}, 60, 5, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHOT, NONE, 7}, 60, 6, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
}

KT1_CASE("V19-CARGO-DEATHNUKE", "a warhead or a command death reaches the cargo of a shielded transport (XEA0306_script.lua:81-86); the transport's own shield still takes its part") {
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {0, 0, 0, 0};
	s.UnitCreated(5, TRANSPORT);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 5, SHOT, NONE, 7}, 10, 1, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	b.cargoOpen = 1;
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 5, SHOT, NONE, 7}, 10, 2, stopped, w, w), 10.0f);
	KT1_CHECK(!stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 10, 3, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
}

KT1_CASE("V19-CARGO-OPEN", "cargo a blast opened stays open until the transport's shield comes up again (lua/shield.lua:1173-1232)") {
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {0, 0, 0, 0};
	w.units[7] = {0, 0, 0, 0};
	s.UnitCreated(5, TRANSPORT);
	w.cargo[5] = {6};
	bool stopped = false;
	b.cargoOpen = 1;
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 10, 1, stopped, w, w), 0.0f);
	b.cargoOpen = 0;
	KT1_CHECK(s.Find(5)->up);                                   // the shield survived the blast
	w.cargo[5] = {7, 6};
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 5, SHOT, NONE, 7}, 10, 40, stopped, w, w), 10.0f);
	KT1_CHECK(!stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {7, 5, SHOT, NONE, 7}, 10, 40, stopped, w, w), 0.0f);   // loaded after the blast
	KT1_CHECK(stopped);
	StepInputs off, on;
	off.active = false;
	StepShield(s, *s.Find(5), 41, off);
	int32_t f = 42;
	for (; f < 3000 && !s.Find(5)->up; ++f) StepShield(s, *s.Find(5), f, on);
	KT1_CHECK(s.Find(5)->up);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 5, SHOT, NONE, 7}, 10, f, stopped, w, w), 0.0f);
	KT1_CHECK(stopped);
	// an unloaded unit is forgotten
	b.cargoOpen = 1;
	KT1_CHECK_EQ(b.PreDamaged(s, {5, NONE, SHOT, NONE, 7}, 10, f, stopped, w, w), 0.0f);
	w.cargo[5] = {7};
	PruneOpened(*s.Find(5), w);
	KT1_CHECK(s.Find(5)->opened == std::vector<int32_t>{7});
}

KT1_CASE("SHD-NUKE", "a nuke bypasses bubble absorption and shelter, but a personal shield still takes its part (08-003)") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	{	// nuclear on: a blast from just outside (104.5 elmos, bubble radius 100) is neither absorbed nor sheltered
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		w.units[6] = {90, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		b.nuclear = true;
		const float p[3] = {104.5f, 0, 0};
		b.Exploded(s, SHELL, p, 7, 1, NONE, 10, w);
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		bool stopped = false;
		KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 104.5f, 12, stopped, w, w), 104.5f);
		KT1_CHECK(!stopped);
		const int32_t handle = ++b.blastSeq;
		b.NewBlast(s, {BlastKey::Called, handle, 0, 0}, p, 30, 104.5f, "kinetic", 1, NONE, 12, w);
		KT1_CHECK_EQ(s.Find(5)->health, 1000.0f);
		KT1_CHECK_EQ(b.ShelterCalled(s, handle, 6, 104.5f, w), 104.5f);
	}
	{	// control, nuclear off: the same blasts are absorbed (100 each) and shelter the unit in full
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		w.units[6] = {90, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		const float p[3] = {104.5f, 0, 0};
		b.Exploded(s, SHELL, p, 7, 1, NONE, 10, w);
		KT1_CHECK_EQ(s.Find(5)->health, 900.0f);
		bool stopped = false;
		KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 104.5f, 12, stopped, w, w), 0.0f);
		KT1_CHECK(stopped);
		const int32_t handle = ++b.blastSeq;
		b.NewBlast(s, {BlastKey::Called, handle, 0, 0}, p, 30, 100, "kinetic", 1, NONE, 12, w);
		KT1_CHECK_EQ(b.ShelterCalled(s, handle, 6, 80, w), 0.0f);
	}
	{	// a blast recorded while nuclear was off still shelters nothing once nuclear is on
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		w.units[6] = {90, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		const float p[3] = {104.5f, 0, 0};
		b.Exploded(s, SHELL, p, 7, 1, NONE, 10, w);
		KT1_CHECK_EQ(s.Find(5)->health, 900.0f);
		b.nuclear = true;
		bool stopped = false;
		KT1_CHECK_EQ(b.PreDamaged(s, {6, NONE, SHELL, NONE, 7}, 104.5f, 12, stopped, w, w), 104.5f);
		KT1_CHECK(!stopped);
	}
	{	// nuclear on against a personal shield: it still absorbs, and only the excess comes through
		ShieldState s = Make();
		ShieldBook b = Book();
		Field w;
		w.units[9] = {600, 0, 0, 0};
		s.UnitCreated(9, PERSONAL);
		b.nuclear = true;
		bool stopped = false;
		KT1_CHECK_EQ(b.PreDamaged(s, {9, NONE, SHOT, NONE, 7}, 60, 1, stopped, w, w), 10.0f);
		KT1_CHECK(stopped && !s.Find(9)->up && s.Find(9)->collapsed);
	}
}

KT1_CASE("SHD-PB-PASS", "CMB-011 variant: a personal bubble takes the hit like a personal shield, hull takes only the excess") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[20] = {0, 0, 0, 0};
	w.units[21] = {100, 0, 0, 0};
	s.UnitCreated(20, PERSONAL_BUBBLE);
	s.UnitCreated(21, PERSONAL_BUBBLE);
	s.Find(20)->health = 50;
	s.Find(21)->health = 50;
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {20, NONE, SHOT, NONE, 7}, 60, 1, stopped, w, w), 10.0f);
	KT1_CHECK(stopped && !s.Find(20)->up && s.Find(20)->collapsed);
	KT1_CHECK_EQ(b.PreDamaged(s, {21, NONE, SHOT, NONE, 7}, 40, 1, stopped, w, w), 0.0f);
	KT1_CHECK(stopped && s.Find(21)->up && s.Find(21)->health == 10);
}

KT1_CASE("SHD-PB-NOCROSS", "CMB-011 variant: no shot stops at its sphere and no bystander is sheltered by the drawn bubble") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[20] = {0, 0, 0, 0};
	w.units[21] = {10, 10, 0, 0};
	s.UnitCreated(20, PERSONAL_BUBBLE);
	w.shots[10] = {100, 10, 0, 0};
	b.Created(s, 10, 7, 1, SHOT, w, w);
	w.shots[10].x = 10;
	b.Crossing(s, 2, w, w);
	KT1_CHECK(w.deleted.empty() && b.flying.count(10) != 0 && s.Find(20)->health == 210);
	const float p[3] = {30, 10, 0};
	b.Exploded(s, SHELL, p, 7, 1, NONE, 3, w);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {21, NONE, SHELL, NONE, 7}, 80, 4, stopped, w, w), 80.0f);
	KT1_CHECK(!stopped && s.Find(20)->health == 210);
}

KT1_CASE("SHD-PB-GEOM", "CMB-011 variant: personal_bubble kind, its sphere about pos+height, and no spill into it") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[20] = {0, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(20, PERSONAL_BUBBLE);
	KT1_CHECK(KindOf("personal_bubble") == Kind::PersonalBubble);
	KT1_CHECK(Inside(s, 20, 0, 10, 0, w) && !Inside(s, 20, 26, 10, 0, w));
	s.defs[BUBBLE].spill = 0.5f;
	KT1_CHECK_EQ(Hit(s, 5, 100, "kinetic", true, 3, 1, w), 0.0f);
	KT1_CHECK(s.Find(5)->health == 900 && s.Find(20)->health == 210);
}

KT1_CASE("SHD-TRANSPORT", "CMB-012 R1: a Transport shield up spares the carrier and its cargo; down (off, drained) both take the hit again") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	s.defs[TRANSPORT].max = 1000;
	ShieldBook b = Book();
	Field w;
	w.units[6] = {20, 0, 0, 0};
	w.units[8] = {500, 0, 0, 0};
	s.UnitCreated(8, TRANSPORT);
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {8, NONE, SHOT, NONE, 7}, 25, 1, stopped, w, w), 0.0f);   // the carrier itself
	KT1_CHECK(stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 8, SHOT, NONE, 7}, 25, 1, stopped, w, w), 0.0f);      // its cargo
	KT1_CHECK(stopped);
	Down(s, *s.Find(8), 2, Reason::Drained);   // the original's DamageDrained/EnergyDrained state
	KT1_CHECK_EQ(b.PreDamaged(s, {8, NONE, SHOT, NONE, 7}, 25, 2, stopped, w, w), 25.0f);
	KT1_CHECK(!stopped);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 8, SHOT, NONE, 7}, 25, 2, stopped, w, w), 25.0f);
	KT1_CHECK(!stopped);
}

KT1_CASE("SHD-TRANSPORT-HEALTH", "shield-transport-health: a hit on the carrier or its cargo drains the transport shield; at 0 it collapses and the next hit lands") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[6] = {20, 0, 0, 0};
	w.units[8] = {500, 0, 0, 0};
	s.UnitCreated(8, TRANSPORT);   // max 50
	bool stopped = false;
	KT1_CHECK_EQ(b.PreDamaged(s, {8, NONE, SHOT, NONE, 7}, 30, 1, stopped, w, w), 0.0f);
	KT1_CHECK(stopped && s.Find(8)->health == 20 && s.Find(8)->up);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 8, SHOT, NONE, 7}, 30, 1, stopped, w, w), 0.0f);   // the cargo's hit takes the rest
	KT1_CHECK(stopped && !s.Find(8)->up && s.Find(8)->collapsed);
	KT1_CHECK_EQ(b.PreDamaged(s, {6, 8, SHOT, NONE, 7}, 30, 2, stopped, w, w), 30.0f);
	KT1_CHECK(!stopped);
}

KT1_CASE("SHD-SAVE-SPHERE", "DS-000104: a loaded game names the units saved with their personal bubble's sphere as hit area: up ones only") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(20, PERSONAL_BUBBLE);
	s.UnitCreated(21, PERSONAL_BUBBLE);
	s.UnitCreated(22, PERSONAL);
	Down(s, *s.Find(21), 3, Reason::Off);
	const std::string bytes = Bytes(s, b);
	ShieldState s2 = Make();
	ShieldBook b2 = Book();
	KT1_CHECK(Loads(bytes, s2, b2));
	KT1_CHECK(SphereWearers(s2) == std::vector<int32_t>{20});
}

KT1_CASE("SHD-SAVE-SHOWN", "DS-000188: after a load every shield, up or down, is sent to the drawing again, once") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	const auto sent = [](ShieldState& s, int32_t f) {
		s.notes.clear();
		for (Shield& x : s.shields) SendState(s, x, f);
		return std::count_if(s.notes.begin(), s.notes.end(), [](const Note& n) { return n.kind == NoteKind::MsgState; });
	};
	ShieldState s = Make();
	ShieldBook b = Book();
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(6, BUBBLE);
	Down(s, *s.Find(6), 3, Reason::Off);
	KT1_CHECK(sent(s, 100) == 2);
	KT1_CHECK(sent(s, 110) == 0);          // nothing changed: nothing sent
	const std::string bytes = Bytes(s, b);
	ShieldState s2 = Make();
	ShieldBook b2 = Book();
	KT1_CHECK(Loads(bytes, s2, b2));
	Reannounce(s2);
	KT1_CHECK(sent(s2, 111) == 2);
	KT1_CHECK(s2.notes.size() == 2 && s2.notes[0].unit == 5 && s2.notes[0].direct && s2.notes[0].amount == 1 && !s2.notes[1].direct);
	KT1_CHECK(sent(s2, 120) == 0);
}

KT1_CASE("SHD-SEND-CAP", "DS-000188: shields over a step's message cap are sent on the next steps, not dropped") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	for (int32_t id = 1; id <= 70; ++id) s.UnitCreated(id, BUBBLE);
	s.notes.clear();
	const auto sent = [&](int32_t f) {
		const size_t before = s.notes.size();
		for (Shield& x : s.shields) SendState(s, x, f);
		return s.notes.size() - before;
	};
	KT1_CHECK(sent(100) == 60 && sent(101) == 10 && sent(110) == 0);
}

KT1_CASE("SHD-SAVE", "shields, flights and blasts come back; other defs, ids past the limit and a cut chunk are refused") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	ShieldState s = Make();
	ShieldBook b = Book();
	Field w;
	w.units[5] = {0, 0, 0, 0};
	w.units[6] = {90, 0, 0, 0};
	s.UnitCreated(5, BUBBLE);
	s.UnitCreated(9, PERSONAL);
	s.values.decayOverride = 6;
	w.shots[10] = {150, 0, 0, 0};
	b.Created(s, 10, 7, 1, SHELL, w, w);
	const float p[3] = {110, 0, 0};
	b.Exploded(s, SHELL, p, 7, 1, NONE, 10, w);
	b.NewBlast(s, {BlastKey::Called, ++b.blastSeq, 0, 0}, p, 30, 10, "ordinary", 1, NONE, 10, w);
	const std::string bytes = Bytes(s, b);
	ShieldState s2 = Make();
	ShieldBook b2 = Book();
	KT1_CHECK(Loads(bytes, s2, b2) && Bytes(s2, b2) == bytes);
	KT1_CHECK(s2.shields.size() == 2 && b2.flying.size() == 1 && b2.blasts.size() == 2 && b2.byShooter.size() == 1 && b2.blastSeq == 1);
	ShieldState other = Make();
	other.hasDef[PERSONAL] = false;
	KT1_CHECK(!Loads(bytes, other, b2));
	KT1::Core::Registry::Reader few(bytes);
	ShieldState s3 = Make();
	KT1_CHECK(!LoadShields(s3, b2, 9, few));
	for (size_t cut = 0; cut < bytes.size(); ++cut) {
		ShieldState x = Make();
		ShieldBook bx = Book();
		KT1_CHECK(!Loads(bytes.substr(0, cut), x, bx));
	}
}

KT1_CASE("SHD-D18-OC-BLAST", "D18: the overcharge blast a rule asks for takes commandDamage (400) off a commander's shield, never the shot's own damage") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	for (const bool command: {true, false}) {
		ShieldState s = Make();
		s.defs[BUBBLE].structure = false;
		s.defs[BUBBLE].command = command;
		ShieldBook b = Book();
		Field w;
		w.units[5] = {0, 0, 0, 0};
		s.UnitCreated(5, BUBBLE);
		const float p[3] = {150, 0, 0};
		// PARITY:D18 the four commanders' OverCharge weapon: commandDamage 400, structureDamage 800
		b.NewBlast(s, {BlastKey::Called, 1, 0, 0}, p, 80, 900, "overcharge", 1, 9, 40, w, NONE, 800, 400);
		KT1_CHECK_EQ(s.Find(5)->health, command ? 600.0f : 100.0f);   // any other mobile unit's shield: the shot's 900
	}
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage fragmentation and cluster visuals (07-016), engine-free. Fixture values are the task's own
// (+~1% on the originals), not the pack's.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/DamageSave.h"
#include "Game/KT1/Core/Damage/DamageState.h"
#include "Game/KT1/Draw/ShotFollower/ShotPieces.h"

#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace KT1::Core::Damage;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t FRAG = 0, CLUSTER = 1, CHILD = 2;   // weapon defs

struct FakeWorld : World {
	std::map<int32_t, int32_t> unitTeam;
	std::map<int32_t, std::array<float, 3>> proPos;
	std::map<int32_t, std::array<float, 3>> proVel;
	float ground = 0;
	float random = 0.5f;
	int32_t nextId = 100;
	DamageState* state = nullptr;
	const DamageDefs* defs = nullptr;
	struct Spawn { int32_t id, wd, owner, team; float pos[3]; float vel[3]; float fall = 0; };
	std::vector<Spawn> spawned;
	std::vector<int32_t> deleted;
	int aims = 0;
	std::map<int32_t, int32_t> proTeam;
	struct Seen { int32_t team; float x, z, r, s; };
	std::vector<Seen> sights;
	std::vector<std::array<float, 3>> flashes;
	void SplitEffect(int32_t, const float (&p)[3]) override { flashes.push_back({p[0], p[1], p[2]}); }
	std::vector<int32_t> pieces;
	void SplitPiece(int32_t id) override { pieces.push_back(id); }

	int32_t ProjectileTeam(int32_t p) override { const auto it = proTeam.find(p); return it != proTeam.end() ? it->second : NONE; }
	void LeaveSight(int32_t team, float x, float z, float r, float s) override { sights.push_back({team, x, z, r, s}); }
	bool ValidUnit(int32_t u) override { return unitTeam.count(u) != 0; }
	bool DeadUnit(int32_t) override { return false; }
	int32_t UnitTeam(int32_t u) override { return unitTeam.count(u) ? unitTeam[u] : NONE; }
	bool Allied(int32_t a, int32_t b) override { return a == b; }
	bool Truce(int32_t, int32_t) override { return false; }
	bool Health(int32_t, float&, float&) override { return false; }
	bool Position(int32_t, float (&)[3]) override { return false; }
	void UnitsInSphere(const float (&)[3], float, std::vector<int32_t>&) override {}
	void UnitsInCylinder(float, float, float, std::vector<int32_t>&) override {}
	void AddDamage(int32_t, float, int32_t, int32_t) override {}
	void ClearBlocking(int32_t) override {}
	void Show(const DotTick&) override {}
	void HitEffect(int32_t, const float (&)[3], KT1::Core::Projectiles::HitEnd) override {}
	bool ProjectilePosition(int32_t p, float (&out)[3]) override {
		auto it = proPos.find(p);
		if (it == proPos.end()) return false;
		for (int i = 0; i < 3; ++i) out[i] = it->second[i];
		return true;
	}
	void ProjectileVelocity(int32_t p, float (&v)[3]) override {
		auto it = proVel.find(p);
		const std::array<float, 3> dflt = {1, -1, 0};
		const auto& s = it != proVel.end() ? it->second : dflt;
		for (int i = 0; i < 3; ++i) v[i] = s[i];
	}
	ProjectileAim Aim(int32_t) override { return {}; }
	int32_t SpawnChild(int32_t wd, const float (&pos)[3], const float (&vel)[3], int32_t owner, int32_t team) override {
		const int32_t id = nextId++;
		Spawn s;
		s.id = id; s.wd = wd; s.owner = owner; s.team = team;
		for (int i = 0; i < 3; ++i) { s.pos[i] = pos[i]; s.vel[i] = vel[i]; }
		spawned.push_back(s);
		proPos[id] = {pos[0], pos[1], pos[2]};
		if (state && defs) ProjectileCreated(*state, *defs, id, owner, wd);   // the engine calls ProjectileCreated inside the spawn
		return id;
	}
	void SetAim(int32_t, const ProjectileAim&) override { aims += 1; }
	void FlyFree(int32_t id, const float (&v)[3], float fall) override {
		for (Spawn& s : spawned) if (s.id == id) { s.fall = fall; for (int i = 0; i < 3; ++i) s.vel[i] = v[i]; }
	}
	bool SetWeave(int32_t, float, int32_t) override { return true; }
	void DeleteProjectile(int32_t p) override { deleted.push_back(p); }
	void BurstProjectile(int32_t) override {}
	float GroundHeight(float, float) override { return ground; }
	float Random() override { return random; }
};

DamageDefs Defs() {
	DamageDefs d;
	d.weapons.resize(3);
	WeaponRules& frag = d.weapons[FRAG];
	frag.pattern = Pattern::Fragment;
	frag.fragCount = 6; frag.fragHeightMu = 45.45f; frag.fragRadiusMu = 7.07f; frag.fragChildSpeed = 12.12f;
	frag.frag2Count = 6; frag.frag2HeightMu = 24.24f; frag.frag2RadiusMu = 4.04f; frag.frag2ChildSpeed = 34.34f;
	WeaponRules& cluster = d.weapons[CLUSTER];
	cluster.pattern = Pattern::ClusterVisual;
	cluster.clusterCount = 7;
	cluster.clusterChildWeapon = CHILD;
	d.units.resize(1);
	return d;
}

DamageParams Params() {
	return MakeParams(DamageConfig{}, 30);   // elmos_per_mu 8, 30 steps a second
}

bool Near(float a, float b) { return std::fabs(a - b) < 0.01f; }

} // namespace

KT1_CASE("FRAG-STAGE1", "a descending fragment shell just below its band spawns its ring once, as stage-1 parents, and is gone") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.unitTeam[1] = 0;
	const DamageParams p = Params();
	ProjectileCreated(s, d, 50, 1, FRAG);
	KT1_CHECK_EQ(static_cast<int>(s.parents.size()), 1);
	w.proPos[50] = {0, 400, 0};                                  // above the 45.45 MU band (363.6 elmos)
	w.proVel[50] = {10, -5, 0};
	RunSplits(s, d, p, 0, w);
	KT1_CHECK(w.spawned.empty());
	w.proPos[50] = {0, 300, 0};                                  // below the band, but ascending
	w.proVel[50] = {10, 5, 0};
	RunSplits(s, d, p, 1, w);
	KT1_CHECK(w.spawned.empty());
	w.proVel[50] = {10, -5, 0};                                  // below the band and descending
	RunSplits(s, d, p, 2, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 6);
	for (const auto& c : w.spawned) {
		KT1_CHECK_EQ(c.wd, FRAG);
		KT1_CHECK_EQ(c.pos[1], 300.0f);
		KT1_CHECK(c.pos[0] == 0 && c.pos[2] == 0);              // all from the shell's own place
		KT1_CHECK(Near(std::sqrt(c.vel[0] * c.vel[0] + c.vel[1] * c.vel[1] + c.vel[2] * c.vel[2]), 12.12f * 8.0f / 30.0f));
	}
	KT1_CHECK_EQ(static_cast<int>(w.deleted.size()), 1);
	KT1_CHECK_EQ(w.deleted[0], 50);
	KT1_CHECK_EQ(s.splits, 1);
	KT1_CHECK_EQ(static_cast<int>(s.parents.size()), 6);
	for (const SplitParent& par : s.parents) KT1_CHECK_EQ(par.stage, 1);
}

KT1_CASE("FRAG-LANDS", "slower pieces come down where the whole shell would, the others round the first") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.unitTeam[1] = 0;
	const DamageParams p = Params();
	const float height = 45.45f * 8.0f, g = 4.9f * 8.0f / 900.0f;
	ProjectileCreated(s, d, 50, 1, FRAG);
	w.proPos[50] = {0, height - 0.01f, 0};
	w.proVel[50] = {8, -16, 0};
	const float left = (std::sqrt(16.0f * 16.0f + 2 * g * height) - 16.0f) / g;   // steps, and 8 elmos on in each
	RunSplits(s, d, p, 0, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 6);
	for (size_t i = 0; i < w.spawned.size(); ++i) {
		const auto& c = w.spawned[i];
		KT1_CHECK(c.fall > 0 && c.fall < g);                      // slower down than the shell
		const float down = -c.vel[1];
		const float t = (std::sqrt(down * down + 2 * c.fall * height) - down) / c.fall;
		const float x = c.vel[0] * t, z = c.vel[2] * t;
		if (i == 0) KT1_CHECK(std::fabs(x - 8.0f * left) < 0.5f && std::fabs(z) < 0.01f);
		else KT1_CHECK(std::hypot(x - 8.0f * left, z) < 7.07f * 8.0f * 1.5f);
	}
}

KT1_CASE("FRAG-STAGE2", "a stage-1 child below the second band spawns terminals untracked; a save keeps its stage") {
	const DamageDefs d = Defs(); const DamageParams p = Params();
	DamageState s; s.Init(64);
	s.parents.push_back(SplitParent{50, FRAG, 1, 1});
	Writer wr;
	SaveDamage(s, wr);
	const std::string bytes = wr.Bytes();
	DamageState loaded; loaded.Init(64);
	Reader rd(bytes);
	KT1_CHECK(LoadDamage(loaded, rd, SaveLimits{64, 3, 1}));
	KT1_CHECK(rd.AtEnd());
	KT1_CHECK_EQ(static_cast<int>(loaded.parents.size()), 1);
	KT1_CHECK_EQ(loaded.parents[0].projectile, 50);
	KT1_CHECK_EQ(loaded.parents[0].stage, 1);
	FakeWorld w;
	w.state = &loaded; w.defs = &d;
	w.unitTeam[1] = 0;
	w.proPos[50] = {0, 100, 0};                                  // below the 24.24 MU band (193.92 elmos)
	w.proVel[50] = {0, -2, 10};
	RunSplits(loaded, d, p, 0, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 6);
	for (const auto& c : w.spawned) {
		KT1_CHECK_EQ(c.wd, FRAG);
		KT1_CHECK(c.pos[0] == 0 && c.pos[2] == 0);
		KT1_CHECK(Near(std::sqrt(c.vel[0] * c.vel[0] + c.vel[1] * c.vel[1] + c.vel[2] * c.vel[2]), 34.34f * 8.0f / 30.0f));
	}
	KT1_CHECK(loaded.parents.empty());                           // terminals untracked
	KT1_CHECK_EQ(static_cast<int>(w.deleted.size()), 1);
	KT1_CHECK_EQ(w.deleted[0], 50);
	KT1_CHECK_EQ(loaded.splits, 1);
}

// the light artillery shells, the originals' numbers with the fixture's own damage-free defs
DamageDefs LightDefs(bool centre) {
	DamageDefs d;
	d.weapons.resize(1);
	WeaponRules& w = d.weapons[FRAG];
	w.pattern = Pattern::Fragment;
	w.fragCount = 5; w.fragHeightMu = 3; w.fragChildSpeed = 6; w.fragSideMu = 5; w.fragAngleVary = 0.35f;
	w.fragSightMu = 4; w.fragSightS = 5;
	if (!centre) { w.fragCentre = false; w.fragChildSpeed = 18; w.fragSideMu = 1.5f; w.fragAngleStep = 0.796f; w.fragAngleVary = 0.8f; w.fragSightMu = 0; }
	d.units.resize(1);
	return d;
}

KT1_CASE("FRAG-PIECE-MARK", "a piece stays marked while it flies; a later shot with its id is none") {
	KT1::Shots::PieceMarks m;
	m.Made(9);
	KT1_CHECK(m.Take(9, true) && m.Take(9, false) && m.Take(9, false));
	KT1_CHECK(!m.Take(9, true));                                  // the id again, on another shot
	KT1_CHECK(!m.Take(3, true) && !m.Take(-1, true));
	m.Made(200);
	KT1_CHECK(m.Take(200, false));                                // first sight came a step late
}

KT1_CASE("FRAG-PIECE-MARK-CLEAR", "a new match forgets the marks: neither a flying piece's id nor one never drawn makes its shot a piece") {
	KT1::Shots::PieceMarks m;
	m.Made(9);
	KT1_CHECK(m.Take(9, true));
	m.Made(12);                                                   // made as the last match ended: never seen
	m.Clear();
	KT1_CHECK(!m.Take(9, false) && !m.Take(12, true));
	m.Made(12);
	KT1_CHECK(m.Take(12, true));                                  // and it marks again
}

KT1_CASE("FRAG-LIGHT-SPLIT", "a light shell splits once below 3 map units: one piece on its way, four round it, all as fast, under full gravity; the split leaves sight to its army") {
	DamageState s; s.Init(64); const DamageDefs d = LightDefs(true); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.proTeam[50] = 7;                                            // its shooter (unit 1) is dead: the shell keeps its army
	const DamageParams p = Params();
	ProjectileCreated(s, d, 50, 1, FRAG);
	w.proPos[50] = {80, 25, 40};
	w.proVel[50] = {2, -3, 0};
	RunSplits(s, d, p, 0, w);
	KT1_CHECK(w.spawned.empty() && w.sights.empty());             // 24 elmos are 3 map units
	w.proPos[50] = {80, 23, 40};
	RunSplits(s, d, p, 1, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 5);
	const float speed = 6.0f * 8.0f / 30.0f, side = 5.0f * 8.0f / 30.0f;
	float sumX = 0, sumZ = 0;
	for (size_t i = 0; i < w.spawned.size(); ++i) {
		const auto& c = w.spawned[i];
		KT1_CHECK_EQ(c.team, 7);
		KT1_CHECK(c.pos[0] == 80 && c.pos[1] == 23 && c.pos[2] == 40);
		KT1_CHECK(Near(std::sqrt(c.vel[0] * c.vel[0] + c.vel[1] * c.vel[1] + c.vel[2] * c.vel[2]), speed));
		KT1_CHECK(std::fabs(c.fall - 4.9f * 8.0f / 900.0f) < 1e-5f);
		const float k = -3.0f / c.vel[1];                         // back to the shell's own fall: what was pushed on
		const float x = c.vel[0] * k - 2.0f, z = c.vel[2] * k;
		KT1_CHECK(std::fabs(std::hypot(x, z) - (i == 0 ? 0.0f : side)) < 0.001f);
		sumX += x; sumZ += z;
	}
	KT1_CHECK(std::hypot(sumX, sumZ) < 0.001f);                   // the four stand evenly round (the draw is the middle one)
	KT1_CHECK_EQ(static_cast<int>(w.sights.size()), 1);
	KT1_CHECK(w.sights[0].team == 7 && w.sights[0].x == 80 && w.sights[0].z == 40 && w.sights[0].r == 4 && w.sights[0].s == 5);
	KT1_CHECK(w.flashes.size() == 1 && w.flashes[0][0] == 80 && w.flashes[0][1] == 23 && w.flashes[0][2] == 40);   // the flash where it burst
	KT1_CHECK_EQ(static_cast<int>(w.deleted.size()), 1);
	KT1_CHECK(s.parents.empty());                                 // no piece splits again
	KT1_CHECK(w.pieces.size() == 5 && w.pieces[0] == w.spawned[0].id && w.pieces[4] == w.spawned[4].id);   // each piece named, for its own look
	for (const auto& c : std::vector<FakeWorld::Spawn>(w.spawned)) {
		w.proVel[c.id] = {0, -1, 0};
		FragmentImpact(s, d, p, c.id, c.pos, w);
	}
	RunSplits(s, d, p, 2, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 5);
	KT1_CHECK_EQ(s.splits, 1);
}

KT1_CASE("FRAG-LIGHT-NO-CENTRE", "the other light shell: all five pieces go to the side, at their own angle apart, and leave no sight") {
	DamageState s; s.Init(64); const DamageDefs d = LightDefs(false); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.unitTeam[1] = 2;
	ProjectileCreated(s, d, 50, 1, FRAG);
	w.proPos[50] = {0, 10, 0};
	w.proVel[50] = {0, -3, 0};
	RunSplits(s, d, Params(), 0, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 5);
	for (size_t i = 0; i < w.spawned.size(); ++i) {
		const auto& c = w.spawned[i];
		KT1_CHECK_EQ(c.team, 2);
		const float k = -3.0f / c.vel[1], a = 0.796f * (0.5f + static_cast<float>(i));
		KT1_CHECK(std::fabs(c.vel[0] * k - 0.4f * std::sin(a)) < 0.001f);   // 1.5 MU/s are 0.4 elmos a step
		KT1_CHECK(std::fabs(c.vel[2] * k - 0.4f * std::cos(a)) < 0.001f);
	}
	KT1_CHECK(w.sights.empty());
}

KT1_CASE("FRAG-LIGHT-STRIKE", "a light shell that strikes something higher up splits there: the hit is one piece, four more follow from a step back; a heavy shell does not") {
	DamageState s; s.Init(64); const DamageDefs d = LightDefs(true); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.proTeam[50] = 3;
	ProjectileCreated(s, d, 50, 1, FRAG);
	w.proVel[50] = {2, -3, 0};
	const float at[3] = {80, 100, 40};
	FragmentImpact(s, d, Params(), 50, at, w);
	FragmentImpact(s, d, Params(), 50, at, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 4);
	for (const auto& c : w.spawned) KT1_CHECK(c.pos[0] == 78 && c.pos[1] == 103 && c.pos[2] == 40);
	KT1_CHECK_EQ(static_cast<int>(w.sights.size()), 1);
	KT1_CHECK(w.deleted.empty());                                 // the engine ends the shell itself
	DamageState s2; s2.Init(64); const DamageDefs heavy = Defs(); FakeWorld w2;
	w2.state = &s2; w2.defs = &heavy;
	ProjectileCreated(s2, heavy, 60, 1, FRAG);
	FragmentImpact(s2, heavy, Params(), 60, at, w2);
	KT1_CHECK(w2.spawned.empty());
}

KT1_CASE("CLUSTER-ONCE", "a cluster bomb's first impact spawns its seven visual children once, upward, in the pattern's directions") {
	DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
	w.state = &s; w.defs = &d;
	w.unitTeam[1] = 0;
	const DamageParams p = Params();
	ProjectileCreated(s, d, 60, 1, CLUSTER);
	KT1_CHECK_EQ(static_cast<int>(s.parents.size()), 1);
	const float at[3] = {0, 10, 0};
	ClusterExplosion(s, d, p, CLUSTER, at, 1, 60, w);
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 7);
	const int xs[7] = {0, 1, 0, 1, -1, -1, -1};                   // the signs at Random() = 0.5 ...
	const int zs[7] = {1, 1, -1, 0, -1, 0, 1};
	for (size_t i = 0; i < w.spawned.size() && i < 7; ++i) {
		const auto& c = w.spawned[i];
		KT1_CHECK_EQ(c.wd, CHILD);
		KT1_CHECK_EQ(c.owner, 1);
		KT1_CHECK_EQ(c.pos[1], 11.0f);                           // clear of the surface the bomb lies on
		KT1_CHECK(c.vel[1] > 0);
		KT1_CHECK(Near(c.vel[1], 2.0f * 1.01f * 8.0f / 30.0f));   // the y ranges' midpoint, +1%, in elmos a step
		if (xs[i] == 0) KT1_CHECK(std::fabs(c.vel[0]) < 1e-6f); else KT1_CHECK((c.vel[0] > 0) == (xs[i] > 0));
		if (zs[i] == 0) KT1_CHECK(std::fabs(c.vel[2]) < 1e-6f); else KT1_CHECK((c.vel[2] > 0) == (zs[i] > 0));
	}
	KT1_CHECK(s.parents.empty());
	KT1_CHECK(w.deleted.empty());
	KT1_CHECK_EQ(w.aims, 0);
	ClusterExplosion(s, d, p, CLUSTER, at, 1, 60, w);            // the same projectile again: nothing new
	KT1_CHECK_EQ(static_cast<int>(w.spawned.size()), 7);
}

KT1_CASE("FRAG-CLUSTER-IMPACT-TYPES", "the visual bomblets come on every impact but one in open air, and the first impact counts") {
	using KT1::Core::Projectiles::EndCause;
	using KT1::Core::Projectiles::HitEnd;
	using KT1::Core::Projectiles::Struck;
	struct Impact { HitEnd end; float y; size_t thrown; };
	const Impact impacts[] = {
		{{Struck::Nothing, EndCause::InPlace}, 10, 0},       // Air
		{{Struck::Nothing, EndCause::InPlace}, -10, 7},      // Underwater
		{{Struck::Nothing, EndCause::Surface}, 0, 7},        // Terrain, Water
		{{Struck::AirUnit, EndCause::Struck}, 80, 7},        // UnitAir
		{{Struck::GroundUnit, EndCause::Struck}, 10, 7},     // Unit
		{{Struck::Feature, EndCause::Struck}, 10, 7},        // Prop
		{{Struck::Shield, EndCause::Struck}, 40, 7},         // Shield
		{{Struck::Shot, EndCause::Struck}, 40, 7},           // Projectile
		{{}, 10, 7},                                         // nothing told: not known to be in the air
	};
	for (const Impact& c : impacts) {
		DamageState s; s.Init(64); const DamageDefs d = Defs(); FakeWorld w;
		w.state = &s; w.defs = &d;
		w.unitTeam[1] = 2;
		ProjectileCreated(s, d, 60, 1, CLUSTER);
		const float at[3] = {0, c.y, 0};
		ClusterExplosion(s, d, Params(), CLUSTER, at, 1, 60, w, c.end);
		KT1_CHECK_EQ(w.spawned.size(), c.thrown);
		ClusterExplosion(s, d, Params(), CLUSTER, at, 1, 60, w, {Struck::Nothing, EndCause::Surface});
		KT1_CHECK_EQ(w.spawned.size(), c.thrown);
	}
}

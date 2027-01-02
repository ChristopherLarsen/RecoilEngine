/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free tests of the decal logic (Lua-free D16): Draw/Decals against gfx_scorch.lua, gfx_terrain_decals.lua,
// decal_cutoff.lua and gfx_tracks.lua, at 30 and 10 steps per second where a period is involved.

#include "../KT1Test.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/Decals/DecalRequest.h"
#include "Game/KT1/Draw/Decals/Dressing.h"
#include "Game/KT1/Draw/Decals/ScorchBox.h"
#include "Game/KT1/Draw/Decals/ScorchTextures.h"
#include "Game/KT1/Draw/Decals/TrackMarks.h"
#include "Game/KT1/Draw/Decals/StructurePlate.h"
#include "Game/KT1/Test/TestIdent.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::FxDecals;
using KT1::Core::Rate;
using KT1::Core::Fx::Locomotion;
using KT1::Core::Fx::Scorch;
using KT1::Core::Fx::ScorchSource;
using KT1::Core::Fx::UnitDefFx;
using KT1::Core::Fx::WeaponFx;

namespace {
bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

float Flat(void*, float x, float) { return x < 500.0f ? 1.0f : 10.0f; }     // a wet strip along the west edge

int Count(const DecalOutput& out, DecalOp op) {
	int n = 0;
	for (const DecalRequest& r : out.requests) n += r.op == op ? 1 : 0;
	return n;
}

struct ScorchRig {
	ScorchConfig config;
	ScorchState state;
	DecalOutput out;
	MarkWorld world{nullptr, &Flat, 4096.0f, 4096.0f};
	ScorchRig() {
		state.tiers = {{40.0f, false, 100.0f, 4.0f}, {60.0f, true}, {20.0f, false, 50.0f, 2.0f}};     // damage, radius in map units
		state.parityWeapon = {0, 0, 0};
		state.textures = {"mainscar_1", "mainscar_2"};
	}
	void Hit(int def, float x, float z, int step, float y = 10.0f, ScorchSource source = ScorchSource::Explosion,
		bool criteria = false, bool onGroundUnit = false) {
		Scorch e;
		e.onGroundUnit = onGroundUnit;
		e.weaponDef = def;
		e.pos = {x, y, z};
		e.source = source;
		e.size = source == ScorchSource::Parity ? 400.0f : 0.0f;
		OnScorch(state, config, e, criteria, step, static_cast<float>(step), world, out);
	}
};
} // namespace

// bug-building-plate (owner 2026-12-19, b2551a0fcd): a pad is plain tarmac as the original's, near opaque inside, fading
// over a soft rounded-square rim, with a flat normal, so pads side by side merge as one slab
KT1_CASE("DEC-PLATE", "faction pads are plain slabs with soft rims, a flat normal and an independent relief cut") {
	KT1_CHECK(Near(Plate::ReliefCut(1125.0f), 337.5f));
	KT1_CHECK(Plate::ReliefCut(0.0f) == 0.0f);
	KT1_CHECK(Plate::Name(Is("T1-BLD-PGEN").race) != Plate::Name(Is("T1-BLD-PGEN", Race::Hadean).race));
	KT1_CHECK(Plate::Name(Race::None) == Plate::Name(Is("T1-BLD-PGEN").race));
	for (char side: Plate::FACTIONS) {
		KT1_CHECK(Plate::Sample(side, 0, 0, false)[3] == 0);
		KT1_CHECK(Plate::Sample(side, 64, 64, false)[3] > 0);
		const auto centre = Plate::Sample(side, 64, 64, false);
		const auto rim = Plate::Sample(side, 6, 64, false);
		KT1_CHECK(rim[3] < centre[3]);                                   // the rim fades out
		const auto left = Plate::Sample(side, 8, 64, true);
		const auto right = Plate::Sample(side, 119, 64, true);
		KT1_CHECK(left[0] == 128 && left[1] == 128 && left[2] == 255 && left == right);   // flat normal, no raised rim
	}
}

KT1_CASE("DEC-TIER", "scorch tiers by area and damage as gfx_scorch.lua") {
	const ScorchConfig c;
	WeaponFx w;
	w.damageAreaOfEffect = 64.0f;
	KT1_CHECK(Near(TierOf(c, w, false).size, 83.2f));
	w.damageAreaOfEffect = 16.0f;
	w.damage = 100.0f;
	KT1_CHECK(Near(TierOf(c, w, false).size, 30.0f));
	w.damage = 10.0f;
	KT1_CHECK(Near(TierOf(c, w, false).size, 20.8f));
	w.damageAreaOfEffect = 8.0f;
	KT1_CHECK(Near(TierOf(c, w, false).size, 18.0f));
	w.damage = 300.0f;
	KT1_CHECK(Near(TierOf(c, w, true).size, 72.0f) && TierOf(c, w, true).death);
	w.damageAreaOfEffect = 400.0f;
	KT1_CHECK(Near(TierOf(c, w, true).size, 150.0f));
	KT1_CHECK(Near(TierOf(c, w, false).radiusMu, 50.0f) && Near(TierOf(c, w, false).damage, 300.0f));     // elmos / 8
}

KT1_CASE("DEC-SCORCH", "marks on dry ground only; a step makes its share") {
	ScorchRig rig;
	rig.Hit(0, 1000.0f, 1000.0f, 1);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Create), 1);
	const DecalRequest& r = rig.out.requests[0];
	KT1_CHECK(r.halfX >= 12.0f && r.halfX <= 15.2f && Near(r.alpha, 1.0f) && r.texture[0] != 0);     // a = 4: 4 x 0.75..0.95 mu
	rig.Hit(0, 100.0f, 1000.0f, 1);               // water
	rig.Hit(0, 2000.0f, 1000.0f, 1, 100.0f);      // an air burst
	rig.Hit(0, 4080.0f, 1000.0f, 1);              // the map edge
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 1);
	for (int i = 0; i < 6; ++i) rig.Hit(2, 1000.0f + 100.0f * static_cast<float>(i), 2000.0f, 2);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 5);     // 4 a step at scale 1
	rig.Hit(1, 3000.0f, 3000.0f, 3, 10.0f, ScorchSource::Explosion, true);     // the criteria effects own death marks
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 5);
	rig.Hit(1, 3000.0f, 3000.0f, 3, 10.0f, ScorchSource::Death);
	KT1_CHECK(Near(rig.out.requests.back().halfX, 60.0f) && Near(rig.out.requests.back().alpha, 0.92f));
	KT1_CHECK(rig.state.marks.back().life >= 200.0f && rig.state.marks.back().life <= 350.0f);
}

// RND-006-E: the generic scorch's size, cut-off and lifetime follow [impact_scorch] with one draw u; the heavier impact's mark is
// larger, reaches farther and lives longer. Radius 2 map units; damage 50 (a = 1) and 400 (a = 2).
KT1_CASE("DEC-RND006-E", "the generic scorch: size, cut-off and life by damage and radius") {
	for (const float damage : {50.0f, 400.0f}) {
		ScorchRig rig;
		rig.state.tiers = {{20.0f, false, damage, 2.0f}};
		rig.Hit(0, 1000.0f, 1000.0f, 1);     // the first impact: no last position, made
		KT1_CHECK_EQ(Count(rig.out, DecalOp::Create), 1);
		const DecalRequest& r = rig.out.requests[0];
		const float a = std::min(1.0f, damage / 100.0f) * 2.0f;
		const float size = r.halfX * 2.0f / 8.0f;     // map units, the full side
		const float u = (size / a - 0.75f) / 0.2f;
		KT1_CHECK_MSG(u >= 0.0f && u < 1.0f, "u " + std::to_string(u));
		KT1_CHECK(Near(r.cutoff, (10.0f + 30.0f * a * (1.0f + u)) * 8.0f, 0.05f));
		KT1_CHECK(Near(r.lifeS, 8.0f + 8.0f * a * (1.0f + u), 0.01f) && Near(rig.state.marks[0].life, r.lifeS));
		KT1_CHECK(r.cutoff >= (damage > 100.0f ? 70.0f : 40.0f) * 8.0f && r.cutoff <= (damage > 100.0f ? 130.0f : 70.0f) * 8.0f);
	}
}

// made_when: within the shared last position's reach only the one-in-ten draw makes a mark; farther, every impact does
KT1_CASE("DEC-IMPACT-GATE", "the generic scorch is made by the draw near the last effects, always farther") {
	ScorchRig rig;
	rig.state.tiers = {{20.0f, false, 100.0f, 2.0f}};
	for (int i = 0; i < 400; ++i) rig.Hit(0, 1000.0f, 1000.0f, i);     // one spot, one hit a step
	const int near = static_cast<int>(rig.state.stats.created);
	KT1_CHECK_MSG(near >= 1 + 20 && near <= 1 + 70, "near " + std::to_string(near));     // the first, then about 40
	ScorchRig far;
	far.state.tiers = rig.state.tiers;
	for (int i = 0; i < 20; ++i) far.Hit(0, 1000.0f + 20.0f * static_cast<float>(i), 1000.0f, i);     // 2.5 mu apart: 6.25 > 2
	KT1_CHECK_EQ(static_cast<int>(far.state.stats.created), 20);
	ScorchRig none;
	none.state.tiers = {{20.0f, false, 100.0f, 0.0f}};     // no damage radius: none
	none.Hit(0, 1000.0f, 1000.0f, 1);
	KT1_CHECK_EQ(static_cast<int>(none.state.stats.created), 0);
}

KT1_CASE("DEC-IMPACT-GATE-PLAIN", "the gate sets the squared distance against the plain radius") {
	ScorchRig rig;
	rig.config.impact_draw = 0.0f;     // no draw: only distance makes a mark
	rig.state.tiers = {{40.0f, false, 100.0f, 4.0f}};
	for (int i = 0; i < 10; ++i) rig.Hit(0, 1000.0f + 24.0f * static_cast<float>(i), 1000.0f, i);     // 3 mu apart: 9 > 4, under 16
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 10);
}

KT1_CASE("DEC-DEATH-CUT", "a death scorch's cut-off is 300 to 600 map units") {
	ScorchRig rig;
	for (int i = 0; i < 20; ++i) rig.Hit(1, 200.0f + 150.0f * static_cast<float>(i), 1000.0f, i * 100);
	KT1_CHECK(!rig.state.marks.empty());
	for (const auto& m : rig.state.marks)
		KT1_CHECK_MSG(m.cutoff >= 300.0f * 8.0f && m.cutoff <= 600.0f * 8.0f, std::to_string(m.cutoff));
}

// RND-006-D: an engine tread mark's cut-off and life by tier, [treads]
KT1_CASE("DEC-RND006-D", "tread cut-offs and lifetimes by tier") {
	const TrackConfig c;
	float cut = 0.0f, life = 0.0f;
	const struct { int tier; float cutMu, life; } rows[] = {{1, 120.0f, 1.0f}, {2, 140.0f, 1.0f}, {3, 160.0f, 1.0f}, {4, 200.0f, 4.0f},
		{5, 200.0f, 4.0f}, {0, 120.0f, 1.0f}};
	for (const auto& row : rows) {
		TreadCut(c, row.tier, cut, life);
		KT1_CHECK_MSG(Near(cut, row.cutMu * 8.0f) && Near(life, row.life), "tier " + std::to_string(row.tier));
	}
}

KT1_CASE("DEC-SCORCH-ALPHA", "an impact scorch is laid at full alpha, as the original") {
	KT1_CHECK(Near(ScorchConfig{}.weapon_alpha, 1.0f) && Near(ScorchConfig{}.parity_alpha, 1.0f));
}

KT1_CASE("DEC-OWNMARK", "a look's own mark is sized by it and silences the weapon's tier mark") {
	ScorchRig rig;
	rig.Hit(0, 1000.0f, 1000.0f, 1, 10.0f, ScorchSource::Parity);
	KT1_CHECK(Near(rig.out.requests[0].halfX, 150.0f) && Near(rig.out.requests[0].alpha, 1.0f));
	rig.Hit(0, 2000.0f, 2000.0f, 2);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 1);
	KT1_CHECK(DeathMark(rig.state, rig.config, 2000.0f, 2000.0f, 33.0f, 50.0f, 0.7f, 3.0f, rig.world, rig.out));
	KT1_CHECK(Near(rig.state.marks.back().life, 50.0f));
	// PARITY: a unit in the shallows is on the Land layer (faf-re unit/CUnitMotion.cpp:2129): x under 500 is the wet strip
	KT1_CHECK(DeathMark(rig.state, rig.config, 100.0f, 2000.0f, 33.0f, 50.0f, 0.7f, 3.0f, rig.world, rig.out));
	KT1_CHECK(Near(rig.out.requests.back().x, 100.0f));
}

KT1_CASE("DEC-OWNMARK-CUT", "a look's own mark takes the cut-off that comes with it, else one by its size") {
	for (const float cut : {0.0f, 2000.0f}) {     // PARITY: units/XRL0302/XRL0302_Script.lua:64: 250 map units
		ScorchRig rig;
		Scorch e;
		e.weaponDef = 0;
		e.pos = {1000.0f, 0.0f, 1000.0f};
		e.size = 44.0f;
		e.lifeS = 120.0f;
		e.cutoff = cut;
		e.source = ScorchSource::Parity;
		OnScorch(rig.state, rig.config, e, true, 1, 1.0f, rig.world, rig.out);
		KT1_CHECK_EQ(rig.out.requests.size(), size_t(1));
		KT1_CHECK_EQ(rig.out.requests[0].cutoff == 2000.0f, cut > 0.0f);
	}
}

KT1_CASE("DEC-SCRIPT-MARK", "a death script's crater: its own width and cut-off, on the sea floor too, for good and outside the cap") {
	ScorchRig rig;
	rig.config.cap = 3;
	rig.state.craters = {"fx_crater_meadow_1"};
	const auto Lay = [&rig](float x, float life, float now) {
		Scorch e;
		e.pos = {x, -30.0f, 1000.0f};
		e.size = 160.0f;                                         // PARITY: SCUDeath01 CreateDecal: 20 map units, cut off at 1200, duration 0
		e.cutoff = 9600.0f;
		e.lifeS = life;
		e.source = ScorchSource::Script;
		OnScorch(rig.state, rig.config, e, true, static_cast<int32_t>(now), now, rig.world, rig.out);
	};
	rig.Hit(2, 1000.0f, 1000.0f, 1);
	Lay(100.0f, -1.0f, 1.0f);                                    // x under 500: the wet strip
	KT1_CHECK_EQ(rig.out.requests.size(), size_t(2));
	const DecalRequest r = rig.out.requests.back();
	KT1_CHECK(r.kind == MarkKind::Crater && r.normalMap == 1 && std::string(r.texture) == "fx_crater_meadow_1");
	KT1_CHECK(r.halfX == 80.0f && r.halfZ == 80.0f && r.cutoff == 9600.0f && r.alpha == 1.0f);
	KT1_CHECK_EQ(r.lifeS, 0.0f);                                 // until removed
	const auto Kept = [&rig, &r] {
		for (const DecalRequest& q : rig.out.requests)
			if (q.op == DecalOp::Remove && q.handle == r.handle) return false;
		return rig.state.keeps == 1 && rig.state.marks[0].handle == r.handle && rig.state.marks[0].live;
	};
	for (int i = 1; i <= 10; ++i) rig.Hit(2, 1000.0f + 100.0f * static_cast<float>(i), 1000.0f, 1 + i);
	KT1_CHECK_EQ(rig.state.marks.size(), size_t(4));             // the cap's three, and the crater
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.dropped), 8);
	KT1_CHECK(Kept());
	ExpireScorch(rig.state, rig.config, 5000.0f, rig.out);
	KT1_CHECK_EQ(rig.state.marks.size(), size_t(1));             // the others' places pass, though it is the first
	KT1_CHECK(Kept());
	Lay(1500.0f, 30.0f, 5000.0f);                                // one with a life goes at its end
	KT1_CHECK_EQ(rig.state.marks.size(), size_t(2));
	ExpireScorch(rig.state, rig.config, 5031.0f, rig.out);
	KT1_CHECK(rig.state.marks.size() == 1 && Kept());
	for (int i = 0; i < 3; ++i) Lay(2000.0f, -1.0f, 5040.0f);
	KT1_CHECK(rig.state.keeps == 3 && rig.state.marks.size() == 3);     // their own cap: the oldest crater goes
	KT1_CHECK(rig.state.marks[0].handle != r.handle);
	rig.state.scale = 0.0f;                                      // the player's option is off
	Lay(2000.0f, -1.0f, 5041.0f);
	KT1_CHECK_EQ(static_cast<int>(rig.state.keeps), 3);
	ClearScorch(rig.state, rig.out);
	KT1_CHECK(rig.state.keeps == 0 && rig.state.marks.empty());
}

KT1_CASE("DEC-SCRIPT-SCORCH", "a strategic blast's burn takes a scorch texture where its crater takes a crater's; both stay") {
	ScorchRig rig;
	rig.state.craters = {"a_crater"};
	for (const ScorchSource source : {ScorchSource::ScriptScorch, ScorchSource::Script}) {
		Scorch e;
		e.pos = {1000.0f, 10.0f, 1000.0f};
		e.size = 480.0f;
		e.lifeS = -1.0f;
		e.cutoff = 9600.0f;
		e.source = source;
		OnScorch(rig.state, rig.config, e, true, 1, 1.0f, rig.world, rig.out);
		const DecalRequest r = rig.out.requests.back();
		const bool crater = std::string(r.texture) == "a_crater";
		KT1_CHECK(crater == (source == ScorchSource::Script));
		KT1_CHECK(r.halfX == 240.0f && r.cutoff == 9600.0f && r.lifeS == 0.0f);
	}
	KT1_CHECK_EQ(rig.state.keeps, 2u);
}

KT1_CASE("DEC-SCRIPT-MARK-PLAIN", "without crater textures it takes the biome's scorch; a later death mark beside it is its own") {
	ScorchRig rig;
	Scorch e;
	e.pos = {1000.0f, 10.0f, 1000.0f};
	e.size = 160.0f;
	e.lifeS = -1.0f;
	e.source = ScorchSource::Script;
	OnScorch(rig.state, rig.config, e, true, 1, 1.0f, rig.world, rig.out);
	KT1_CHECK(rig.out.requests[0].normalMap == 0 && std::string(rig.out.requests[0].texture).starts_with("mainscar_"));
	rig.Hit(1, 1001.0f, 1001.0f, 2);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.merged), 0);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 2);
	const std::vector<std::string> known = {"fx_crater_dunes_1", "fx_crater_dunes_2", "fx_crater_meadow_2"};
	KT1_CHECK(CraterTextures("dunes", known) == (std::vector<std::string>{"fx_crater_dunes_1", "fx_crater_dunes_2"}));
	KT1_CHECK(CraterTextures("", known) == std::vector<std::string>{"fx_crater_meadow_2"} && CraterTextures("swamp", known).empty());
}

KT1_CASE("DEC-REVEAL", "time spent out of sight counts toward decal lifetime") {
	ScorchRig rig;
	rig.config.fade_s = 4.0f;
	rig.world.hiddenSeconds = 8.0f;
	KT1_CHECK(DeathMark(rig.state, rig.config, 1000, 1000, 20, 10, 1, 30, rig.world, rig.out));
	KT1_CHECK(rig.out.requests.size() == 1 && Near(rig.out.requests.front().lifeS, 2.0f) && Near(rig.out.requests.front().alpha, 0.5f));
	ExpireScorch(rig.state, rig.config, 32, rig.out);
	KT1_CHECK(rig.state.marks.empty());
	rig.world.hiddenSeconds = 200.0f;
	rig.Hit(0, 1000, 1000, 250);
	KT1_CHECK(rig.state.marks.empty() && !rig.state.hasLast);
}

KT1_CASE("DEC-EXPIRE", "marks fade over their last seconds, go at their life, and the oldest go over the cap") {
	ScorchRig rig;
	rig.config.cap = 3;
	for (int i = 0; i < 4; ++i) rig.Hit(2, 1000.0f + 100.0f * static_cast<float>(i), 1000.0f, i);
	KT1_CHECK_EQ(static_cast<int>(rig.state.marks.size()), 3);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.dropped), 1);
	rig.state.marks[0].life = 100.0f;
	rig.state.marks[0].born = 0.0f;
	rig.out.requests.clear();
	ExpireScorch(rig.state, rig.config, 90.0f, rig.out);     // 10 of the 25 fade seconds left
	KT1_CHECK(Count(rig.out, DecalOp::Alpha) >= 1);
	KT1_CHECK(Near(rig.state.marks[0].alpha0, 1.0f));
	KT1_CHECK(Near(rig.state.marks[0].alpha, 0.4f));
	rig.out.requests.clear();
	ExpireScorch(rig.state, rig.config, 90.5f, rig.out);     // not yet again
	KT1_CHECK(rig.out.requests.empty());
	ExpireScorch(rig.state, rig.config, 101.0f, rig.out);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Remove), 1);
	rig.state.scale = 0.0f;
	ExpireScorch(rig.state, rig.config, 110.0f, rig.out);
	KT1_CHECK(rig.state.marks.empty() && rig.state.grid.empty());
}

namespace {
// land rising to the east of a shore at x = 1000
float Coast(void*, float x, float) { return x < 1000.0f ? -20.0f : (x - 1000.0f) * 0.05f + 0.6f; }
void Up(void*, float x, float, float (&n)[3]) {
	n[0] = x > 3000.0f ? 0.3f : 0.0f;
	n[1] = x > 3000.0f ? 0.95f : 1.0f;
	n[2] = 0.0f;
}
} // namespace

KT1_CASE("DEC-FOCUS", "20-008: first sight persists through fog, not across unrelated observers") {
	ScorchRig rig;
	const auto hidden = [](float, float) { return false; };
	const auto visible = [](float, float) { return true; };
	FocusScorch(rig.state, 0, visible, rig.out);
	KT1_CHECK(DeathMark(rig.state, rig.config, 1000, 1000, 60, 100, 0.5f, 0, rig.world, rig.out));
	rig.out.requests.clear();
	FocusScorch(rig.state, 0, hidden, rig.out);
	KT1_CHECK(rig.out.requests.empty());
	FocusScorch(rig.state, 1, hidden, rig.out);
	KT1_CHECK(rig.out.requests.size() == 1 && rig.out.requests.back().alpha == 0);
	rig.out.requests.clear();
	ExpireScorch(rig.state, rig.config, 90, rig.out);   // hidden fade must not reveal it
	KT1_CHECK(rig.out.requests.empty());
	FocusScorch(rig.state, 1, visible, rig.out);
	FocusScorch(rig.state, 1, hidden, rig.out);
	FocusScorch(rig.state, 0, hidden, rig.out);
	KT1_CHECK(rig.out.requests.size() == 1 && Near(rig.out.requests.back().alpha, 0.2f));
	FocusScorch(rig.state, -1, visible, rig.out);   // full view must not grant sight to another army
	FocusScorch(rig.state, 2, hidden, rig.out);
	KT1_CHECK(rig.out.requests.size() == 2 && rig.out.requests.back().alpha == 0);
}

KT1_CASE("DEC-SCAN", "20-011: long-lived marks cannot indefinitely prevent later marks expiring") {
	ScorchRig rig;
	rig.config.scan_max = 1;
	for (int i = 0; i < 3; ++i)
		DeathMark(rig.state, rig.config, 1000 + i * 100, 1000, 20, i == 2 ? 5 : 200, 1, 0, rig.world, rig.out);
	rig.out.requests.clear();
	for (int i = 0; i < 3; ++i) ExpireScorch(rig.state, rig.config, 10 + i, rig.out);
	KT1_CHECK(Count(rig.out, DecalOp::Remove) == 1 && rig.state.grid.size() == 2);
	KT1_CHECK(rig.state.marks.size() == 3 && !rig.state.marks[2].live);
}

KT1_CASE("DEC-MAP-NEAR", "05-004/20-007: grouped map decals use their near fade instead of a second far cut") {
	DressingConfig cfg;
	cfg.fade_fraction = 0.5f;
	DressingState state;
	DecalOutput out;
	DecalRequest r;
	r.alpha = 0.8f;
	r.nearCutoff = 100;
	r.cutoff = 20;
	const auto first = AddCutDecal(state, r, out, "ridge");
	KT1_CHECK(out.requests.size() == 1 && out.requests[0].cutoff == 0 && out.requests[0].alpha == 0);
	ApplyZoom(state, 75, 1, out, cfg);
	KT1_CHECK(out.requests.size() == 2 && Near(out.requests.back().alpha, 0.4f));
	ApplyZoom(state, 150, 1, out, cfg);
	KT1_CHECK(CutDecalDrawn(state, first).value_or(false) && Near(out.requests.back().alpha, 0.8f));
	r.nearCutoff = 0;
	const auto second = AddCutDecal(state, r, out, "ridge");
	const auto& group = state.groups.at("ridge");
	KT1_CHECK(group.size() == 2 && group[0] == first && group[1] == second);
	KT1_CHECK(!CutDecalDrawn(state, second).value_or(true));   // first far cut inserted past its threshold
	ApplyZoom(state, 0, 1, out, cfg);
	KT1_CHECK(!CutDecalDrawn(state, first).value_or(true) && CutDecalDrawn(state, second).value_or(false));
}

// TER-008 v8 G, I, K, L, P without a picture: the dev scene's decals (dev_ter008_decals.lua), the same cut list, the zoom given
KT1_CASE("DEC-TER008-CASES", "TER-008 v8 G, I, K, L, P: a decal goes at its own cut-off in map units, whatever its size") {
	constexpr float MU = 8.0f;     // PARITY: elmos in a map unit (TER-008 R11)
	DressingState state;
	DecalOutput out;
	const auto lay = [&](float size, float cutoff) {
		DecalRequest r;
		r.halfX = r.halfZ = size * 0.5f;
		r.cutoff = cutoff;
		r.alpha = 1.0f;
		return AddCutDecal(state, r, out);
	};
	const uint32_t fixture = lay(48.0f, 90.0f * MU), near80 = lay(48.0f, 80.0f * MU), far400 = lay(48.0f, 400.0f * MU);
	const uint32_t small = lay(24.0f, 200.0f * MU), large = lay(192.0f, 200.0f * MU), tiny = lay(2.0f, 1.0e6f);
	const auto drawn = [&](uint32_t handle, float zoom) {
		ApplyZoom(state, zoom, 1.0f, out);
		return CutDecalDrawn(state, handle).value();
	};
	KT1_CHECK(drawn(fixture, 710.0f) && !drawn(fixture, 730.0f));                                // G, I: 90 map units are 720 elmos
	KT1_CHECK(drawn(near80, 40.0f * MU) && !drawn(near80, 150.0f * MU));                         // K
	KT1_CHECK(drawn(far400, 40.0f * MU) && drawn(far400, 150.0f * MU));
	KT1_CHECK(drawn(small, 199.0f * MU) && drawn(large, 199.0f * MU));                           // L: two sizes, one parameter
	KT1_CHECK(!drawn(small, 201.0f * MU) && !drawn(large, 201.0f * MU));
	KT1_CHECK(drawn(tiny, 6000.0f));                                                             // P: the build has no size limit
}

KT1_CASE("DEC-CUTOFF", "cut-offs by quantile as decal_cutoff.lua") {
	DressingConfig c;
	c.map_unit = 8.0f;
	c.cutoffs = {{0.0f, 10.0f}, {0.5f, 40.0f}, {1.0f, 160.0f}};   // the test's own table
	KT1_CHECK(Near(CutoffElmos(c, 0.0f), 80.0f) && Near(CutoffElmos(c, 0.5f), 320.0f, 0.1f));
	KT1_CHECK(Near(CutoffElmos(c, 1.0f), 1280.0f, 0.5f));
	KT1_CHECK(Near(CutoffElmos(c, 0.25f), 160.0f, 0.1f));             // between rows: geometric
	KT1_CHECK(CutoffQuantile(0.0f, 0.0f, 8.0f) == 0.0f);
	const float q = CutoffQuantile(808.0f, 16.0f, 8.0f);
	KT1_CHECK(q >= 0.0f && q < 1.0f && q == CutoffQuantile(815.0f, 23.0f, 8.0f));
}

KT1_CASE("DEC-DRESS", "the same map lays the same decals, each where its kind's rule holds; zoom hides by cut-off") {
	DressingConfig c;
	DressingWorld world{nullptr, &Coast, &Up, 4096.0f, 4096.0f};
	DressingIn in;
	in.mapNameLength = 6;
	in.biome = 2;
	WichmannHill a, b;
	SeedDressing(a, in, world);
	SeedDressing(b, in, world);
	for (int i = 0; i < 100; ++i) {
		const float u = NextUnit(a);
		KT1_CHECK(u >= 0.0f && u < 1.0f && u == NextUnit(b));
	}
	KT1_CHECK_EQ(DressingCount(c, world, 1.0f), 576);       // 2197 a million, 512 units a side
	KT1_CHECK_EQ(DressingCount(c, world, 0.5f), 288);
	KT1_CHECK_EQ(DressingCount(c, world, 1.5f), 576);
	DressingState first, second;
	DecalOutput one, two;
	PlaceDressing(first, c, in, world, one);
	PlaceDressing(second, c, in, world, two);
	KT1_CHECK_EQ(static_cast<int>(first.created + first.dropped), 576);
	KT1_CHECK(first.created > 500 && one.requests.size() == two.requests.size());
	for (size_t i = 0; i < one.requests.size(); ++i) {
		const DecalRequest& r = one.requests[i];
		KT1_CHECK(r.x == two.requests[i].x && r.rotation == two.requests[i].rotation);
		KT1_CHECK(Coast(nullptr, r.x, r.z) > 0.0f && r.halfX > 0.0f && r.cutoff >= 400.0f);
		const int number = std::atoi(std::strchr(r.texture, '_') + 1);
		const int kind = (number - c.first_texture - (in.biome - 1) * c.per_biome - 1) / 2;
		KT1_CHECK(kind >= 0 && kind < static_cast<int>(DressingType::Count));
		const DressingTypeRow& row = c.types[static_cast<size_t>(kind)];
		float normal[3];
		Up(nullptr, r.x, r.z, normal);
		const float slope = 1.0f - normal[1];
		if (static_cast<DressingType>(kind) != DressingType::Shore)     // a shore mark moves inland after its rule held
			KT1_CHECK((row.slope_min <= 0.0f || slope > row.slope_min) && (row.slope_max >= 1.0f || slope < row.slope_max));
		if (static_cast<DressingType>(kind) == DressingType::Erosion)     // down the slope of the ground's normal
			KT1_CHECK(std::fabs(r.rotation - std::atan2(normal[0], normal[2])) <= c.erosion_turn + 0.001f);
	}
	for (int type = 0; type < static_cast<int>(DressingType::Count); ++type) KT1_CHECK(first.byType[type] > 0);
	KT1_CHECK(one.requests[0].texture[0] == 'm');
	DecalOutput zoom;
	ApplyZoom(first, 2000.0f, 0.9f, zoom);
	const size_t hidden = zoom.requests.size();
	KT1_CHECK(hidden > 0 && hidden < first.cuts.size() && zoom.requests[0].alpha == 0.0f);
	ApplyZoom(first, 2000.0f, 0.9f, zoom);
	KT1_CHECK_EQ(zoom.requests.size(), hidden);
	ApplyZoom(first, 0.0f, 0.9f, zoom);
	KT1_CHECK_EQ(zoom.requests.size(), hidden * 2);
	KT1_CHECK(Near(zoom.requests.back().alpha, 0.9f) && first.hidden == 0);
}

KT1_CASE("DEC-BUDGET", "track caps by option value and class by movement") {
	const TrackConfig c;
	const TrackBudget off = BudgetOf(c, 0.0f), low = BudgetOf(c, 0.5f), mid = BudgetOf(c, 1.5f), high = BudgetOf(c, 2.0f);
	KT1_CHECK(off.cap == 0 && off.perStep == 0 && off.thin);
	KT1_CHECK(low.cap == 2000 && low.perStep == 12 && low.nearest == 150 && low.thin && !low.downwash);
	KT1_CHECK(mid.cap == 7000 && mid.perStep == 52 && mid.nearest == 450 && Near(mid.printLife, 0.875f) && !mid.downwash);
	KT1_CHECK(high.cap == 10000 && high.perStep == 80 && high.nearest == -1 && high.downwash && !high.thin);
	UnitDefFx d;
	d.loco = Locomotion::Treads;
	KT1_CHECK(KindOf(d) == TrackKind::None);
	d.flags = KT1::Core::Fx::UnitDefFlag::TreadMarks;
	KT1_CHECK(KindOf(d) == TrackKind::Treads);
	d.loco = Locomotion::Legs;
	KT1_CHECK(KindOf(d) == TrackKind::None);
	d.legs = 4;
	KT1_CHECK(KindOf(d) == TrackKind::Prints);
}

namespace {
struct TrackRig {
	TrackConfig config;
	TrackState state;
	DecalOutput out;
	std::vector<Contact> contacts;
	UnitDefFx def;
	std::vector<WalkerIn> units;
	int step = 0;
	TrackRig(int sps, Locomotion loco, int legs, float scale = 2.0f) {
		Rate::SetStepsPerSecond(sps);
		def.loco = loco;
		def.legs = static_cast<uint8_t>(legs);
		def.descW = 20.0f;
		def.descL = 30.0f;
		def.descStride = 12.0f;
		state.scale = scale;
		InitTracks(state, config, 64);
		WalkerIn u;
		u.unit = 0;
		u.y = 1.0f;
		u.groundY = 1.0f;
		u.showable = true;
		u.def = &def;
		units = {u};
		AddUnit(state, config, 0, 1, def, 0.0f, 0.0f);
	}
	// each step the unit moves `speed` elmos a second north
	void Run(float seconds, float speed) {
		const int steps = static_cast<int>(seconds * static_cast<float>(Rate::StepsPerSecond()) + 0.5f);
		for (int i = 0; i < steps; ++i, ++step) {
			units[0].z += speed * Rate::StepSeconds();
			StepTracks(state, config, units, step, static_cast<float>(step) * Rate::StepSeconds(), contacts, out);
		}
	}
};
} // namespace

KT1_RATE_CASE("DEC-PRINT-CELL", "the planted foot selects the ground cell, while both steps still make dust contacts") {
	const int hz = testCase.StepsPerSecond();
	TrackRig rig(hz, Locomotion::Legs, 2);
	auto& u = rig.units.front();
	KT1::Core::Fx::TrackSample feet;
	feet.feet = 2;
	feet.footX[0] = 12;
	feet.footX[1] = 20;
	u.feet = &feet;
	rig.state.printAt = [](float x, float) { return x >= 16.0f; };
	const int every = Rate::Every(rig.config.walk_every_s);
	// Half a stride per look. First the hull is eligible and the foot isn't.
	// Then invert the hull gate while the opposite foot lands on enabled ground.
	for (int i = 0; i < 2; ++i) {
		u.z += 6;
		u.x = i == 0 ? 17.0f : 15.0f;
		u.takesTracks = u.x >= 16;
		feet.footZ[0] = feet.footZ[1] = u.z;
		StepTracks(rig.state, rig.config, rig.units, i * every, i * 0.1f, rig.contacts, rig.out);
	}
	KT1_CHECK_EQ(rig.contacts.size(), 2u);
	KT1_CHECK_EQ(rig.out.requests.size(), 1u);
	if (rig.contacts.size() == 2 && rig.out.requests.size() == 1) {
		KT1_CHECK(Near(rig.contacts[0].x, 12) && Near(rig.contacts[1].x, 20));
		const auto& print = rig.out.requests[0];
		KT1_CHECK(Near(print.x, 20) && Near(print.z, 12) && Near(print.lifeS, 4));
	}

	// One draw spanning several steps. The first projected foot is behind the
	// boundary, though both latest piece positions are on receiving terrain.
	TrackRig grouped(hz, Locomotion::Legs, 2);
	grouped.state.printAt = [](float, float z) { return z >= 16.0f; };
	auto& end = grouped.units.front();
	end.z = 18.0f;
	feet.footZ[0] = feet.footZ[1] = end.z;
	end.feet = &feet;
	StepTracksOver(grouped.state, grouped.config, grouped.units, 1, every * 3, grouped.contacts, grouped.out);
	KT1_CHECK_EQ(grouped.contacts.size(), 3u);
	KT1_CHECK_EQ(grouped.out.requests.size(), 1u);
	if (grouped.out.requests.size() == 1) KT1_CHECK(Near(grouped.out.requests[0].z, 18));
}

KT1_RATE_CASE("DEC-PRINT-LAST-SLOT", "mixed terrain changes prints while preserving contact admission at the last slot") {
	const int hz = testCase.StepsPerSecond();
	for (const int slots : {1, 2}) {
		for (const bool finalCell : {false, true}) {
			for (const bool allowFirst : {false, true}) {
				TrackRig rig(hz, Locomotion::Legs, 2);
				rig.state.budget.perStep = slots;
				if (finalCell) rig.state.printAt = [](float x, float) { return x >= 16.0f; };
				KT1::Core::Fx::TrackSample foot;
				foot.feet = 2;
				foot.footX[0] = allowFirst ? 20.0f : 12.0f;
				foot.footZ[0] = 6.0f;
				auto& first = rig.units.front();
				first.feet = &foot;
				first.x = allowFirst ? 15.0f : 17.0f;
				first.z = 6.0f;
				first.takesTracks = !allowFirst;
				WalkerIn second = first;
				second.unit = 3;  // same stagger at both rates
				second.feet = nullptr;
				second.x = 1.0f;
				second.takesTracks = false;
				rig.units.push_back(second);
				AddUnit(rig.state, rig.config, second.unit, 1, rig.def, second.x, 0.0f);
				StepTracks(rig.state, rig.config, rig.units, 0, 0.0f, rig.contacts, rig.out);
				const bool marked = finalCell ? allowFirst : !allowFirst;
				KT1_CHECK_EQ(rig.out.requests.size(), marked ? 1u : 0u);
				KT1_CHECK_EQ(rig.state.made, marked ? 1 : 0);
				KT1_CHECK_EQ(rig.contacts.size(), !allowFirst && slots == 1 ? 1u : 2u);
				if (rig.contacts.size() == 2) KT1_CHECK_EQ(rig.contacts[1].unit, second.unit);
			}
		}
	}
}

KT1_RATE_CASE("DEC-PRINT-ADMISSION", "mixed lanes respect visibility, height, slot limits and the next step") {
	const int hz = testCase.StepsPerSecond();
	TrackRig rig(hz, Locomotion::Legs, 2);
	rig.state.budget.perStep = 1;
	rig.state.printAt = [](float x, float) { return x >= 16.0f; };
	KT1::Core::Fx::TrackSample foot;
	foot.feet = 2;
	foot.footX[0] = 15.99f;
	foot.footX[1] = 16.0f;
	foot.footZ[0] = 6.0f;
	foot.footZ[1] = 12.0f;
	rig.units.front().feet = &foot;
	rig.units.front().x = 17.0f;
	rig.units.front().z = 6.0f;
	WalkerIn second = rig.units.front();
	second.feet = nullptr;
	second.unit = 3;
	second.x = 25.0f;
	rig.units.push_back(second);
	AddUnit(rig.state, rig.config, second.unit, 1, rig.def, second.x, 0.0f);
	// A rejected footprint leaves room for the next print. The first contact is retained.
	StepTracks(rig.state, rig.config, rig.units, 0, 0.0f, rig.contacts, rig.out);
	KT1_CHECK_EQ(rig.contacts.size(), 1u);
	if (!rig.contacts.empty()) KT1_CHECK_EQ(rig.contacts.front().unit, 0);
	KT1_CHECK_EQ(rig.out.requests.size(), 1u);
	if (!rig.out.requests.empty()) KT1_CHECK(Near(rig.out.requests.front().x, 31.0f));
	for (WalkerIn& u : rig.units) u.z += 6.0f;
	const int every = Rate::Every(rig.config.walk_every_s);
	StepTracks(rig.state, rig.config, rig.units, every, rig.config.walk_every_s, rig.contacts, rig.out);
	KT1_CHECK_EQ(rig.contacts.size(), 2u);
	KT1_CHECK_EQ(rig.out.requests.size(), 2u);
	if (rig.out.requests.size() == 2) KT1_CHECK(Near(rig.out.requests.back().x, 16.0f));

	for (int mode = 0; mode < 3; ++mode) {
		TrackRig blocked(hz, Locomotion::Legs, 2);
		blocked.state.printAt = [](float, float) { return true; };
		WalkerIn& u = blocked.units.front();
		u.z = 6.0f;
		u.takesTracks = false;
		if (mode == 0) u.showable = false;
		if (mode == 1) u.y = u.groundY + blocked.config.contact_height;
		if (mode == 2) blocked.state.budget.perStep = 0;
		StepTracks(blocked.state, blocked.config, blocked.units, 0, 0.0f, blocked.contacts, blocked.out);
		KT1_CHECK(blocked.out.requests.empty() && blocked.contacts.empty());
	}
}

KT1_CASE("DEC-MIXED-EXPIRY", "expired downwash frees capacity before older scuffs or footprints are evicted") {
	TrackState state;
	DecalOutput out;
	state.budget.cap = 3;
	state.prints = {{1, 4.0f}};
	state.shortMarks = {{2, 3.0f}, {3, 1.75f}, {4, 3.5f}};
	ExpireTracks(state, 1.75f, out);
	KT1_CHECK(out.requests.size() == 1 && out.requests.front().op == DecalOp::Remove && out.requests.front().handle == 3);
	KT1_CHECK(state.prints.size() == 1 && state.stats.capped == 0);
	KT1_CHECK(state.shortMarks.size() == 2 && state.shortMarks[0].handle == 2 && state.shortMarks[1].handle == 4);
	ExpireTracks(state, 4.0f, out);
	KT1_CHECK(out.requests.size() == 4 && state.shortMarks.empty() && state.prints.empty());
}

KT1_RATE_CASE("DEC-WALK", "a walker prints once per leg contact along the distance walked") {
	TrackRig rig(testCase.StepsPerSecond(), Locomotion::Legs, 4);
	rig.Run(4.0f, 30.0f);     // 120 elmos: 10 cycles of 12, 4 legs
	const int contacts = static_cast<int>(rig.contacts.size());
	KT1_CHECK_MSG(contacts >= 37 && contacts <= 40, "contacts " + std::to_string(contacts));
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.prints), contacts);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Create), contacts);
	const DecalRequest& r = rig.out.requests[0];
	KT1_CHECK(Near(r.halfX, 3.5f) && Near(r.halfZ, 4.9f) && r.normalMap == 1 && r.zoomFade == 1);
	KT1_CHECK(Near(r.alphaFalloff, 0.85f / 4.0f));               // RND-006-D2: the [footfall] default life, any unit
	KT1_CHECK(Near(r.cutoff, 800.0f) && Near(r.lifeS, 4.0f));     // RND-006-D2: [footfall] cut-off 100 map units
	KT1_CHECK(Near(std::fabs(r.x), 6.0f));                       // beside the body, a share of its width
	const int created = Count(rig.out, DecalOp::Create);
	rig.units[0].showable = false;
	rig.Run(2.0f, 30.0f);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Create), created);
	ExpireTracks(rig.state, 100.0f, rig.out);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Remove), created);
	KT1_CHECK(rig.state.prints.empty());
}

KT1_RATE_CASE("DEC-THIN", "below High a many-legged walker prints every second contact of a leg, twelve legs too") {
	TrackRig rig(testCase.StepsPerSecond(), Locomotion::Legs, 6, 1.0f);
	rig.Run(4.0f, 30.0f);
	const int prints = static_cast<int>(rig.state.stats.prints), contacts = static_cast<int>(rig.contacts.size());
	KT1_CHECK_MSG(contacts >= 55 && prints >= contacts / 2 - 6 && prints <= contacts / 2 + 6,
		"prints " + std::to_string(prints) + " of " + std::to_string(contacts));
	TrackRig many(testCase.StepsPerSecond(), Locomotion::Legs, 12);
	many.Run(2.0f, 30.0f);
	KT1_CHECK(many.contacts.size() >= 48 && many.contacts.size() <= 60);
}

KT1_RATE_CASE("DEC-HOVER", "hover units scuff every body length, rotors ring low over land on High only") {
	TrackRig hover(testCase.StepsPerSecond(), Locomotion::Hover, 0);
	hover.Run(4.0f, 31.0f);     // 124 elmos, a body is 30
	KT1_CHECK_MSG(hover.state.stats.scuffs >= 3 && hover.state.stats.scuffs <= 4, std::to_string(hover.state.stats.scuffs));
	KT1_CHECK(Near(hover.out.requests[0].halfX, 19.5f));
	TrackRig rotor(testCase.StepsPerSecond(), Locomotion::Rotor, 0);
	rotor.units[0].y = 31.0f;
	rotor.Run(2.0f, 10.0f);
	KT1_CHECK_EQ(static_cast<int>(rotor.state.stats.washes), 4);
	KT1_CHECK(Near(rotor.out.requests[0].halfX, 41.25f) && Near(rotor.out.requests[0].alpha, 0.42f));
	TrackRig low(testCase.StepsPerSecond(), Locomotion::Rotor, 0, 1.0f);
	low.units[0].y = 31.0f;
	low.state.budget = BudgetOf(low.config, 1.0f);
	low.Run(2.0f, 10.0f);
	KT1_CHECK_EQ(static_cast<int>(low.state.stats.washes), 0);
}

KT1_CASE("DEC-TREADS", "engine tracks are on for the nearest candidates; changes are listed once") {
	TrackConfig c;
	TrackState s;
	s.scale = 0.5f;
	c.budget.low_nearest = 4.0f;     // two at scale 0.5
	InitTracks(s, c, 16);
	UnitDefFx d;
	d.loco = Locomotion::Wheels;
	for (int u = 1; u <= 4; ++u) AddUnit(s, c, u, 1, d, 0.0f, 0.0f);
	std::vector<TreadCandidate> candidates = {{1, 40.0f}, {2, 10.0f}, {3, 30.0f}, {4, 20.0f}};
	SwitchTreads(s, candidates, true);
	KT1_CHECK(s.switchOn.empty() && s.switchOff == std::vector<int32_t>({1, 3}));
	KT1_CHECK_EQ(static_cast<int>(s.stats.tracksOn), 2);
	SwitchTreads(s, candidates, true);
	KT1_CHECK(s.switchOn.empty() && s.switchOff.empty());
	SwitchTreads(s, candidates, false);
	KT1_CHECK(s.switchOff == std::vector<int32_t>({2, 4}));
	RemoveUnit(s, 2);
	s.scale = 2.0f;
	s.budget = BudgetOf(c, s.scale);
	SwitchTreads(s, candidates, true);
	KT1_CHECK(s.switchOn == std::vector<int32_t>({1, 3, 4}));
}

KT1_CASE("DEC-RATES", "the game's drawing values give one rate row per size class: the nearest class, then its rate") {
	const std::vector<RateRow> rows = RateRows({256, 512, 1024, 2048, 4096}, {{1024, 2197.0f}, {4096, 261.0f}}, 100.0f);
	KT1_CHECK_EQ(rows.size(), size_t(5));
	DressingConfig c;
	c.rates = rows;
	const auto count = [&c](float elmos) {
		DressingWorld world{nullptr, &Coast, &Up, elmos, elmos};
		return DressingCount(c, world, 1.0f);
	};
	KT1_CHECK_EQ(count(32768.0f), 4379);      // 4096 units a side, 261 a million
	KT1_CHECK_EQ(count(16384.0f), 419);       // 2048: a class without a rate takes the fallback, not a neighbour's
	KT1_CHECK_EQ(count(8192.0f), 2304);       // 1024
	KT1_CHECK(RateRows({}, {{1024, 1.0f}}, 100.0f).empty());
}

KT1_CASE("DEC-CAP-HOLES", "a mark that went early holds its place under the cap until the oldest passes it") {
	ScorchRig rig;
	rig.config.cap = 3;
	for (int i = 0; i < 3; ++i) rig.Hit(2, 1000.0f + 100.0f * static_cast<float>(i), 1000.0f, i);
	rig.state.marks[0].life = 1000.0f;
	rig.state.marks[1].life = 10.0f;
	rig.state.marks[2].life = 1000.0f;
	rig.out.requests.clear();
	ExpireScorch(rig.state, rig.config, 20.0f, rig.out);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Remove), 1);
	KT1_CHECK_EQ(static_cast<int>(rig.state.marks.size()), 3);
	rig.Hit(2, 1400.0f, 1000.0f, 30);     // over the cap: the oldest goes, though only two were alive
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.dropped), 1);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Remove), 2);
	rig.Hit(2, 1500.0f, 1000.0f, 31);     // the oldest place is the one gone early: passed, nothing dropped
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.dropped), 1);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Remove), 2);
	KT1_CHECK_EQ(static_cast<int>(rig.state.marks.size()), 3);
	rig.out.requests.clear();
	ClearScorch(rig.state, rig.out);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Remove), 3);
}

KT1_RATE_CASE("DEC-CATCHUP", "a frame that covers several sim steps follows every walker and gives each step its share") {
	TrackRig rig(testCase.StepsPerSecond(), Locomotion::Legs, 4);
	rig.units[0].unit = 1;     // its step among the three is not the first
	AddUnit(rig.state, rig.config, 1, 1, rig.def, 0.0f, 0.0f);
	const int frames = 4 * testCase.StepsPerSecond() / 3;
	for (int i = 0; i < frames; ++i) {
		rig.units[0].z += 30.0f * 3.0f * Rate::StepSeconds();
		StepTracksOver(rig.state, rig.config, rig.units, i * 3, i * 3 + 2, rig.contacts, rig.out);
	}
	KT1_CHECK_MSG(rig.contacts.size() >= 36 && rig.contacts.size() <= 41, "contacts " + std::to_string(rig.contacts.size()));
	ScorchRig scorch;
	scorch.state.span = 3;
	const int most = 3 * 4 * 30 / testCase.StepsPerSecond();     // KT1 lint: allow frame-literal 4 a step of 30 a second, three steps
	for (int i = 0; i < most + 2; ++i) scorch.Hit(2, 600.0f + 100.0f * static_cast<float>(i % 14), 2000.0f + 200.0f * static_cast<float>(i / 14), 9);
	KT1_CHECK_EQ(static_cast<int>(scorch.state.stats.created), most);
}

KT1_RATE_CASE("DEC-PASSED-STEPS", "a frame that covers several steps lays the marks the steps would have laid one by one") {
	for (const Locomotion loco : {Locomotion::Hover, Locomotion::Legs}) {
		const int legs = loco == Locomotion::Legs ? 4 : 0;
		TrackRig single(testCase.StepsPerSecond(), loco, legs), grouped(testCase.StepsPerSecond(), loco, legs);
		const float stride = 91.7137f * Rate::StepSeconds();     // elmos a step; no contact falls on a step exactly
		constexpr int STEPS = 120, FRAME = 5;
		for (int step = 0; step < STEPS; ++step) {
			single.units[0].z += stride;
			StepTracksOver(single.state, single.config, single.units, step, step, single.contacts, single.out);
		}
		for (int from = 0; from < STEPS; from += FRAME) {
			grouped.units[0].z += stride * static_cast<float>(FRAME);
			StepTracksOver(grouped.state, grouped.config, grouped.units, from, from + FRAME - 1, grouped.contacts, grouped.out);
		}
		KT1_CHECK(!single.out.requests.empty());
		KT1_CHECK_EQ(static_cast<int>(grouped.contacts.size()), static_cast<int>(single.contacts.size()));
		KT1_CHECK_EQ(Count(grouped.out, DecalOp::Create), Count(single.out, DecalOp::Create));
		if (grouped.out.requests.size() != single.out.requests.size()) continue;
		float worst = 0.0f;
		for (size_t i = 0; i < single.out.requests.size(); ++i)
			worst = std::max(worst, std::fabs(grouped.out.requests[i].z - single.out.requests[i].z)
				+ std::fabs(grouped.out.requests[i].x - single.out.requests[i].x));
		KT1_CHECK_MSG(worst < 0.01f, "a mark lies " + std::to_string(worst) + " elmos off");
	}
}

KT1_RATE_CASE("DEC-JUMP", "a unit that jumped within one drawn frame leaves no mark on the way") {
	TrackRig rig(testCase.StepsPerSecond(), Locomotion::Hover, 0);
	constexpr int STEPS = 60, FRAME = 5;
	constexpr float JUMP = 5000.0f;
	for (int from = 0; from < STEPS; from += FRAME) {
		rig.units[0].z += from == STEPS / 2 ? JUMP : 20.0f;
		StepTracksOver(rig.state, rig.config, rig.units, from, from + FRAME - 1, rig.contacts, rig.out);
	}
	KT1_CHECK(!rig.out.requests.empty());
	int between = 0;
	for (const DecalRequest& r : rig.out.requests)
		if (r.op == DecalOp::Create && r.z > 500.0f && r.z < JUMP - 100.0f) ++between;
	KT1_CHECK_EQ(between, 0);
}

// GAME-DESIGN.md 2026-11-29 (owner, c76a351): a unit drawn as a strategic icon draws none of its ground marks
KT1_CASE("DEC-ICON-VIEW", "with every unit an icon no mark shows; otherwise the marks fade out by where the icons take over") {
	const TrackConfig config;
	IconView view;
	view.screenIcons = true;
	view.fadeStart = 1036.0f;
	float nearDist = -1.0f, farDist = -1.0f;
	MarkFadeRange(config, view, nearDist, farDist);
	KT1_CHECK_EQ(farDist, 1036.0f * config.icon_size_factor);
	KT1_CHECK_EQ(nearDist, farDist * config.fade_from);
	view.allIcons = true;
	MarkFadeRange(config, view, nearDist, farDist);
	KT1_CHECK_EQ(nearDist, 0.0f);
	KT1_CHECK_EQ(farDist, 1.0f);                                           // every mark is beyond it
	KT1_CHECK_EQ(MarkFadeFar(config, view), 1036.0f * config.icon_size_factor);   // the distance the stats report stays
	view.screenIcons = false;
	KT1_CHECK_EQ(MarkFadeFar(config, view), view.iconDist * config.icon_dist_factor);
}

KT1_CASE("DEC-TEXTURES", "a kind with one known texture takes it twice; a kind with none turns the dressing off") {
	DressingConfig c;
	const DressingWorld world{nullptr, &Coast, &Up, 4096.0f, 4096.0f};
	DressingIn in;
	in.biome = 1;
	std::vector<std::string> known;
	for (int kind = 0; kind < static_cast<int>(DressingType::Count); ++kind)
		known.push_back("mainscar_" + std::to_string(c.first_texture + kind * 2 + 1));     // the first of each pair
	in.known = &known;
	DressingState one;
	DecalOutput out;
	PlaceDressing(one, c, in, world, out);
	KT1_CHECK(one.created > 500 && !one.missing);
	for (const DecalRequest& r : out.requests) {
		KT1_CHECK(r.mapDressing);
		KT1_CHECK(Near(r.fadeFraction, c.fade_fraction) && Near(r.minAlpha, c.min_alpha));
		KT1_CHECK(std::find(known.begin(), known.end(), r.texture) != known.end());
	}
	known.pop_back();
	DressingState none;
	DecalOutput empty;
	PlaceDressing(none, c, in, world, empty);
	KT1_CHECK(none.missing && empty.requests.empty() && none.done);
}

KT1_CASE("DEC-TERRAIN-PASSES", "terrain glow is drawn over albedo, separate from the earlier glow mask") {
	KT1_CHECK(TerrainMaskThreshold(TerrainDecalType::GlowMask) == 0.90f);
	KT1_CHECK(TerrainMaskThreshold(TerrainDecalType::Glow) == 0.0f && TerrainMaskThreshold(TerrainDecalType::Albedo) == 0.0f);
	KT1_CHECK(TerrainPass(TerrainDecalType::GlowMask) < TerrainPass(TerrainDecalType::Albedo));
	KT1_CHECK(TerrainPass(TerrainDecalType::Albedo) < TerrainPass(TerrainDecalType::AlbedoXP));
	KT1_CHECK(TerrainPass(TerrainDecalType::AlbedoXP) < TerrainPass(TerrainDecalType::Glow));
}

KT1_CASE("DEC-MAP-OWNERSHIP", "only map dressing is regenerated after loading and water types stay off dry land") {
	DressingState state;
	DecalOutput out;
	DecalRequest script;
	script.cutoff = 500.0f;
	AddCutDecal(state, script, out);
	DecalRequest map = script;
	map.mapDressing = true;
	AddCutDecal(state, map, out);
	KT1_CHECK_EQ(out.requests.size(), size_t(2));
	KT1_CHECK(!out.requests.front().mapDressing && out.requests.back().mapDressing);
	KT1_CHECK(WaterOnly(LookupTerrainDecalType("Water Albedo")));
	KT1_CHECK(WaterOnly(LookupTerrainDecalType("Water Normals")));
	KT1_CHECK(!WaterOnly(TerrainDecalType::Albedo) && !WaterOnly(TerrainDecalType::Normals));
}

// TER-008: a terrain decal's cut-off is its diagonal times its type's factor, unless the map gave one of its own
KT1_CASE("DEC-TERRAIN-CUTOFF", "terrain cut-offs: the long fade for Albedo, Water Albedo and Glow Mask, an explicit one wins") {
	const DressingConfig cfg;
	KT1_CHECK(Near(cfg.albedo_factor, 15.8f) && Near(cfg.normal_factor, 6.3f));
	const float diag = TerrainDiagonal(30.0f, 40.0f, 0.0f);     // sides 60 and 80
	KT1_CHECK(Near(diag, 100.0f));
	const float quarter = 1.57079632679489661923f;     // pi / 2: a quarter turn
	KT1_CHECK(Near(TerrainDiagonal(30.0f, 40.0f, quarter), diag, 0.01f));
	for (const TerrainDecalType type : {TerrainDecalType::Albedo, TerrainDecalType::WaterAlbedo, TerrainDecalType::GlowMask})
		KT1_CHECK(Near(TerrainCutoffLOD(type, diag, 0.0f, cfg), 1580.0f, 0.05f));
	for (const TerrainDecalType type : {TerrainDecalType::Normals, TerrainDecalType::WaterNormals, TerrainDecalType::Glow})
		KT1_CHECK(Near(TerrainCutoffLOD(type, diag, 0.0f, cfg), 630.0f, 0.05f));
	KT1_CHECK(Near(TerrainCutoffLOD(LookupTerrainDecalType("Albedo"), diag, 0.0f, cfg), 1580.0f, 0.05f));
	KT1_CHECK(Near(TerrainCutoffLOD(LookupTerrainDecalType("Water Albedo"), diag, 0.0f, cfg), 1580.0f, 0.05f));
	KT1_CHECK(Near(TerrainCutoffLOD(LookupTerrainDecalType("Glow Mask"), diag, 0.0f, cfg), 1580.0f, 0.05f));
	KT1_CHECK(Near(TerrainCutoffLOD(LookupTerrainDecalType("Normals"), diag, 0.0f, cfg), 630.0f, 0.05f));
	KT1_CHECK(Near(TerrainCutoffLOD(LookupTerrainDecalType("Water Normals"), diag, 0.0f, cfg), 630.0f, 0.05f));
	KT1_CHECK(Near(TerrainCutoffLOD(LookupTerrainDecalType("Glow"), diag, 0.0f, cfg), 630.0f, 0.05f));
	for (int value = 0; value <= 9; ++value) {
		const TerrainDecalType type = static_cast<TerrainDecalType>(value);
		KT1_CHECK(Near(TerrainCutoffLOD(type, diag, 999.0f, cfg), 999.0f));
	}
	KT1_CHECK(LookupTerrainDecalType("") == TerrainDecalType::Albedo);
	KT1_CHECK(LookupTerrainDecalType("no such type") == TerrainDecalType::Undefined);
	KT1_CHECK(LookupTerrainDecalType("WaterAlbedo") == TerrainDecalType::Undefined);     // names are exact: no joined spellings
}

// TER-008: the far fade runs from fade_fraction of the cut-off, the near fade up to the near cut-off, both linear
KT1_CASE("DEC-TERRAIN-LOD", "terrain decal alpha: the far and near fades, and drawn down to min_alpha") {
	const DressingConfig cfg;
	KT1_CHECK(Near(cfg.fade_fraction, 0.25f) && Near(cfg.min_alpha, 0.0041f));
	const float cutoff = 1580.0f;     // 0.25 of it is 395; the midpoint of the fade is 987.5
	KT1_CHECK(Near(TerrainLodAlpha(0.0f, cutoff, 0.0f, cfg), 1.0f));
	KT1_CHECK(Near(TerrainLodAlpha(395.0f, cutoff, 0.0f, cfg), 1.0f));
	KT1_CHECK(Near(TerrainLodAlpha(691.25f, cutoff, 0.0f, cfg), 0.75f));
	KT1_CHECK(Near(TerrainLodAlpha(987.5f, cutoff, 0.0f, cfg), 0.5f));
	KT1_CHECK(Near(TerrainLodAlpha(1580.0f, cutoff, 0.0f, cfg), 0.0f));
	KT1_CHECK(Near(TerrainLodAlpha(3000.0f, cutoff, 0.0f, cfg), 0.0f));
	const float nearCutoff = 1000.0f;     // 0.25 of it is 250; the midpoint of the near fade is 625; the near lane alone, cut-off kept
	KT1_CHECK(Near(TerrainLodAlpha(250.0f, cutoff, nearCutoff, cfg), 0.0f));
	KT1_CHECK(Near(TerrainLodAlpha(625.0f, cutoff, nearCutoff, cfg), 0.5f));
	KT1_CHECK(Near(TerrainLodAlpha(1000.0f, cutoff, nearCutoff, cfg), 1.0f));
	KT1_CHECK(Near(TerrainLodAlpha(1500.0f, cutoff, nearCutoff, cfg), 1.0f));
	const float atMin = cutoff - cfg.min_alpha * (cutoff - cfg.fade_fraction * cutoff);     // where the far alpha reaches min_alpha
	KT1_CHECK(Near(TerrainLodAlpha(atMin, cutoff, 0.0f, cfg), cfg.min_alpha, 0.0005f));
	KT1_CHECK(TerrainDecalDrawn(atMin - 0.1f, cutoff, 0.0f, cfg));
	KT1_CHECK(!TerrainDecalDrawn(atMin + 0.1f, cutoff, 0.0f, cfg));
	KT1_CHECK(TerrainDecalDrawn(atMin - 0.1f, cutoff, 0.0f, cfg) == (TerrainLodAlpha(atMin - 0.1f, cutoff, 0.0f, cfg) >= cfg.min_alpha));
}

// RND-006 v5 B2, both kinds of decal: the map's own (TerrainLodAlpha) and the units' marks (the shader's ramp)
KT1_CASE("RND-006-B2", "a decal of cut-off 200: full to the fade's start, then even to nothing at 200, no pop") {
	constexpr float MU = 8.0f, CUT = 200.0f * MU;     // PARITY: elmos in a map unit
	constexpr float PACK_SHARE = 0.255f;              // PARITY:G0-DRAWZOOM r6 fade_start_share
	const DressingConfig cfg;
	KT1_CHECK(std::fabs(cfg.fade_fraction / PACK_SHARE - 1.0f) < 0.05f);     // DESIGN: 5 %, a pack value lies near the original's
	const float start = cfg.fade_fraction * CUT;
	const auto map = [&](float d) { return TerrainLodAlpha(d, CUT, 0.0f, cfg); };
	const auto mark = [&](float d) { return MarkRamp(CUT, 0.25f, d); };     // SupComDecalCut::DEFAULT_FADE
	KT1_CHECK(map(0.0f) == 1.0f && mark(0.0f) == 1.0f && Near(map(start), 1.0f) && Near(mark(start), 1.0f));
	KT1_CHECK(map(CUT) == 0.0f && mark(CUT) == 0.0f && map(CUT * 2.0f) == 0.0f && mark(CUT * 2.0f) == 0.0f);
	constexpr int STEPS = 20;
	for (int i = 0; i <= STEPS; ++i) {     // even: each step of zoom takes the same share
		const float share = static_cast<float>(i) / STEPS, at = start + (CUT - start) * share;
		KT1_CHECK(Near(map(at), 1.0f - share, 0.001f) && Near(mark(at), 1.0f - share, 0.001f));
	}
}

KT1_CASE("RND-006-B3", "RND-006 v5: a colour and a relief decal of one size without a cut-off take the diagonal times the pack's rows") {
	constexpr float COLOUR = 15.3f, RELIEF = 6.1f, NEAR_PACK = 0.05f;     // PARITY:G0-DRAWZOOM r6 default_cutoff_*; DESIGN: 5 %
	const DressingConfig cfg;
	const float diag = TerrainDiagonal(30.0f, 40.0f, 0.0f);
	const float colour = TerrainCutoffLOD(TerrainDecalType::Albedo, diag, 0.0f, cfg);
	const float relief = TerrainCutoffLOD(TerrainDecalType::Normals, diag, 0.0f, cfg);
	KT1_CHECK(std::fabs(colour / (COLOUR * diag) - 1.0f) < NEAR_PACK);
	KT1_CHECK(std::fabs(relief / (RELIEF * diag) - 1.0f) < NEAR_PACK);
}

KT1_CASE("DEC-TERRAIN-GROUPS-HIST", "terrain groups in first-seen order and the fidelity deciles of the areas") {
	const TerrainDecalGroups groups = TerrainGroups({"a", "", "a", "b", "a"});
	KT1_CHECK_EQ(static_cast<int>(groups.groups.size()), 2);
	KT1_CHECK(groups.groups[0].name == "a" && groups.groups[0].members == std::vector<int>({0, 2, 4}));
	KT1_CHECK(groups.groups[1].name == "b" && groups.groups[1].members == std::vector<int>({3}));
	KT1_CHECK(groups.ungrouped == std::vector<int>({1}));
	const std::vector<float> areas = {900.0f, 100.0f, 400.0f, 100.0f, 1600.0f};
	const auto thresholds = LodThresholds(areas);
	KT1_CHECK(Near(thresholds[0], 0.0f));
	for (size_t i = 1; i < thresholds.size(); ++i) KT1_CHECK(thresholds[i] >= thresholds[i - 1]);
	KT1_CHECK(Near(thresholds[9], 1600.0f));     // distinct areas 100, 400, 900, 1600: slot 9 is the last of them
	KT1_CHECK(Near(thresholds[static_cast<size_t>(std::clamp(-3, 0, 9))], thresholds[0]));
	KT1_CHECK(Near(thresholds[static_cast<size_t>(std::clamp(99, 0, 9))], thresholds[9]));
}

KT1_CASE("DEC-SCORCH-STRUCTURE", "a high hit on a unit standing on land marks; the same height with no ground unit is an air burst") {
	ScorchRig rig;
	rig.Hit(0, 2000.0f, 1000.0f, 1, 100.0f);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 0);
	rig.Hit(0, 2000.0f, 1000.0f, 1, 100.0f, ScorchSource::Explosion, false, true);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 1);
	rig.Hit(0, 100.0f, 1000.0f, 1, 100.0f, ScorchSource::Explosion, false, true);     // water still drops it
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.created), 1);
}

// R2 palette (2026-12-20): a map can turn the scattered dressing off (mapinfo dressingAlpha) and keep its own decals,
// which hold their decalAlpha when a zoom hides and shows them again
KT1_CASE("DEC-DRESS-ALPHA", "map-authored decals keep their own alpha when the scattered dressing alpha is 0") {
	DressingConfig cfg;
	DressingState state;
	DecalOutput out;
	state.cuts.push_back({500.0f, out.nextHandle++});     // a scattered decal: the dressing alpha
	DecalRequest map;
	map.cutoff = 600.0f;
	map.alpha = 0.9f;
	const uint32_t own = AddCutDecal(state, map, out);
	ApplyZoom(state, 1000.0f, 0.0f, out, cfg);     // both hidden
	out.requests.clear();
	ApplyZoom(state, 100.0f, 0.0f, out, cfg);      // both drawn again; the scattered one at alpha 0
	KT1_CHECK_EQ(static_cast<int>(out.requests.size()), 2);
	for (const DecalRequest& r : out.requests)
		KT1_CHECK(r.handle == own ? Near(r.alpha, 0.9f) : r.alpha == 0.0f);
	out.requests.clear();
	ApplyZoom(state, 1000.0f, 0.9f, out, cfg);     // hiding is alpha 0 for both
	for (const DecalRequest& r : out.requests) KT1_CHECK(r.alpha == 0.0f);
}

// RND-006-A2 (R1): the fade is by camera distance; a decal at the view's top edge is farther than the centre one, the
// bottom one nearest, so with the camera pulled back the top fades out first and the bottom last.
KT1_CASE("RND-006-A2", "cut-off 200: top-edge decal fades out first, bottom-edge last as the camera pulls back") {
	const DressingConfig cfg;
	const float cutoff = 200.0f;
	const float top = 1.15f, centre = 1.0f, bottom = 0.85f;     // distance shares of the view's three decals
	float goneTop = -1.0f, goneCentre = -1.0f, goneBottom = -1.0f;
	for (float back = 50.0f; back <= 400.0f; back += 1.0f) {
		const float aT = TerrainLodAlpha(back * top, cutoff, 0.0f, cfg);
		const float aC = TerrainLodAlpha(back * centre, cutoff, 0.0f, cfg);
		const float aB = TerrainLodAlpha(back * bottom, cutoff, 0.0f, cfg);
		KT1_CHECK(aT <= aC + 1e-6f && aC <= aB + 1e-6f);
		if (goneTop < 0.0f && aT <= 0.0f) goneTop = back;
		if (goneCentre < 0.0f && aC <= 0.0f) goneCentre = back;
		if (goneBottom < 0.0f && aB <= 0.0f) goneBottom = back;
	}
	KT1_CHECK(goneTop > 0.0f && goneTop < goneCentre && goneCentre < goneBottom);
}

// RND-006-B2 (R3): full strength to fade_fraction x cut-off, then linear to nothing at the cut-off, no jump anywhere.
KT1_CASE("RND-006-B2-R3", "cut-off 200: full strength to the fade start, even fade to nothing at 200, no pop") {
	const DressingConfig cfg;
	const float cutoff = 200.0f, start = cfg.fade_fraction * cutoff;
	KT1_CHECK(Near(TerrainLodAlpha(0.0f, cutoff, 0.0f, cfg), 1.0f) && Near(TerrainLodAlpha(start, cutoff, 0.0f, cfg), 1.0f));
	KT1_CHECK(Near(TerrainLodAlpha(cutoff, cutoff, 0.0f, cfg), 0.0f) && Near(TerrainLodAlpha(cutoff * 1.5f, cutoff, 0.0f, cfg), 0.0f));
	KT1_CHECK(Near(TerrainLodAlpha((start + cutoff) * 0.5f, cutoff, 0.0f, cfg), 0.5f));
	const float stepMax = 0.1f / (cutoff - start) + 1e-4f;     // one tenth of a unit of zoom moves the alpha this much at most
	float prev = 1.0f;
	for (float d = 0.0f; d <= 260.0f; d += 0.1f) {
		const float a = TerrainLodAlpha(d, cutoff, 0.0f, cfg);
		KT1_CHECK(a <= prev + 1e-6f && prev - a <= stepMax);
		prev = a;
	}
}

// RND-006-B3 (R3): a decal made without a cut-off gets its diagonal times the type's row: the colour (Albedo) row
// and the relief (Normals) row; same size, so the colour decal's cut-off is the longer.
KT1_CASE("RND-006-B3-R3", "a colour and a relief decal of one size, no cut-off: diagonal x the two default rows") {
	const DressingConfig cfg;
	const float diag = TerrainDiagonal(25.0f, 60.0f, 0.3f);
	const float colour = TerrainCutoffLOD(TerrainDecalType::Albedo, diag, 0.0f, cfg);
	const float relief = TerrainCutoffLOD(TerrainDecalType::Normals, diag, 0.0f, cfg);
	KT1_CHECK(Near(colour, diag * cfg.albedo_factor, 0.05f) && Near(relief, diag * cfg.normal_factor, 0.05f));
	KT1_CHECK(colour > relief && relief > 0.0f);
}

KT1_CASE("DEC-SCORCH-BIOMES", "each of the six biomes has its own four scorch marks; any other map takes the first's") {
	std::vector<std::string> known;
	for (int i = 1; i <= 177; ++i) known.push_back("mainscar_" + std::to_string(i));
	const auto four = [](int first) {
		std::vector<std::string> names;
		for (int k = 0; k < 4; ++k) names.push_back("mainscar_" + std::to_string(first + k));
		return names;
	};
	KT1_CHECK(ScorchTextures("meadow", known) == four(1));
	KT1_CHECK(ScorchTextures("tundra", known) == four(5));
	KT1_CHECK(ScorchTextures("dunes", known) == four(9));
	KT1_CHECK(ScorchTextures("badlands", known) == four(13));
	KT1_CHECK(ScorchTextures("ember", known) == four(17));
	KT1_CHECK(ScorchTextures("lunar", known) == four(174));     // after the 173 older slots
	KT1_CHECK(ScorchTextures("", known) == four(1) && ScorchTextures("swamp", known) == four(1));
	known.resize(173);                                          // a package from before lunar's marks
	KT1_CHECK(ScorchTextures("lunar", known) == four(1));
	KT1_CHECK(ScorchTextures("lunar", {}).empty());
}

KT1_CASE("DEC-SCORCH-BOX", "a blast mark's box takes every height of the ground under it; on flat ground it keeps the stock half diagonal") {
	auto flat = [](float, float) { return 50.0f; };
	KT1_CHECK(Near(BoxHalfHeight(flat, 100.0f, 100.0f, 30.0f, 40.0f), 50.0f));                 // sqrt(30^2 + 40^2)
	auto slope = [](float x, float) { return 0.5f * x; };                                       // 1 in 2: 30 up at +60
	KT1_CHECK(BoxHalfHeight(slope, 0.0f, 0.0f, 60.0f, 60.0f) >= 30.0f + BOX_MARGIN - 0.01f);
	auto pit = [](float x, float z) { return (std::fabs(x) > 20.0f || std::fabs(z) > 20.0f) ? 0.0f : -120.0f; };  // mark in a crater
	KT1_CHECK(BoxHalfHeight(pit, 0.0f, 0.0f, 40.0f, 40.0f) >= 120.0f);
}

KT1_CASE("DEC-SCORCH-WEAPON-BOX", "an ordinary impact uses the upright blast box at its actual size and rotation") {
	ScorchRig rig;
	rig.Hit(0, 1000.0f, 1000.0f, 1);
	KT1_CHECK_EQ(Count(rig.out, DecalOp::Create), 1);
	DecalRequest r = rig.out.requests.front();
	KT1_CHECK(r.kind == MarkKind::Weapon);
	auto flat = [](float, float) { return 50.0f; };
	KT1_CHECK(Near(BlastBoxHeight(r, flat).value_or(0.0f), std::sqrt(r.halfX * r.halfX + r.halfZ * r.halfZ)));
	// A 45-degree turn puts one corner on a ridge beyond the unrotated square.
	r.halfX = r.halfZ = 40.0f;
	r.rotation = 0.78539816f;
	auto ridge = [](float x, float) { return x > 1050.0f ? 150.0f : 50.0f; };
	for (MarkKind kind: {MarkKind::Weapon, MarkKind::Scorch, MarkKind::Death, MarkKind::Crater}) {
		r.kind = kind;
		KT1_CHECK(Near(BlastBoxHeight(r, ridge).value_or(0.0f), 100.0f + BOX_MARGIN));
	}
	for (MarkKind kind: {MarkKind::Print, MarkKind::Wash, MarkKind::Scuff, MarkKind::Dressing}) {
		r.kind = kind;
		KT1_CHECK(!BlastBoxHeight(r, ridge).has_value());
	}
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ViewSettings (LUA-FREE D07): the ported rules against the values the Lua computed.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <vector>

#include "Game/KT1/Draw/TerrainStack/CoastSchedule.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"

#include "Game/KT1/Core/ViewSettings/ViewCullState.h"
#include "Game/KT1/Core/ViewSettings/EffectDepth.h"
#include "Game/KT1/Core/ViewSettings/ViewSceneState.h"
#include "Game/KT1/Core/ViewSettings/ViewSettingsState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::View;

KT1_CASE("BLOOM-STRENGTH", "the original mix is the default and custom intensity stays within the compositing range") {
	using KT1::Looks::BloomMix;
	KT1_CHECK(BloomMix(100.0f) == 0.55f && BloomMix(50.0f) == 0.5f * BloomMix(100.0f));
	KT1_CHECK(BloomMix(-1.0f) == BloomMix(25.0f) && BloomMix(200.0f) == BloomMix(150.0f));
	KT1_CHECK(BloomMix(150.0f) > BloomMix(100.0f) && BloomMix(150.0f) < 1.0f);
}

KT1_CASE("WATER-COAST-SCHEDULE", "a pending coast upload is consumed even when drawing skips or repeats simulation frames") {
	WaterCoast::Schedule coast;
	using WaterCoast::Task;
	KT1_CHECK(coast.Next(11, false, false) == Task::Idle);
	KT1_CHECK(coast.Next(11, false, true) == Task::Upload);
	KT1_CHECK(coast.Next(11, true, true) == Task::Idle);
	KT1_CHECK(coast.Next(15, true, true) == Task::Idle);
	KT1_CHECK(coast.Next(22, true, true) == Task::Apply);
	KT1_CHECK(coast.Next(27, false, true) == Task::Upload);
	KT1_CHECK(coast.Next(33, true, false) == Task::Apply);
}

// RND-006 v5 P, the rule: an emitter's cut-off of 150 map units is the width of the view at the emitter. The cut is asked only when
// a particle is made (ExplosionGenerator Explosion, ShotTrackEmit), so those in the air live on; seeing that is the scene's part.
KT1_CASE("RND-006-P", "no new particles once the view is wider at the emitter than its cut-off") {
	constexpr float CUT = 150.0f * 8.0f, TAN_30 = 0.57735f;     // half of a 60 degree horizontal field of view
	const float scale = EffectCutScale(1.0f, TAN_30);
	const auto made = [&](float width, float detail) { return EffectVisible(width / (2.0f * TAN_30), CUT, scale * detail); };
	KT1_CHECK(made(1190.0f, 1.0f) && !made(1210.0f, 1.0f));
	KT1_CHECK(!EffectVisible(1100.0f, CUT, scale));             // 1,100 deep is 1,270 wide: past it, though the depth is not
	KT1_CHECK(made(1210.0f, 1.05f) && !made(1190.0f, 0.95f));   // the detail option scales the cut (R14)
	KT1_CHECK(EffectCutScale(0.8f, 0.0f) == 0.8f);              // no field of view known: the depth, as before
	KT1_CHECK(EffectVisible(1.0e6f, CUT, EffectCutScale(0.0f, TAN_30)));   // detail 0: culling off
}

// RND-006 v5 Q
KT1_CASE("RND-006-Q", "lowest fidelity: a kind flagged off is never made, one flagged on is the same at every level") {
	const int off = FidelityLevel("medium"), on = FidelityLevel("low");
	KT1_CHECK(!EffectAtFidelity(off, 0) && EffectAtFidelity(off, 1) && EffectAtFidelity(off, 2));
	for (int level = 0; level <= 2; ++level) KT1_CHECK(EffectAtFidelity(on, level));
}

KT1_CASE("VIEW-FX-DEPTH", "a particle uses its own depth and detail scale, with an inclusive cutoff and explicit opt-out") {
	KT1_CHECK(EffectVisible(600.0f, 1200.0f, 0.5f));
	KT1_CHECK(!EffectVisible(601.0f, 1200.0f, 0.5f));
	KT1_CHECK(EffectVisible(601.0f, 1200.0f, 1.0f));
	KT1_CHECK(EffectVisible(2401.0f, 1200.0f, 0.0f));
	KT1_CHECK(EffectVisible(2401.0f, 0.0f, 1.0f));
	KT1_CHECK(EffectVisible(2401.0f, -1.0f, 1.0f));
}

namespace {
bool Near(float a, float b, float eps = 0.001f) { return std::fabs(a - b) <= eps; }

// DESIGN: sweeps of this test's own; the defaults have none
DetailConfig TestDetail() {
	DetailConfig d;
	d.sweeps = {
		{"models", {100, 140}, {200, 220}, {240, 260}},
		{"models_small", {50, 70}, {80, 100}, {90, 130}},
		{"plants", {300, 340}, {400, -1}, {400, 500}},
	};
	return d;
}

ViewRow Row(const char* gate, const char* unit, float from, float to) {
	ViewRow r;
	r.gate = gate;
	r.unit = unit;
	r.from = from;
	r.to = to;
	return r;
}
}

KT1_CASE("VIEW-LEVEL", "the level at each bound, the band for one level, none at the icon switch") {
	const ZoomBounds b;
	KT1_CHECK_EQ(RawLevel(b, 449.9f), 0);
	KT1_CHECK_EQ(RawLevel(b, 450), 1);
	KT1_CHECK_EQ(LevelFor(b, 460, 0, false), 0);                   // inside 5 percent
	KT1_CHECK_EQ(LevelFor(b, 473, 0, false), 1);
	KT1_CHECK_EQ(LevelFor(b, 440, 1, false), 1);
	KT1_CHECK_EQ(LevelFor(b, 427, 1, false), 0);
	KT1_CHECK_EQ(LevelFor(b, 1036, 3, false), 4);                  // the icon switch: one step
	KT1_CHECK_EQ(LevelFor(b, 1035, 4, false), 3);
	KT1_CHECK_EQ(LevelFor(b, 5000, 0, false), 6);                  // a jump takes no band
	KT1_CHECK_EQ(LevelFor(b, 100, 3, true), 7);
	KT1_CHECK_EQ(LevelFor(b, 460, ZOOM_NONE, false), 1);
}

KT1_CASE("VIEW-DETAIL", "the detail option scales by the ratio of bracket midpoints") {
	const DetailConfig d = TestDetail();
	KT1_CHECK_EQ(DetailIndex(d, 39), 0);
	KT1_CHECK_EQ(DetailIndex(d, 40), 1);
	KT1_CHECK_EQ(DetailIndex(d, 99), 1);
	KT1_CHECK_EQ(DetailIndex(d, 100), 2);
	KT1_CHECK(DetailFactor(d, "models", 1) == 1);
	KT1_CHECK(Near(DetailFactor(d, "models", 0), 120.0f / 210.0f));
	KT1_CHECK(Near(DetailFactor(d, "models", 2), 250.0f / 210.0f));
	KT1_CHECK(DetailFactor(d, "plants", 2) == 1);                  // the middle bracket is open
	KT1_CHECK(Near(DetailFactor(d, "plants", 0), 320.0f / 400.0f));
	KT1_CHECK(DetailFactor(d, "effects", 0) == DetailFactor(d, "models_small", 0));
	KT1_CHECK(DetailFactor(d, "nothing", 0) == 1);
	KT1_CHECK(DetailFactor(DetailConfig(), "models", 0) == 1);     // no sweep by default
}

// RND-006 R14. PARITY: faf-re render/RCamManager.cpp 30 to 33 and 330 (1.2, 1.0, 0.9); FAF lua/options/options.lua 1743 to 1744
// (0.70, set over the factor, not times it). The game's data gives these numbers (data/kt1/viewsettings.json).
KT1_CASE("RND-006-L", "every cut-off lies at the middle value's zoom divided by the option's factor: 1.2, 1, 0.9, extreme 0.70") {
	ViewSettingsConfig c;
	c.detail = TestDetail();                       // a factor for the option goes before the sweeps
	c.detail.lowest_below = 31;
	c.detail.highest_from = 120;
	c.detail.extreme_from = 200;
	constexpr float FACTOR[DETAILS] = {1.2f, 1.0f, 0.9f, 0.70f};
	std::copy(std::begin(FACTOR), std::end(FACTOR), c.detail.measure_factor);
	KT1_CHECK(DetailIndex(c.detail, 30) == 0 && DetailIndex(c.detail, 60) == 1 && DetailIndex(c.detail, 120) == 2);
	KT1_CHECK(DetailIndex(c.detail, 150) == 2 && DetailIndex(c.detail, 200) == 3);
	c.rows = {Row("bars", "elmos", 0, 1600), Row("plants", "scale", 0, NO_END), Row("own", "elmos", 0, 100)};
	c.rows[0].sweep = "bars";
	c.rows[1].sweep = "plants";
	c.rows[2].detail[0] = 0.5f;
	c.rows[2].detail[2] = 2.0f;
	c.model_cull.early = false;
	ViewTable table;
	KT1_CHECK(CompileRows(c, table));
	for (int i = 0; i < DETAILS; ++i) {
		for (const char* kind : {"models", "models_small", "models_lead", "bars", "icons", "plants", "effects"})
			KT1_CHECK(Near(DetailFactor(c.detail, kind, i) * FACTOR[i], 1.0f));
		KT1_CHECK(Near(CullZoom(c, ModelClass::Large, i) * FACTOR[i], CullZoom(c, ModelClass::Large, 1), 0.01f));
		KT1_CHECK(Near(DecalMeasure(c.detail, 1000.0f, i), 1000.0f * FACTOR[i], 0.01f));     // a decal's cut-off moves with the rest
		KT1_CHECK(Near(End(table.gates[0], i) * FACTOR[i], 1600.0f, 0.01f));
		KT1_CHECK(Near(Factor(table.gates[1], i) * FACTOR[i], 1.0f));
	}
	KT1_CHECK(End(table.gates[2], 0) == 50 && End(table.gates[2], 2) == 200 && End(table.gates[2], 3) == 200);   // a row's own factors
	KT1_CHECK(Near(End(table.gates[0], 3), 1600.0f / 0.70f, 0.01f));      // not 0.9 x 0.70
	KT1_CHECK_EQ(DetailIndex(TestDetail(), 200), 2);                      // no extra value by default
}

KT1_CASE("VIEW-GATES", "rows hold by level or distance; a row is written only when its bit moves") {
	ViewSettingsConfig c;
	c.rows = {Row("shadow", "level", 0, 1), Row("far", "elmos", 1000, NO_END)};
	c.rows[0].target = "SupComX";
	c.rows[0].value = 1;
	c.rows[0].write_other = true;
	c.rows[0].other_value = 7;
	c.rows[1].hysteresis = 0.1f;
	ViewState s;
	KT1_CHECK(CompileRows(c, s.table));
	ViewInputs in;
	in.distance = 300;
	std::vector<int> rows;
	KT1_CHECK(UpdateView(s, c, in));
	RowsToWrite(s, c, rows);
	KT1_CHECK_EQ(rows.size(), size_t(1));
	KT1_CHECK_EQ(s.log.Writes().back().value, 1.0f);
	rows.clear();
	KT1_CHECK(!UpdateView(s, c, in));
	RowsToWrite(s, c, rows);
	KT1_CHECK(rows.empty());
	in.distance = 1050;                                           // inside the far row's band: not yet
	UpdateView(s, c, in);
	KT1_CHECK_EQ(HoldingRow(s, c, FindGate(c, "far")), -1);
	RowsToWrite(s, c, rows);                                      // the shadow row stopped holding
	KT1_CHECK_EQ(s.log.Writes().back().value, 7.0f);
	in.distance = 1200;
	UpdateView(s, c, in);
	KT1_CHECK_EQ(HoldingRow(s, c, FindGate(c, "far")), 1);
	in.distance = 950;                                            // leaves late
	UpdateView(s, c, in);
	KT1_CHECK_EQ(HoldingRow(s, c, FindGate(c, "far")), 1);
	KT1_CHECK_EQ(FindGate(c, "none"), -1);
}

KT1_CASE("VIEW-SHADOW", "under the cap the setting scales the cut, the top step is the cap; a 2 percent band") {
	const ShadowCutConfig c;
	KT1_CHECK_EQ(ShadowClamp(c, 20), 100);
	KT1_CHECK_EQ(ShadowClamp(c, 1000), 600);
	KT1_CHECK_EQ(ShadowClamp(c, 304), 300);
	KT1_CHECK_EQ(ShadowClamp(c, 306), 310);
	const float cut = ShadowCutZoom(c, 600, true);
	KT1_CHECK(cut == 102.5f);                                       // the top step is the cap
	KT1_CHECK(ShadowCutZoom(c, 300, true) == 51.25f);               // half the range: half the cap
	KT1_CHECK(ShadowCutZoom(c, 590, true) < cut);                   // every step below the top moves the cut
	KT1_CHECK(ShadowCutZoom(c, 2000, true) == cut);                 // out of range: clamped to the top
	KT1_CHECK(ShadowCutZoom(c, 300, false) == 300);
	KT1_CHECK(!ShadowNext(false, cut * 1.019f, cut, c.hysteresis));
	KT1_CHECK(ShadowNext(false, cut * 1.021f, cut, c.hysteresis));
	KT1_CHECK(ShadowNext(true, cut * 0.981f, cut, c.hysteresis));
	KT1_CHECK(!ShadowNext(true, cut * 0.979f, cut, c.hysteresis));
	KT1_CHECK_EQ(int(ShadowMask(c, 255, true)), 255 - 48);
	KT1_CHECK_EQ(int(ShadowMask(c, 207, false)), 255);
	KT1_CHECK_EQ(int(ShadowMask(c, 0, false)), 0);
	IdSweep sweep;
	const std::vector<int32_t> ids = {1, 2, 3, 4, 5};
	StartSweep(sweep, ids, true);
	std::vector<int32_t> out;
	KT1_CHECK(!StepSweep(sweep, 3, out));
	KT1_CHECK(StepSweep(sweep, 3, out));
	KT1_CHECK(out == ids);
}

KT1_CASE("VIEW-MODEL", "removal zoom by class, the detail factor and the 1500 cap") {
	ViewSettingsConfig c;
	c.detail = TestDetail();
	c.detail.sweeps.push_back({"models_lead", {100, 120}, {140, 160}, {180, 200}});
	KT1_CHECK(ClassOf(c.model_cull, {"x", 2, 2, true}) == ModelClass::Lead);
	KT1_CHECK(ClassOf(c.model_cull, {"a_cmd_b", 6, 6, false}) == ModelClass::Large);
	KT1_CHECK(ClassOf(c.model_cull, {"x", 2, 6, false}) == ModelClass::Small);
	KT1_CHECK(ClassOf(c.model_cull, {"x", 6, 6, false}) == ModelClass::Large);
	KT1_CHECK(CullZoom(c, ModelClass::Large, 1) == 1500);
	KT1_CHECK(CullZoom(c, ModelClass::Small, 0) < 1500);
	c.model_cull.early = false;
	KT1_CHECK(CullZoom(c, ModelClass::Lead, 1) == 236.5f * 8);
	KT1_CHECK(CullZoom(c, ModelClass::Small, 1) == 1760);
	KT1_CHECK(CullZoom(c, ModelClass::Large, 1) == 3680);
	KT1_CHECK(Near(CullZoom(c, ModelClass::Lead, 0), 236.5f * 8 * 110.0f / 150.0f, 0.01f));
}

KT1_CASE("VIEW-WRECK", "a wreck takes the farthest zoom of its units; an experimental's is never cut") {
	WreckZoom w;
	MergeWreckZoom(w, 900, false);
	MergeWreckZoom(w, 1200, false);
	MergeWreckZoom(w, 900, false);
	KT1_CHECK(w.zoom == 1200);
	KT1_CHECK(!w.never);
	MergeWreckZoom(w, 0, true);
	MergeWreckZoom(w, 900, false);
	KT1_CHECK(w.never);
}

KT1_CASE("VIEW-WRECK-PROP", "16-058: map wrecks stay hidden until both gates clear and use the current shadow distance") {
	ViewSettingsConfig c;
	CullState wrecks;
	PropState props;
	wrecks.Init(16);
	props.Init(16);
	const auto w = wrecks.index.Add(4);
	const auto p = props.index.Add(4);
	wrecks.hidden[w] = 1;
	KT1_CHECK(FeatureMask(wrecks, props, 4, 63, c, false, false) == 0);
	props.hiddenBy[p] = HIDDEN_BY_ZOOM;
	KT1_CHECK(FeatureMask(wrecks, props, 4, 0, c, false, false) == 0);
	wrecks.hidden[w] = 0;
	KT1_CHECK(FeatureMask(wrecks, props, 4, 0, c, true, false) == 0);
	wrecks.Clear();
	props.hiddenBy[p] = 0;
	KT1_CHECK(FeatureMask(wrecks, props, 4, 0, c, true, false) == 15);
	props.hiddenBy[p] = HIDDEN_BY_DISTANCE;
	KT1_CHECK(FeatureMask(wrecks, props, 4, 15, c, true, false) == 0);
	props.hiddenBy[p] = 0;
	KT1_CHECK(FeatureMask(wrecks, props, 4, 0, c, false, false) == 63);
}

KT1_CASE("VIEW-CULL", "a set is switched at its zoom; a new object takes its set's state") {
	CullState s;
	s.Init(16);
	std::vector<MaskWrite> out;
	AddCullable(s, 1, 1500, out);
	AddCullable(s, 2, 900, out);
	StepCull(s, 899, out);
	KT1_CHECK(out.empty());
	StepCull(s, 1500, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	out.clear();
	AddCullable(s, 3, 1500, out);                                 // arrives culled
	KT1_CHECK_EQ(out.size(), size_t(1));
	KT1_CHECK(out[0].hide);
	out.clear();
	RemoveCullable(s, 1);
	RestoreCull(s, out);
	KT1_CHECK_EQ(out.size(), size_t(2));                          // the removed one is not written
	KT1_CHECK(!out[0].hide);
}

KT1_CASE("VIEW-REFLECT", "reflections fade with the tank's screen length, in 32 steps") {
	const ZoomSwitchConfig c;
	KT1_CHECK(ReflectionStrength(c, 200, 1, 1080, 45) == 1);
	KT1_CHECK(ReflectionStrength(c, 5000, 1, 1080, 45) == 0);
	const float s = ReflectionStrength(c, 1500, 1, 1080, 45);
	KT1_CHECK(s > 0);
	KT1_CHECK(s < 1);
	KT1_CHECK(Near(s * 32, std::floor(s * 32 + 0.5f)));
	KT1_CHECK(ReflectionStrength(c, 1500, 0.5f, 1080, 45) < s);    // 50 percent switches off nearer
	KT1_CHECK(Near(TankPixels(DistanceForPixels(12, 1080, 45, 19.3f), 1080, 45, 19.3f), 12));
	KT1_CHECK(ZoomSwitchLevel(c, 25) == 0.25f);
	KT1_CHECK(ZoomSwitchLevel(c, 0.5f) == 0.5f);
	KT1_CHECK(ZoomSwitchLevel(c, 70) == 0.5f);
}

KT1_CASE("VIEW-PROPCUT", "a kind's last distance, scaled, with the play-zoom floor; its size class") {
	PropCullConfig c;
	c.last_by_size[0] = 80;                                        // DESIGN: this test's own, under the floor below
	const auto prop = [](const char* cls, float sideUnits, bool wreck = false) {
		PropFacts f;
		f.propClass = cls;
		f.side = sideUnits * 8;
		f.wreck = wreck;
		return f;
	};
	KT1_CHECK(PropCut(c, prop("knockable_single", 0), 0.5f) == 2000);
	KT1_CHECK(PropCut(c, prop("boulder_small", 0), 0.5f) == 640);      // under the floor of 700: its own distance holds
	KT1_CHECK(PropCut(c, prop("boulder_medium", 0), 0.5f) == 1280);
	KT1_CHECK(PropCut(c, prop("tree", 9), 0.5f) == 5600);              // longest kinds outlast the plants (RND-003 v4 R5)
	KT1_CHECK(PropCut(c, prop("boulder_large", 0), 0.5f) == 5600);     // large rocks take the longest distance
	KT1_CHECK(PropCut(c, prop("tree", 9), 0) == 0);
	KT1_CHECK(PropCut(c, prop("", 1), 0.5f) == NO_END);
	KT1_CHECK(PropCut(c, prop("tree", 1, true), 0.5f) == NO_END);
	PropFacts decor = prop("", 1, true);
	decor.decor = true;
	KT1_CHECK(PropCut(c, decor, 0.5f) == 2000);
	KT1_CHECK_EQ(PropSize(c, prop("knockable_cluster", 9)), 0);
	KT1_CHECK_EQ(PropSize(c, prop("tree", 9)), 2);
	KT1_CHECK_EQ(PropSize(c, prop("tree", 1.0f)), 1);
}

KT1_CASE("VIEW-PROPS", "cells switch whole or prop by prop; own distance and zoom gate combine") {
	const ViewSettingsConfig c;
	PropState s;
	s.Init(16);
	std::vector<MaskWrite> out;
	PropFacts plant;
	plant.propClass = "knockable_single";
	plant.x = 100;
	plant.z = 100;
	AddProp(s, c.props, 3, plant, 1000, out);
	plant.x = 400;
	AddProp(s, c.props, 7, plant, 1000, out);
	const float inside[3] = {100, 0, 100}, through[3] = {-700, 0, 100};
	PropDistancePass(s, c.props, inside, out);
	KT1_CHECK(out.empty());
	PropDistancePass(s, c.props, through, out);                    // 800 and 1100 elmos away
	KT1_CHECK_EQ(out.size(), size_t(1));
	KT1_CHECK_EQ(out[0].id, 7);
	out.clear();
	PropZoomPass(s, c, 5000, 1, out);                              // gone: only the shown one changes
	KT1_CHECK_EQ(out.size(), size_t(1));
	KT1_CHECK_EQ(out[0].id, 3);
	out.clear();
	PropZoomPass(s, c, 100, 1, out);
	KT1_CHECK_EQ(out.size(), size_t(1));                           // 7 stays beyond its own distance
	RemoveProp(s, 3);
	out.clear();
	RestoreProps(s, out);
	KT1_CHECK_EQ(out.size(), size_t(1));
	KT1_CHECK_EQ(s.index.Size(), 1);
}

KT1_CASE("VIEW-LOOK", "the ground look moves only by a step or onto an end") {
	const GroundLookConfig c;
	KT1_CHECK(LookFar(c, 1500) == 0);
	KT1_CHECK(LookFar(c, 4800) == 1);
	KT1_CHECK(LookNear(c, 450) == 1);
	KT1_CHECK(LookNear(c, 1500) == 0);
	SceneState s;
	KT1_CHECK(LookMoved(s, c, 0, 0));
	s.lookFar = 0;
	s.lookNear = 0.5f;
	KT1_CHECK(!LookMoved(s, c, 0, 0.505f));
	KT1_CHECK(LookMoved(s, c, 0, 0.52f));
	s.lookNear = 0.995f;
	KT1_CHECK(LookMoved(s, c, 0, 1));
	GroundLook base;
	base.diffuse[0] = 1;
	base.splat[0] = 0.4f;
	const GroundLook l = ApplyLook(c, base, 1, 1);
	KT1_CHECK(Near(l.diffuse[0], 1.0f));                       // the Lua's dimming never ran: none by default
	KT1_CHECK(l.splat[0] == 0.4f);
	GroundLookConfig dimmed;
	dimmed.near_dim = 0.35f;
	KT1_CHECK(Near(ApplyLook(dimmed, base, 1, 1).diffuse[0], 0.65f));
}

KT1_CASE("VIEW-WATER", "the far cut gives the player's mode back; dynamic water is replaced") {
	const WaterConfig c;
	SceneState s;
	KT1_CHECK_EQ(FarWaterMode(s, c, 1, 4), NO_WATER_MODE);
	KT1_CHECK_EQ(FarWaterMode(s, c, 2, 4), 0);
	KT1_CHECK_EQ(FarWaterMode(s, c, 3, 0), NO_WATER_MODE);
	KT1_CHECK_EQ(FarWaterMode(s, c, 1, 0), 4);
	FarWaterMode(s, c, 2, 4);
	KT1_CHECK_EQ(FarWaterMode(s, c, 1, 1), NO_WATER_MODE);         // someone else's mode stays
	KT1_CHECK_EQ(GuardWaterMode(c, 2), 4);
	KT1_CHECK_EQ(GuardWaterMode(c, 4), NO_WATER_MODE);
}

KT1_CASE("VIEW-FX-FIDELITY", "an effect element is made at its lowest fidelity level and above, never below") {
	KT1_CHECK(FidelityLevel("low") == 0 && FidelityLevel("medium") == 1 && FidelityLevel("high") == 2 && FidelityLevel("") == 0);
	KT1_CHECK(EffectAtFidelity(FidelityLevel("low"), 0));
	KT1_CHECK(!EffectAtFidelity(FidelityLevel("medium"), 0) && EffectAtFidelity(FidelityLevel("medium"), 1));
	KT1_CHECK(!EffectAtFidelity(FidelityLevel("high"), 1) && EffectAtFidelity(FidelityLevel("high"), 2));
}

KT1_CASE("RND-006-P-R8", "R8: an emitter with cut-off 150 stops making particles past 150 at the emitter, and not before") {
	KT1_CHECK(EffectVisible(149.0f, 150.0f, 1.0f));
	KT1_CHECK(EffectVisible(150.0f, 150.0f, 1.0f));     // the boundary itself still emits
	KT1_CHECK(!EffectVisible(151.0f, 150.0f, 1.0f));    // past it: no new particle (the gate is on emission only)
	KT1_CHECK(!EffectVisible(5000.0f, 150.0f, 1.0f));
}

KT1_CASE("RND-006-Q-R8", "R8: at the lowest fidelity an effect kind flagged off is never made; a kind flagged on is unchanged") {
	KT1_CHECK(!EffectAtFidelity(FidelityLevel("medium"), 0));   // flagged off at the lowest value
	KT1_CHECK(!EffectAtFidelity(FidelityLevel("high"), 0));
	KT1_CHECK(EffectAtFidelity(FidelityLevel("low"), 0));       // flagged on everywhere
	KT1_CHECK(EffectAtFidelity(FidelityLevel("medium"), 1) && EffectAtFidelity(FidelityLevel("high"), 2));
}

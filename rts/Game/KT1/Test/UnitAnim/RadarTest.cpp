/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the radar look of scripts/pm/radar.lua deploys mast by mast and petal by petal,
// sweeps, and stows in the reverse order, waking where the Lua thread would (its Sleeps, and the frame a piece stops).

#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/SaveBlock.h"
#include "Game/KT1/Core/UnitAnim/Radar.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::UnitAnim;

constexpr int FRAME_MS = 33;    // DESIGN: base unit_script.lua at 30 Hz
constexpr int MOVE_FRAMES = 21;   // a mast stage of 0.7 s; the piece "stops" this many frames after its Move

struct Sim {
	RadarState s;
	std::vector<RadarCall> calls, all;
	int moveDoneAt = -1;   // the frame the waited piece stops
	void Frame(int f, bool active) {
		calls.clear();
		if (f == 0) Radar::Start(s, f, active, FRAME_MS, calls);
		else Radar::StepSleep(s, f, active, FRAME_MS, calls);
		Track(f);
		// after the frame's animation
		std::vector<RadarCall> more;
		const bool done = s.wait != DW_SLEEP && moveDoneAt >= 0 && f >= moveDoneAt;
		Radar::StepAnim(s, f, active, done, FRAME_MS, more);
		calls.insert(calls.end(), more.begin(), more.end());
		Track(f);
	}
	void Track(int f) {
		for (const RadarCall& c : calls) {
			if (c.op == DO_MOVE || c.op == DO_TURN) moveDoneAt = f + MOVE_FRAMES;
		}
		all.insert(all.end(), calls.begin(), calls.end());
		calls.clear();
	}
};

} // namespace

KT1_CASE("ANM-RADAR-01", "an active radar deploys: three masts, six petals of 21 steps, then the sweep") {
	Sim r;
	int f = 0;
	for (; f < 2000 && r.s.phase != DP_DEPLOYED; ++f) r.Frame(f, true);
	KT1_CHECK(r.s.phase == DP_DEPLOYED && r.s.sweeping && r.s.masts == 3 && r.s.petals == 6);
	KT1_CHECK_EQ(r.s.tDeploy, 0);
	KT1_CHECK_EQ(r.s.tMasts, 3 * MOVE_FRAMES);
	KT1_CHECK_EQ(Radar::PetalSteps(), 21);
	KT1_CHECK_EQ(r.s.tPetals, 3 * MOVE_FRAMES + 6 * 21);   // a petal: 21 one-frame steps, the next starts in the frame the last ends
	KT1_CHECK_EQ(r.s.tSweep, r.s.tPetals);
	int moves = 0, sets = 0, spins = 0;
	for (const RadarCall& c : r.all) { moves += c.op == DO_MOVE; sets += c.op == DO_TURN_NOW; spins += c.op == DO_SPIN; }
	KT1_CHECK_EQ(moves, 3);
	KT1_CHECK_EQ(sets, 6 * 22 * 3);   // 21 steps and the final set, three angles each
	KT1_CHECK_EQ(spins, 1);
	KT1_CHECK(r.all.back().op == DO_SPIN && std::fabs(r.all.back().a - Radar::SWEEP_DPS * Radar::DEG) < 1e-6f);
}

KT1_CASE("ANM-RADAR-02", "switched off it stows in reverse: spin forward, petals 6..1, masts 3..1") {
	Sim r;
	int f = 0;
	for (; r.s.phase != DP_DEPLOYED; ++f) r.Frame(f, true);
	const int off = f + 5;
	for (; f < off; ++f) r.Frame(f, true);
	r.all.clear();
	for (; f < off + 2000 && r.s.phase != DP_STOWED; ++f) r.Frame(f, false);
	KT1_CHECK(r.s.phase == DP_STOWED && r.s.masts == 0 && r.s.petals == 0 && !r.s.sweeping);
	KT1_CHECK(r.all.size() > 2 && r.all[0].op == DO_STOP_SPIN && r.all[1].op == DO_TURN && r.all[1].a == 0);
	KT1_CHECK(r.s.tStow >= off && r.s.tStow <= off + 3);   // the next look of the Sleep(100) loop
	KT1_CHECK_EQ(r.s.tFwd, r.s.tStow + MOVE_FRAMES);
	KT1_CHECK_EQ(r.s.tClosed, r.s.tFwd + 6 * 21);
	KT1_CHECK_EQ(r.s.tStowed, r.s.tClosed + 3 * MOVE_FRAMES);
	std::vector<int> order;   // the petal slots in the order they move
	for (const RadarCall& c : r.all) if (c.op == DO_TURN_NOW && (order.empty() || order.back() != c.slot)) order.push_back(c.slot);
	KT1_CHECK(order.size() == 6 && order[0] == RD_PETAL0 + 5 && order[5] == RD_PETAL0);
	std::vector<int> masts;
	for (const RadarCall& c : r.all) if (c.op == DO_MOVE) masts.push_back(c.slot);
	KT1_CHECK(masts == std::vector<int>({2, 1, 0}) && r.all.back().a == 0);
}

KT1_CASE("ANM-RADAR-03", "an inactive new radar stays stowed and only looks every 3 frames; turning off mid-deploy finishes the step") {
	Sim r;
	for (int f = 0; f < 30; ++f) r.Frame(f, false);
	KT1_CHECK(r.all.empty() && r.s.phase == DP_STOWED && r.s.wakeAt == 30);
	Sim d;
	int f = 0;
	for (; f < 10; ++f) d.Frame(f, true);   // mast1 rising
	KT1_CHECK(d.s.at == DA_MAST_UP && d.s.masts == 0);
	for (; f < 400 && !(d.s.phase == DP_STOWED && d.s.masts == 0 && f > 30); ++f) d.Frame(f, false);
	KT1_CHECK_EQ(d.s.masts, 0);   // the risen mast came down again
	int ups = 0, downs = 0;
	for (const RadarCall& c : d.all) if (c.op == DO_MOVE) (c.a > 0 ? ups : downs)++;
	KT1_CHECK(ups == 1 && downs == 1);
}

KT1_CASE("ANM-RADAR-04", "the hinge rotation at 0 is no turn and at pi/4 matches the Lua's Euler angles") {
	std::vector<RadarCall> c;
	Radar::Set(1, 0, c);   // petal2: axis -x
	KT1_CHECK(c.size() == 3 && std::fabs(c[0].a) < 1e-6f && std::fabs(c[1].a) < 1e-6f && std::fabs(c[2].a) < 1e-6f);
	c.clear();
	Radar::Set(1, Radar::PI / 4, c);   // an eighth of a turn about -x: only the x angle
	KT1_CHECK(std::fabs(c[0].a - Radar::PI / 4) < 1e-4f && c[0].axis == 0 && std::fabs(c[2].a) < 1e-4f);
}

KT1_CASE("ANM-RADAR-SCRIPT-RESUME", "the saved script wait resumes the current mast before stowing a suspended radar") {
	Sim prior;
	for (int f = 0; f < 10; ++f) prior.Frame(f, true);
	KT1_CHECK(prior.s.at == DA_MAST_UP && prior.s.wait == DW_MOVE && prior.s.masts == 0);

	constexpr int RADARS = 6;   // DESIGN: enough records for a too-large per-record minimum to reject an intact v6 chunk
	Saved saved;
	saved.ramIds = {4};
	saved.rams.resize(1);
	saved.rams.front().orderedWake = true;
	RadarSaved radar;
	radar.s = prior.s;
	radar.scriptWake = true;
	for (int i = 0; i < RADARS; ++i) {
		saved.radarIds.push_back(7 + i);
		saved.radars.push_back(radar);
	}
	using namespace KT1::Core::Registry;
	Writer writer;
	Save(saved, writer);
	const std::string v8 = writer.Bytes();
	const std::string v7 = v8.substr(0, v8.size() - RADARS);   // v7 ended before the radar ownership trailer
	const std::string v6 = v7.substr(0, v7.size() - saved.rams.size());   // v6 ended before the ram ownership trailer

	const auto restore = [](uint32_t version, const std::string& bytes, Saved& result) {
		std::vector<Chunk> chunks;
		std::string why;
		if (!ReadBlock(WriteBlock({{"UnitAnim", version, bytes}}), chunks, why)) return why;
		return RestoreChunk(chunks, "UnitAnim", MIN_REGISTRY_SAVE_VERSION, SAVE_VERSION,
			[&result](Reader& in, uint32_t v) { return Load(result, in, 100, v); });
	};
	Saved result;
	const bool restored = restore(8, v8, result).empty() && result.radarIds == saved.radarIds;
	KT1_CHECK(restored);
	if (!restored) return;
	KT1_CHECK(result.radars.back().scriptWake && result.radars.back().s.wait == DW_MOVE);
	KT1_CHECK(result.rams.front().orderedWake);
	Saved old7, old6, refused;
	const bool read7 = restore(7, v7, old7).empty() && old7.radarIds == saved.radarIds;
	const bool read6 = restore(6, v6, old6).empty() && old6.radarIds == saved.radarIds;
	KT1_CHECK(read7 && read6);
	if (read7 && read6) {
		KT1_CHECK(!old7.radars.back().scriptWake && old7.rams.front().orderedWake);
		KT1_CHECK(!old6.radars.back().scriptWake && !old6.rams.front().orderedWake);
		KT1_CHECK(old6.radars.back().s.at == DA_MAST_UP && old6.radars.back().s.wait == DW_MOVE);
	}
	KT1_CHECK(restore(5, v6, refused) == "UnitAnim: save version 5, this engine reads 6 through 8");
	KT1_CHECK(restore(9, v8, refused) == "UnitAnim: save version 9, this engine reads 6 through 8");
	KT1_CHECK(restore(6, v6 + "x", refused) == "UnitAnim: its chunk did not read back");

	Sim resumed;
	resumed.s = result.radars[0].s;
	resumed.moveDoneAt = prior.moveDoneAt;
	for (int f = 10; f <= 2 * MOVE_FRAMES + 3; ++f) resumed.Frame(f, false);
	KT1_CHECK(resumed.s.phase == DP_STOWED && resumed.s.masts == 0 && resumed.s.tStow == MOVE_FRAMES + 3);
	KT1_CHECK(resumed.all.size() == 1 && resumed.all[0].op == DO_MOVE && resumed.all[0].slot == 0 && resumed.all[0].a == 0);
}

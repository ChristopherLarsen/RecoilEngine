/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 sound cues core cases (LUA-FREE H06 part 2): a state saved in a busy fight (units added and swap-removed, the
// limit full, limited rows, beam gaps and loops, movement, loops, fuel, capture, layers, shields, barrel tracking, charge
// episodes, names first raised mid-game) and
// loaded into a fresh state writes the same bytes and runs on bit for bit as the unbroken one; another unit limit or
// config, a used state, a value out of range, and every cut of the chunk are refused.

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Cues/CueSave.h"
#include "Game/KT1/Test/KT1Test.h"

#include <string>
#include <vector>

using namespace KT1::Core::Cues;
using KT1::Core::Rate;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t SPS = 10;
constexpr int32_t MAX_UNITS = 64;
constexpr int32_t WEAPONS = 8;
constexpr int32_t SAVED_AT = 47;     // the busy steps 0 .. this - 1
constexpr int32_t RUN_ON = 120;      // steps after the save
constexpr size_t FIRST_FLAG = 28;    // the first unit's mobile flag: capacity, step, budget, sent, cut, count, id (4 bytes each)

CueConfig Config() {
	CueConfig c;
	c.max_per_step = 5;     // 15 a step at 10: some are cut
	CueRow limited = PlainRow("Explosion", "impact_big");
	limited.min_gap_s = 0.3f;
	limited.max_per_s = 2.0f;
	c.rows.push_back(limited);
	CueRow capped = PlainRow("ProjectileCreated", "fire_heavy");
	capped.max_per_s = 3.0f;
	c.rows.push_back(capped);
	return c;
}

// one step of the fight, the same calls on every state; what the rules answered, as text
std::string Run(CueState& st, const CueParams& p, const CueConfig& c, int32_t s) {
	std::string out;
	const auto put = [&out](int v) { out += std::to_string(v); out += ','; };
	st.log.clear();                                          // as CueSim::Step
	BeginStep(st, p, s);
	if (s % 3 == 0) st.AddUnit((s * 7 + 3) % MAX_UNITS, {s % 2 == 0, s % 4 != 1, s % 3 == 0, s % 6 == 0});   // some units active (port 23-001)
	if (s % 5 == 4) put(st.RemoveUnit((s * 11) % MAX_UNITS) ? 1 : 0);   // swap-remove: slots leave id order
	if (s % 7 == 6) put(st.RemoveUnit((s * 7 + 3 - 21) % MAX_UNITS) ? 1 : 0);
	for (int k = 0; k < 20; ++k) put(Admit(st) ? 1 : 0);    // over the limit: counted as cut
	for (int32_t row = 0; row < static_cast<int32_t>(c.rows.size()); ++row) put(RowAdmit(st, c, row) ? 1 : 0);
	// a beam weapon's admitted hit and its loop, as CueSim drives them: the saved chunk carries beamOn and beamUnit
	const auto beam = [&st, &p, &put](int32_t wd) {
		put(BeamAdmit(st, p, wd) ? 1 : 0);
		const BeamCue bc = BeamLaneStep(st, p, wd);
		put(static_cast<int>(bc));
		if (bc == BeamCue::Start) st.beamUnit[wd] = wd;   // in range as a unit id here (wd < WEAPONS < MAX_UNITS)
		else if (bc == BeamCue::Stop) st.beamUnit[wd] = -1;
	};
	beam(s % WEAPONS);
	beam((s * 3) % WEAPONS);
	const auto live = st.units.AscendingIds();
	const std::vector<int32_t> ids(live.begin(), live.end());
	for (const int32_t id : ids) {
		if (MoveDue(p, id, s)) put(MoveChanged(st, id, (id + s) % 3 == 0) ? 1 : 0);
		put(LoopChanged(st, id, (id * s) % 4 == 0) ? 1 : 0);
		const FuelFacts f{static_cast<float>(100 - (s * id) % 120), 100.0f, id % 2 == 0 ? -1.0f : 0.3f, (s + id) % 6 < 2,
		                  static_cast<float>(50 + (s % 9) * 5), 100.0f};
		put(FuelStep(st, p, id, f));
		if (id % 4 == 1) put(static_cast<int>(CaptureStep(st, p, id, id + 1, (s % 13 == 0) ? 0.0f : 0.01f * static_cast<float>(s % 40))));
		if (id % 9 == 2 && s % 17 == 0) CaptureEnd(st, id);
		if (id % 5 == 0 && s % 11 == 0) FuelForget(st, id);
		put(static_cast<int>(LayerStep(st, id, (s / 4 + id) % 3 == 0)));
		put(static_cast<int>(ShieldStateStep(st, id, (s + id) % 3 - 1, s % 2 == 0)));
		put(ShieldHitAdmit(st, p, id) ? 1 : 0);
		put(static_cast<int>(BarrelStep(st, id, (id + s) % 4 < 2)));   // 23-007
		put(static_cast<int>(ChargeStep(st, id, static_cast<float>((s + id) % 5) / 4.0f)));   // 23-007: 0, .25, .5, .75, complete
		const int32_t cue = CueId(st, "cue_" + std::to_string((s + id) % 11));   // names first heard mid-game
		const float pos[3] = {static_cast<float>(id) * 0.37f, static_cast<float>(s) * 1.5f, -static_cast<float>(id + s) / 7.0f};
		Log(st, id, cue, pos);
	}
	put(st.budget);
	out += std::to_string(st.sent) + "/" + std::to_string(st.cut);
	return out;
}

SimSave BusySim() {
	SimSave sim;
	sim.movesDue = true;
	sim.loopsDue = false;
	sim.refilledByGadget = true;
	sim.moves.push_back({12, 3, 1, 0, {1.25f, 2.5f, -3.75f}, true});
	sim.moves.push_back({40, 0, 0, 0, {0.0f, 0.0f, 0.0f}, false});
	return sim;
}

struct Saved {
	CueConfig config = Config();
	CueParams params;
	CueState state;
	SimSave sim = BusySim();
	std::string bytes;
	Saved() {
		Rate::SetStepsPerSecond(SPS);
		params = MakeParams(config);
		state.Init(MAX_UNITS, WEAPONS, config);
		for (int32_t s = 0; s < SAVED_AT; ++s) Run(state, params, config, s);
		Writer w;
		SaveAll(state, sim, w);
		bytes = w.Bytes();
	}
	SaveLimits Limits() const { return {MAX_UNITS, params.cuesPerStep}; }
	// a fresh state of the same config and the load into it
	bool LoadInto(CueState& st, SimSave& s, const std::string& b, const SaveLimits& l, const CueConfig& c) const {
		st.Init(l.maxUnits, WEAPONS, c);
		Reader r(b);
		return LoadAll(st, s, r, l);
	}
};

} // namespace

KT1_CASE("SND-SAVE-ROUNDTRIP", "a busy state loaded into a fresh one writes the same bytes and runs on bit for bit") {
	Saved a;
	KT1_CHECK(a.state.units.Size() > 3);
	KT1_CHECK(a.state.cut > 0);
	KT1_CHECK(a.state.cueNames.size() > a.config.rows.size());
	KT1_CHECK(!a.state.log.empty());
	bool outOfOrder = false;                                  // the swap-removes left slots out of id order
	const auto slots = a.state.units.SlotIds();
	for (size_t i = 1; i < slots.size(); ++i) outOfOrder = outOfOrder || slots[i] < slots[i - 1];
	KT1_CHECK(outOfOrder);

	CueState b;
	SimSave sim;
	KT1_CHECK(a.LoadInto(b, sim, a.bytes, a.Limits(), a.config));
	Writer again;
	SaveAll(b, sim, again);
	KT1_CHECK(again.Bytes() == a.bytes);
	KT1_CHECK_EQ(sim.refilledByGadget, true);
	KT1_CHECK_EQ(sim.moves.size(), size_t(2));
	KT1_CHECK_EQ(sim.moves[0].pos[2], -3.75f);

	bool same = true;
	for (int32_t s = SAVED_AT; s < SAVED_AT + RUN_ON; ++s) {
		const std::string x = Run(a.state, a.params, a.config, s);
		const std::string y = Run(b, a.params, a.config, s);
		if (x != y) { KT1_CHECK_MSG(false, "step " + std::to_string(s) + ": " + x + " | " + y); same = false; break; }
	}
	KT1_CHECK(same);
	Writer endA, endB;
	SaveAll(a.state, a.sim, endA);
	SaveAll(b, a.sim, endB);
	KT1_CHECK(endA.Bytes() == endB.Bytes());
	KT1_CHECK_EQ(b.sent, a.state.sent);
	KT1_CHECK_EQ(b.cut, a.state.cut);
}

KT1_CASE("SND-SAVE-CUT", "every cut of the chunk, and a byte past its end, are refused") {
	const Saved a;
	int accepted = 0;
	for (size_t n = 0; n < a.bytes.size(); ++n) {
		CueState st;
		SimSave sim;
		if (a.LoadInto(st, sim, a.bytes.substr(0, n), a.Limits(), a.config)) ++accepted;
	}
	KT1_CHECK_EQ(accepted, 0);
	CueState st;
	SimSave sim;
	KT1_CHECK(!a.LoadInto(st, sim, a.bytes + std::string(1, '\0'), a.Limits(), a.config));
}

KT1_CASE("SND-SAVE-REFUSE", "another unit limit or config, a used state and values out of range are refused") {
	const Saved a;
	CueState st;
	SimSave sim;
	SaveLimits other = a.Limits();
	other.maxUnits = MAX_UNITS * 2;
	KT1_CHECK(!a.LoadInto(st, sim, a.bytes, other, a.config));         // another unit limit

	CueConfig fewer = a.config;
	fewer.rows.pop_back();
	KT1_CHECK(!a.LoadInto(st, sim, a.bytes, a.Limits(), fewer));       // another row list
	CueConfig renamed = a.config;
	renamed.rows[0].cue = "shot";
	KT1_CHECK(!a.LoadInto(st, sim, a.bytes, a.Limits(), renamed));     // the same rows, other cue ids

	st.Init(MAX_UNITS, WEAPONS, a.config);
	st.AddUnit(2, {true, false, false});
	Reader used(a.bytes);
	KT1_CHECK(!LoadAll(st, sim, used, a.Limits()));                    // not fresh from Init

	std::string flag = a.bytes;
	flag[FIRST_FLAG] = 2;
	KT1_CHECK(!a.LoadInto(st, sim, flag, a.Limits(), a.config));       // a flag that is not 0 or 1

	SaveLimits tight = a.Limits();
	tight.cuesPerStep = 0;
	CueState budgetState;
	budgetState.Init(MAX_UNITS, WEAPONS, a.config);
	budgetState.budget = 5;
	Writer w;
	SaveAll(budgetState, sim, w);
	KT1_CHECK(!a.LoadInto(st, sim, w.Bytes(), tight, a.config));       // more budget than a step holds

	KT1_CHECK(a.LoadInto(st, sim, a.bytes, a.Limits(), a.config));     // and the good chunk still loads
}

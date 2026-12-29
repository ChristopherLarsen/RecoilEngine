/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 lint: allow-file file-size the native doors of IntelCoverage stand beside the Lua ones until S07 deletes the Lua doors
// KT1 rule: IntelFacts (version 1; LUA-FREE S06). int_coverage's facts pass with the facts held here, read on demand.
//
// Replaces:   the bulk copy of rts/Lua/SupComIntFacts.cpp (Spring.SupComIntFactsRun writes 27 columns into int_coverage's F
//             tables and two fields per source, every frame); that file stands down while this rule is on. The pass itself is
//             the same, line for line, with its pure part in Core/Intel/IntelFactsCore (cells, keys, stamp, shot record, reach).
// Switch:     mod option kt1_intelfacts: 0 (default), 1, check (gamedata/kt1/options/intelfacts.lua). Check is compute-only
//             (checkSafe, KT1Register.h): Lua runs its own pass and reads its own columns; this rule computes into its own,
//             places no circle and writes nothing; int_coverage compares the two (CompareFacts).
// Phase:      none of its own: int_coverage calls Run from its GameFrame where it called SupComIntFactsRun, and every reader
//             comes after it in that GameFrame (design §8). GameFrame here does nothing.
// Config:     the rule's numbers come from int_coverage through Init (int_values.lua, int_cell_values.lua, int_lag_values.lua);
//             times in seconds, converted once to steps (IntelFactsCore Steps::From).
// Timer:      KT1::IntelFacts (each Run call).
// State:      Core/Intel/IntelFactsState.h (Init's cfg, per unit, source and slot), saved with the game (LUA-FREE H06 part 2).
// Lua (synced only), Spring.KT1.IntelFacts (each call in full: game-build docs/engine/rules/intel-facts.md):
//   Init(cfg) -> ok, Source(u, vr, wr, nv, sensors), UnitAnswers(u, upkeepOff, scale), Reset(), Slot(j, u), Fresh(u, on),
//   Unsettle(u), Run(cand, cn, part, f, stamp, all0, shadow, fin, drop, ev, F, lean) -> nRead, nStill, nShot, nFin, nDrop, nEv,
//   Fact(u) -> def, owner, sub, landed, px, pz, fcx, fcz, ccx, ccz; Fact(u, "dr", kind) -> dr, stamps (vision: and stf); Fact(u, "row") (check); Fact(u, "built"),
//   Circle(u), SensorCircle(u, kind) (check mode and cases).
// Determinism: units in the order Lua gives them (ascending slot), per-def and per-unit vectors, no hash order; float maths in
//             the Lua's order (Core), no FMA contraction.

#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <climits>
#include <set>
#include <utility>
#include "Game/KT1/Core/Intel/IntelFactsCore.h"
#include "Game/KT1/Core/Intel/IntelReasons.h"
#include "Game/KT1/Core/Intel/IntelRecharge.h"
#include "Game/KT1/Core/Intel/IntelFactsState.h"
#include "Game/KT1/Rules/Intel/IntelFactsApi.h"
#include "Game/KT1/Rules/Intel/KT1IntelFactsLua.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Lua/SupComIntIndex.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace C = IntelFactsCore;
using namespace IntelFactsLua;

using C::NONE;
using C::NSENS;                                                            // the sensor kinds, fixed order (size)
const char* const SENS_NAME[NSENS] = { "radar", "sonar", "omni", "water_vision" };
constexpr bool SENS_SWITCHED[NSENS] = { true, true, true, false };          // DESIGN: int_coverage SWITCHED (on/off-able)
constexpr bool SENS_POWER[NSENS] = { true, true, false, false };            // DESIGN: int_coverage POWER_FIELD (ECO-003 v9 R5: on/off only)
constexpr int RADAR = 0, SONAR = 1, OMNI = 2, WATER_VISION = 3;                       // DESIGN: indices of SENS_NAME
constexpr float EV_LANDED = 1.0f, EV_UNDER = 2.0f;                          // DESIGN: event codes of ev (int_landed, under water)

// the state (Core/Intel/IntelFactsState.h; saved with the game, LUA-FREE H06 part 2)
using C::Placed;
using C::Sens;
using C::Src;
using C::Unit;
using C::SlotRec;
using C::Cfg;

// DESIGN: cfg.sensors, int_coverage's unitpass_intel_sensors: Lua does the sensor kinds, this pass does them, or shadow
constexpr int SENS_LUA = 0, SENS_ON = 1, SENS_SHADOW = 2;   // DESIGN

// The columns Run still writes into int_coverage's F (lean, SIM-CUTS-RANKED §9): the wide five for every unit read, the rest only
// for the units Lua finishes and the full-record defs (cloakers, jammers, fake contacts), or for every unit when lean is off.
enum Col { C_PX, C_PZ, C_PY, C_PDEF, C_POWN, C_PCLOAK, C_FCX, C_FCZ, C_CCX, C_CCZ, C_VX, C_VZ, C_VKEY, C_SKEY, C_FK, C_CK, C_FB,
	C_CB, C_PSUB, C_PLAND, C_N };
const char* const COL_NAME[C_N] = { "px", "pz", "py", "pdef", "pown", "pcloak", "fcx", "fcz", "ccx", "ccz", "vx", "vz", "vkey", "skey",
	"fk", "ck", "fb", "cb", "psub", "pland" };

// The state it keeps between calls is Core/Intel/IntelFactsState.h's, all of it saved with the game (LUA-FREE H06 part 2).
class IntelFacts : public Rule, private C::State {
public:
	IntelFacts() : Rule(Info()) {}
	~IntelFacts() override { if (live == this) live = nullptr; }
	static inline IntelFacts* live = nullptr;   // the running rule: Recharge is asked per unit and step

	static RuleInfo Info() {
		RuleInfo i{"IntelFacts", 1, true, "LuaRules/Gadgets/int_coverage.lua (facts copy of SupComIntFactsRun)", true};   // default on (proof complete 2026-11-28: check, verify, off/on pairs L12272 and L12276)
		i.checkSafe = true;                                                // compute-only in check (design §8)
		i.persist = Core::Registry::Persist::Saved;                        // LUA-FREE H06 part 2
		return i;
	}

	void Start() override {
		units.assign(unitHandler.MaxUnits(), Unit{});
		srcs.assign(unitHandler.MaxUnits(), Src{});
		waits.assign(unitHandler.MaxUnits(), {});
		live = SwitchMode() == Mode::On ? this : nullptr;
		SimHooks::AddUnitDeleted("IntelFacts", 0, [this](int id) { if (ValidId(id)) waits[id] = {}; });
		// PARITY:IN5 a given unit is a new one there, whose intel works at once (lua.nx2 lua/SimUtils.lua:386, defaultcomponents.lua:53-60)
		SimHooks::AddUnitGiven("IntelFacts", 0, [this](const CUnit* unit, int, int) { if (ValidId(unit->id)) waits[unit->id] = {}; });
		slots.clear();
		redraws.clear();
		const UnitDef* point = unitDefHandler->GetUnitDefByName("spc_vision_point");
		pointDef = point != nullptr ? point->id : -1;
	}

	// after Start on load: everything int_coverage handed it (Init's cfg included: int_coverage does not call Init again after a
	// load, F.efKey) and every unit's, source's and slot's state, as at the save
	uint32_t SaveVersion() const override { return C::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return C::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { C::SaveState(*this, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		C::State got;
		if (!C::LoadState(got, in, version) || got.units.size() != units.size()) return false;   // per unit id: the same unit limit
		static_cast<C::State&>(*this) = std::move(got);
		redraws.clear();
		for (int u = 0; u < (int)srcs.size(); ++u) {
			auto& s = srcs[u];
			if (!s.present || !s.hasV || !s.hasDr) continue;
			if (!C::VisionSettled(s.st, s.sh)) s.calm = false;
			ScheduleRedraw(u, s.st, -1);
		}
		return true;
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Init", LInit);
		LuaPushRawNamedCFunc(L, "Source", LSource);
		LuaPushRawNamedCFunc(L, "UnitAnswers", LUnitAnswers);
		LuaPushRawNamedCFunc(L, "Reset", LReset);
		LuaPushRawNamedCFunc(L, "Slot", LSlot);
		LuaPushRawNamedCFunc(L, "Fresh", LFresh);
		LuaPushRawNamedCFunc(L, "Unsettle", LUnsettle);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "Fact", LFact);
		LuaPushRawNamedCFunc(L, "Circle", LCircle);
		LuaPushRawNamedCFunc(L, "SensorCircle", LSensorCircle);
	}

private:
	static IntelFacts* Self(lua_State* L) {
		IntelFacts* r = static_cast<IntelFacts*>(Registry::Get().Find("IntelFacts"));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	bool ValidId(int u) const { return u >= 0 && u < (int)units.size(); }
	static bool Flag(const std::vector<uint8_t>& v, int d) { return d >= 0 && (size_t)d < v.size() && v[d] != 0; }

	void SetSource(int u, const float* vision, const float* water, bool nv, const float (*sensors)[NSENS]) {   // a sensor radius below 0: none
		Src& s = srcs[u];
		if (vision == nullptr && water == nullptr && !nv && sensors == nullptr) {
			if (s.present) FreeAll(s, u);
			s = Src{};
			units[u].built = false;
			return;
		}
		s.present = true;
		// Removing only ordinary sight leaves other sensors alive, so FreeAll did not run.
		if (vision == nullptr && s.hasV) {
			FreeVision(s, u);
			s.hasDr = false;
			s.dr = 0;
		}
		s.hasV = vision != nullptr; s.vr = s.hasV ? *vision : 0.0f;
		s.hasW = water != nullptr; s.wr = s.hasW ? *water : 0.0f;
		s.nv = nv;
		s.anySens = false;
		for (int k = 0; k < NSENS; ++k) {
			const bool has = sensors != nullptr && (*sensors)[k] >= 0.0f;
			Sens& c = s.sens[k];
			if (!has && c.has) FreeSens(c, k, u);
			c.has = has; c.r = has ? (*sensors)[k] : 0.0f;
			s.anySens = s.anySens || has;
		}
	}
	void SetSlot(int j, int u) {
		if (j < 1) return;
		if (j >= (int)slots.size()) slots.resize(j + 1);
		SlotRec& sr = slots[j];
		if (sr.u >= 0 && ValidId(sr.u) && units[sr.u].slot == j) units[sr.u].slot = -1;
		sr.u = u;
		if (sr.u < 0) { sr.readU = -1; sr.hasRow = false; }                // F.Drop: F.ids[j] = nil
		if (ValidId(sr.u)) units[sr.u].slot = j;
	}
	void SetFresh(int u, bool on) {
		if (!ValidId(u)) return;
		units[u].fresh = on;
		if (on) freshIds.push_back(u);
	}
	void EndRun(bool all0, int stamp) {
		if (all0) Sweep(stamp);                                            // in shadow too: it frees no index circle there (lastShadow)
		for (const int u : freshIds) if (ValidId(u)) units[u].fresh = false;   // int_coverage clears F.fresh after the pass
		freshIds.clear();
	}

public:
	// ---- the native caller's doors (IntelFactsApi.h) ----
	bool NativeInit(const Cfg& c) {
		cfg = c;
		const C::Geometry& g = cfg.rules.geo;
		cfg.ok = g.fe > 0.0f && g.ce > 0.0f && cfg.rules.cell > 0.0f;
		for (int k = 0; k < NSENS; ++k) if (!(cfg.sensCell[k] > 0.0f)) cfg.ok = false;
		return cfg.ok;
	}
	bool NativeRun(const std::vector<int32_t>& cand, bool part, int n, int frame, int stamp, bool all0, IntelFactsApi::Out& to) {
		if (!cfg.ok) return false;
		ScopedTimer t(hashString("KT1::IntelFacts"));
		to.fin.clear(); to.drop.clear(); to.events.clear(); to.radii.clear(); to.vision.clear();
		out = &to;
		lean = true;
		lastShadow = false;
		const float FG = (float)cfg.rules.steps.FG, f = (float)frame, ff = C::Mod(f, FG);
		Counts counts;
		for (int ci = 0; ci < n; ++ci) {
			const int i = part ? cand[ci] : ci + 1;
			if (i >= 1 && i < (int)slots.size()) Candidate(i, f, FG, ff, stamp, all0, false, nullptr, counts);
		}
		RedrawDue(frame, stamp);
		EndRun(all0, stamp);
		out = nullptr;
		return true;
	}
	void NativeSource(int u, const float* vision, const float* water, bool nv, const float (*sensors)[NSENS]) {
		if (ValidId(u)) SetSource(u, vision, water, nv, sensors);
	}
	void NativeAnswers(int u, bool upkeepOff, float scale) {
		if (!ValidId(u) || !srcs[u].present) return;
		srcs[u].upOff = upkeepOff;
		srcs[u].scale = scale;
	}
	void NativeReset() { for (size_t u = 0; u < srcs.size(); ++u) if (srcs[u].present) FreeAll(srcs[u], (int)u); }
	void NativeSlot(int j, int u) { SetSlot(j, u); }
	void NativeFresh(int u, bool on) { SetFresh(u, on); }
	void NativeUnsettle(int u) { if (ValidId(u)) srcs[u].calm = false; }
	bool NativeSonarLive(int u, int owner) const {
		return ValidId(u) && srcs[u].present && srcs[u].sens[SONAR].Emitting(owner);
	}
	const Src* NativeSourceOf(int u) const { return ValidId(u) && srcs[u].present ? &srcs[u] : nullptr; }
	const C::Row* NativeRow(int j) const { return (j < 1 || j >= (int)slots.size()) ? nullptr : &slots[j].row; }
	const Cfg& NativeCfg() const { return cfg; }
	bool NativeRecharge(int u, Core::Intel::Kind kind, bool built, bool on, int frame, int ticks) {
		return ValidId(u) ? waits[u].Step(kind, built, on, frame, ticks) : built && on;
	}
	bool NativeKindSeen(int u, Core::Intel::Kind kind) const { return ValidId(u) && waits[u].Knows(kind); }
	bool NativeKindWorks(int u, Core::Intel::Kind kind) const { return ValidId(u) && waits[u].Works(kind); }

private:
	// ---- circles (the index writes; never in shadow) ----
	void FreeSens(Sens& c, int k, int u) {
		if (c.pc.a == NONE) return;
		if (c.pc.placed) SupComIntIndex::FreeC(SENS_NAME[k], c.pc.a, u);
		if (c.trail) SupComIntIndex::FreeC("radar_leave", c.pc.a, u);
		c.pc = Placed{}; c.trail = false;
	}
	void FreeVision(Src& s, int u) {
		if (s.slotA == NONE) return;
		if (!lastShadow) { SupComIntIndex::FreeC("vision", s.slotA, u); SupComIntIndex::FreeC("vision_leave", s.slotA, u); }
		s.slotA = NONE; s.trail = false;
	}
	void FreeAll(Src& s, int u) {
		FreeVision(s, u);
		for (int k = 0; k < NSENS; ++k) FreeSens(s.sens[k], k, u);
	}

	// ---- the pass ----
	struct Read { const CUnit* unit = nullptr; float x = 0, y = 0, z = 0, gh = 0; int fl = 0; };

	// the sensor kinds of one source (F.SrcLua's loop for the four kinds), before vision
	void SensorKinds(Src& s, int u, int d, int a, float x, float z, bool built, bool carried, bool landed, int fl, bool wet,
	                 float f, int stamp, bool shadow) {
		const bool sShadow = shadow || cfg.sensors == SENS_SHADOW;
		const bool active = Toggles::Active() && Toggles::Test(u, Core::Toggles::Cap::Intel) ?
			Toggles::Working(u, Core::Toggles::Cap::Intel) : (fl & FL_ACTIVE) != 0;
		// REQ ECO-003 v9 R5: radar and sonar keep full range while their averaged power is positive (scale is 0 or 1).
		// PARITY:DS-000229 one energy reason switches radar, sonar and omni together, so all of them wait when it clears.
		const bool unpowered = (s.sens[RADAR].has || s.sens[SONAR].has) ? s.scale <= 0 : s.upOff;
		uint8_t why = uint8_t(Core::IntelReasons::Collect(Flag(cfg.onoff, d) && !active, unpowered, Core::IntelReasons::StunOff((fl & FL_STUNNED) != 0), false)
			| Core::IntelReasons::Stored((fl & FL_STORED) != 0));
		const bool on = why == Core::IntelReasons::WHY_NONE;
		const int rt = (d >= 0 && d < (int)cfg.reactDef.size() && cfg.reactDef[d] >= 0) ? cfg.reactDef[d] : cfg.reactTicks;
		using Core::Intel::Kind;
		const bool freeOmni = s.sens[OMNI].has && Flag(cfg.freeOmni, d);
		const bool switched = s.sens[RADAR].has || s.sens[SONAR].has || (s.sens[OMNI].has && !freeOmni);   // a unit without them does not stop its other kinds
		const bool ready = !switched || waits[u].Step(Kind::Sensors, built, on, gs->frameNum, rt);
		// PARITY:IN3 (units.nx2 URL0402_script.lua:99-107, XRL0403_script.lua:160-170, URS0201_script.lua:58-66): the sonar of these
		// walkers is off ashore and waits when they enter the water. One finished ashore is deaf from the start (MobileUnit.lua:117-126
		// calls the change of layer once more after the finish); one finished in the water hears at once.
		const bool hears = !s.sens[SONAR].has || !Flag(cfg.shoreSonar, d) || waits[u].Step(Kind::ShoreSonar, built, on && wet, gs->frameNum, rt);
		if (!ready && built && on) {   // 12-057/12-015
			why |= Core::IntelReasons::WHY_HOLD;
			s.calm = false;
		}
		// an omni that needs no upkeep: every reason but the empty store, and its own recharge step
		uint8_t omniWhy = Core::IntelReasons::FreeOmni(Flag(cfg.onoff, d) && !active,
			Core::IntelReasons::StunOff((fl & FL_STUNNED) != 0), (fl & FL_STORED) != 0);
		if (freeOmni && !waits[u].Step(Kind::FreeOmni, built, omniWhy == Core::IntelReasons::WHY_NONE, gs->frameNum, rt)
				&& built && omniWhy == Core::IntelReasons::WHY_NONE) {
			omniWhy |= Core::IntelReasons::WHY_HOLD;
			s.calm = false;
		}
		const bool air = Flag(cfg.air, d);
		const C::Rules& R = cfg.rules;
		for (int k = 0; k < NSENS; ++k) {
			Sens& c = s.sens[k];
			if (!c.has) continue;
			const bool unpaid = k == OMNI && freeOmni;
			bool live = Core::IntelReasons::Available(SENS_SWITCHED[k], unpaid ? omniWhy : why, built, carried, cfg.unfinished);
			float r = c.r;
			if (SENS_POWER[k]) r = r * s.scale;
			else if (SENS_SWITCHED[k] && s.upOff && !unpaid) live = false;   // omni uses the unaveraged switch
			if (k == SONAR && built && !hears) live = false;   // PARITY:IN3
			if (k == WATER_VISION && air && landed) r = r * R.landedVision;
			if (k == WATER_VISION) live = live && C::WaterVisionLive(cfg.waterSeesSub, wet, air);   // PARITY: 02-038
			c.hasDr = live && r > 0.0f; c.dr = c.hasDr ? r : 0.0f;
			if (c.pc.a != NONE && (c.pc.a != a || !c.hasDr)) { if (sShadow) { c.pc = Placed{}; c.trail = false; } else FreeSens(c, k, u); }
			if (!c.hasDr) continue;
			const float sc = cfg.sensCell[k];
			float qx, qz, sx, sz;
			C::Stamp(R, c.st, x, z, c.dr * R.geo.MU, f, sc, qx, qz);
			C::Shot(R.steps, c.sh, qx, qz, sc, f, sx, sz);
			const float cE = C::Reach(c.dr, R.geo.MU, sc);
			const float r2 = C::CircleR2(cE, sc);
			const bool same = c.pc.placed && c.pc.a == a && c.pc.x == sx && c.pc.z == sz && c.pc.r2 == r2 && c.pc.ce == cE;
			if (!sShadow && !same) { SupComIntIndex::PutC(SENS_NAME[k], a, u, sx, sz, r2, stamp, cE); c.pc.placed = true; }
			if (k == RADAR && !sShadow) RadarLeave(c, a, u, sx, sz, r2, cE, stamp);
			c.pc.a = a; c.pc.x = sx; c.pc.z = sz; c.pc.r2 = r2; c.pc.ce = cE; c.pc.mark = stamp;
		}
	}

	// radar's leaving point (DESIGN: no current requirement; int_coverage VI.RadarLeave)
	void RadarLeave(Sens& c, int a, int u, float sx, float sz, float r2, float cE, int stamp) {
		if (c.sh.lcx != sx || c.sh.lcz != sz) {
			if (!c.trail || c.pc.a != a || c.tlx != c.sh.lcx || c.tlz != c.sh.lcz || c.tr2 != r2 || c.tce != cE) {
				SupComIntIndex::PutC("radar_leave", a, u, c.sh.lcx, c.sh.lcz, r2, stamp, cE);
				c.trail = true; c.tlx = c.sh.lcx; c.tlz = c.sh.lcz; c.tr2 = r2; c.tce = cE;
			}
		} else if (c.trail) { SupComIntIndex::FreeC("radar_leave", a, u); c.trail = false; }
	}

	// Derived from saved stamps. An earlier stamp may have been superseded
	// or its unit id reused by the time its deadline comes around.
	std::set<std::pair<int, int>> redraws;
	void ScheduleRedraw(int u, const C::Stamped& st, int frame) {
		const int due = C::PendingRedraw(cfg.rules, st, u);
		if (due > frame) redraws.emplace(due, u);
	}
	void RedrawDue(int frame, int stamp) {
		while (!redraws.empty() && redraws.begin()->first <= frame) {
			const auto [due, u] = *redraws.begin();
			redraws.erase(redraws.begin());
			Src& s = srcs[u];
			if (due != frame || !s.present || !s.hasV || !s.hasDr || C::PendingRedraw(cfg.rules, s.st, u) != frame) continue;
			const int j = units[u].slot;
			if (j < 1 || j >= (int)slots.size() || slots[j].u != u || !slots[j].hasRow) continue;
			// Use the last sampled facts. Do not advance growth, sensors or
			// detection a second time by running a full extra candidate.
			const auto& row = slots[j].row;
			if (s.slotA == row.own) DrawVision(s, u, row.own, row.px, row.pz, false, (float)frame, stamp, false);
		}
	}

	// the vision part of one source; returns whether its circle was redrawn (int_prof's shot count)
	bool Vision(Src& s, int u, int a, float x, float z, bool liveV, bool landed, bool air, bool sub, bool all0, float f,
	            int stamp, bool shadow, lua_State* L, int EV, int& nEv) {
		const C::Rules& R = cfg.rules;
		float r = s.vr;
		if (air) {
			if (landed) r = r * R.landedVision;
			const int lv = landed ? 1 : 0;
			if (s.landed != lv) { s.landed = lv; OutEv(L, EV, nEv, u, EV_LANDED, lv); }
		}
		if (sub) r = s.hasW ? s.wr : r;
		r = r * s.grow;
		s.hasDr = liveV && r > 0.0f; s.dr = s.hasDr ? r : 0.0f;
		if (s.rda != NONE && (s.rda != a || !s.hasDr)) {
			if (s.slotA == s.rda) FreeVision(s, u);
			s.rda = NONE;
		}
		if (!s.hasDr) return false;
		return DrawVision(s, u, a, x, z, all0, f, stamp, shadow);
	}

	bool DrawVision(Src& s, int u, int a, float x, float z, bool all0, float f, int stamp, bool shadow) {
		const C::Rules& R = cfg.rules;
		const float cell = R.cell;
		float qx, qz;
		C::Stamp(R, s.st, x, z, s.dr * R.geo.MU, f, cell, qx, qz);
		if (out != nullptr && s.st.fresh == 0) ScheduleRedraw(u, s.st, static_cast<int>(f));
		const float kx = C::Floor(qx / cell), kz = C::Floor(qz / cell);
		const bool k0 = !all0 && s.slotA == a;
		if (k0 && s.sh.hf.size() == 1 && s.sh.hasC && s.sh.c == cell && s.hasRk && s.rkx == kx && s.rkz == kz && s.rdr == s.dr && s.rda == a) {
			s.mark = stamp;                                                    // kept alive
			return false;
		}
		s.hasRk = true; s.rkx = kx; s.rkz = kz; s.rdr = s.dr; s.rda = a;
		float sx, sz;
		C::Shot(R.steps, s.sh, qx, qz, cell, f, sx, sz);
		const float cE = C::Reach(s.dr, R.geo.MU, cell);
		const float r2 = C::CircleR2(cE, cell);
		if (s.slotA != NONE && s.slotA != a) FreeVision(s, u);
		if (!shadow) SupComIntIndex::PutC("vision", a, u, sx, sz, r2, stamp, cE);
		if (!shadow && out != nullptr && cE > 0) out->vision.push_back({a, sx, sz, cE});
		s.slotA = a; s.mark = stamp;
		s.trail = s.sh.lcx != sx || s.sh.lcz != sz;
		if (s.trail) {
			s.tlx = s.sh.lcx; s.tlz = s.sh.lcz;
			if (!shadow) SupComIntIndex::PutC("vision_leave", a, u, s.sh.lcx, s.sh.lcz, r2, stamp, cE);
		} else if (!shadow) SupComIntIndex::FreeC("vision_leave", a, u);
		return true;
	}

	// what Run answers: into Lua's tables, or into a native caller's lists (out)
	void OutEv(lua_State* L, int EV, int& n, int u, float code, int v) {
		if (out == nullptr) { PushEv(L, EV, n, u, code, v); return; }
		n += 1;
		out->events.push_back({u, code == EV_LANDED, v == 1});
	}
	void OutPair(lua_State* L, int t, std::vector<IntelFactsApi::Pair>* to, int& n, int a, int b) {
		if (to == nullptr) { Push2(L, t, n, (float)a, (float)b); return; }
		n += 1;
		to->push_back({a, b});
	}

	struct Counts { int rd = 0, st = 0, sh = 0, fin = 0, drop = 0, ev = 0; };

	// the row back into F (not in shadow): the wide five always, the rest when whole
	void WriteRow(lua_State* L, int i, const C::Row& o, bool luaDef, bool whole) const {
		auto N = [&](Col c, float v) { lua_pushnumber(L, v); lua_rawseti(L, col[c], i); };
		auto B = [&](Col c, bool v) { lua_pushboolean(L, v); lua_rawseti(L, col[c], i); };
		N(C_PX, o.px); N(C_PZ, o.pz); N(C_PY, o.py); N(C_PDEF, (float)o.def); N(C_POWN, (float)o.own);
		if (!luaDef) B(C_PCLOAK, false);                                     // Lua answers the units it finishes
		if (!whole) return;
		N(C_FCX, o.fcx); N(C_FCZ, o.fcz); N(C_CCX, o.ccx); N(C_CCZ, o.ccz); N(C_VX, o.px); N(C_VZ, o.pz);
		N(C_VKEY, o.vkey); N(C_SKEY, o.skey); N(C_FK, o.fk); N(C_CK, o.ck); N(C_FB, o.fb); N(C_CB, o.cb);
		B(C_PSUB, o.sub); B(C_PLAND, o.landed);
	}

	// PARITY:IN5b (units.nx2 UEA0304, URA0303, URA0304, URA0401, URL0101 scripts): finished for a human, its hiding switch is off.
	// The switch bits are inverted (set: off) and are what effect and upkeep follow; the player's button turns the same bit
	// back. The engine's own on/off state is left alone, because no button would bring it back.
	static void StartSwitchedOff(int u, const CUnit& unit) {
		using Core::Toggles::Cap;
		uint32_t caps = 0;
		for (const Cap cap : {Cap::Stealth, Cap::Cloak, Cap::Jamming})
			if (Toggles::Active() && Toggles::Test(u, cap)) caps |= Core::Toggles::Value(cap);
		for (const Cap cap : {Cap::Stealth, Cap::Cloak, Cap::Jamming})
			if (Core::Toggles::Test(caps, cap) && Toggles::Working(u, cap)) Toggles::Set(u, cap, true);
		if (caps == 0 && unit.activated) const_cast<CUnit&>(unit).Deactivate();
	}

	// one candidate slot (the body of SupComIntFactsRun's loop)
	void Candidate(int i, float f, float FG, float ff, int stamp, bool all0, bool shadow, lua_State* L, Counts& n) {
		constexpr int FIN = 8, DROP = 9, EV = 10;                          // DESIGN: Run's argument slots (LRun)
		SlotRec& sr = slots[i];
		const int u = sr.u;
		if (u < 0 || !ValidId(u)) return;                                  // a hole is a unit that is gone
		Unit& un = units[u];
		const bool same = sr.readU == u;
		const bool fresh = un.fresh;
		sr.readU = u;
		const bool rd = C::ReadNow(all0, u, FG, ff, fresh, same);
		if (!rd) return;
		n.rd += 1;
		const CUnit* unit = unitHandler.GetUnit(u);
		if (unit == nullptr) {                                             // gone without a destroy event: F.Drop after the call
			OutPair(L, DROP, out != nullptr ? &out->drop : nullptr, n.drop, i, u);
			n.st += 1;
			return;
		}
		const float x = unit->pos.x, y = unit->pos.y, z = unit->pos.z;
		Src& s = srcs[u];
		if (!s.defDone && !unit->beingBuilt) {
			s.defDone = true;
			if (Flag(cfg.grow, unit->unitDef->id)) s.grow = cfg.growMin;     // PARITY:IN8b it starts at its smallest circle
			if (Flag(cfg.defOff, unit->unitDef->id) && cfg.HumanOwner(unit->team, unit->allyteam)) StartSwitchedOff(u, *unit);
		}
		const bool calm = s.present && s.calm;
		const C::Row& o = sr.row;
		if (!all0 && same && !fresh && calm && sr.hasRow && x == o.px && z == o.pz && y == o.py) { n.st += 1; return; }
		const int layer = Layer(unit);
		const int fl = Flags(unit, layer);
		const float gh = CGround::GetHeightReal(x, z, true);
		C::Row& row = sr.row;
		C::Cells(cfg.rules.geo, x, z, row);
		row.py = y; row.def = unit->unitDef->id; row.own = unit->allyteam;
		row.sub = Submerged(unit, y, layer);
		// seabed reads LAYER_NONE: the submerged flag stands for it, and the layer's own name for a giant whose back is above water
		row.wet = layer != LAYER_NONE || row.sub || OnSeabed(unit, y)   // PARITY:IN3 lua.nx2 Unit.lua:3422-3426
			|| row.def == pointDef;                 // PARITY:IN8a a view point sees into water wherever it stands
		const bool air = Flag(cfg.air, row.def);
		row.landed = air && C::Landed(cfg.rules, y, gh);
		sr.hasRow = true;
		const bool luaDef = Flag(cfg.lua, row.def);
		const bool sensOn = cfg.sensors == SENS_ON;
		const bool luaFin = luaDef || (s.present && (s.nv || (!s.hasV && !(sensOn && s.anySens))));
		if (!shadow && out == nullptr) WriteRow(L, i, row, luaDef, !lean || luaFin || Flag(cfg.full, row.def));
		if (luaFin) OutPair(L, FIN, out != nullptr ? &out->fin : nullptr, n.fin, i, fl);
		if (!s.present || (!s.hasV && !(cfg.sensors != SENS_LUA && s.anySens))) return;
		SourceOf(s, u, row, fl, air, f, stamp, all0, shadow, L, EV, n);
	}

	void SourceOf(Src& s, int u, const C::Row& row, int fl, bool air, float f, int stamp, bool all0, bool shadow,
	              lua_State* L, int EV, Counts& n) {
		Unit& un = units[u];
		un.built = (fl & FL_BUILDING) == 0;   // 12-063: an unfinished source never keeps a formerly active sensor
		const bool carried = (fl & FL_CARRIED) != 0;
		if (cfg.sensors != SENS_LUA && s.anySens)
			SensorKinds(s, u, row.def, row.own, row.px, row.pz, un.built, carried, row.landed, fl, row.wet, f, stamp, shadow);
		if (!s.hasV) {                                                     // a sensor-only source: no vision part
			if (cfg.sensors == SENS_ON) { un.nv = true; s.calm = false; }
			return;
		}
		const bool liveV = Core::IntelReasons::Available(false, Core::IntelReasons::WHY_NONE, un.built, carried, cfg.unfinished);
		if (Flag(cfg.grow, row.def)) {                                     // PARITY:IN8b, 12-066: a building site sees its smallest circle
			const bool active = Toggles::Active() && Toggles::Test(u, Core::Toggles::Cap::Intel) ?
				Toggles::Working(u, Core::Toggles::Cap::Intel) : (fl & FL_ACTIVE) != 0;
			const bool pw = (!Flag(cfg.onoff, row.def) || active) && !s.upOff && liveV;
			const float g = un.built ? C::Grown(s.grow, pw, cfg.growStep, cfg.growMin, cfg.growMax) : cfg.growMin;
			if (g != s.grow) { s.grow = g; s.calm = false; }
		}
		const float oldRadius = s.dr;
		if (Vision(s, u, row.own, row.px, row.pz, liveV, row.landed, air, row.sub, all0, f, stamp, shadow, L, EV, n.ev)) n.sh += 1;
		// 12-034 / 12-066: the fog follows this source's live sight, including the layer and landed adjustments.
		if (out != nullptr && (s.hasW || Flag(cfg.grow, row.def)) && (all0 || oldRadius != s.dr))
			out->radii.push_back({u, s.dr * cfg.rules.geo.MU});
		const int uv = row.sub ? 1 : 0;                                    // the engine's sight radius follows the water radius
		if (s.hasW && liveV && s.under != uv) { s.under = uv; OutEv(L, EV, n.ev, u, EV_UNDER, uv); }
		const bool other = s.nv || s.anySens;
		un.nv = other;
		// DESIGN: a growing circle never settles; the calm skip reads no switch change (design note, 12-066)
		s.calm = !other && un.built && !carried && !Flag(cfg.cloak, row.def) && !Flag(cfg.grow, row.def) && s.hasDr && C::VisionSettled(s.st, s.sh);
	}

	void Sweep(int stamp) {                                                // all0: circles not written this pass (VI.Sweep)
		for (size_t u = 0; u < srcs.size(); ++u) {
			Src& s = srcs[u];
			if (!s.present) continue;
			if (s.slotA != NONE && s.mark != stamp) FreeVision(s, (int)u);
			if (cfg.sensors != SENS_LUA)
				for (int k = 0; k < NSENS; ++k)
					if (s.sens[k].pc.a != NONE && s.sens[k].pc.mark != stamp) FreeSens(s.sens[k], k, (int)u);
		}
	}

	static int LInit(lua_State* L);
	static int LSource(lua_State* L);
	static int LUnitAnswers(lua_State* L);
	static int LReset(lua_State* L);
	static int LSlot(lua_State* L);
	static int LFresh(lua_State* L);
	static int LUnsettle(lua_State* L);
	static int LRun(lua_State* L);
	static int LFact(lua_State* L);
	static int LCircle(lua_State* L);
	static int LSensorCircle(lua_State* L);

	// cfg, units, freshIds, srcs, slots, lastShadow: C::State (saved)
	IntelFactsApi::Out* out = nullptr;    // a native Run in progress: where its answers go
	bool lean = false;                    // this Run's lean flag
	int pointDef = -1;                    // the view points' def (Rules/VisionPoints)
	int col[C_N] = {};                    // this Run's stack index of each F column
};

int IntelFacts::LInit(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	Cfg& c = r->cfg;
	C::Geometry& g = c.rules.geo;
	g.fe = Num(L, 1, "fe", 0); g.ce = Num(L, 1, "ce", 0);
	g.fnx = Num(L, 1, "fnx", 0); g.fnz = Num(L, 1, "fnz", 0); g.cnx = Num(L, 1, "cnx", 0); g.cnz = Num(L, 1, "cnz", 0);
	g.FB = Num(L, 1, "FB", g.FB); g.CB = Num(L, 1, "CB", g.CB); g.VS = Num(L, 1, "VS", g.VS); g.SS = Num(L, 1, "SS", g.SS);
	g.MU = Num(L, 1, "MU", g.MU);
	c.rules.cell = Num(L, 1, "cell", 0);
	c.rules.redrawFraction = Num(L, 1, "rf", 0);
	c.rules.restampOnCell = Bool(L, 1, "rc");
	c.rules.landedHeight = Num(L, 1, "landedH", 0); c.rules.landedVision = Num(L, 1, "landedV", 1);
	C::Seconds sec;                                                    // times in seconds (LUA-FREE-PLAN §2.2 p6)
	sec.redrawInterval = Num(L, 1, "redraw_interval", 0);
	sec.moveLagEnter = Num(L, 1, "move_lag_enter", 0); sec.moveLagLeave = Num(L, 1, "move_lag_leave", 0);
	sec.redrawPeriod = Num(L, 1, "redraw_period", sec.redrawPeriod); sec.refTick = Num(L, 1, "ref_tick", sec.refTick);
	sec.factsGridTicks = Num(L, 1, "facts_grid_ticks", sec.factsGridTicks);
	c.rules.steps = C::Steps::From(sec, GAME_SPEED, true, (int32_t)Num(L, 1, "sg", 1));   // the pass runs staggered only (efOK)
	c.unfinished = Bool(L, 1, "unfinished"); c.waterSeesSub = Bool(L, 1, "waterSeesSub");
	c.sensors = (int)Num(L, 1, "sensors", 0);
	for (int k = 0; k < NSENS; ++k) c.sensCell[k] = Num(L, 1, (std::string("cell_") + SENS_NAME[k]).c_str(), 0);
	c.reactTicks = (int)(Num(L, 1, "react_s", 0) * GAME_SPEED);
	c.growStep = Num(L, 1, "grow_step", 0.1f);                           // PLACEHOLDER 12-066: share per pass until data sets it
	c.growMin = Num(L, 1, "grow_min", 0.2f);                             // PLACEHOLDER 12-066: lowest share until data sets it
	c.reactDef.assign(unitDefHandler->NumUnitDefs() + 1, -1);            // 12-015: react_def[defId] = seconds (DESIGN: -1 none)
	lua_getfield(L, 1, "react_def");
	if (lua_istable(L, -1))
		for (size_t d = 0; d < c.reactDef.size(); ++d) {
			lua_rawgeti(L, -1, (int)d);
			if (lua_isnumber(L, -1)) c.reactDef[d] = (int)(lua_tofloat(L, -1) * GAME_SPEED);
			lua_pop(L, 1);
		}
	lua_pop(L, 1);
	DefFlags(L, 1, "grow", c.grow); DefFlags(L, 1, "def_off", c.defOff); DefFlags(L, 1, "human_ally", c.human);
	DefFlags(L, 1, "air", c.air); DefFlags(L, 1, "lua", c.lua); DefFlags(L, 1, "cloak", c.cloak); DefFlags(L, 1, "onoff", c.onoff); DefFlags(L, 1, "full", c.full);
	const bool noHeight = Num(L, 1, "hk", 0) == 0.0f;                    // the production rule has no height term
	c.ok = g.fe > 0.0f && g.ce > 0.0f && c.rules.cell > 0.0f && noHeight;
	if (c.sensors != SENS_LUA) for (int k = 0; k < NSENS; ++k) if (!(c.sensCell[k] > 0.0f)) c.ok = false;
	lua_pushboolean(L, c.ok);
	return 1;
}

int IntelFacts::LSource(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	if (!r->ValidId(u)) return 0;
	const bool hasV = lua_isnumber(L, 2), hasW = lua_isnumber(L, 3), sens = lua_istable(L, 5), nv = lua_toboolean(L, 4);
	const float v = hasV ? lua_tofloat(L, 2) : 0.0f, w = hasW ? lua_tofloat(L, 3) : 0.0f;
	float radii[NSENS];
	for (int k = 0; k < NSENS; ++k) {
		radii[k] = -1.0f;
		if (!sens) continue;
		lua_getfield(L, 5, SENS_NAME[k]);
		if (lua_isnumber(L, -1)) radii[k] = lua_tofloat(L, -1);
		lua_pop(L, 1);
	}
	r->SetSource(u, hasV ? &v : nullptr, hasW ? &w : nullptr, nv, sens ? &radii : nullptr);
	return 0;
}

int IntelFacts::LUnitAnswers(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	if (!r->ValidId(u) || !r->srcs[u].present) return 0;
	r->srcs[u].upOff = lua_toboolean(L, 2);
	r->srcs[u].scale = (float)luaL_optnumber(L, 3, 1.0);
	return 0;
}

int IntelFacts::LReset(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	for (size_t u = 0; u < r->srcs.size(); ++u) if (r->srcs[u].present) r->FreeAll(r->srcs[u], (int)u);
	return 0;
}

int IntelFacts::LSlot(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int j = luaL_checkint(L, 1);
	r->SetSlot(j, lua_isnumber(L, 2) ? lua_toint(L, 2) : -1);
	return 0;
}

int IntelFacts::LFresh(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	r->SetFresh(u, lua_toboolean(L, 2));
	return 0;
}

int IntelFacts::LUnsettle(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	if (r->ValidId(u)) r->srcs[u].calm = false;
	return 0;
}

int IntelFacts::LRun(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	const int cn = luaL_checkint(L, 2);
	const bool part = lua_toboolean(L, 3);
	const float f = luaL_checkfloat(L, 4);
	const int stamp = luaL_checkint(L, 5);
	const bool all0 = lua_toboolean(L, 6);
	const bool shadow = lua_toboolean(L, 7);
	luaL_checktype(L, 8, LUA_TTABLE); luaL_checktype(L, 9, LUA_TTABLE); luaL_checktype(L, 10, LUA_TTABLE);
	luaL_checktype(L, 11, LUA_TTABLE);
	r->lean = lua_toboolean(L, 12);
	lua_settop(L, 11);
	if (!lua_checkstack(L, C_N + 8)) return luaL_error(L, "KT1.IntelFacts.Run: stack");
	for (int c = 0; c < C_N && !shadow; ++c) {                         // the shadow writes no column                                    // F[name], made when absent (as SupComIntFactsRun's Field)
		lua_getfield(L, 11, COL_NAME[c]);
		if (!lua_istable(L, -1)) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_setfield(L, 11, COL_NAME[c]); }
		r->col[c] = lua_gettop(L);
	}
	if (!r->cfg.ok) return luaL_error(L, "KT1.IntelFacts.Run: Init first");
	ScopedTimer t(hashString("KT1::IntelFacts"));
	r->lastShadow = shadow;
	const float FG = (float)r->cfg.rules.steps.FG;
	const float ff = C::Mod(f, FG);
	Counts n;
	for (int ci = 1; ci <= cn; ++ci) {
		int i = ci;
		if (part) { lua_rawgeti(L, 1, ci); i = lua_toint(L, -1); lua_pop(L, 1); }
		if (i >= 1 && i < (int)r->slots.size()) r->Candidate(i, f, FG, ff, stamp, all0, shadow, L, n);
	}
	r->EndRun(all0, stamp);
	lua_pushnumber(L, n.rd); lua_pushnumber(L, n.st); lua_pushnumber(L, n.sh);
	lua_pushnumber(L, n.fin); lua_pushnumber(L, n.drop); lua_pushnumber(L, n.ev);
	return 6;
}

int IntelFacts::LFact(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	if (!r->ValidId(u)) return 0;
	if (lua_isstring(L, 2)) {
		const std::string col = lua_tostring(L, 2);
		if (col == "built") { lua_pushboolean(L, r->units[u].built); return 1; }
		if (col == "row") {   // check mode: the rest of the row WriteRow writes (py, vx, vz, vkey, skey, fk, ck, fb, cb), pcloak written false
			const int j = r->units[u].slot;
			if (j < 1 || j >= (int)r->slots.size() || !r->slots[j].hasRow) return 0;
			return PushRow(L, r->slots[j].row, !Flag(r->cfg.lua, r->slots[j].row.def));
		}
		if (col != "dr") return luaL_error(L, "KT1.IntelFacts.Fact: unknown column %s", col.c_str());
		const Src& s = r->srcs[u];
		if (!s.present) return 0;
		const std::string kind = luaL_optstring(L, 3, "vision");
		if (kind == "vision") {   // and the stamp's frame (cases)
			if (s.hasDr) lua_pushnumber(L, s.dr); else lua_pushnil(L);
			lua_pushnumber(L, s.st.stamps);
			if (s.st.has) lua_pushnumber(L, s.st.f); else lua_pushnil(L);
			return 3;
		}
		for (int k = 0; k < NSENS; ++k)
			if (kind == SENS_NAME[k]) {
				const Sens& c = s.sens[k];
				if (c.hasDr) lua_pushnumber(L, c.dr); else lua_pushnil(L);
				lua_pushnumber(L, c.st.stamps);
				return 2;
			}
		return 0;
	}
	const int j = r->units[u].slot;
	if (j < 1 || j >= (int)r->slots.size() || !r->slots[j].hasRow) return 0;
	const C::Row& o = r->slots[j].row;
	lua_pushnumber(L, o.def); lua_pushnumber(L, o.own); lua_pushboolean(L, o.sub); lua_pushboolean(L, o.landed);
	lua_pushnumber(L, o.px); lua_pushnumber(L, o.pz);
	lua_pushnumber(L, o.fcx); lua_pushnumber(L, o.fcz); lua_pushnumber(L, o.ccx); lua_pushnumber(L, o.ccz);
	return 10;
}

int IntelFacts::LCircle(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	if (!r->ValidId(u) || !r->srcs[u].present) return 0;
	const Src& s = r->srcs[u];
	const float cell = r->cfg.rules.cell;
	if (s.slotA == NONE) lua_pushnil(L); else lua_pushnumber(L, s.slotA);
	lua_pushnumber(L, s.sh.scx); lua_pushnumber(L, s.sh.scz);
	const float cE = s.hasRk ? C::Reach(s.rdr, r->cfg.rules.geo.MU, cell) : 0.0f;
	lua_pushnumber(L, C::CircleR2(cE, cell)); lua_pushnumber(L, cE);
	lua_pushboolean(L, s.trail); lua_pushnumber(L, s.tlx); lua_pushnumber(L, s.tlz);
	if (s.hasDr) lua_pushnumber(L, s.dr); else lua_pushnil(L);
	lua_pushboolean(L, s.calm);
	lua_pushnumber(L, s.st.stamps);
	return 11;
}

int IntelFacts::LSensorCircle(lua_State* L) {
	IntelFacts* r = Self(L);
	if (r == nullptr) return 0;
	const int u = luaL_checkint(L, 1);
	if (!r->ValidId(u) || !r->srcs[u].present) return 0;
	const std::string kind = luaL_checkstring(L, 2);
	for (int k = 0; k < NSENS; ++k) {
		if (kind != SENS_NAME[k]) continue;
		const Sens& c = r->srcs[u].sens[k];
		if (c.pc.a == NONE) lua_pushnil(L); else lua_pushnumber(L, c.pc.a);
		lua_pushnumber(L, c.pc.x); lua_pushnumber(L, c.pc.z); lua_pushnumber(L, c.pc.r2); lua_pushnumber(L, c.pc.ce);
		if (c.hasDr) lua_pushnumber(L, c.dr); else lua_pushnil(L);
		lua_pushnumber(L, c.st.stamps);
		return 7;
	}
	return 0;
}

IntelFacts* Native() {
	static constinit Registry::Kept kept{"IntelFacts"};
	Rule* r = kept.Get();
	return r != nullptr && r->SwitchMode() == Rule::Mode::On ? static_cast<IntelFacts*>(r) : nullptr;
}

} // namespace

namespace IntelFactsApi {
bool Active() { return Native() != nullptr; }
bool Init(const C::Cfg& cfg) { IntelFacts* r = Native(); return r != nullptr && r->NativeInit(cfg); }
void Source(int u, const float* vision, const float* water, bool nv, const float (*sensors)[NSENS]) {
	if (IntelFacts* r = Native()) r->NativeSource(u, vision, water, nv, sensors);
}
void Answers(int u, bool upkeepOff, float scale) { if (IntelFacts* r = Native()) r->NativeAnswers(u, upkeepOff, scale); }
void Reset() { if (IntelFacts* r = Native()) r->NativeReset(); }
void Slot(int j, int u) { if (IntelFacts* r = Native()) r->NativeSlot(j, u); }
void Fresh(int u, bool on) { if (IntelFacts* r = Native()) r->NativeFresh(u, on); }
void Unsettle(int u) { if (IntelFacts* r = Native()) r->NativeUnsettle(u); }
bool SonarLive(int u, int owner) { const IntelFacts* r = Native(); return r && r->NativeSonarLive(u, owner); }
const C::Src* SourceOf(int u) { const IntelFacts* r = Native(); return r ? r->NativeSourceOf(u) : nullptr; }
bool Run(const std::vector<int32_t>& cand, bool part, int n, int frame, int stamp, bool all0, Out& out) {
	IntelFacts* r = Native();
	return r != nullptr && r->NativeRun(cand, part, n, frame, stamp, all0, out);
}
const C::Row* RowOf(int slot) { const IntelFacts* r = Native(); return r != nullptr ? r->NativeRow(slot) : nullptr; }
bool Recharge(int u, Core::Intel::Kind kind, bool built, bool on, int frame, int ticks) {
	return IntelFacts::live != nullptr ? IntelFacts::live->NativeRecharge(u, kind, built, on, frame, ticks) : built && on;
}
bool KindSeen(int u, Core::Intel::Kind kind) { return IntelFacts::live != nullptr && IntelFacts::live->NativeKindSeen(u, kind); }
bool KindWorks(int u, Core::Intel::Kind kind) { return IntelFacts::live != nullptr && IntelFacts::live->NativeKindWorks(u, kind); }
const C::Cfg* Config() { const IntelFacts* r = Native(); return r != nullptr ? &r->NativeCfg() : nullptr; }
} // namespace IntelFactsApi

KT1_REGISTER_SYSTEM(IntelFacts, 4000, IntelFacts)

} // namespace KT1

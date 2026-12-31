/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Intel (version 2). The detection loop of int_coverage.lua: for each live unit u and each army a (ally team, not Gaia)
// that does not own u, whether a sees u, has it as a contact, or neither, and whether a seen unit is also a contact (IEV-05).
// The engine sends only the changes; Lua does what a change does (int_coverage.lua F.OnState).
//
// Replaces:   int_coverage.lua's per-unit, per-army detection loop (GameFrame, "Detection of every enemy unit by each army") under
//             the production rule (exact distance, int_cpp buckets, no height term, not the INT-002 v1 water fixture). With this
//             on, Lua walks only the fake units (REQ INT-008: few; Lua decides them) and the events. The source circles, the
//             released raster rule, fakes and everything a change does stay in Lua. Ported from the fork's unit pass step "intel"
//             (rts/Sim/Units/SupComUnitPassIntel.cpp, docs/engine/INTEL-STEP10-DESIGN.md), which decided the same but left the
//             Lua loop walking every (unit, army) pair.
// Switch:     mod option kt1_intel (default off)
// Config:     gamedata/kt1/intel.lua or, with kt1_jsonconfig, data/kt1/intel.json (no tuning values: the rule numbers come from int_values.lua through Rules())
// Unit data:  per def floater, jam, canMove, hover: pushed once by the gadget (Defs), from its own tables
// Timer:      KT1::Intel (each Run() call)
// Lua (synced only):
//   Spring.KT1.Intel.Rules{exact, water_sees_sub, sonar_ships, cell, rate}   exact false: Run decides nothing
//   Spring.KT1.Intel.Defs{[defID] = {floater, jam, canMove, hover, radarStealth}}   hover: motion class hover (absent: the hull test, def floater)
//   Spring.KT1.Intel.Group(a, {ally teams of a's group, a included})
//   Spring.KT1.Intel.UnitFlags(u, cloak, fake)                              a fake unit is skipped (Lua decides it)
//   Spring.KT1.Intel.SetVisibility(u, "focus"|"allies"|"enemies"|"neutrals", "always"|"never"|"intel"|"default")
//   Spring.KT1.Intel.Forget(u)                                              a unit died: its states start over
//   Spring.KT1.Intel.Turn(a)                                                army turns on: until the next call only army a (-1: none) decides
//                                                                           the units visited this frame (a new or given unit: every army);
//                                                                           Turn() or Turn(nil): off, every army decides every visit
//   Spring.KT1.Intel.Run() -> { u, a, code, ... }   the changes this frame; code = now (0 none, 1 contact, 2 seen) + 4 * also
//   Spring.KT1.Intel.State(u, a) -> now, also, frame of the last change (nil when never set)
// Rule, for each target u (ascending id) visited this frame, each pushed army a (ascending), a not Gaia, a not u's ally team:
//   u in a's group (an ally's unit): seen, also a contact (Lua's trivial branch).
//   Otherwise, jam_field and cloak_field of u's owner at u. Stealth fields of any army except a subtract from a's coverage.
//   Above water: vision ok = not cloaked; radar ok = no radar stealth and (u jams or not in a jam field).
//   Under water, or (sonar_ships) on the water surface and not hover (INT-002 v2 R5, S07g): sonar ok = not in stealth sonar.
//   seen = water vision of an uncloaked submerged unit, or ordinary vision. Omni (own or an ally's), radar and sonar give
//   contact; where omni reaches, no cloak holds against sight (PARITY:IN4). With the cell rule a prior radar or ordinary vision detection can also use that kind's leaving trail
//   (INT-005 v8). Every coverage is "any circle of a's group" in the int_cpp
//   index (Lua/SupComIntIndex), as Lua asks it.
//   Visited: id % rate == frame % rate, or out of its slice when it is new or changed owner since its last visit (Lua's fresh).
//   Army turns (INT-005 v8 R3c, owner 2026-11-25): int_coverage sets rate to the frames of one reference tick and calls Turn
//   before each Run with the ally team whose turn the tick is, so each army's states change on its own turn only.
// Determinism: units ascending id, armies ascending; bool answers of the circle index (order free); no thread, clock or hash order.
// Events:     returned by Run(), which int_coverage calls once a frame after it placed the frame's circles.
// LOS apply:  rule IntelLos (mod option kt1_intellos, default off; SYNCED-LUA-TO-ENGINE #3b, Lua-free S07). On: Run sets each
//             event's LOS mask and state itself, at the event, as int_coverage F.OnState did (a first decision: mask 15; then
//             los = seen, radar = contRadar = seen or contact, prevLos = seen or (seen before and (a structure or not none))),
//             and Lua's event loop no longer does. An event that only changes "also" sets nothing (Lua's state did not change).
//             Check: nothing is set; Run returns a second list, per event the code it would set (16 x mask + the 4 bits, -1 none),
//             and int_coverage counts the events where the LOS state Lua left differs. On with Rules{los_verify = true}: the same
//             list of the codes it set, and int_coverage checks the unit's LOS state against each (the on-mode write itself).
// Doc:        game-build docs/engine/rules/intel.md

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/Intel/IntelDetectState.h"
#include "Game/KT1/Core/Intel/IntelContact.h"
#include "Game/KT1/Core/Move/JobRange.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Move/TwoPhase.h"
#include "Game/KT1/Core/StillHide/StillHide.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Host/RulesLightCheck.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Intel/IntelDetectApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/Intel/Visibility.h"
#include "Rendering/Units/SupComGhosts.h"   // KT1 lint: allow sim-draw-include clear a hidden structure from the drawer
#include "Game/KT1/Rules/StillHide/StillHideApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/Intel/IntelFactsApi.h"
#include "Game/KT1/Rules/Intel/KT1IntelFactsLua.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Lua/SupComIntIndex.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/StringHash.h"
#include "System/SupComExactVerify.h"
#include "System/SupComSimSwitch.h"
#include "System/Threading/ThreadPool.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

// ECO-003 R5 c, the original's energy-dependent intel: a stealth whose upkeep got no power is off, as the cloak is
bool Unpowered(int unit, int f) {
	static const Core::SimHost::EventBatch* none = new Core::SimHost::EventBatch;   // never freed: no destructor at exit
	return Economy::EnergyIntelOff(SimContext{f, Core::SimHost::Phase::FrameStart, Core::SimHost::IdRange::All(), *none, false}, unit);
}

// The state it keeps between frames is Core/Intel/IntelDetectState.h's (saved with the game, LUA-FREE H06 part 2).
class Intel : public Rule, private Core::IntelDetect::State {
public:
	Intel() : Rule({"Intel", 3, true, "LuaRules/Gadgets/int_coverage.lua (detection loop)", false, false, false,
	                Core::Registry::Persist::Saved}) {}

	void Start() override {
		const UnitDef* marker = unitDefHandler->GetUnitDefByName("spc_vision_point");
		markerDef = marker != nullptr ? marker->id : -1;
		const int n = int(unitHandler.MaxUnits());
		recs.assign(n, UnitRec{});
		turns = false; turn = -1;
		// read again for each match: a client that played a match before must not keep that match's option
		looksFor = {};
		parOn = SupComSimSwitch::Get("SupComIntelPar", false);
		for (auto& p : armies) p.second.st.assign(n, St{});
		ForgetMemos();
		const Rule* lr = Registry::Get().Find("IntelLos");
		los = (lr == nullptr || !lr->Enabled()) ? Los::Off : (lr->SwitchMode() == Mode::Check ? Los::Check : Los::On);
	}

	// after Start on load: everything int_coverage handed it and every pair's state, as at the save
	uint32_t SaveVersion() const override { return Core::IntelDetect::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return Core::IntelDetect::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { Core::IntelDetect::Save(*this, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		ForgetMemos();
		return Core::IntelDetect::Load(*this, in, version);
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Rules", LRules);
		LuaPushRawNamedCFunc(L, "Defs", LDefs);
		LuaPushRawNamedCFunc(L, "Group", LGroup);
		LuaPushRawNamedCFunc(L, "UnitFlags", LUnitFlags);
		LuaPushRawNamedCFunc(L, "SetVisibility", LSetVisibility);
		LuaPushRawNamedCFunc(L, "Forget", LForget);
		LuaPushRawNamedCFunc(L, "Turn", LTurn);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "State", LState);
	}

private:
	// DESIGN: a pair's detection state and the event code Run() returns (rules/intel.md; int_coverage F.NOW): state + ALSO x also
	static constexpr unsigned char ST_NONE = Core::IntelDetect::ST_NONE, ST_CONTACT = Core::IntelDetect::ST_CONTACT,
		ST_SEEN = Core::IntelDetect::ST_SEEN;
	static constexpr int ALSO = 4;                                              // DESIGN
	static constexpr int LOS_CODE_FIRST = 16;                                   // DESIGN: IntelLos check code, the first decision (mask set)
	using RulesT = Core::IntelDetect::RulesT;
	using Def = Core::IntelDetect::Def;
	using UnitRec = Core::IntelDetect::UnitRec;
	using St = Core::IntelDetect::St;
	using Army = Core::IntelDetect::Army;
	enum class Los { Off, On, Check };   // rule IntelLos's switch, read at Start

	static Intel* SyncedSelf(lua_State* L) {
		Intel* r = static_cast<Intel*>(Registry::Get().Find("Intel"));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static bool InGroup(const std::vector<int>& g, int ally) {
		for (const int x : g) if (x == ally) return true;
		return false;
	}

	static bool IsSub(const CUnit* u) {   // seabed units are under water too (int_coverage's Submerged: layer, then height below 0)
		return KT1::IntelFactsLua::Submerged(u, u->pos.y, KT1::IntelFactsLua::Layer(u));
	}

	// INT-002 v2 R5, R7, R8 (S07g): sonar judges the layer a unit is in now, not its hull. On the water surface: move layer
	// "water" (a ship, a surfaced submersible, an amphibious floater afloat), except a hover unit, whose layer over water is
	// "water" too (motion class from the def's `hover`). Under water is IsSub. Air, land: neither. Replaces the hull test
	// (def floater) of the original int_coverage rule, which missed a floater afloat (INT-002-I) and a surfaced sub (-N).
	// A game that sends no hover keeps the hull test, so this engine on an older game decides as before.
	static bool OnWaterSurface(const CUnit* u, const Def& df) {
		if (!df.layered || dynamic_cast<const CSupComGroundMoveType*>(u->moveType) == nullptr)
			return df.floater;   // no move layer (a floating structure, air): the def decides, as before
		return !df.hover && KT1::IntelFactsLua::Layer(u) == KT1::IntelFactsLua::LAYER_WATER;
	}

	UnitRec& Rec(int id) {
		if (id >= (int)recs.size()) recs.resize(id + 1);
		return recs[id];
	}

	// ---- the exact skip of unchanged pairs (perf 2026-12-06; mod option supcomintelskip, default on) ----
	// A (unit, army) pair outside the army's group is not decided again when everything its last decision read is as it was:
	// the unit's x and z, owner, def, sub, sonar case, cloak flag and stealth, the rules, defs and groups (epoch), and no circle change in
	// any bucket the decision can read (SupComIntIndex::Latest over every kind Decide asks). Decide is idempotent on unchanged
	// inputs: its leave lags read only their previous channel bits, which give the same state again, so the
	// skipped decision would have sent no event, written no LOS and changed nothing. Memos are not saved: after a load or Start
	// every pair is decided again. Answers and events are the same with the skip off.
	// No cap: the owner's one-tick cap (2026-12-06) limits deferral; this skip is exact reuse (every input in the key), so it
	// applies at every visit (coordinator ruling 2026-12-07). Mod option supcomexactverify = 1 decides every skipped pair in full
	// and checks that nothing changed (SupComExactVerify.h).
	struct Memo { unsigned long long at = 0, sg = 0, ep = 0; float x = 0.0f, z = 0.0f; int owner = -1, def = -1; unsigned char bits = 0; };
	static bool SkipOn() { static const SupComSimSwitch::Switch on{"SupComIntelSkip", true}; return on; }
	static bool SkipLog() { static const SupComSimSwitch::Switch on{"SupComIntelSkipLog", false}; return on; }
	Memo& MemoOf(int a, int id) {
		std::vector<Memo>& v = memos[a];
		if (id >= (int)v.size()) v.resize(std::max<size_t>(id + 1, recs.size()));
		return v[id];
	}
	void ForgetMemos() { memos.clear(); ++epoch; }
	void ForgetMemo(int id) {
		for (auto& p : memos) if (id >= 0 && id < (int)p.second.size()) p.second[id] = Memo{};
	}
	static bool SameRules(const RulesT& a, const RulesT& b) {
		return a.exact == b.exact && a.waterSeesSub == b.waterSeesSub && a.sonarShips == b.sonarShips && a.losVerify == b.losVerify
			&& a.cell == b.cell && a.rate == b.rate;
	}
	static bool SameDefs(const std::vector<Def>& a, const std::vector<Def>& b) {
		if (a.size() != b.size()) return false;
		for (size_t i = 0; i < a.size(); ++i)
			if (a[i].floater != b[i].floater || a[i].jam != b[i].jam || a[i].canMove != b[i].canMove || a[i].hover != b[i].hover
				|| a[i].layered != b[i].layered || a[i].radarStealth != b[i].radarStealth || a[i].sonarStealth != b[i].sonarStealth || a[i].reactSteps != b[i].reactSteps) return false;
		return true;
	}
	St& StOf(Army& ar, int id) {
		if (id >= (int)ar.st.size()) ar.st.resize(std::max<size_t>(id + 1, recs.size()));
		return ar.st[id];
	}

	// int_coverage F.OnState's two LOS calls for one event, as their Lua functions do them (LuaSyncedCtrl SetUnitLosMask with 15,
	// then SetUnitLosState with the four bits). Returns the code (16 x first + bits); writes only when apply.
	static int LosApply(CUnit* u, int a, unsigned char now, bool first, bool canMove, bool apply) {
		if (first && apply) {
			// KT1 lint: allow direct-write F01 base has no SimContext (F05); written only with IntelLos on, never in check, as LuaSyncedCtrl does
			u->losStatus[a] = LOS_ALL_MASK_BITS | (u->losStatus[a] & LOS_ALL_BITS);
			// KT1 lint: allow direct-write F01 base has no SimContext (F05); written only with IntelLos on, never in check, as LuaSyncedCtrl does
			u->SetLosStatus(a, u->CalcLosStatus(a));
		}
		const unsigned char ls = u->losStatus[a];
		const bool seen = now == ST_SEEN, radar = seen || now == ST_CONTACT;
		const bool keepPrev = (ls & LOS_PREVLOS) != 0 && (!canMove || now != ST_NONE);
		const unsigned char b = (seen ? LOS_INLOS : 0) | (radar ? (LOS_INRADAR | LOS_CONTRADAR) : 0) | ((seen || keepPrev) ? LOS_PREVLOS : 0);
		// KT1 lint: allow direct-write F01 base has no SimContext (F05); written only with IntelLos on, never in check, as LuaSyncedCtrl does
		if (apply) u->SetLosStatus(a, (ls & LOS_ALL_MASK_BITS) | b);
		return (first ? LOS_CODE_FIRST : 0) + b;
	}

	// ---- several cores in one step (march-speed 2026-12-22; mod option supcomintelpar, default off) ----
	// Decide is two phases. Compute: for each (unit, army) pair, read the world as it is at the start of Run and write only the
	// pair's own state (St, Memo, the unit's stealth step); it records the commit it wants in a fixed slot instead of doing it.
	// Commit: serial, in id order then army order, exactly the serial path's ev / lcode / LosApply / Suppress / Hide. The job
	// grouping is a constant (PAR_GROUP), so what runs where depends on the thread count only for scheduling, never for results.
	// The one difference from the serial path (switch off): a decision no longer sees LOS side effects of earlier commits of this
	// Run (event handlers of SetLosStatus); the same for every thread count.
	struct Out { int a = 0; unsigned char now = 0; bool also = false, change = false, first = false, canMove = false, never = false; };
	static constexpr int PAR_GROUP = 16;                                   // DESIGN: units per job; fixed so results do not depend on threads
	std::vector<uint8_t> globalOmni;                                       // by ally team: a cheating computer's omni (MR7); not saved, the AI rule gives it again after a load
	bool parOn = false;                                                    // set in Start, not saved: the mod option is part of the game setup

	// the commit of one decided pair (the serial path's, moved out unchanged)
	void Commit(CUnit* u, const Out& o) {
		const int a = o.a;
		ev.push_back(u->id); ev.push_back(a); ev.push_back(o.now + ALSO * (o.also ? 1 : 0));
		if (los != Los::Off) {
			const int code = o.change ? LosApply(u, a, o.now, o.first, o.canMove, los == Los::On) : -1;
			if (o.never && los == Los::On) {
				if (auto* memory = IntelMemoryApi::Get()) memory->Suppress(a, u->id);
				SupComGhosts::Hide(a, u);
			}
			if (los == Los::Check || rules.losVerify) lcode.push_back(code);
		}
	}

	// kt1ruleslight 2: the circles each army and each owner is asked about, looked up once for the whole Run instead of by name at
	// each question. Any change of a circle, a kind, a group or the armies makes them again.
	using Look = SupComIntIndex::Look;
	struct ArmyLooks { Look ownOmni, omni, water, stealthRadar, stealthSonar, radar, radarLeave, sonar, vision, visionLeave; };
	struct OwnerLooks { Look jam, cloak; };
	struct LooksFor {
		unsigned long long gen = 0, sg = 0, ep = 0;
		bool operator==(const LooksFor&) const = default;
	};
	std::vector<ArmyLooks> armyLooks;    // by ally team
	std::vector<OwnerLooks> ownerLooks;  // by ally team
	LooksFor looksFor;                   // sg 0: none made
	SupComIntIndex::Hints hints;         // the serial path's
	LooksFor LooksNow() const { return {(Core::Move::matchSpeed.rulesFault & 2) != 0 ? 0ull : SupComIntIndex::Gen(), SupComIntIndex::StructGen(), epoch}; }
	void MakeLooks() {
		const auto set = [](Look& l, const char* kind, const std::vector<int>& who) { SupComIntIndex::Resolve(l, kind, who.data(), int(who.size())); };
		const int count = int(fieldOwners.size());
		armyLooks.resize(size_t(count));
		ownerLooks.resize(size_t(count));
		for (int a = 0; a < count; ++a) {
			SupComIntIndex::Resolve(ownerLooks[a].jam, "jam_field", &a, 1);
			SupComIntIndex::Resolve(ownerLooks[a].cloak, "cloak_field", &a, 1);
			const auto army = armies.find(a);
			if (army == armies.end()) continue;
			ArmyLooks& l = armyLooks[a];
			const std::vector<int>& g = army->second.group;
			SupComIntIndex::Resolve(l.ownOmni, "omni", &a, 1);
			set(l.omni, "omni", g);
			set(l.water, "water_vision", g);
			set(l.stealthRadar, "stealth_radar", fieldOwners[a]);
			set(l.stealthSonar, "stealth_sonar", fieldOwners[a]);
			set(l.radar, "radar", g);
			set(l.radarLeave, "radar_leave", g);
			set(l.sonar, (Core::Move::matchSpeed.rulesFault & 16) != 0 ? "radar" : "sonar", g);   // PROOF ONLY
			set(l.vision, "vision", g);
			set(l.visionLeave, "vision_leave", g);
		}
		looksFor = LooksNow();
	}

	// out == nullptr: the serial path (commits at once, shared probe and counters). Else the compute phase: no commit, no shared writes.
	void Decide(CUnit* u, UnitRec& r, int f, bool fresh, SupComIntIndex::Probe& pr, unsigned long long& nDec, unsigned long long& nSk,
		Out* out = nullptr, int* outN = nullptr) {
		const int owner = u->allyteam;
		const bool looks = Core::Move::Lighter(Core::Move::RULES_LOOKS);
		const int d = u->unitDef->id;
		const Def df = (d >= 0 && d < (int)defs.size()) ? defs[d] : Def{};
		const float x = u->pos.x, z = u->pos.z;   // float sim maths (LUA-FREE-PLAN r7); SupComIntIndex widens them exactly
		bool fieldsRead = false, inJam = false, inCloak = false;
		// SeesAny, by its look when there is one
		const auto asks = [&](const Look* look, const char* kind, const int* who, int n) {
			if (look == nullptr) return SupComIntIndex::SeesAny(kind, who, n, x, z);
			const bool seen = SupComIntIndex::SeesLook(*look, out == nullptr ? &hints : nullptr, x, z);
			if (!Core::Move::Lighter(Core::Move::RULES_CHECK)) return seen;
			RulesLightCheck::Asked(kind, seen);
			if (seen != SupComIntIndex::SeesAny(kind, who, n, x, z) && RulesLightCheck::Say())
				LOG_L(L_ERROR, "[KT1Light] MISMATCH look %s unit %d: %d", kind, u->id, int(seen));
			return seen;
		};
		const bool switchedOn = Toggles::Active() && Toggles::Test(u->id, Core::Toggles::Cap::Stealth) ?
			Toggles::Working(u->id, Core::Toggles::Cap::Stealth) : u->activated;
		// PARITY:DS-000212 the hiding scout's own stealth comes and goes with its cloak
		const bool stealth = !(df.radarStealth || df.sonarStealth) ? switchedOn
			: Core::StillHide::FollowsHiding(StillHideApi::Hides(d), StillHideApi::Hidden(u->id), switchedOn);
		// 11-115: stealth an installed upgrade granted (the def has none of its own): on while its toggle is on
		const bool grantStealth = Toggles::Active() && !Toggles::Test(u->id, Core::Toggles::Cap::Stealth)
			&& Toggles::Allowed(u->id, Core::Toggles::Cap::Stealth) && Toggles::Working(u->id, Core::Toggles::Cap::Stealth);
		const bool powered = !((df.radarStealth || df.sonarStealth || grantStealth) && Unpowered(u->id, f));
		// PARITY:DS-000229 own stealth waits like every other intel: after its switch, energy, carrier storage or an upgrade
		const bool own = df.radarStealth || df.sonarStealth || grantStealth || IntelFactsApi::KindSeen(u->id, Core::Intel::Kind::Stealth);
		const bool stealthOn = own && IntelFactsApi::Recharge(u->id, Core::Intel::Kind::Stealth, !u->beingBuilt, powered && !u->kt1Stored && (stealth || grantStealth), f, df.reactSteps);
		const int modes = Visibility::Read(u->modParams);
		// On its own army's turn no other army decides it: the loop below would pass over every army. Its stealth has had its step.
		if (turns && !fresh && owner == turn && modes < 0) return;
		const bool sub = IsSub(u);
		const bool skipOn = modes < 0 && SkipOn();
		// KT1 hook: INTEL_RadarStealth (12-027), INTEL_SonarStealth (12-030): cache the effective flags, including grants.
		const Core::IntelDetect::Target target{sub, sub || (rules.sonarShips && OnWaterSurface(u, df)), r.cloak,
			stealthOn && (df.radarStealth || grantStealth), stealthOn && (df.sonarStealth || grantStealth)};
		for (auto& p : armies) {
			const int a = p.first;
			if (a < 0 || a >= int(fieldOwners.size()) || a == gaia || (a == owner && modes < 0)) continue;
			if (turns && !fresh && a != turn) continue;            // army turns: the others wait for theirs
			Army& ar = p.second;
			const std::vector<int>& g = ar.group;
			unsigned char now;
			bool also;
			uint8_t channels = 0;
			St& s = StOf(ar, u->id);
			// Resolve on the observer's army, never the local client's focus in synced code.
			using Viz = Core::Visibility::Mode;
			const bool allied = owner == a || InGroup(g, owner);
			const auto relation = Core::Visibility::For(owner == a, owner == gaia || u->IsNeutral(), allied);
			const Viz mode = modes < 0 ? Viz::Default : Core::Visibility::Get(static_cast<uint8_t>(modes), relation);
			const bool ally = mode == Viz::Always || (mode == Viz::Default && (owner == gaia || allied));
			const bool globalSight = losHandler->GetGlobalLOS(a);
			const auto cheats = [this](int army) { return army >= 0 && army < (int)globalOmni.size() && globalOmni[army] != 0; };
			const bool omniAll = std::any_of(g.begin(), g.end(), cheats) || cheats(a);
			Memo* m = nullptr;
			unsigned char bits = 0;
			bool verify = false;                                   // supcomexactverify: a skip decided in full, then checked
			St was;
			size_t evWas = 0, lcWas = 0;
			if (!ally && skipOn) {
				bits = target.MemoBits(globalSight, omniAll);
				m = &MemoOf(a, u->id);
				unsigned long long latest = 0;
				if (s.set && m->at != 0 && m->ep == epoch && m->x == x && m->z == z && m->owner == owner && m->def == d
					&& m->bits == bits && SupComIntIndex::Latest(pr, x, z, latest) && m->sg == SupComIntIndex::StructGen() && latest <= m->at) {
					if (!SupComExactVerify::On()) {
						++nSk;
						continue;                                      // as deciding again: no change (s.set is already true)
					}
					verify = true; was = s; evWas = ev.size(); lcWas = lcode.size();
				}
				++nDec;
			}
			if (d == markerDef || mode == Viz::Never) {
				now = ST_NONE; also = false;                            // 12-061: a sight source never creates a contact
			} else if (ally) {
				now = ST_SEEN; also = true;                              // an ally's unit
			} else {
				// asked for each army: a commit of the one before may have moved a circle. The compute phase finds them made
				if (looks && out == nullptr && looksFor != LooksNow()) MakeLooks();
				if (!fieldsRead) {                                 // the owner's fields, once per unit
					const int ol[1] = { owner };
					const OwnerLooks* mine = looks && owner >= 0 && owner < int(ownerLooks.size()) ? &ownerLooks[owner] : nullptr;
					inJam = asks(mine != nullptr ? &mine->jam : nullptr, "jam_field", ol, 1);
					inCloak = asks(mine != nullptr ? &mine->cloak : nullptr, "cloak_field", ol, 1);
					fieldsRead = true;
				}
				const int* gl = g.data();
				const int gn = int(g.size());
				using Core::IntelDetect::Reveal;
				const ArmyLooks* const by = looks ? &armyLooks[a] : nullptr;   // a < fieldOwners.size(), as armyLooks
				const auto look = [by](Look ArmyLooks::* which) { return by != nullptr ? &(by->*which) : nullptr; };
				const bool ownOmni = omniAll || asks(look(&ArmyLooks::ownOmni), "omni", &a, 1);
				const auto reveal = Core::IntelDetect::OmniReveal(ownOmni,
					!ownOmni && gn > 1 && asks(look(&ArmyLooks::omni), "omni", gl, gn));
				const bool inOmni = reveal != Reveal::None;
				const bool water = target.WaterVision(rules.waterSeesSub, inOmni) && asks(look(&ArmyLooks::water), "water_vision", gl, gn);
				const auto& other = fieldOwners[a];
				const auto field = [&](Look ArmyLooks::* which, const char* kind) { return asks(look(which), kind, other.data(), int(other.size())); };
				// INT-004 v2 R1/R2: apply each field to this observer's contact kind, including radar's leaving lag.
				const auto covered = [&](Look ArmyLooks::* now, const char* kind, Look ArmyLooks::* leave, const char* trail, Core::IntelDetect::Channel channel) {
					return asks(look(now), kind, gl, gn) || (rules.cell > 0.0f && s.Has(channel) && asks(look(leave), trail, gl, gn));
				};
				const bool radar = !sub && covered(&ArmyLooks::radar, "radar", &ArmyLooks::radarLeave, "radar_leave", Core::IntelDetect::CH_RADAR)
					&& target.Radar(field(&ArmyLooks::stealthRadar, "stealth_radar"), df.jam, inJam);
				const bool sonar = target.sonarLayer && asks(look(&ArmyLooks::sonar), "sonar", gl, gn) && target.Sonar(field(&ArmyLooks::stealthSonar, "stealth_sonar"));
				const bool vision = target.GlobalVision(globalSight, inCloak, inOmni)
					|| (target.Vision(inCloak, inOmni) && covered(&ArmyLooks::vision, "vision", &ArmyLooks::visionLeave, "vision_leave", Core::IntelDetect::CH_VISION));
				if (radar) channels |= Core::IntelDetect::CH_RADAR;
				if (sonar) channels |= Core::IntelDetect::CH_SONAR;
				if (inOmni) channels |= Core::IntelDetect::CH_OMNI;
				if (vision) channels |= Core::IntelDetect::CH_VISION;
				if (water) channels |= Core::IntelDetect::CH_WATER;
				const bool seen = water || vision;
				const bool contact = inOmni || radar || sonar;
				now = seen ? ST_SEEN : (contact ? ST_CONTACT : ST_NONE);
				also = seen && contact;
			}
			const bool hideGhost = mode == Viz::Never && (u->losStatus[a] & LOS_PREVLOS) != 0;
			const bool first = !s.set, change = first || s.now != now || hideGhost;
			if (s.Update(now, also, channels, f) || hideGhost) {   // a first visit sends every army, none too (Lua sets the LOS mask then)
				const Out o{a, now, also, change, first, df.canMove || mode == Viz::Never, mode == Viz::Never};
				if (out != nullptr) out[(*outN)++] = o;            // compute phase: the serial commit does it, in order
				else Commit(u, o);
			}
			if (verify) {                                             // the skip's claim: the decision changed nothing
				const bool same = s.now == was.now && s.also == was.also && s.channels == was.channels && s.frame == was.frame
					&& ev.size() == evWas && lcode.size() == lcWas;
				SupComExactVerify::Check(SupComExactVerify::INTEL_DETECT, same, u->id, a);
			} else if (m != nullptr)                                  // after the decision: what it read
				*m = Memo{SupComIntIndex::Gen(), SupComIntIndex::StructGen(), epoch, x, z, owner, d, bits};
		}
	}

	void Run(int f) {
		ev.clear();
		lcode.clear();
		if (!rules.exact) return;
		const int count = teamHandler.ActiveAllyTeams();
		if (gaia != teamHandler.GaiaAllyTeamID() || int(fieldOwners.size()) != count) {
			gaia = teamHandler.GaiaAllyTeamID();
			fieldOwners = Core::IntelDetect::FieldOwners(count, gaia);
			++epoch;
		}
		const int rate = rules.rate < 1 ? 1 : rules.rate;
		{
		const KT1::StepCosts::Slice prep(KT1::StepCosts::IDPrep);
		ids.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			if (u->isDead) continue;
			const UnitRec& r = Rec(u->id);
			// army turns: a unit by its id phase within the tick; without them one shared tick for every unit, on f % rate == 0
			// (INT-005 v11 R3c, R3d: one phase whatever the unit ids). A new unit or one that changed army is decided at once.
			const bool due = turns ? (u->id % rate) == (f % rate) : (f % rate) == 0;
			if (rate == 1 || due || !r.seen || r.ally != u->allyteam) ids.push_back(u->id);
		}
		std::sort(ids.begin(), ids.end());                       // the active list is in synced order, not id order
		}
		if (SkipLog() && f % SKIP_LOG_FRAMES == 0) {
			LOG("[INTELSKIP] f=%d decided %llu skipped %llu pairs since the last line", f, nDecide, nSkip);
			nDecide = nSkip = 0;
		}
		const bool par = parOn && !SupComExactVerify::On();
		if (par) work.clear();
		{
		const KT1::StepCosts::Slice serialDecide(KT1::StepCosts::IDDecide, !par);   // the serial loop; the parallel one is in RunParallel
		for (const int id : ids) {
			CUnit* u = unitHandler.GetUnit(id);
			UnitRec& r = Rec(id);
			const bool fresh = !r.seen || r.ally != u->allyteam;
			r.seen = true;
			r.ally = u->allyteam;
			if (r.fake) continue;
			if (par) work.push_back(Work{u, &r, fresh});
			else Decide(u, r, f, fresh, probe, nDecide, nSkip);
		}
		}
		if (par) RunParallel(f);
	}

	struct Work { CUnit* u; UnitRec* r; bool fresh; };
	std::vector<Work> work;                   // scratch: this frame's units to decide, in id order
	KT1::Core::Move::TwoPhase<Out> phases;    // scratch: slots per work item (one per army at most)

	// the two phases (see Out). Nothing here resizes a container the compute phase reads, so the jobs only touch their own slots.
	void RunParallel(int f) {
		const int n = int(work.size());
		if (n == 0) return;
		int maxId = 0;
		for (const Work& w : work) maxId = std::max(maxId, w.u->id);
		const size_t want = std::max<size_t>(size_t(maxId) + 1, recs.size());
		for (auto& p : armies) {                                 // sizes StOf and MemoOf would grow to, once, in order
			if (maxId >= int(p.second.st.size())) p.second.st.resize(want);
			if (p.first >= 0) {
				std::vector<Memo>& v = memos[p.first];
				if (maxId >= int(v.size())) v.resize(want);
			}
		}
		if (SkipOn()) {                                          // make every kind's version grid now: Latest then only reads
			const KT1::StepCosts::Slice warmSlice(KT1::StepCosts::IDWarm);
			SupComIntIndex::Probe warm{PROBE_KINDS, 11, 0, {}};
			unsigned long long ignored = 0;
			SupComIntIndex::Latest(warm, 0.0, 0.0, ignored);
		}
		if (Core::Move::Lighter(Core::Move::RULES_LOOKS) && looksFor != LooksNow()) MakeLooks();
		const size_t slots = std::max<size_t>(armies.size(), 1);
		const int jobs = KT1::Core::Move::JobCount(n, PAR_GROUP);
		std::vector<unsigned long long> nd(size_t(jobs), 0), ns(size_t(jobs), 0);
		{
		const KT1::StepCosts::Slice computeSlice(KT1::StepCosts::IDDecide);   // the wall time of the compute phase, taken on this thread
		phases.Prepare(n, PAR_GROUP, slots);
		for_mt(0, jobs, [&](const int job) {
			SupComIntIndex::Probe local{PROBE_KINDS, 11, 0, {}};
			phases.Compute(job, [&](int i, Out* out, int* outN) {
				const Work& w = work[size_t(i)];
				Decide(w.u, *w.r, f, w.fresh, local, nd[size_t(job)], ns[size_t(job)], out, outN);
			});
		});
		}
		for (int j = 0; j < jobs; ++j) { nDecide += nd[size_t(j)]; nSkip += ns[size_t(j)]; }
		const KT1::StepCosts::Slice commitSlice(KT1::StepCosts::IDCommit);
		phases.Commit([&](int i, const Out& o) { Commit(work[size_t(i)].u, o); });   // id order, then army order, as the serial path
	}

	void ForgetUnit(int id) {
		if (id < 0) return;
		Rec(id) = UnitRec{};
		for (auto& p : armies) StOf(p.second, id) = St{};
		ForgetMemo(id);
	}

	static bool Has(lua_State* L, int t, const char* k) {
		lua_getfield(L, t, k);
		const bool b = !lua_isnil(L, -1);
		lua_pop(L, 1);
		return b;
	}

	static bool Bool(lua_State* L, int t, const char* k) {
		lua_getfield(L, t, k);
		const bool b = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return b;
	}

	static int LRules(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		RulesT q;
		q.exact = Bool(L, 1, "exact");
		q.waterSeesSub = Bool(L, 1, "water_sees_sub");
		q.sonarShips = Bool(L, 1, "sonar_ships");
		q.losVerify = Bool(L, 1, "los_verify");
		lua_getfield(L, 1, "cell"); q.cell = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : 0.0f; lua_pop(L, 1);
		lua_getfield(L, 1, "rate"); q.rate = lua_isnumber(L, -1) ? lua_toint(L, -1) : 1; lua_pop(L, 1);
		r->NativeRules(q);
		return 0;
	}

	static int LSetVisibility(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr || r->los != Los::On || !CLuaHandle::GetHandleFullCtrl(L)) return 0;
		const int id = luaL_checkint(L, 1);
		if (id < 0 || static_cast<size_t>(id) >= unitHandler.MaxUnits()) return 0;
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->unitDef->id == r->markerDef || r->Rec(id).fake) return 0;
		static const char* const relations[] = {"focus", "allies", "enemies", "neutrals", nullptr};
		static const char* const values[] = {"default", "always", "never", "intel", nullptr};
		const auto relation = static_cast<Core::Visibility::Relation>(luaL_checkoption(L, 2, nullptr, relations));
		const auto mode = static_cast<Core::Visibility::Mode>(luaL_checkoption(L, 3, nullptr, values));
		const uint8_t old = static_cast<uint8_t>(std::max(0, Visibility::Read(u->modParams)));
		const uint8_t next = Core::Visibility::Set(old, relation, mode);
		if (next != old) {
			auto& param = u->modParams[Visibility::KEY];
			param.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;
			param.value = static_cast<float>(next);
			r->Rec(id).seen = false;
			for (auto& entry : r->armies) r->StOf(entry.second, id) = St{};
			r->ForgetMemo(id);
		}
		lua_pushboolean(L, true);
		return 1;
	}

	static int LDefs(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		luaL_checktype(L, 1, LUA_TTABLE);
		std::vector<Def> d(unitDefHandler->NumUnitDefs() + 1, Def{});
		for (lua_pushnil(L); lua_next(L, 1) != 0; lua_pop(L, 1)) {      // order free: a map from def id
			if (!lua_isnumber(L, -2) || !lua_istable(L, -1)) continue;
			const int id = lua_toint(L, -2);
			if (id < 0 || id >= (int)d.size()) continue;
			const int t = lua_gettop(L);
			d[id] = Def{ Bool(L, t, "floater"), Bool(L, t, "jam"), Bool(L, t, "canMove"), Bool(L, t, "hover"), Has(L, t, "hover"), Bool(L, t, "radarStealth"), Bool(L, t, "sonarStealth") };
		}
		r->NativeDefs(d);
		return 0;
	}

	static int LGroup(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int a = luaL_checkint(L, 1);
		luaL_checktype(L, 2, LUA_TTABLE);
		std::vector<int> g;
		const int n = int(lua_objlen(L, 2));
		for (int i = 1; i <= n; ++i) { lua_rawgeti(L, 2, i); g.push_back(lua_toint(L, -1)); lua_pop(L, 1); }
		r->NativeGroup(a, g);
		return 0;
	}

	static int LUnitFlags(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int id = luaL_checkint(L, 1);
		if (id < 0) return 0;
		UnitRec& u = r->Rec(id);
		u.cloak = lua_toboolean(L, 2);
		u.fake = lua_toboolean(L, 3);
		return 0;
	}

	static int LForget(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		r->ForgetUnit(luaL_checkint(L, 1));
		return 0;
	}

public:
	// ---- the native caller's doors (IntelDetectApi.h) ----
	void NativeRules(const RulesT& q) {
		if (!SameRules(rules, q)) ++epoch;
		rules = q;
	}
	void NativeDefs(const std::vector<Def>& d) {
		if (!SameDefs(defs, d)) ++epoch;
		defs = d;
	}
	void NativeGroup(int a, const std::vector<int>& g) {
		Army& ar = armies[a];
		if (ar.group != g) ++epoch;
		ar.group = g;
		if (ar.st.size() < recs.size()) ar.st.resize(recs.size());
	}
	void NativeFlags(int id, bool cloak, bool fake) {
		UnitRec& u = Rec(id);
		u.cloak = cloak;
		u.fake = fake;
	}
	void NativeForget(int id) { ForgetUnit(id); }
	void NativeGlobalOmni(int a, bool on) {
		if (a < 0) return;
		if (a >= (int)globalOmni.size()) globalOmni.resize(a + 1, 0);
		globalOmni[a] = on ? 1 : 0;
	}
	static void NativeLos(CUnit* u, int a, int now, bool first, bool canMove) { LosApply(u, a, static_cast<unsigned char>(now), first, canMove, true); }
	static void NativeSeenBefore(CUnit* u, int a, bool contact) {
		// KT1 lint: allow direct-write,check-write as LosApply; only IntelCoverage (no check mode) calls it
		u->losStatus[a] = LOS_ALL_MASK_BITS | (u->losStatus[a] & LOS_ALL_BITS);
		// KT1 lint: allow direct-write,check-write as LosApply; only IntelCoverage (no check mode) calls it
		u->SetLosStatus(a, u->CalcLosStatus(a));
		// KT1 lint: allow direct-write,check-write as LosApply; only IntelCoverage (no check mode) calls it
		u->SetLosStatus(a, (u->losStatus[a] & LOS_ALL_MASK_BITS) | LOS_PREVLOS | (contact ? (LOS_INRADAR | LOS_CONTRADAR) : 0));
	}
	void NativeTurn(bool on, int a) { turns = on; turn = on ? a : -1; }
	const std::vector<int>& NativeRun() {
		ScopedTimer t(hashString("KT1::Intel"));
		Run(gs->frameNum);
		return ev;
	}

private:
	static int LTurn(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		r->turns = !lua_isnoneornil(L, 1);
		r->turn = r->turns ? luaL_checkint(L, 1) : -1;
		return 0;
	}

	static int LRun(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		{
			ScopedTimer t(hashString("KT1::Intel"));
			r->Run(gs->frameNum);
		}
		const std::vector<int>& ev = r->ev;
		lua_createtable(L, (int)ev.size(), 0);
		for (size_t i = 0; i < ev.size(); ++i) { lua_pushnumber(L, ev[i]); lua_rawseti(L, -2, (int)i + 1); }
		if (r->los == Los::Off || (r->los == Los::On && !r->rules.losVerify)) return 1;
		const std::vector<int>& lc = r->lcode;                        // check: per event the LOS code IntelLos would set
		lua_createtable(L, (int)lc.size(), 0);
		for (size_t i = 0; i < lc.size(); ++i) { lua_pushnumber(L, lc[i]); lua_rawseti(L, -2, (int)i + 1); }
		return 2;
	}

	static int LState(lua_State* L) {
		Intel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int u = luaL_checkint(L, 1), a = luaL_checkint(L, 2);
		const auto it = r->armies.find(a);
		if (it == r->armies.end() || u < 0 || u >= (int)it->second.st.size() || !it->second.st[u].set) return 0;
		const St& s = it->second.st[u];
		lua_pushnumber(L, s.now);
		lua_pushboolean(L, s.also);
		lua_pushnumber(L, s.frame);
		return 3;
	}

	// rules, turns, turn, defs, armies, recs: Core::IntelDetect::State (saved)
	int gaia = -1;                      // read at each Run
	int markerDef = -1;
	std::vector<std::vector<int>> fieldOwners;  // per observer, derived from the active armies
	std::vector<int> ids, ev;           // scratch; this frame's events
	Los los = Los::Off;                 // IntelLos: apply the events' LOS state here (On) or report it (Check)
	std::vector<int> lcode;             // check: per event the LOS code (LosApply), -1 when it sets nothing
	// the exact skip (not saved): per army, per unit id, what the pair's last decision read; epoch moves with rules, defs, groups
	std::map<int, std::vector<Memo>> memos;
	unsigned long long epoch = 1, nDecide = 0, nSkip = 0;
	static constexpr int SKIP_LOG_FRAMES = 900;                    // DESIGN: [INTELSKIP] line period (30 s at 30 Hz)
	static constexpr const char* PROBE_KINDS[] = {"stealth_radar", "stealth_sonar", "jam_field", "cloak_field", "omni", "water_vision",
		"radar", "sonar", "radar_leave", "vision", "vision_leave"};   // every kind Decide can ask
	SupComIntIndex::Probe probe{PROBE_KINDS, 11, 0, {}};
};

// The switch of the LOS apply (kt1_intellos). Holds no state: Intel reads its mode at Start. Check-safe: in check Intel computes only.
class IntelLos : public Rule {
public:
	IntelLos() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo i{"IntelLos", 1, true, "LuaRules/Gadgets/int_coverage.lua (F.OnState's LOS calls for the kt1_intel events)", true};   // default on (proof complete 2026-11-28)
		i.checkSafe = true;
		// nothing to save: no member, no Lua call; what Intel writes with it on is the units' LOS state, which the engine saves
		i.persist = Core::Registry::Persist::Stateless;
		return i;
	}
};

Intel* Native() {
	static constinit Registry::Kept kept{"Intel"}, keptLos{"IntelLos"};
	Rule* r = kept.Get();
	const Rule* los = keptLos.Get();
	const bool on = r != nullptr && r->SwitchMode() == Rule::Mode::On && los != nullptr && los->SwitchMode() == Rule::Mode::On;
	return on ? static_cast<Intel*>(r) : nullptr;
}

} // namespace

namespace IntelDetectApi {
bool Active() { return Native() != nullptr; }
void Rules(const Core::IntelDetect::RulesT& rules) { if (Intel* r = Native()) r->NativeRules(rules); }
void Defs(const std::vector<Core::IntelDetect::Def>& defs) { if (Intel* r = Native()) r->NativeDefs(defs); }
void Group(int a, const std::vector<int>& group) { if (Intel* r = Native()) r->NativeGroup(a, group); }
void UnitFlags(int unit, bool cloak, bool fake) { if (Intel* r = Native()) r->NativeFlags(unit, cloak, fake); }
void Forget(int unit) { if (Intel* r = Native()) r->NativeForget(unit); }
void GlobalOmni(int a, bool on) { if (Intel* r = Native()) r->NativeGlobalOmni(a, on); }
void Turn(bool on, int a) { if (Intel* r = Native()) r->NativeTurn(on, a); }
void ApplyLos(CUnit* u, int a, int now, bool first, bool canMove) { if (Native() != nullptr) Intel::NativeLos(u, a, now, first, canMove); }
void SeenBefore(CUnit* u, int a, bool contact) { if (Native() != nullptr) Intel::NativeSeenBefore(u, a, contact); }
const std::vector<int>* Run() { Intel* r = Native(); return r != nullptr ? &r->NativeRun() : nullptr; }
} // namespace IntelDetectApi

KT1_REGISTER_SYSTEM(Intel, 800, Intel)
KT1_REGISTER_SYSTEM(IntelLos, 4001, IntelLos)   // the after-move range (KT1Register.h); no GameFrame

} // namespace KT1

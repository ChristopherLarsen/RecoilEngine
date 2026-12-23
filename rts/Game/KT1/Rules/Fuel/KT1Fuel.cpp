/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Fuel (version 1). The fuel of every aircraft that uses fuel (SPC-012 v3 R3-R6, v6 R10, v9 R8), stepped each frame in the
// engine. The air staging gadget keeps the pads, queues, docking, repair and the empty-tank penalty, fed by this rule's events.
//
// Replaces:   the fuel step of LuaRules/Gadgets/spc_staging.lua (its per-aircraft walk, the height read and the gauge); the gadget
//             stays, reads fuel through this rule and pulls Events() when this is on
// Switch:     mod option kt1_fuel (default off)
// Config:     gamedata/kt1/fuel.lua or, with kt1_jsonconfig, data/kt1/fuel.json (FuelConfig.h)
//               climb_above   elmos above the ground at which an aircraft counts as flying (burns fuel)                  (DESIGN 4)
//               gauge_step    share of the capacity the gauge must move before it is sent again                         (DESIGN 0.005)
//               low_every     frames between the fuel steps (and low looks) of one flying aircraft                       (DESIGN 5)
//               low_fraction  low-fuel fraction where the unit gives none (the gadget pushes its own with SetLowDefault) (DESIGN 0.19)
// Unit data:  the unit def's customParams spc_fuel_capacity (seconds; > 0: uses fuel), spc_fuel_recharge_rate,
//             spc_fuel_ground_rate, spc_fuel_low_fraction: the same keys the gadget reads
// Timer:      KT1::Fuel
// Lua:        Spring.KT1.Fuel.Events() -> { kind, unitID, value, ... } since the last pull (synced only):
//               1 empty (value 0), 2 fuel again after empty (value: fuel), 3 low (value: fuel; docked ones too),
//               4 gauge (value: fuel; sent when it moved by gauge_step of the capacity, or crossed empty or full),
//               5 gone (value 0): the engine deleted the aircraft; the gadget drops what it keeps for it
//             Spring.KT1.Fuel.Created(unitID)   synced, from UnitCreated: a full aircraft, also on a reused id (empty and gauge state stay, as the Lua's)
//             Spring.KT1.Fuel.Destroyed(unitID) synced, from UnitDestroyed: its gauge, empty and dock state and its last
//                                          step are dropped, the fuel stays: the dead aircraft is stepped (by low_every
//                                          frames) while the engine keeps it, as the Lua did
//             Spring.KT1.Fuel.Get(unitID) -> fuel (seconds) or nil
//             Spring.KT1.Fuel.Set(unitID, fuel)          synced only: tests and the save check
//             Spring.KT1.Fuel.Dock(unitID, mult or nil)  synced only: docked at a pad or stored in a carrier: refuels at
//                                                         recharge x mult per second; nil: not docked
//             Spring.KT1.Fuel.SetLowDefault(fraction)    synced only
//             Spring.KT1.Fuel.Config()
//             Spring.KT1.Fuel.Drive()   synced: the gadget runs the pass from now on (this rule's own GameFrame
//                                          returns): it runs before every gadget, so it saw the Lua's state one step late
//             Spring.KT1.Fuel.Run()     synced: this step's pass, at the Lua original's place; once a step
// Rule, each frame, over the fuel users in the walk order (the gadget's old fuelOrd: every fuel user in ascending unit id, renewed
// every low_every frames; an aircraft seen since is appended). An aircraft is seen first with a full tank. The aircraft at place i
// (from 1) is due when i % low_every == frame % low_every, and every frame when it is docked (mult set), empty, or has at most
// low_every / 30 s of fuel. A due aircraft steps by dt = the frames since its last step (a new one has none in its first frame):
//   docked: the first step finishes the pending flight batch, then credits one step at the pad rate (SPC-012 R5)
//   carried by a transport: unchanged
//   else above the ground by more than climb_above: fuel = max(0, fuel - dt / 30); else fuel = min(cap, fuel + ground x dt / 30)
//   then its events: gauge, empty / fuel again, and low (below the low fraction; the gadget skips the ones at a pad).
// Determinism: ids ascending; float maths on synced state in one fixed order; no thread, clock or hash order.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/Fuel/FuelState.h: per unit id the fuel, the gauge last sent, the dock
//             multiplier, the empty flag, the last step and begin frames, whether it is tracked, and whether the pointer kept
//             there was the unit holding the id (re-bound by id on load; nullptr elsewhere); the walk order as it stands; the
//             unpulled events; the low-fuel default the gadget pushed; Drive's luaDriven (the gadget's saved Lua does not call
//             Drive again) and the last frame stepped. Rebuilt, not saved: the config, the per-def tables (Start, from the unit
//             defs), the scratch id list (cleared before each use).
// Doc:        game-build docs/engine/rules/fuel.md

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Data/Check.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Fuel/FuelState.h"
#include "Game/KT1/Core/Fuel/FuelOwners.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/Fuel/FuelConfig.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Game/KT1/KT1Config.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Misc/GlobalSynced.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Cues/AbilityCue.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

float Param(const UnitDef* ud, const char* key, float def) {
	const auto it = ud->customParams.find(key);
	if (it == ud->customParams.end()) return def;
	char* end = nullptr;
	const float v = std::strtof(it->second.c_str(), &end);
	return (end != it->second.c_str()) ? v : def;
}

void RegisterFuelDeaths();

class Fuel : public Rule {
public:
	// saves its state in a saved game (LUA-FREE H06)
	Fuel() : Rule({"Fuel", 1, true, "LuaRules/Gadgets/spc_staging.lua (fuel step)", false, false, false, Core::Registry::Persist::Saved}) {}

	uint32_t SaveVersion() const override { return Core::Fuel::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		Core::Fuel::State s;
		s.fuel = fuel; s.sent = sent; s.mult = mult; s.empty = empty;
		s.at.assign(at.begin(), at.end()); s.begun.assign(begun.begin(), begun.end()); s.tracked = tracked;
		s.ord.assign(ord.begin(), ord.end());
		s.events = events;
		s.lowDefault = lowDefault; s.luaDriven = luaDriven; s.stepped = stepped;
		// held: the pointer kept at the id is the unit holding it now; every other pointer is stale or null and only ever
		// compares unequal to a live unit, as nullptr does after the load
		std::vector<char> held(owners.Size(), 0);
		for (size_t id = 0; id < owners.Size(); ++id) {
			const CUnit* o = owners.Of((int)id);
			held[id] = (o != nullptr && o == unitHandler.GetUnit(id)) ? 1 : 0;
		}
		s.Save(out, held);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		Core::Fuel::State s;
		std::vector<int32_t> heldIds;
		if (version != Core::Fuel::SAVE_VERSION || !s.Load(in, unitHandler.MaxUnits(), heldIds)) return false;
		std::vector<const CUnit*> bound(s.Size(), nullptr);
		for (const int32_t id : heldIds) {
			const CUnit* u = unitHandler.GetUnit(id);
			// the save's units are loaded before this: a held id with no unit, or one that uses no fuel, is bad data
			if (u == nullptr) return false;
			const int d = u->unitDef->id;
			if (d < 0 || d >= (int)cap.size() || !(cap[d] > 0.0f)) return false;
			bound[id] = u;
		}
		owners = Core::Fuel::Owners<CUnit>();
		owners.Grow(bound.size());
		for (size_t id = 0; id < bound.size(); ++id) if (bound[id] != nullptr) owners.Bind((int)id, bound[id]);
		fuel = std::move(s.fuel); sent = std::move(s.sent); mult = std::move(s.mult); empty = std::move(s.empty);
		at.assign(s.at.begin(), s.at.end()); begun.assign(s.begun.begin(), s.begun.end()); tracked = std::move(s.tracked);
		ord.assign(s.ord.begin(), s.ord.end());
		events = std::move(s.events);
		lowDefault = s.lowDefault; luaDriven = s.luaDriven; stepped = s.stepped;
		return true;
	}

	void LoadConfig(const LuaTable& t) override {
		climbAbove = t.GetFloat("climb_above", 4.0f);
		gaugeStep = t.GetFloat("gauge_step", 0.005f);
		lowEvery = KT1::ConfigFrames(t, "low_every_s", "low_every", 5);   // DESIGN: the default of the old key, frames at 30 Hz, which KT1::ConfigFrames converts
		lowDefault = t.GetFloat("low_fraction", 0.19f);
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("climb_above", climbAbove);
		v.Add("gauge_step", gaugeStep);
		v.Add("low_every", lowEvery);
		v.Add("low_fraction", lowDefault);
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		const Data::Report report = Data::ParseInto(text, strictness, cfg);
		climbAbove = cfg.climbAbove;
		gaugeStep = cfg.gaugeStep;
		lowEvery = Core::Rate::Every(cfg.lowEveryS);
		lowDefault = cfg.lowFraction;
		return report;
	}

	void Start() override {
		RegisterFuelDeaths();
		stepped = -1;   // not luaDriven: the gadget may call Drive() before the rules start
		const int n = unitDefHandler->NumUnitDefs();
		cap.assign(n + 1, 0.0f);
		fuelled.clear();
		recharge.assign(n + 1, 0.0f);
		ground.assign(n + 1, 0.0f);
		low.assign(n + 1, -1.0f);
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			if (ud == nullptr) continue;
			const float c = Param(ud, "spc_fuel_capacity", 0.0f);
			if (!(c > 0.0f)) continue;
			cap[d] = c;
			fuelled.push_back(d);
			recharge[d] = Param(ud, "spc_fuel_recharge_rate", 0.0f);
			ground[d] = Param(ud, "spc_fuel_ground_rate", 0.0f);
			low[d] = Param(ud, "spc_fuel_low_fraction", -1.0f);
		}
	}

	void GameFrame(int frame) override { if (!luaDriven) Step(frame); }

	// The engine made u. A state already bound to u's id and address and not begun in this frame (by the gadget's Created,
	// which runs first) is a dead unit's: the pool handed its id and address to u, so the address alone cannot tell them apart
	// (saveload-fix 2026-11-29; with or without a save). It is forgotten (event 5, as at a due step) and u is taken up full.
	static void Born(const CUnit* u) {
		Fuel* r = Self();
		if (r == nullptr || !r->Enabled() || u == nullptr || r->begun.size() <= (size_t)u->id || r->begun[u->id] == gs->frameNum) return;
		if (r->owners.Is(u->id, u)) r->Forget(u->id);   // the dead one's gone event, and its gauge and empty state dropped (review 2026-11-29)
	}

	void Step(int frame) {
		if (frame == stepped) return;
		stepped = frame;
		Grow();
		const int every = std::max(1, lowEvery);   // the Lua's FUEL_N
		// a fuel user not seen yet (no gadget, or made before the rules started) is taken up here, in ascending id
		ids.clear();
		ForUnitsOfDefs(fuelled, [this](const CUnit* u) { if (!owners.Is(u->id, u)) ids.push_back(u->id); });
		std::sort(ids.begin(), ids.end());
		for (const int id : ids) {
			const CUnit* u = unitHandler.GetUnit(id);
			Begin(id, u, cap[u->unitDef->id]);
		}
		const int slot = frame % every;
		if (slot == 0) {   // the walk order, renewed: every aircraft with fuel state, ascending id
			ord.erase(std::remove_if(ord.begin(), ord.end(), [this](int id) { return !tracked[id]; }), ord.end());
			std::sort(ord.begin(), ord.end());
			ord.erase(std::unique(ord.begin(), ord.end()), ord.end());
		}
		const float nearEmpty = (float)every / GAME_SPEED;
		for (size_t i = 0, n = ord.size(); i < n; ++i) {
			const int id = ord[i];
			if (!tracked[id]) continue;
			if (!((int)((i + 1) % (size_t)every) == slot || fuel[id] <= nearEmpty || mult[id] >= 0.0f || empty[id])) continue;
			const int dt = frame - (at[id] != NONE ? at[id] : frame - every);
			if (dt <= 0) continue;
			const CUnit* u = unitHandler.GetUnit(id);
			if (!owners.Is(id, u) || !(cap[u->unitDef->id < (int)cap.size() ? u->unitDef->id : 0] > 0.0f)) { Forget(id); continue; }
			at[id] = frame;
			const int d = u->unitDef->id;
			const float c = cap[d];
			float v = fuel[id];
			const bool wasLow = v < (low[d] >= 0.0f ? low[d] : lowDefault) * c;
			const float padRate = mult[id] >= 0.0f ? recharge[d] * mult[id] : -1.0f;
			float undockedRate = 0.0f;   // carried aircraft neither burn nor recharge
			if ((padRate < 0.0f || dt > 1) && u->GetTransporter() == nullptr) {
				const float terrain = CGround::GetHeightReal(u->pos.x, u->pos.z, true);
				undockedRate = Core::Fuel::UndockedRate(Core::Fuel::AboveSurface(u->pos.y, terrain, climbAbove), u->moveType->HoversInPlace(), ground[d]);   // SPC-012 R3
			}
			v = Core::Fuel::Advance(v, c, dt, GAME_SPEED, undockedRate, padRate);
			fuel[id] = v;
			const float s = sent[id];
			if (s < 0.0f || std::fabs(v - s) >= gaugeStep * c || (v <= 0.0f) != (s <= 0.0f) || (v >= c) != (s >= c)) {
				Push(4, id, v);   // DESIGN: event code of this rule's Lua pull protocol
				sent[id] = v;
			}
			if (v <= 0.0f && !empty[id]) { empty[id] = 1; Push(1, id, 0.0f); Cues::Raise(Core::Cues::FuelCue(1, wasLow), id); }
			else if (v > 0.0f && empty[id]) { empty[id] = 0; Push(2, id, v); Cues::Raise(Core::Cues::FuelCue(2, wasLow), id); }   // DESIGN: event code of this rule's Lua pull protocol
			const float lf = low[d] >= 0.0f ? low[d] : lowDefault;
			if (v < lf * c) { Push(3, id, v); if (const char* cue = Core::Cues::FuelCue(3, wasLow)) Cues::Raise(cue, id); }   // DESIGN: event code of this rule's Lua pull protocol
		}
	}

	// FuelApi.h
	static Fuel* Live() { Fuel* r = Self(); return (r != nullptr && r->Enabled()) ? r : nullptr; }
	bool NativeGet(int id, float& v) {
		if (!Tracked(id)) return false;
		v = fuel[id];
		return true;
	}
	void NativeSet(int id, float v) {
		if (!Tracked(id)) return;
		fuel[id] = std::max(0.0f, std::min(cap[owners.Of(id)->unitDef->id], v));
		at[id] = Core::Fuel::SetFrame(at[id], stepped);
	}
	bool NativeShort(int id) { return Tracked(id) && fuel[id] < cap[owners.Of(id)->unitDef->id]; }
	bool NativeRoom(int id, float& room, float& perSecond) {
		if (!Tracked(id)) return false;
		const int d = owners.Of(id)->unitDef->id;
		room = std::max(0.0f, cap[d] - fuel[id]);
		perSecond = recharge[d];
		return true;
	}
	void NativeAdd(int id, float seconds) {   // at[id] stays: the steps since then still count for the pad or the ground
		if (Tracked(id) && seconds > 0.0f) fuel[id] = std::min(cap[owners.Of(id)->unitDef->id], fuel[id] + seconds);
	}
	void NativeDock(int id, float m) { if (Tracked(id)) mult[id] = m < 0.0f ? -1.0f : m; }
	void NativeLowDefault(float f) { lowDefault = f; }
	void NativeDrive() { luaDriven = true; }
	void NativeCreated(int id) {
		const CUnit* u = cap.empty() ? nullptr : unitHandler.GetUnit(id);
		if (u == nullptr) return;
		const int d = u->unitDef->id;
		if (d < 0 || d >= (int)cap.size() || !(cap[d] > 0.0f)) return;
		Grow();
		if (!(owners.Is(id, u) && begun[id] == gs->frameNum)) Begin(id, u, cap[d]);
	}
	void NativeDestroyed(int id) {
		if (id < 0 || id >= (int)tracked.size() || !tracked[id]) return;
		at[id] = NONE; begun[id] = NONE; sent[id] = -1.0f; mult[id] = -1.0f; empty[id] = 0;
	}
	std::vector<float> NativeEvents() { std::vector<float> out; out.swap(events); return out; }

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Events", LEvents);
		LuaPushRawNamedCFunc(L, "Get", LGet);
		LuaPushRawNamedCFunc(L, "Set", LSet);
		LuaPushRawNamedCFunc(L, "Dock", LDock);
		LuaPushRawNamedCFunc(L, "SetLowDefault", LSetLowDefault);
		LuaPushRawNamedCFunc(L, "Created", LCreated);
		LuaPushRawNamedCFunc(L, "Destroyed", LDestroyed);
		LuaPushRawNamedCFunc(L, "Drive", LDrive);
		LuaPushRawNamedCFunc(L, "Run", LRun);
		LuaPushRawNamedCFunc(L, "Config", LConfig);
	}

private:
	static constexpr size_t MAX_EVENTS = 3 * 131072;   // DESIGN: events held between pulls (the gadget pulls every frame): room for 3 an aircraft at the unit limit
	static constexpr int NONE = std::numeric_limits<int>::min();   // no frame
	static_assert(NONE == Core::Fuel::NO_FRAME && MAX_EVENTS == Core::Fuel::MAX_EVENTS, "the saved state's limits are the rule's");

	void Push(int kind, int id, float v) {
		if (events.size() + 3 > MAX_EVENTS) return;   // DESIGN: one event is 3 numbers
		events.push_back((float)kind);
		events.push_back((float)id);
		events.push_back(v);
	}

	static Fuel* Self() {
		static constinit Registry::Kept kept{"Fuel"};
		return static_cast<Fuel*>(kept.Get());
	}
	static Fuel* SyncedSelf(lua_State* L) {
		Fuel* r = Self();
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	void Grow() {
		const unsigned int maxU = unitHandler.MaxUnits();
		if (owners.Size() >= maxU) return;
		owners.Grow(maxU);
		fuel.resize(maxU, 0.0f);
		sent.resize(maxU, -1.0f);
		mult.resize(maxU, -1.0f);
		empty.resize(maxU, 0);
		at.resize(maxU, NONE);
		begun.resize(maxU, NONE);
		tracked.resize(maxU, 0);
	}
	void Begin(int id, const CUnit* u, float c) {
		owners.Bind(id, u); fuel[id] = c; mult[id] = -1.0f;   // sent and empty stay, as the Lua's creation left fuelSent and emptied
		at[id] = gs->frameNum; begun[id] = gs->frameNum; tracked[id] = 1;
		ord.push_back(id);
	}
	// the aircraft of this state is gone: found at its first due step after the engine deleted it, as the Lua found it
	void Forget(int id) { owners.Clear(id); tracked[id] = 0; at[id] = NONE; begun[id] = NONE; sent[id] = -1.0f; empty[id] = 0; Push(5, id, 0.0f); }   // DESIGN: event code of this rule's Lua pull protocol
	// A unit that uses fuel is tracked from the first time anyone asks for it (a gadget may set the fuel of an aircraft in the frame
	// it is created, before the rule's next frame sees it): starts full, as the gadget's UnitCreated did.
	bool Tracked(int id) {
		if (id < 0 || cap.empty()) return false;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr) return false;
		const int d = u->unitDef->id;
		if (d < 0 || d >= (int)cap.size() || !(cap[d] > 0.0f)) return false;
		Grow();
		if (id >= (int)owners.Size()) return false;
		if (!owners.Is(id, u)) Begin(id, u, cap[d]);
		return true;
	}

	static int LEvents(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		lua_createtable(L, (int)r->events.size(), 0);
		for (size_t i = 0; i < r->events.size(); ++i) { lua_pushnumber(L, r->events[i]); lua_rawseti(L, -2, (int)i + 1); }
		r->events.clear();
		return 1;
	}
	static int LGet(lua_State* L) {
		Fuel* r = Self();
		const int id = luaL_checkint(L, 1);
		if (r == nullptr || !r->Enabled()) return 0;
		if (CLuaHandle::GetHandleSynced(L)) {
			if (!r->Tracked(id)) return 0;
		} else {   // unsynced: reads what the synced side holds, begins nothing
			const CUnit* u = (id >= 0 && id < (int)r->owners.Size()) ? unitHandler.GetUnit(id) : nullptr;
			if (!r->owners.Is(id, u)) return 0;
		}
		lua_pushnumber(L, r->fuel[id]);
		return 1;
	}
	static int LSet(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		const int id = luaL_checkint(L, 1);
		if (r != nullptr && !lua_isnoneornil(L, 2)) r->NativeSet(id, luaL_checkfloat(L, 2));
		return 0;
	}
	static int LDock(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		const int id = luaL_checkint(L, 1);
		if (r == nullptr || !r->Tracked(id)) return 0;
		r->mult[id] = lua_isnoneornil(L, 2) ? -1.0f : std::max(0.0f, luaL_checkfloat(L, 2));
		return 0;
	}
	static int LSetLowDefault(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		if (r != nullptr) r->lowDefault = luaL_checkfloat(L, 1);
		return 0;
	}
	static int LCreated(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		const int id = luaL_checkint(L, 1);
		const CUnit* u = (r != nullptr && id >= 0 && !r->cap.empty()) ? unitHandler.GetUnit(id) : nullptr;
		if (u == nullptr) return 0;
		const int d = u->unitDef->id;
		if (d < 0 || d >= (int)r->cap.size() || !(r->cap[d] > 0.0f)) return 0;
		r->Grow();
		// not twice for a unit already begun this frame (a gadget below read its fuel first); an older state under this id and
		// address belongs to a unit that is gone
		if (!(r->owners.Is(id, u) && r->begun[id] == gs->frameNum)) r->Begin(id, u, r->cap[d]);
		return 0;
	}
	static int LDestroyed(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		const int id = luaL_checkint(L, 1);
		if (r == nullptr || id < 0 || id >= (int)r->tracked.size() || !r->tracked[id]) return 0;
		r->at[id] = NONE; r->begun[id] = NONE; r->sent[id] = -1.0f; r->mult[id] = -1.0f; r->empty[id] = 0;
		return 0;
	}
	static int LDrive(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		if (r != nullptr) r->luaDriven = true;
		return 0;
	}
	static int LRun(lua_State* L) {
		Fuel* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		r->luaDriven = true;
		{
			ScopedTimer t(hashString("KT1::Fuel"));   // as the registry times GameFrame
			r->Step(gs->frameNum);
		}
		return 0;
	}
	static int LConfig(lua_State* L) {
		const Fuel* r = Self();
		if (r == nullptr) return 0;
		lua_newtable(L);
		LuaPushNamedNumber(L, "climb_above", r->climbAbove);
		LuaPushNamedNumber(L, "gauge_step", r->gaugeStep);
		LuaPushNamedNumber(L, "low_every", r->lowEvery);
		LuaPushNamedNumber(L, "low_fraction", r->lowDefault);
		return 1;
	}

	FuelConfig cfg;
	float climbAbove = 4.0f, gaugeStep = 0.005f, lowDefault = 0.19f;   // DESIGN: fallbacks of gamedata/kt1/fuel.lua
	int lowEvery = 5;   // DESIGN: fallback of gamedata/kt1/fuel.lua low_every, a frame count (SIM-10HZ stage 0)
	std::vector<float> cap, recharge, ground, low;   // per def id
	std::vector<int> fuelled;                        // the def ids with a capacity
	Core::Fuel::Owners<CUnit> owners;                // per unit id: who the state belongs to (an id, and its address, is reused)
	std::vector<float> fuel, sent, mult;             // per unit id
	std::vector<char> empty;                         // per unit id
	std::vector<int> at;                             // per unit id: the frame of the last step, or NONE
	std::vector<int> begun;                          // per unit id: the frame the state began, NONE after Destroyed
	std::vector<char> tracked;                       // per unit id: has fuel state
	std::vector<int> ord;                            // the walk order (ids; one id may stand twice until it is renewed)
	std::vector<float> events;                       // (kind, unit, value) triples since the last pull
	std::vector<int> ids;                            // scratch: fuel users to take up
	bool luaDriven = false;                          // the gadget calls Run()
	int stepped = -1;                                // the last step run
};

// The engine's UnitCreated for the rule (not UnitDestroyed: the engine keeps a dead aircraft a few frames and the rule steps
// it, as the Lua did). Without it a unit reusing a dead one's id and address kept the dead unit's tank.
class FuelDeaths final : public CEventClient {
public:
	FuelDeaths() : CEventClient("[KT1Fuel]", CLIENT_ORDER, true) {}
	bool WantsEvent(const std::string& name) override { return name == "UnitCreated"; }
	int GetReadAllyTeam() const override { return AllAccessTeam; }
	void UnitCreated(const CUnit* u, const CUnit*) override { Fuel::Born(u); }
private:
	static constexpr int CLIENT_ORDER = LUA_HANDLE_ORDER_RULES + 6;   // DESIGN: after LuaRules (the gadget's Created first), a free number of the family
};

void RegisterFuelDeaths() {
	static FuelDeaths* client = nullptr;
	if (client == nullptr) client = new FuelDeaths();
	else eventHandler.RemoveClient(client);
	eventHandler.AddClient(client);
}

} // namespace

namespace FuelApi {
bool Active() { return Fuel::Live() != nullptr; }
bool Get(int unit, float& v) { Fuel* r = Fuel::Live(); return r != nullptr && r->NativeGet(unit, v); }
void Set(int unit, float v) { if (Fuel* r = Fuel::Live()) r->NativeSet(unit, v); }
bool Short(int unit) { Fuel* r = Fuel::Live(); return r != nullptr && r->NativeShort(unit); }
bool Room(int unit, float& room, float& perSecond) { Fuel* r = Fuel::Live(); return r != nullptr && r->NativeRoom(unit, room, perSecond); }
void Add(int unit, float seconds) { if (Fuel* r = Fuel::Live()) r->NativeAdd(unit, seconds); }
void Dock(int unit, float m) { if (Fuel* r = Fuel::Live()) r->NativeDock(unit, m); }
void SetLowDefault(float f) { if (Fuel* r = Fuel::Live()) r->NativeLowDefault(f); }
void Drive() { if (Fuel* r = Fuel::Live()) r->NativeDrive(); }
void Run() {
	Fuel* r = Fuel::Live();
	if (r == nullptr) return;
	r->NativeDrive();
	ScopedTimer t(hashString("KT1::Fuel"));
	r->Step(gs->frameNum);
}
void Created(int unit) { if (Fuel* r = Fuel::Live()) r->NativeCreated(unit); }
void Destroyed(int unit) { if (Fuel* r = Fuel::Live()) r->NativeDestroyed(unit); }
std::vector<float> TakeEvents() { Fuel* r = Fuel::Live(); return r != nullptr ? r->NativeEvents() : std::vector<float>{}; }
} // namespace FuelApi

KT1_REGISTER_SYSTEM(Fuel, 600, Fuel)

} // namespace KT1

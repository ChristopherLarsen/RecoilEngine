/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, step S10: see KT1OrdersTrack.h.

#include "KT1OrdersTrack.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "OrdersInternal.h"
#include "OrdersTrackPort.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/Orders/TrackTrace.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Game/KT1/Core/Orders/TrackFactsList.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Rules/Common/OpenDeck.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"
#include "System/Threading/ThreadPool.h"
#include "streflop_cond.h"   // math:: as the Lua math library (lmathlib): the probe and tie points are the Lua's floats

namespace KT1::Orders {

namespace CO = Core::Orders;
using Track::Values;

namespace {

constexpr const char* SYSTEM = "Orders";
// DESIGN: directly after LuaRules, as the turn adapter's client
constexpr int CLIENT_ORDER = LUA_HANDLE_ORDER_RULES + 1;
constexpr int HALF_SQUARE = SQUARE_SIZE / 2;   // DESIGN: elmos of half footprint per footprint square (RS.BlockR's 4)
constexpr int ARG_STEP = 1;          // DESIGN: TrackBegin's arguments
constexpr int ARG_MOVERS = 2;        // DESIGN
constexpr int ARG_ARRIVAL = 3;       // DESIGN
constexpr int ARG_GIVE_UP = 4;       // DESIGN
constexpr int ARG_SCHEDULE = 5;      // DESIGN
constexpr int ARG_SKIP_FAR = 6;      // DESIGN
constexpr int ARG_SKIP_REFILL = 7;   // DESIGN
constexpr int ARG_BUDGET = 8;        // DESIGN
constexpr int ARG_ROUTE = 9;         // DESIGN
constexpr int ARG_DEFORM = 10;       // DESIGN

float TrigCos(float a) { return math::cos(a); }
float TrigSin(float a) { return math::sin(a); }

struct Adapter {
	bool active = false;             // call-ins are collected and the Lua calls answer
	bool check = false;
	bool walking = false;            // between TrackBegin and TrackEnd
	std::unique_ptr<CO::State> own;      // check and recording: the pass's own state, from the first pass
	CO::State* state = nullptr;          // the pass's state: `own`, or on mode the family's (Internal::State())
	bool native = false;                 // on mode: the pass gives its orders
	bool ready = false;                  // on mode: run and probes are set from `values`
	Values values;
	std::vector<CO::UnitId> movers;      // on mode, reused
	std::vector<CO::TrackFacts> moverFacts;   // on mode, reused: the movers' facts
	CO::TrackRun run;
	float arrivalMu = 0, giveUpS = 0;    // the Lua's, as last seen
	CO::ProbeParams probes;
	CO::TrackInput in;               // the pass being collected
	CO::TrackOutput out;
	std::vector<CO::TrackEvent> events;  // since the last pass
	std::vector<CO::TrackEvent> held;    // arrived during a pass: applied after it
	std::vector<CO::TrackFacts> facts;   // read before the Lua's walk, ascending unit id
	std::vector<int32_t> drivers;        // the port's, by unit id: kt1ruleslight 16
	std::vector<TrackAhead> answers;     // by index of facts: ReadTrackAhead; empty: the walk asks
};

Adapter track;

float MapX() { return static_cast<float>(mapDims.mapx * SQUARE_SIZE); }
float MapZ() { return static_cast<float>(mapDims.mapy * SQUARE_SIZE); }

// ---- call-ins -------------------------------------------------------------------------------------------------------

void Note(const CO::TrackEvent& event) {
	if (track.native) {
		// the turn adapter drops a dead unit's records; the pass's grids and the fresh list take the rest
		if (event.kind != CO::TrackEventKind::Leave) CO::ApplyTrackEvent(*track.state, event);
		return;
	}
	if (track.walking) {
		track.held.push_back(event);
		return;
	}
	track.events.push_back(event);
	if (track.state != nullptr) CO::ApplyTrackEvent(*track.state, event);
}

void NoteMark(float x, float z, int xsize, int zsize) {
	CO::TrackEvent e;
	e.kind = CO::TrackEventKind::Mark;
	e.x = x;
	e.z = z;
	e.radius = static_cast<float>(std::max(xsize, zsize) * HALF_SQUARE);   // RS.BlockR
	e.step = gs->frameNum;
	Note(e);
}

// a fake's call-ins never reach ord_orders.lua (gamedata/fake_units.lua)
class TrackClient final : public CEventClient {
public:
	TrackClient() : CEventClient("[KT1OrdersTrack]", CLIENT_ORDER, true) {}
	bool WantsEvent(const std::string& name) override {
		return name == "UnitCreated" || name == "UnitDestroyed" || name == "UnitCommand" || name == "FeatureCreated"
		       || name == "FeatureDestroyed";
	}
	int GetReadAllyTeam() const override { return AllAccessTeam; }

	void UnitCreated(const CUnit* u, const CUnit*) override {
		if (!track.active || Fakes::Is(u)) return;
		if (u->unitDef->canfly && u->unitDef->IsTransportUnit()) FerryButton(*unitHandler.GetUnit(u->id));
		if (u->unitDef->canmove || IsOpenDeck(*u->unitDef)) return;   // a teleport pad shuts nobody in
		if (track.state != nullptr) track.state->structures.Add(u->id, u->pos.x, u->pos.z);
		NoteMark(u->pos.x, u->pos.z, u->unitDef->xsize, u->unitDef->zsize);
	}
	void UnitDestroyed(const CUnit* u, const CUnit*, int) override {
		if (!track.active || Fakes::Is(u)) return;
		if (track.state != nullptr) track.state->structures.Remove(u->id);
		if (!u->unitDef->canmove) NoteMark(u->pos.x, u->pos.z, u->unitDef->xsize, u->unitDef->zsize);
		CO::TrackEvent e;
		e.kind = CO::TrackEventKind::Leave;
		e.unit = u->id;
		Note(e);
	}
	void UnitCommand(const CUnit* u, const Command& c, int, bool, bool) override {
		if (!track.active || Fakes::Is(u)) return;
		const bool stops = (c.GetID() == CMD_STOP && (c.GetOpts() & SHIFT_KEY) == 0) || (c.GetID() == CMD_REMOVE && Removes(u, c));
		if (c.GetID() != CMD_MOVE && !stops) return;
		CO::TrackEvent e;
		e.kind = stops ? CO::TrackEventKind::Stopped : CO::TrackEventKind::Fresh;
		e.unit = u->id;
		e.defId = u->unitDef->id;
		e.step = gs->frameNum;
		Note(e);
	}
	void FeatureCreated(const CFeature* f) override { Blocking(f); }
	void FeatureDestroyed(const CFeature* f) override { Blocking(f); }

private:
	// The pass's own removals come here too: it has read what it needs of the track, and writes the new one after them (TrackStep Fail, ApplyRedirect).
	// During the Lua's walk its events wait until after it, so those are left out
	static bool Removes(const CUnit* u, const Command& c) {
		if (track.walking || track.state == nullptr) return false;
		std::vector<float> named;
		for (unsigned int i = 0; i < c.GetNumParams(); ++i) named.push_back(c.GetParam(i));
		return CO::RemovesTracked(*track.state, u->id, named, (c.GetOpts() & ALT_KEY) != 0, CMD_MOVE);
	}

	// the ferry order (UI-GAP-024): dragged from the pickup point to the set-down point
	static void FerryButton(CUnit& transport) {
		if (transport.commandAI == nullptr || !Check::MayWrite()) return;
		SCommandDescription d;
		d.id = CO::CUSTOM_FERRY;
		d.type = CMDTYPE_ICON_FRONT;
		d.name = "Ferry";
		d.action = "ferry";
		d.tooltip = "Ferry: drag from the pickup point to the set-down point";
		d.params = {"20"};   // DESIGN: the front line's half width on the cursor, elmos
		transport.commandAI->InsertCommandDescription(-1u, std::move(d));   // KT1 lint: allow direct-write the mode is tested above
	}

	static void Blocking(const CFeature* f) {
		if (track.active && f->def->collidable) NoteMark(f->pos.x, f->pos.z, f->def->xsize, f->def->zsize);
	}
};

// Not a static object: CEventClient's destructor calls the event handler, which may be gone by process exit.
TrackClient* client = nullptr;

// ---- one pass -------------------------------------------------------------------------------------------------------

CO::TrackInit MakeInit(const Values& v) {
	CO::TrackInit init;
	init.stepsPerSecond = Core::Rate::StepsPerSecond();
	init.maxUnits = unitHandler.MaxUnits();
	init.arrivalRadiusMu = v.arrivalMu;
	init.giveUpS = v.giveUpS;
	init.schedule = v.schedule;
	init.skipFarOrderFill = v.skipFarOrderFill;
	init.skipFarRefill = v.skipFarRefill;
	init.fillBudget = v.fillBudget;
	init.settings = {MapX(), MapZ(), v.terrainDeforms, v.routeFollow};
	init.ids = {CMD_INSERT, CMD_REMOVE, CMD_MOVE, ALT_KEY};
	for (const CO::DefFacts& def : Internal::Defs())
		init.defFlags.push_back(def.flags);
	init.values = CO::TrackValues(Internal::Config());
	return init;
}

void AddStructures() {
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		if (!u->unitDef->canmove && !Fakes::Is(u) && !IsOpenDeck(*u->unitDef)) track.state->structures.Add(u->id, u->pos.x, u->pos.z);
	}
}

// the pass keeps the first walk's values: a fixture switched during a run is not followed
void WarnOnNewTimes(lua_State* L) {
	const float arrival = luaL_checkfloat(L, ARG_ARRIVAL);
	const float giveUp = luaL_checkfloat(L, ARG_GIVE_UP);
	if (arrival == track.arrivalMu && giveUp == track.giveUpS) return;
	LOG_L(L_WARNING, "[KT1] Orders: the move tracking's arrival radius or give-up time changed during the run");
	track.arrivalMu = arrival;
	track.giveUpS = giveUp;
}

// the first pass: the state from the init, then what happened before it and the structures already standing
void SetUpState(const CO::TrackInput& in) {
	track.own = std::make_unique<CO::State>();
	track.state = track.own.get();
	track.run.params.trig = {TrigCos, TrigSin, nullptr};
	CO::ApplyTrackInit(in.init, *track.state, track.run);
	track.run.params.tiesNearest = Core::Move::Light(Core::Move::LIGHT_TIES);
	track.state->defs = Internal::Defs();   // the probes read more of a def than the walk's init carries
	for (const CO::TrackEvent& event : in.events)
		CO::ApplyTrackEvent(*track.state, event);
	AddStructures();
	track.probes = CO::MakeProbeParams(Internal::Config(), MapX(), MapZ());
	track.probes.trig = track.run.params.trig;
}

// the units the walk can visit: the Lua's list and every tracked move
void ReadFacts() {
	std::vector<CO::UnitId> units = track.in.movers;
	for (const CO::UnitId unit : track.state->moveUnits)
		units.push_back(unit);
	std::sort(units.begin(), units.end());
	units.erase(std::unique(units.begin(), units.end()), units.end());
	track.facts.clear();
	CO::TrackFacts f;
	for (const CO::UnitId unit : units) {
		if (ReadTrackFacts(unit, f)) track.facts.push_back(f);
	}
}

// OrdersRule's Movers(): ground movers not carried whose current command is a move without the internal option. Their facts are
// read here too, while the unit is at hand; `facts` and `out` ascend by unit id
bool ReadMover(const CUnit* u, CO::TrackFacts& out) {
	if (!u->unitDef->canmove || u->unitDef->canfly || u->GetTransporter() != nullptr) return false;
	const ::Command* front = Internal::FrontOf(*u);
	if (front == nullptr || front->IsInternalOrder() || Internal::KindOf(front->GetID()) != CO::CommandKind::Move) return false;
	const CO::OrderView view = Internal::ViewOf(*front);
	ReadTrackFacts(*u, &view, out);
	return true;
}

// ReadMovers with the reads on all threads, and put in order by unit id instead of sorted
void ReadMoversAhead(const std::vector<CUnit*>& units, std::vector<CO::TrackFacts>& facts, std::vector<CO::UnitId>& out) {
	static std::vector<CO::TrackFacts> found;   // by unit id; reused: synced code is one thread
	static std::vector<uint8_t> has;
	found.resize(unitHandler.MaxUnits());
	has.assign(unitHandler.MaxUnits(), 0);
	FormationMoves::WaitsForRow(units[0]);      // its first question looks the rule up: not on several threads
	for_mt_chunk(0, static_cast<int>(units.size()), [&](const int i) { has[units[i]->id] = ReadMover(units[i], found[units[i]->id]) ? 1 : 0; }, Core::Move::LISTEN_CHUNK);
	facts.clear();
	out.clear();
	for (size_t id = 0; id < has.size(); ++id) {
		if (has[id] == 0) continue;
		facts.push_back(found[id]);
		out.push_back(static_cast<CO::UnitId>(id));
	}
}

void ReadMovers(std::vector<CO::TrackFacts>& facts, std::vector<CO::UnitId>& out) {
	if (const auto& units = unitHandler.GetActiveUnits(); Core::Move::ListensAhead(Core::Move::LISTEN_TRACK, units.size())) {
		ReadMoversAhead(units, facts, out);
		return;
	}
	static std::vector<CO::TrackFacts> found;                  // reused, both: synced code is one thread
	static std::vector<std::pair<CO::UnitId, uint32_t>> order;
	found.clear();
	order.clear();
	for (const CUnit* u : unitHandler.GetActiveUnits()) {
		CO::TrackFacts f;
		if (!ReadMover(u, f)) continue;
		order.emplace_back(u->id, static_cast<uint32_t>(found.size()));
		found.push_back(f);
	}
	std::sort(order.begin(), order.end());   // no unit is there twice
	facts.clear();
	out.clear();
	for (const auto& [unit, at] : order) {
		facts.push_back(found[at]);
		out.push_back(unit);
	}
}

// the check's rows, as ord_orders.lua answers them (RS.TrackGiven, RS.TrackEnd and ApplyRedirect)
void Report(const CO::TrackOutput& out, const CO::TrackOrderIds& ids) {
	const auto give = [](const char* column, int unit, int index, int field, float value) {
		Check::Native(SYSTEM, column, unit, index, field, value);
	};
	for (const CO::TrackDue& due : out.due) {
		give("stale_due", due.unit, 0, 0, static_cast<float>(due.stale));
		give("giveup_due", due.unit, 0, 0, static_cast<float>(due.giveUp));
	}
	for (const CO::TrackStop& stop : out.stops) {
		give("stop_x", stop.unit, 0, 0, stop.x);
		give("stop_z", stop.unit, 0, 0, stop.z);
	}
	for (const CO::Failure& failure : out.failed)
		give("order_failed", failure.unit, 0, 0, static_cast<float>(failure.step));
	// a unit's orders of one pass follow each other (a unit is visited once)
	CO::UnitId last = CO::NO_UNIT;
	int index = 0;
	for (const CO::TrackOrder& order : out.orders) {
		index = (order.unit == last) ? index + 1 : 0;
		last = order.unit;
		const CO::OrderIssue issue = CO::ToIssue(order, ids);
		give("order_field", issue.unit, index, 0, static_cast<float>(issue.id));
		give("order_field", issue.unit, index, 1, static_cast<float>(issue.options));
		for (int i = 0; i < issue.numParams; ++i)
			give("order_field", issue.unit, index, i + 2, issue.params[i]);   // DESIGN: after the id and the options
	}
}

void FinishPass() {
	EngineTrackPort live(*track.state, track.probes, track.facts, false);
	CO::RecordingTrackPort recording(live, track.in);
	CO::WalkTracking(*track.state, track.run.params, track.run.settings, track.in.now, track.in.movers, recording,
	                 track.out);
	track.walking = false;
	if (Trace::On(SYSTEM)) {
		Core::Trace::Bytes bytes;
		CO::Put(bytes, track.in);
		Trace::Input(SYSTEM, "track", bytes.View());
	}
	if (track.check) Report(track.out, track.run.ids);
	for (const CO::TrackEvent& event : track.held)
		Note(event);
	track.held.clear();
}

// ---- Lua ------------------------------------------------------------------------------------------------------------

bool Caller(lua_State* L) { return track.active && !track.native && CLuaHandle::GetHandleSynced(L); }

int LBegin(lua_State* L) {
	if (!Caller(L)) return 0;
	luaL_checktype(L, ARG_MOVERS, LUA_TTABLE);
	track.in = CO::TrackInput{};
	track.in.now = luaL_checkint(L, ARG_STEP);
	track.in.events.swap(track.events);
	const int n = static_cast<int>(lua_objlen(L, ARG_MOVERS));
	for (int i = 1; i <= n; ++i) {
		lua_rawgeti(L, ARG_MOVERS, i);
		track.in.movers.push_back(lua_toint(L, -1));
		lua_pop(L, 1);
	}
	if (track.state == nullptr) {
		track.in.hasInit = true;
		track.in.init = MakeInit(Track::ReadValues(L, ARG_ARRIVAL));
		track.arrivalMu = track.in.init.arrivalRadiusMu;
		track.giveUpS = track.in.init.giveUpS;
		SetUpState(track.in);
		// the waypoint step checked beside the Lua arrives where the Lua does (on mode: the take-over hands every value)
		if (track.check) Internal::HandArrivalRadius(track.arrivalMu);
	} else {
		WarnOnNewTimes(L);
	}
	ReadFacts();
	track.walking = true;
	return 0;
}

int LEnd(lua_State* L) {
	if (Caller(L) && track.walking) FinishPass();
	return 0;
}

} // namespace

namespace Track {

Values ReadValues(lua_State* L, int first) {
	Values v;
	v.arrivalMu = luaL_checkfloat(L, first);
	v.giveUpS = luaL_checkfloat(L, first + 1);
	v.schedule = lua_toboolean(L, first + 2) != 0;          // DESIGN: Values' order
	v.skipFarOrderFill = lua_toboolean(L, first + 3) != 0;  // DESIGN
	v.skipFarRefill = lua_toboolean(L, first + 4) != 0;     // DESIGN
	v.fillBudget = lua_toboolean(L, first + 5) != 0;        // DESIGN
	v.routeFollow = lua_toboolean(L, first + 6) != 0;       // DESIGN
	v.terrainDeforms = lua_toboolean(L, first + 7) != 0;    // DESIGN
	return v;
}

void SetValues(const Values& values) {
	track.values = values;
	track.ready = false;
}

void TakeOver(CO::State& state) {
	track.native = true;
	track.state = &state;
	AddStructures();
}

void Resume(CO::State& state) {
	track.native = true;
	track.state = &state;
}

// TrackMoves on mode: the engine's movers, in ascending id (the list ord_orders.lua walks with the family off)
void Run(const SimContext& context) {
	if (!track.native) return;
	if (!track.ready) {
		track.run.params.trig = {TrigCos, TrigSin, nullptr};
		CO::MakeTrackRun(MakeInit(track.values), track.run);
		track.run.params.tiesNearest = Core::Move::Light(Core::Move::LIGHT_TIES);   // no part of the init: MakeTrackRun makes the values anew
		track.probes = CO::MakeProbeParams(Internal::Config(), MapX(), MapZ());
		track.probes.trig = track.run.params.trig;
		track.ready = true;
	}
	{ const KT1::StepCosts::Slice t(KT1::StepCosts::TRMovers); ReadMovers(track.moverFacts, track.movers); }
	track.in = CO::TrackInput{};
	track.in.now = context.frame;
	track.in.movers = track.movers;
	{
		const KT1::StepCosts::Slice t(KT1::StepCosts::TRFacts);
		CO::ListFacts(track.moverFacts, track.state->moveUnits, [](CO::UnitId unit, CO::TrackFacts& f) { return ReadTrackFacts(unit, f); }, track.facts);
		track.answers.clear();
		if (Core::Move::ListensAhead(Core::Move::LISTEN_TRACK, track.facts.size())) ReadTrackAhead(*track.state, track.probes, track.run.params, track.facts, track.answers);
	}
	EngineTrackPort live(*track.state, track.probes, track.facts, true, track.answers, &track.drivers);
	const KT1::StepCosts::Slice t(KT1::StepCosts::TRWalk);
	CO::WalkTracking(*track.state, track.run.params, track.run.settings, context.frame, track.movers, live, track.out);
}

void Start(bool check, bool record, bool family) {
	track = Adapter{};
	if (!check && !record && !family) return;
	track.active = true;
	track.check = check;
	if (client == nullptr) client = new TrackClient();
	else eventHandler.RemoveClient(client);
	eventHandler.AddClient(client);
	// UnitDestroyed comes before the death script: a structure frees its ground only here
	SimHooks::AddUnitDeleted(SYSTEM, 0, [](int id) {
		const CUnit* u = unitHandler.GetUnit(id);
		if (track.active && u != nullptr && !u->unitDef->canmove)
			NoteMark(u->pos.x, u->pos.z, u->unitDef->xsize, u->unitDef->zsize);
	});
}

void Stop() { track = Adapter{}; }

// a factory's yard is ground others can or cannot cross, as it opens and closes
void NoteYard(const CSolidObject& object) {
	if (track.active)
		NoteMark(object.pos.x, object.pos.z, object.xsize, object.zsize);
}

// REQ PTH-003 v2 R2: impassable ground made by a script (Spring.SetMapSquareTerrainType) counts as a blocking change, as a
// structure does; one type-map cell is 2 x 2 squares
void NoteTerrain(float x, float z) {
	if (track.active)
		NoteMark(x, z, 2, 2);
}

void PushLua(lua_State* L) {
	LuaPushRawNamedCFunc(L, "TrackBegin", LBegin);
	LuaPushRawNamedCFunc(L, "TrackEnd", LEnd);
}

} // namespace Track

} // namespace KT1::Orders

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Commander (version 1; LUA-FREE S14). Command units: arrival, stores, box, regeneration, vision, short moves, special shot, death blast.
//
// Replaces:   LuaRules/Gadgets/unit_cmd_core.lua, unit_cmd_move.lua, unit_cmd_shot.lua, unit_cmd_death.lua (REQ CMD-001, CMD-003, CMD-005, CMD-009
//             to CMD-012, MOV-019). While it is on those gadgets hand their call-ins over at their own places.
// Switch:     mod option kt1_commander (default off)
// Config:     gamedata/kt1/commander.lua; the rest from the unit defs; both are saved
// Timer:      KT1::Commander
// Lua:        Spring.KT1.Commander (CommanderLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended. The latency and goal cell paths the design rule mov.click_orders turned off are left out.
// KT1 lint: allow direct-write the gadgets' writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <limits>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/Damage/AreaHit.h"
#include "Game/KT1/Core/Lifecycle/Regen.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Host/DisplayEvents.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Commander/CommanderApi.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/Commander/CommanderRule.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Misc/CollisionVolume.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/ScriptMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {

namespace CO = Core::Commander;

namespace {
constexpr const char* NAME = "Commander";
constexpr size_t POINT = 3;            // DESIGN: a point order's parameters
constexpr float RADIUS_SHARE = 0.75f;  // DESIGN (unit_cmd_core.lua): the radius's share of the box's side

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
CScriptMoveType* ScriptMove(CUnit& u) { return u.UsingScriptMoveType() ? static_cast<CScriptMoveType*>(u.moveType) : nullptr; }
void SetVelocity(CUnit& u, float y) {
	if (CScriptMoveType* m = ScriptMove(u)) m->SetVelocity(float3(0.0f, y, 0.0f));
}
void Hide(CUnit& u, bool on) {         // SetUnitNoDraw, SetUnitNoSelect (a unit just created is not selected), SetUnitNoMinimap
	u.noDraw = on;
	u.noSelect = on;
	u.noMinimap = on;
}
void Store(float& level, float& storage, float value) { level = std::min(level, storage = std::max(0.0f, value)); }   // SetTeamResource "ms", "es"
void Fill(float& level, float storage, float value) { level = std::min(storage, std::max(0.0f, value)); }             // "m", "e"
void Box(CUnit& u, const CO::HitBox& b) {   // CMD-003 R1: an axis-aligned box in the unit's frame, its bottom at the unit's position
	const float3 mid(b.midX, b.midY, b.midZ);
	const bool moved = mid != u.midPos;
	if (moved) quadField.RemoveUnit(&u);
	u.SetMidAndAimPos(mid, mid, true);
	if (moved) quadField.MovedUnit(&u);
	u.collisionVolume.InitShape(float3(b.x, b.y, b.z), ZeroVector, CollisionVolume::COLVOL_TYPE_BOX, CollisionVolume::COLVOL_HITTEST_CONT, 0);
	const float radius = std::max(1.0f, std::max(b.x, b.z) * RADIUS_SHARE);
	const bool resized = radius != u.radius;
	if (resized) quadField.RemoveUnit(&u);
	u.SetRadiusAndHeight(radius, std::max(1.0f, b.y));
	if (resized) quadField.MovedUnit(&u);
	else quadField.VolumeChanged(&u);
}
} // namespace

Commander::Commander() : Rule({NAME, 1, true, "LuaRules/Gadgets/unit_cmd_core.lua, unit_cmd_move.lua, unit_cmd_shot.lua, unit_cmd_death.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Commander* Commander::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Commander*>(r) : nullptr;
}

void Commander::Start() {
	CTimeProfiler::RegisterTimer("KT1::Commander");
	BuildDefs();
	carriers.Init(MAX_TEAMS);
	if (LongArrival()) SnapshotBoard::Get().Publish(carriers);
	consumer = Economy::AddConsumer(NAME, this, &Commander::Granted);
}

void Commander::Save(Core::Registry::Writer& w) const {
	CO::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
	int32_t control = controlFrame;
	a(control);
	CO::Shooters fired = shooters;
	a(fired);
	CO::Drains owed = drains;
	a(owed);
}
bool Commander::Load(Core::Registry::Reader& r, uint32_t version) {
	Core::Registry::WalkIn a(r);
	if (!CO::ReadSaved(a, version, state, controlFrame, shooters, drains)) return false;   // before any unit is touched
	// as DS-000143: the engine does not save these flags; the units are already loaded here (CregLoadSaveHandler LoadGame)
	const auto shipOut = [this](int32_t def) {
		const auto it = ships.find(def);
		if (it != ships.end() && LongArrival()) return longPlan->open;
		return it != ships.end() ? PlanOf(it->second).out : std::numeric_limits<int32_t>::max();
	};
	flights.clear();
	for (const CO::ArrivalLook& l : state.ArrivalLooks(gs->GetLuaSimFrame(), shipOut)) {
		CUnit* u = Doors::Unit(l.unit);
		if (u == nullptr) continue;
		HideArriving(*u, l.hidden);
		u->noSelect = !LongArrival();
	}
	for (const int32_t id : state.Carriers()) {
		CUnit* u = Doors::Unit(id);
		if (u != nullptr) u->noSelect = true;
	}
	if (version == CO::SAVE_VERSION) {   // a save from before controlFrame: derive the epoch from the arrival timing
		bool any = false, arriving = false;
		for (const auto& [id, c] : state.units) {
			if (!c.atStart) continue;
			any = true;
			arriving = arriving || c.arriving;
		}
		const CO::Arrival& v = state.values.arrival;
		if (any && !arriving) controlFrame = MatchStartApi::PrebuiltBase() ? 0 : static_cast<int32_t>(std::ceil(v.hidden + v.arrival));
	}
	PublishControl();
	return true;
}

// Match clock epoch (plan item 5). Synced: the same frame on every client, from the same arrival events.
void Commander::PublishControl() const {
	Doors::GameParam("mch_control_frame", controlFrame == CO::NONE ? -1.0f : static_cast<float>(controlFrame), Doors::PUBLIC);
}
void Commander::UpdateControl(int32_t f) {
	if (controlFrame != CO::NONE) return;
	bool any = false;
	for (const auto& [id, c] : state.units) {
		if (!c.atStart || c.dead) continue;
		if (c.arriving) return;
		any = true;
	}
	if (!any) return;
	controlFrame = MatchStartApi::PrebuiltBase() ? 0 : f;
	PublishControl();
	Log("[M1] match clock starts frame %d", controlFrame);
}

void Commander::Log(const char* format, ...) {
	char text[512];                    // DESIGN: longer than any line of the rule
	va_list args;
	va_start(args, format);
	std::vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	LOG("%s", text);
}

// Before its ship has let it out a commander is not seen; without a ship it simply stands on its start point (owner 2027-01-01: no gate flash).
void Commander::HideArriving(CUnit& u, bool hidden) const {
	Hide(u, hidden);
	const CO::Def* d = state.DefOf(u.unitDef->id);
	if (d == nullptr || !ships.contains(d->ship)) u.noDraw = u.noMinimap = false;
}

// ------------------------------------------------------------------ the core
void Commander::Created(int32_t id) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr || !state.IsCommand(u->unitDef->id)) return;
	const int32_t f = gs->GetLuaSimFrame();
	CO::Unit& c = state.units[id];
	c = {};
	c.SetArrival(f, f == 0 && MatchStartApi::PrebuiltBase());
	c.team = u->team;
	c.regen = state.DefOf(u->unitDef->id)->regen;
	Box(*u, CO::HitBoxOf(u->unitDef->customParams, state.values.arrival));
	if (c.arriving) {                  // CMD-001 R3, R4: hidden, not clickable, frozen until R5
		HideArriving(*u, true);
		u->EnableScriptMoveType();
		if (LongArrival()) {             // it takes orders from the first second, and starts on them when it is clear of the ship
			u->noSelect = false;
			Doors::Param(*u, "cmd_early", 1.0f);
		}
	}
	if (c.atStart && controlFrame == CO::NONE) PublishControl();   // the clock holds 0:00 until the arrival ends
	Doors::Param(*u, "cmd_arriving", c.arriving ? 1.0f : 0.0f);
	Doors::Param(*u, "cmd_regen", c.regen);
	Log("[M1] command unit %d created frame %d team %d", id, f, u->team);
}

void Commander::Destroyed(int32_t id) {
	const auto it = state.units.find(id);
	if (it == state.units.end()) return;
	if (CUnit* pod = Doors::Unit(it->second.pod)) Doors::Kill(*pod, false, true);
	it->second.dead = true;            // listed until removed from the world (CMD-012 R6)
}

bool Commander::Allow(int32_t id, int32_t cmd, bool player) {
	const auto it = state.units.find(id);
	if (it == state.units.end() || it->second.AcceptsOrder(gs->GetLuaSimFrame(), LongArrival() ? 0.0f : CO::OrderLock(state.values.arrival), player)) return true;
	Log("[M1] player order %d refused for unit %d while hidden, frame %d", cmd, id, gs->GetLuaSimFrame());
	return false;
}

void Commander::BaseStores(int32_t team) {   // CMD-009 R2
	if (!teamHandler.IsValidTeam(team)) return;
	CTeam* t = teamHandler.Team(team);
	if (t == nullptr) return;
	Store(t->res.energy, t->resStorage.energy, state.values.arrival.baseEnergy);
	Store(t->res.metal, t->resStorage.metal, state.values.arrival.baseMass);
	Fill(t->res.energy, t->resStorage.energy, 0);
	Fill(t->res.metal, t->resStorage.metal, 0);
}

void Commander::StartPod(int32_t id, CO::Unit& c) {
	const CO::Arrival& v = state.values.arrival;
	const UnitDef* def = v.podDef >= 0 ? unitDefHandler->GetUnitDefByID(static_cast<int>(v.podDef)) : nullptr;
	const CUnit* u = Doors::Unit(id);
	if (def == nullptr || u == nullptr) return;
	const float3 at = u->pos;
	CUnit* pod = Doors::Create(def, at.x, at.y, at.z, 0, c.team);
	if (pod == nullptr) return;
	pod->SetNeutral(true);
	// Plan item 10: the pod's model m1_droppod.s3o is a placeholder box (m1_boxes texture, 26 tall, radius 15.6). Drawn,
	// it is the dark rectangle over the commander's spot from the drop until the arrival ends. Keep it in the sim (the
	// arrival timing reads it) but never draw it, its shadow or its minimap mark, until real arrival art exists.
	Hide(*pod, true);
	pod->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	pod->UnBlock();
	pod->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);
	pod->EnableScriptMoveType();
	if (CScriptMoveType* m = ScriptMove(*pod)) m->SetPosition(float3(at.x, at.y + v.podDrop, at.z));
	SetVelocity(*pod, -v.podDrop / v.arrival);
	c.pod = pod->id;
	c.podGround = at.y;
}

// The long arrival replaces hidden + arrival, so that the order lock, the match clock and every reader of the release agree with it.
void Commander::ReadLong() {
	longPlan.reset();
	const auto asked = MatchFacts::Given("arrival_full");
	if (asked != "1" && asked != "true") return;
	const auto b = CO::Beats::Of(beats);
	if (!b) {
		LOG_L(L_ERROR, "[KT1] Commander: arrival_full is asked for, but its beats are missing or wrong: the short arrival runs");
		return;
	}
	longPlan = CO::LongPlan::Of(*b, GAME_SPEED);
	state.values.arrival.arrival = static_cast<float>(longPlan->release) - state.values.arrival.hidden;
}

CO::ShipPlan Commander::PlanOf(const Ship& s) const {
	const CO::Arrival& v = state.values.arrival;
	return CO::ShipPlan::Of(v.hidden, v.arrival, s.descend, s.open, s.hold, s.seconds, static_cast<float>(GAME_SPEED));
}

namespace {
// one clip's keys on the ship's pieces at t seconds; turns in degrees about the clip's axis (the engine's piece rotation)
// at(track): its seconds. snap: shown at once, as the short arrival does; else drawn smoothly between two steps
template<class At> void PoseBy(CUnit& ship, const Commander::Clip& clip, const At& at, bool snap) {
	for (const Commander::Track& tr : clip.tracks) {
		for (LocalModelPiece& p : ship.localModel.pieces) {
			if (p.original == nullptr || p.original->name != tr.piece) continue;
			const float val = CO::Sample(tr.keys, at(tr));
			if (tr.turn) {
				float3 rot = p.GetRotation();
				rot[tr.axis] = val * math::DEG_TO_RAD;
				p.SetRotation(rot);
				p.SetRotationNoInterpolation(snap);
			} else {
				float3 pos = p.GetPosition();
				pos[tr.axis] = p.original->offset[tr.axis] + val;
				p.SetPosition(pos);
				p.SetPositionNoInterpolation(snap);
			}
			break;
		}
	}
}
void Pose(CUnit& ship, const Commander::Clip& clip, float t, bool snap = true) {
	PoseBy(ship, clip, [t](const Commander::Track&) { return t; }, snap);
}
}

namespace {
// the dish on the Human ship's back goes round all the time; no clip names it
void TurnDish(CUnit& ship, int32_t age) {
	constexpr float DEGREES = 60.0f;   // DESIGN: a second, as the radar cars
	for (LocalModelPiece& p : ship.localModel.pieces) {
		if (p.original == nullptr || p.original->name != "spin1") continue;
		float3 rot = p.GetRotation();
		rot.y = ClampRad(static_cast<float>(age) * DEGREES / static_cast<float>(GAME_SPEED) * math::DEG_TO_RAD);
		p.SetRotation(rot);
		return;
	}
}
constexpr float SPOT_SHARE = 0.7f;   // DESIGN (bug 4): the share of the ship's radius it needs clear and level on the ground
constexpr float SPOT_STEP = 8.0f;    // DESIGN: elmos between two ground samples under the ship: one map square, so a building
                                     // of one square cannot fall between two samples
constexpr float SPOT_MIN = 40.0f;    // DESIGN (bug 4): the least radius tested clear under a ship; its unit radius can be far
                                     // smaller than the hull, and a test of the centre alone lands it on a building
constexpr float SPOT_RISE = 16.0f;   // DESIGN: the most the ground under the ship may stand above or below its centre
float MapW() { return static_cast<float>(mapDims.mapx * SQUARE_SIZE); }
float MapD() { return static_cast<float>(mapDims.mapy * SQUARE_SIZE); }
// the ship's centre when its walk `r` (model frame) ends on `at` and the ship faces (fx, fz)
void ShipAt(const float3& at, const CO::Ramp& r, float fx, float fz, float& sx, float& sz) {
	float ox = 0, oz = 0;
	CO::ModelToWorld(r.endX, r.endZ, fx, fz, -fz, fx, ox, oz);
	sx = at.x - ox;
	sz = at.z - oz;
}
// bug 4: how blocked a landing is: ground samples under the ship off the map, under something standing there (a building,
// a feature) or too far above or below its centre, and squares of the walk off the map or under something; 0 is clear
int32_t SpotBlocked(const CUnit& cmd, const float3& at, const CO::Ramp& r, float fx, float fz, float spot) {
	float sx = 0, sz = 0;
	ShipAt(at, r, fx, fz, sx, sz);
	const float w = MapW(), d = MapD();
	const auto off = [w, d](float x, float z) { return x < 0 || z < 0 || x >= w || z >= d; };
	const auto under = [&cmd](float x, float z) { return groundBlockingObjectMap.GroundBlocked(float3(x, 0.0f, z), &cmd); };
	const float base = CGround::GetHeightReal(sx, sz);
	int32_t n = 0;
	const float step = SPOT_STEP;
	const int32_t k = static_cast<int32_t>(spot / step);
	for (int32_t i = -k; i <= k; ++i) {
		for (int32_t j = -k; j <= k; ++j) {
			const float dx = static_cast<float>(i) * step, dz = static_cast<float>(j) * step;
			if (dx * dx + dz * dz > spot * spot) continue;
			const float x = sx + dx, z = sz + dz;
			if (off(x, z) || under(x, z) || std::fabs(CGround::GetHeightReal(x, z) - base) > SPOT_RISE) n = n + 1;
		}
	}
	const float len = Core::DetMath::Dist2(r.footX - r.bayX, r.footZ - r.bayZ) + Core::DetMath::Dist2(r.endX - r.footX, r.endZ - r.footZ);
	const int32_t steps = std::max<int32_t>(1, static_cast<int32_t>(len / static_cast<float>(SQUARE_SIZE)));
	for (int32_t i = 0; i <= steps; ++i) {
		float mx = 0, mz = 0, ox = 0, oz = 0;
		r.At(static_cast<float>(i) / static_cast<float>(steps), mx, mz);
		CO::ModelToWorld(mx, mz, fx, fz, -fz, fx, ox, oz);
		if (off(sx + ox, sz + oz) || under(sx + ox, sz + oz)) n = n + 1;
	}
	return n;
}
// bug 4: the heading an arriving start commander ends its walk on: the one it was given at the start, towards the middle
// of the map (MatchStart Spawn, DESIGN); any other faces the way it walked
short FinalHeading(const CO::Unit& c, short walk) {
	const float dx = MapW() / 2 - c.endX, dz = MapD() / 2 - c.endZ;
	return c.atStart && dx * dx + dz * dz > 0 ? GetHeadingFromVector(dx, dz) : walk;
}
short WalkHeading(const CO::Unit& c) {
	const float dx = c.endX - c.bayX, dz = c.endZ - c.bayZ;
	return dx * dx + dz * dz > 0 ? GetHeadingFromVector(dx, dz) : 0;
}
}

// the walk in the ship's frame: the bay is the bind position of its ramp piece (the model's own data), else the centre
CO::Ramp Commander::RampOf(const CUnit& ship, const Ship& s) {
	float bayX = 0, bayZ = 0;
	for (const LocalModelPiece& p : ship.localModel.pieces)
		if (p.original != nullptr && p.original->name == s.bayPiece) { bayX = p.original->bposeTransform.t.x; bayZ = p.original->bposeTransform.t.z; break; }
	return CO::Ramp::Of(bayX, bayZ, s.footX, s.footZ, s.away, s.inside);
}

// The faction dropship (DESIGN, dropship-arrival plan; playtest 1257 bug 4): lands just north of the start point, turned
// so that its door faces south, opens, the commander walks out of the bay, down the ramp and south on to the start point,
// turns to its match-start heading there, and the ship flies off. North blocked (the map edge, a building, steep ground):
// the nearest clear way round from south (CO::WalkHeadings).
bool Commander::StartShip(int32_t id, CO::Unit& c) {
	const int32_t def = state.DefOf(Doors::Unit(id) != nullptr ? Doors::Unit(id)->unitDef->id : -1) != nullptr
		? state.DefOf(Doors::Unit(id)->unitDef->id)->ship : CO::NONE;
	const auto it = ships.find(def);
	const UnitDef* ud = def != CO::NONE ? unitDefHandler->GetUnitDefByID(def) : nullptr;
	const CUnit* u = Doors::Unit(id);
	if (it == ships.end() || ud == nullptr || u == nullptr) return false;
	const Ship& s = it->second;
	const float3 at = u->pos;
	CUnit* ship = Doors::Create(ud, at.x, at.y, at.z, 0, c.team);
	if (ship == nullptr) return false;
	ship->SetNeutral(true);
	ship->noSelect = true;
	ship->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	ship->UnBlock();
	ship->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);
	ship->EnableScriptMoveType();
	const CO::Ramp ramp = RampOf(*ship, s);
	// the ship's turn: the model's walk out (bay to end) points the way the commander walks, south when that is clear
	const float spot = std::max(SPOT_MIN, ship->radius * SPOT_SHARE);
	const std::vector<int32_t> ways = CO::WalkHeadings();
	std::vector<int32_t> blocked;
	std::vector<short> headings;
	for (const int32_t way : ways) {
		const float3 t = GetVectorFromHeading(static_cast<short>(way));
		float fx = 0, fz = 0;
		CO::AimModel(ramp.endX - ramp.bayX, ramp.endZ - ramp.bayZ, t.x, t.z, fx, fz);
		const short h = GetHeadingFromVector(fx, fz);
		const float3 f = GetVectorFromHeading(h);
		headings.push_back(h);
		blocked.push_back(SpotBlocked(*u, at, ramp, f.x, f.z, spot));
	}
	const size_t pick = CO::PickWalk(blocked);
	const float3 front = GetVectorFromHeading(headings[pick]);
	if (CScriptMoveType* m = ScriptMove(*ship)) m->SetHeading(headings[pick]);
	const auto world = [front](float mx, float mz, float& wx, float& wz) {
		CO::ModelToWorld(mx, mz, front.x, front.z, -front.z, front.x, wx, wz);
	};
	float ox = 0, oz = 0;
	world(ramp.endX, ramp.endZ, ox, oz);   // the commander ends on the start point: the ship sits back from it
	c.startX = at.x - ox; c.startZ = at.z - oz;
	c.endX = at.x; c.endZ = at.z;
	world(ramp.bayX, ramp.bayZ, ox, oz);  c.bayX = c.startX + ox;  c.bayZ = c.startZ + oz;
	world(ramp.footX, ramp.footZ, ox, oz); c.rampX = c.startX + ox; c.rampZ = c.startZ + oz;
	c.podGround = CGround::GetHeightReal(c.startX, c.startZ);
	if (CScriptMoveType* m = ScriptMove(*ship)) m->SetPosition(float3(c.startX, c.podGround + s.height, c.startZ));
	SetVelocity(*ship, 0);
	Pose(*ship, s.landing, 0.0f);
	c.pod = ship->id;
	c.ship = def;
	Log("[M1] command unit %d dropship lands at %.1f,%.1f heading %d; walk %.1f,%.1f to %.1f,%.1f heading %d (way %d of %d, %d blocked)",
		id, c.startX, c.startZ, static_cast<int>(headings[pick]), c.bayX, c.bayZ, c.endX, c.endZ, static_cast<int>(ways[pick]),
		static_cast<int>(pick + 1), static_cast<int>(ways.size()), static_cast<int>(blocked[pick]));
	return true;
}

void Commander::StepShip(int32_t id, CO::Unit& c, int32_t age) {
	if (CUnit* dish = Doors::Unit(c.pod); dish != nullptr) TurnDish(*dish, age);
	if (LongArrival()) return StepLong(id, c, age);
	const auto it = ships.find(c.ship);
	CUnit* ship = Doors::Unit(c.pod);
	if (it == ships.end() || ship == nullptr) { c.pod = CO::NONE; return; }
	const Ship& s = it->second;
	const CO::ShipPlan plan = PlanOf(s);
	const float fps = static_cast<float>(GAME_SPEED);
	CScriptMoveType* m = ScriptMove(*ship);
	if (age < plan.land) {   // Landing ends at touchdown (its last key is the landed rest)
		if (m != nullptr) m->SetPosition(float3(c.startX, c.podGround + plan.Height(age, s.height), c.startZ));
		Pose(*ship, s.landing, s.landing.seconds - static_cast<float>(plan.land - age) / fps);
	} else if (age < plan.takeoff) {
		if (age == plan.land) Cues::Raise("commander_arrive", id);   // PARITY: one arrival sound; ours starts at touchdown
		// CargoBay from touchdown: shut, open, held while the commander walks out, shut
		if (m != nullptr) m->SetPosition(float3(c.startX, c.podGround, c.startZ));
		SetVelocity(*ship, 0);
		Pose(*ship, s.cargo, std::min(s.seconds, static_cast<float>(age - plan.land) / fps));
	} else {
		SetVelocity(*ship, s.climb / fps);
		Pose(*ship, s.takeoff, static_cast<float>(age - plan.takeoff) / fps);
		if (ship->pos.y > c.podGround + s.gone) {
			Doors::Kill(*ship, false, true);
			c.pod = CO::NONE;
			return;
		}
	}
	WalkOut(id, c, age, plan.out, plan.release, 0.0f, 0.0f);
}

// The long arrival: a slow banked way in (Flight.h), straight down with all doors opening, the walk from touchdown, the doors shut as soon
// as the commander is clear, a slow lift-off. Every beat is a pure
// function of the age, so a load or a replay goes on from the same moment.
void Commander::StepLong(int32_t id, CO::Unit& c, int32_t age) {
	const auto it = ships.find(c.ship);
	CUnit* ship = Doors::Unit(c.pod);
	if (it == ships.end() || ship == nullptr) { c.pod = CO::NONE; return; }
	const Ship& s = it->second;
	const CO::LongPlan& plan = *longPlan;
	float height = plan.Height(age, s.height, s.height);
	CScriptMoveType* m = ScriptMove(*ship);
	if (age <= plan.land) height += FlyIn(*ship, c, s, age, height);
	else if (m != nullptr) m->SetPosition(float3(c.startX, c.podGround + height, c.startZ));
	// its legs are out, and the engines that swing point down, before they burn in full; they turn back once it is well up
	if (age <= plan.land) Pose(*ship, s.landing, s.landing.seconds * CO::LongPlan::Part(age, plan.start, plan.brake), false);
	ShowCarrier(*ship, c, s, age, height);
	if (age >= plan.open && age <= plan.shut) Pose(*ship, s.cargo, plan.DoorTime(age, s.cargo.seconds, s.doorLead, s.doorRest), false);
	if (age > plan.takeoff) {
		const int32_t up = (plan.takeoff + 2 * plan.lifted) / 3;   // DESIGN
		Pose(*ship, s.takeoff, s.takeoff.seconds * CO::LongPlan::Part(age, up, 2 * plan.lifted - up), false);
		if (height > s.gone) {
			Doors::Kill(*ship, false, true);
			flights.erase(c.pod);
			c.pod = CO::NONE;
			return;
		}
	}
	float top = 0.0f;
	for (const LocalModelPiece& p : ship->localModel.pieces)
		if (p.original != nullptr && p.original->name == s.bayPiece) top = std::max(0.0f, p.original->goffset.y);
	if (age >= plan.open && age < plan.land) Ride(id, c, age, height + top);
	WalkOut(id, c, age, plan.land, plan.release, top, s.inside);
}

// Its way in: where it is, which way it looks and leans. Returns how much higher than `height` it flies, to clear a hill.
float Commander::FlyIn(CUnit& ship, const CO::Unit& c, const Ship& s, int32_t age, float height) {
	const CO::LongPlan& plan = *longPlan;
	auto it = flights.find(ship.id);
	if (it == flights.end()) {   // also after a load: from what the save keeps, the model and the map's own ground, which no crater changes
		const CO::Ramp ramp = RampOf(ship, s);
		float fx = 0, fz = 0;
		CO::AimModel(ramp.endX - ramp.bayX, ramp.endZ - ramp.bayZ, c.endX - c.bayX, c.endZ - c.bayZ, fx, fz);
		const float turn = CO::Flight::TurnTo(GetHeadingFromVector(fx, fz));
		const float r = ship.radius, d = r * 0.7f;   // DESIGN: the ground is looked at in nine points under it
		const auto top = [&](float x, float z) {
			float high = CGround::GetOrigHeight(c.startX + x, c.startZ + z);
			const float around[][2] = {{r, 0}, {-r, 0}, {0, r}, {0, -r}, {d, d}, {d, -d}, {-d, d}, {-d, -d}};
			for (const auto& a : around) high = std::max(high, CGround::GetOrigHeight(c.startX + x + a[0], c.startZ + z + a[1]));
			return std::max(high, 0.0f) - c.podGround;
		};
		it = flights.emplace(ship.id, CO::Flight::Over(plan, turn, s.height, GAME_SPEED / 10, top)).first;
		Log("[M1] dropship %d flies in: turn %.1f degrees, way %.0f, raised %.0f", ship.id, turn * math::RAD_TO_DEG, it->second.way, it->second.raise);
	}
	const float u = CO::Flight::When(plan, age), lift = it->second.raise * CO::Flight::Left(u);
	const CO::Flight::Pose o = it->second.At(u);
	float front[3], right[3];
	CO::PoseDirs(o, front, right);
	ship.ForcedSpin(float3(front[0], front[1], front[2]).Normalize(), float3(right[0], right[1], right[2]).Normalize());
	if (CScriptMoveType* m = ScriptMove(ship)) m->SetPosition(float3(c.startX + o.x, c.podGround + height + lift, c.startZ + o.z));
	return lift;
}

// The doors open before touchdown: the commander stands in the bay and comes down with the ship. It is level and over its place by then.
void Commander::Ride(int32_t id, const CO::Unit& c, int32_t age, float up) {
	CUnit* u = Doors::Unit(id);
	CScriptMoveType* um = u != nullptr && c.arriving ? ScriptMove(*u) : nullptr;
	if (um == nullptr) return;
	if (age == longPlan->open) {
		Hide(*u, false);
		u->noSelect = false;
	}
	um->SetVelocity(float3(0.0f, 0.0f, 0.0f));
	um->SetPosition(float3(c.bayX, c.podGround + up, c.bayZ));
	um->SetHeading(WalkHeading(c));
	if (age == longPlan->open) u->UpdatePrevFrameTransform();   // picture only: else it is first drawn where it waited, on the start point
}

// Each sound is as long as its beat (tools/audio/make_own_sounds.py), so it starts with the beat and needs no end.
void Commander::ShowCarrier(const CUnit& ship, const CO::Unit& c, const Ship& s, int32_t age, float height) {
	const CO::LongPlan& plan = *longPlan;
	if (age == plan.start) Cues::Raise("carrier_descend_" + s.race, ship.id);
	if (age == plan.land) Cues::Raise("carrier_land", ship.id);
	if (age == plan.land) Cues::Raise("carrier_idle_" + s.race, ship.id);
	if (age == plan.open) Cues::Raise("carrier_hatch", ship.id);
	if (age == plan.open) Cues::Raise("carrier_ramp", ship.id);
	if (age == plan.clear) Cues::Raise("carrier_ramp_in", ship.id);
	if (age == plan.clear) Cues::Raise("carrier_doors", ship.id);
	if (age == plan.spool) Cues::Raise("carrier_lift_" + s.race, ship.id);
	CO::Carrier k;
	k.unit = ship.id;
	const bool stands = age >= plan.land && age <= plan.takeoff;
	const float under = ship.pos.x == c.startX && ship.pos.z == c.startZ ? c.podGround : CGround::GetHeightReal(ship.pos.x, ship.pos.z);
	k.ground = {ship.pos.x, under, ship.pos.z};
	k.height = stands ? 0.0f : std::max(0.01f, c.podGround + height - under);
	k.span = ship.radius;
	k.thrust = CO::ThrustAt(plan, age, GAME_SPEED);
	k.dust = CO::DustAt(plan, age, k.height);
	k.heat = CO::HeatAt(plan, age, GAME_SPEED);
	k.faction = s.race == "x" ? Core::Fx::Faction::Arachnid : s.race == "y" ? Core::Fx::Faction::Grey
		: s.race == "z" ? Core::Fx::Faction::Hadean : Core::Fx::Faction::Human;
	carriers.Put(carrierCount++, static_cast<uint32_t>(ship.id), k);
}

void Commander::WalkOut(int32_t id, CO::Unit& c, int32_t age, int32_t out, int32_t release, float top, float inside) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr || !c.arriving || age < out) return;
	CScriptMoveType* um = ScriptMove(*u);
	if (age == out) {        // out of the bay; in the short arrival still not clickable until release
		Hide(*u, false);
		u->noSelect = !LongArrival();
		if (LongArrival()) u->script->StartMoving(false);   // its legs walk: a script move does not tell the unit's script
	}
	if (um == nullptr) return;
	// bay -> ramp foot -> start point, at an even pace over the first part of the hold, facing the way it walks (south);
	// then on the start point it turns to its match-start heading (bug 4)
	const float span = static_cast<float>(std::max<int32_t>(1, release - out));
	const float now = static_cast<float>(age - out) / span, next = static_cast<float>(age + 1 - out) / span;
	const CO::Ramp path{c.bayX, c.bayZ, c.rampX, c.rampZ, c.endX, c.endZ};
	float x = 0, z = 0, nx = 0, nz = 0;
	path.At(CO::WalkPart(now), x, z);
	path.At(CO::WalkPart(next), nx, nz);
	um->SetPosition(float3(x, CGround::GetHeightReal(x, z) + path.Rise(CO::WalkPart(now), top, inside), z));
	um->SetVelocity(float3(nx - x, 0.0f, nz - z));
	const short walk = WalkHeading(c);
	if (age == out && !LongArrival()) {
		um->SetHeading(walk);
		u->UpdatePrevFrameTransform();   // as in Ride: first drawn in the bay, not on its way there
	}
	um->SetHeading(CO::WalkPart(now) < 1.0f ? walk : static_cast<short>(CO::TurnHeading(walk, FinalHeading(c, walk), CO::TurnPart(next))));
}

void Commander::EndArrival(int32_t id, CO::Unit& c, int32_t f) {
	c.arriving = false;
	CUnit* u = Doors::Unit(id);
	if (c.ship == CO::NONE) {
		if (CUnit* pod = Doors::Unit(c.pod)) Doors::Kill(*pod, false, true);
		c.pod = CO::NONE;
	} else if (u != nullptr) {   // the ship stays for its takeoff; the walk ended on the start point
		u->noSelect = false;
		if (CScriptMoveType* um = ScriptMove(*u)) {
			um->SetVelocity(float3(0.0f, 0.0f, 0.0f));
			um->SetPosition(float3(c.endX, CGround::GetHeightReal(c.endX, c.endZ), c.endZ));
			um->SetHeading(FinalHeading(c, WalkHeading(c)));   // ready on the start point, facing as at match start (bug 4)
		}
	}
	if (u == nullptr) return;
	Hide(*u, false);
	Doors::Param(*u, "cmd_arriving", 0.0f);
	if (LongArrival()) u->script->StopMoving();
	const CCommandQueue& q = Doors::Queue(*u);   // R5: given again, so that they start with the standard latency
	const std::vector<Command> queue(q.begin(), q.end());
	u->DisableScriptMoveType();
	Log("[M1] command unit %d arrival ends frame %d (%.2f s after creation); %d queued orders", id, f,
		static_cast<float>(f - c.born) / static_cast<float>(GAME_SPEED), static_cast<int>(queue.size()));
	if (queue.empty()) return;
	Doors::Order(*u, CMD_STOP, {});
	for (size_t i = 0; i < queue.size(); ++i) {
		const Command& o = queue[i];
		std::vector<float> params;
		for (unsigned k = 0; k < o.GetNumParams(); ++k) params.push_back(o.GetParam(k));
		Doors::Order(*u, o.GetID(), params, o.GetOpts() | (i > 0 ? SHIFT_KEY : 0));
	}
}

// a common army is filled once, by its first living start commander; else every start commander fills, as before
bool Commander::FillsStores(int32_t id, int32_t team) const {
	if (MatchStartApi::Seats(team) <= 1) return true;
	for (const auto& [other, o] : state.units)
		if (o.atStart && !o.dead && o.team == team) return other == id;
	return true;
}

void Commander::Step(int32_t id, CO::Unit& c, int32_t f, float incomeTick, float extraMass, float extraEnergy) {
	const CO::Arrival& v = state.values.arrival;
	const float age = static_cast<float>(f - c.born);
	if (c.atStart && age == v.storesDelay && teamHandler.IsValidTeam(c.team) && FillsStores(id, c.team)) {   // CMD-009 R3
		const int32_t seats = MatchStartApi::Seats(c.team);
		float income = Economy::Active() ? incomeTick * static_cast<float>(Economy::BookedSettles(Doors::Now(), id)) : 0.0f;
		float mass = v.massStore, energy = v.energyStore;   // the commander's own stores
		if (seats > 1) {   // a common army's one fill: what every start commander holds and has earned (simInit.lua:532-534)
			mass = 0;
			energy = 0;
			for (const auto& [other, o] : state.units) {
				const CUnit* w = o.atStart && !o.dead && o.team == c.team ? Doors::Unit(other) : nullptr;
				if (w == nullptr) continue;
				mass += w->unitDef->storage.metal;
				energy += w->unitDef->storage.energy;
				if (other != id && Economy::Active()) income += incomeTick * static_cast<float>(Economy::BookedSettles(Doors::Now(), other));
			}
		}
		// the lobby's start extras are each player's
		extraMass *= static_cast<float>(seats);
		extraEnergy *= static_cast<float>(seats);
		CTeam* t = teamHandler.Team(c.team);
		if (extraMass > 0 || extraEnergy > 0) {
			const float ms = t->resStorage.metal, es = t->resStorage.energy;
			Store(t->res.metal, t->resStorage.metal, ms + extraMass);
			Store(t->res.energy, t->resStorage.energy, es + extraEnergy);
		}
		Fill(t->res.metal, t->resStorage.metal, mass + extraMass);
		Fill(t->res.energy, t->resStorage.energy, energy + income + extraEnergy);
	}
	const CUnit* self = Doors::Unit(id);
	const auto* cd = self != nullptr ? state.DefOf(self->unitDef->id) : nullptr;
	const auto sit = cd != nullptr ? ships.find(cd->ship) : ships.end();
	if (c.arriving && sit != ships.end()) {   // dropship arrival
		const int32_t start = LongArrival() ? longPlan->start : PlanOf(sit->second).start;
		if (c.ship == CO::NONE && static_cast<int32_t>(age) == start && StartShip(id, c))
			Log("[M1] command unit %d dropship starts frame %d", id, f);
		if (c.pod != CO::NONE) StepShip(id, c, static_cast<int32_t>(age));
		if (age >= v.hidden + v.arrival) EndArrival(id, c, f);
	} else if (c.arriving) {
		if (age == v.hidden) {
			StartPod(id, c);
			Log("[M1] command unit %d arrival starts frame %d", id, f);
		} else if (age >= v.hidden + v.arrival) {
			EndArrival(id, c, f);
		}
		CUnit* pod = Doors::Unit(c.pod);
		if (pod != nullptr && pod->pos.y <= c.podGround) SetVelocity(*pod, 0);
	} else if (c.ship != CO::NONE && c.pod != CO::NONE) {
		StepShip(id, c, static_cast<int32_t>(age));   // closing doors, takeoff, removal
	}
	CUnit* u = Doors::Unit(id);
	if (u == nullptr || f % static_cast<int32_t>(v.tick) != 0) return;
	if (u->health < u->maxHealth) {    // CMD-011 R2: no pause after damage
		const float regen = KT1::Core::Lifecycle::RegenOverride(u->modParams).value_or(Doors::ParamOf(*u, "cmd_regen", c.regen));
		Doors::Health(*u, std::min(u->maxHealth, u->health + regen * v.refTick));
	}
	const int32_t under = u->pos.y < 0 ? 1 : 0;   // CMD-010 R2
	if (under == c.under) return;
	c.under = under;
	u->ChangeLos(u->realLosRadius = std::clamp(static_cast<int>(under != 0 ? v.waterVision : v.vision), 0, MAX_UNIT_SENSOR_RADIUS), u->realAirLosRadius);
}

void Commander::Frame(int32_t f, float incomeTick, float extraMass, float extraEnergy) {
	// PARITY: 01-056. A pending arrival must neither start nor unhide the commander after game over.
	if (MatchFreezeApi::Frozen()) return;
	std::vector<int32_t> keys;
	for (const auto& [id, c] : state.units) keys.push_back(id);
	carrierCount = 0;
	if (LongArrival()) carriers.Begin(f);
	for (const int32_t id : keys) {
		CO::Unit& c = state.units[id];
		if (!c.dead) Step(id, c, f, incomeTick, extraMass, extraEnergy);
		else if (Doors::Unit(id) == nullptr) state.units.erase(id);
	}
	if (LongArrival()) carriers.Commit();
	UpdateControl(f);
}

// ------------------------------------------------------------------ short moves (T51, MOV-019)
bool Commander::MoveAllow(int32_t id, int32_t cmd, const std::vector<float>& params, bool shift) {
	if (passing) return true;
	state.direct.erase(id);            // any new order ends a short move
	CUnit* u = Doors::Unit(id);
	if (cmd != CMD_MOVE || shift || params.size() < POINT || u == nullptr || !state.IsCommand(u->unitDef->id)) return true;
	if (Doors::ParamOf(*u, "cmd_arriving", 0.0f) == 1.0f) return true;
	const CO::Move& v = state.values.move;
	const float x = params[0], z = params[2];   // DESIGN: x, y, z
	if (Sq(u->pos.x - x) + Sq(u->pos.z - z) > v.direct * v.direct) return true;
	passing = true;                    // the engine counts a goal inside its arrival radius as reached: driven by its goal
	Doors::Order(*u, CMD_STOP, {});
	passing = false;
	const float y = CGround::GetHeightReal(x, z);
	constexpr float HALF_TURN = 32768.0f;   // DESIGN: the engine's heading units
	const float want = std::floor(math::atan2(x - u->pos.x, z - u->pos.z) * HALF_TURN / math::PI + 0.5f);   // DESIGN: rounded
	state.direct[id] = {x, y, z, gs->GetLuaSimFrame()};
	const bool behind = std::fabs(CO::Wrap(want - static_cast<float>(u->heading))) > v.behind;
	Doors::Goal(*u, x, y, z, behind ? v.arrival : v.radius);
	return false;
}

void Commander::MoveFrame(int32_t f) {
	if (state.direct.empty()) return;
	const CO::Move& v = state.values.move;
	const std::map<int32_t, CO::Direct> list = state.direct;
	for (const auto& [id, g] : list) {
		CUnit* u = Doors::Unit(id);
		if (u != nullptr && Sq(u->pos.x - g.x) + Sq(u->pos.z - g.z) > v.radius * v.radius && static_cast<float>(f - g.since) <= v.giveUp) continue;
		state.direct.erase(id);
		if (u != nullptr) Doors::Goal(*u, u->pos.x, g.y, u->pos.z, v.radius);
	}
}

// ------------------------------------------------------------------ the death blast (CMD-012)
void Commander::Died(int32_t id) {
	const CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	const CO::Death& v = state.values.death;
	const int32_t f = gs->GetLuaSimFrame();
	const float3 at = u->midPos;
	const float p[3] = {at.x, at.y, at.z};
	const std::vector<float> who = {static_cast<float>(id), static_cast<float>(u->unitDef->id), static_cast<float>(u->team), static_cast<float>(u->allyteam), at.x, at.y, at.z};
	DisplayEvents::Send(Core::Fx::CommanderBlast{id, u->unitDef->id, u->team, u->allyteam, {at.x, at.y, at.z}, f, 0});   // the look goes first
	const bool shields = ShieldsApi::Active();   // ally -1: every army's bubbles absorb
	const int32_t out = shields ? ShieldsApi::Blast(p, v.rOut, v.dOut, Doors::NO_UNIT, id, "death_blast") : 0;
	const int32_t in = shields ? ShieldsApi::Blast(p, v.rIn, v.dIn, Doors::NO_UNIT, id, "death_blast") : 0;
	int32_t hits = 0;
	if (shields) ShieldsApi::CargoOpen(true);   // V19: PARITY units/XEA0306/XEA0306_script.lua:81-86
	for (const int32_t victim : Doors::InSphere(at.x, at.y, at.z, v.rOut)) {
		CUnit* t = victim != id ? Doors::Living(victim) : nullptr;
		if (t == nullptr) continue;
		const float d = math::sqrt(Sq(t->midPos.x - at.x) + Sq(t->midPos.y - at.y) + Sq(t->midPos.z - at.z));
		if (d > v.rOut) continue;
		const bool inner = d <= v.rIn;
		const CO::Def* def = state.DefOf(t->unitDef->id);
		const float m = def != nullptr ? def->deathScale : 1.0f;
		float damage = (v.dOut + (inner ? v.dIn : 0.0f)) * m;
		if (shields) damage = ShieldsApi::Shelter(out, victim, v.dOut * m) + (inner ? ShieldsApi::Shelter(in, victim, v.dIn * m) : 0.0f);
		const Core::Damage::AreaHit area(victim);
		Doors::Damage(*t, damage, nullptr, static_cast<int32_t>(v.weapon));
		hits = hits + 1;
		Log("[M1J] {\"tag\":\"blast\",\"frame\":%d,\"source\":%d,\"victim\":%d,\"dist_mu\":%.3f,\"damage\":%.3f}", f, id, victim, d / v.elmosPerMu, damage);
	}
	if (shields) ShieldsApi::CargoOpen(false);
	// PARITY: both rings hit wrecks and props too (lua/sim/weapons/ACUDeathWeapon.lua:46-49, lua/sim/Prop.lua:152), less what the bubbles over them took
	Doors::DamageFeatures(p, v.rIn, v.dIn, static_cast<int32_t>(v.weapon), false, true, shields ? in : Doors::NO_UNIT);
	Doors::DamageFeatures(p, v.rOut, v.dOut, static_cast<int32_t>(v.weapon), false, true, shields ? out : Doors::NO_UNIT);
	notes.push_back({"death", {static_cast<float>(id), static_cast<float>(hits), at.x, at.y, at.z}, ""});
	Log("[M1] command unit %d death blast frame %d: %d victims", id, f, hits);
}

bool CommanderApi::DeathRings(float& inner, float& innerRadius, float& outer, float& outerRadius) {
	const Commander* r = Commander::Find();
	if (r == nullptr) return false;
	const CO::Death& v = r->state.values.death;
	inner = v.dIn;
	innerRadius = v.rIn;
	outer = v.dOut;
	outerRadius = v.rOut;
	return true;
}

void CommanderApi::BaseStores(int32_t team) {
	if (Commander* r = Commander::Find()) r->BaseStores(team);
}

bool CommanderApi::ShotShort(const CUnit& u, int32_t weapon) {
	const Commander* r = Commander::Find();
	return r != nullptr && r->ShotShort(u, weapon);
}

// ORDER: 4805, after Shields' and Economy's, which it calls
KT1_REGISTER_SYSTEM(Commander, 4805, Commander)

} // namespace KT1

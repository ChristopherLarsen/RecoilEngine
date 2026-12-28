/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Rally: a unit leaving its factory (ord_rally.lua UnitFromFactory, GroundExit, Rebuild, GameFrame).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>

#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Pickup/PickupApi.h"
#include "Game/KT1/Rules/Exp/ExpApi.h"
#include "Game/KT1/Rules/Rally/RallyApi.h"
#include "Game/KT1/Rules/Rally/RallyRule.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/GroundMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/StringHash.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1 {

namespace RA = Core::Rally;

namespace {
constexpr float WATCH_S = 2.0f;     // DESIGN (ord_rally.lua): seconds after the unit leaves in which the engine's step is taken out
constexpr int32_t RECHECK_F = 5;    // DESIGN (ord_rally.lua): steps of 30 a second between looks
constexpr int32_t REBUILD_F = 2;    // DESIGN (ord_rally.lua): frames after the unit leaves: the order of events, no time
constexpr size_t EXIT_LOOK = 8;     // DESIGN (ord_rally.lua GroundExit): orders looked at
constexpr size_t QUEUE_LOOK = 32;   // DESIGN (ord_rally.lua Rebuild): orders looked at in front of the inherited ones
constexpr int32_t WAYPOINT = 39401; // DESIGN: the orders rule's waypoint step
constexpr size_t POINT = 3;         // DESIGN: a point order's parameters

bool IsPoint(const Command& c) { return c.GetNumParams() >= POINT; }

bool Has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

bool SetSpeed(CUnit& u, float value) {   // Spring.MoveCtrl.SetGroundMoveTypeData(u, "maxSpeed", value)
	static constexpr char KEY[] = "maxSpeed";
	// A factory roll-off can temporarily switch to script movement during
	// the hold. Release the same ground mover that we stopped.
	auto* ground = dynamic_cast<CGroundMoveType*>(value > 0 && u.UsingScriptMoveType() ? u.prevMoveType : u.moveType);
	return ground != nullptr && ground->SetMemberValue(spring::LiteHash(KEY, sizeof(KEY) - 1, 0), &value);
}
} // namespace

SendingOff::SendingOff() { PickupApi::ExitOrders(true); }
SendingOff::~SendingOff() { PickupApi::ExitOrders(false); }

void Rally::Order(CUnit& u, const Kept& k, int32_t options) {
	if (k.point) Doors::RallyOrder(u, k.cmd, {k.x, k.y, k.z}, options);   // R16: a queued patrol anchors as the player's
	else if (Doors::Living(k.target) != nullptr) {
		// 13-029: the native factory marks inherited guards so Pickup registers
		// a rider at a ferry beacon. KT1's own rally list needs that mark too.
		PickupApi::FactoryOrders(true);
		Doors::RallyOrder(u, k.cmd, {static_cast<float>(k.target)}, options);
		PickupApi::FactoryOrders(false);
	}
}

void Rally::GiveKept(CUnit& u, const std::vector<Kept>& orders) {
	const int32_t id = u.id;
	for (const Kept& k : orders) if (CUnit* now = Doors::Living(id)) Order(*now, k, SHIFT_KEY);
}
void RallyApi::GiveKept(int32_t unit, const std::vector<Core::Rally::KeptOrder>& orders) {
	Rally* r = Rally::Find();
	CUnit* u = Doors::Living(unit);
	if (r != nullptr && u != nullptr) r->GiveKept(*u, orders);
}

// ECO-012 v4 R3 (b): a released land unit stays at rest before it first moves
void Rally::Hold(CUnit& u) {
	const int32_t delay = RA::MoveOffDelayFrames(state.values.moveOffDelay, GAME_SPEED);
	if (delay <= 0 || state.held.contains(u.id)) return;
	const float speed = u.moveType->GetMaxSpeed() * GAME_SPEED;
	if (speed > 0 && SetSpeed(u, 0)) state.held[u.id] = {gs->GetLuaSimFrame() + delay, speed};
}

// a ship by its movement class: our ship defs carry no minWaterDepth, so that field alone took every ship for a land unit
static bool Ship(const CUnit& u) { return u.moveDef != nullptr && u.moveDef->speedModClass == MoveDef::Ship; }

static bool Winged(const CUnit& u) { return u.unitDef->canfly && DefParams::Is(*u.unitDef, "supcom_air_winged", "1"); }

static bool Shipyard(const CUnit& fac) {
	const auto code = fac.unitDef->customParams.find("eco_code");
	return code != fac.unitDef->customParams.end() && Has(code->second, "FAC-NAV");
}

static bool GuardGone(const RA::KeptOrder& o) {
	return o.cmd == CMD_GUARD && Doors::Living(o.point ? static_cast<int32_t>(o.x) : o.target) == nullptr;
}

// SP5a: a mobile factory's finished unit takes the player's rally
bool Rally::GiveRally(CUnit& u, int32_t facId, bool queued) {
	const auto it = state.rally.find(facId);
	const CUnit* fac = Doors::Unit(facId);
	if (it == state.rally.end() || it->second.empty() || fac == nullptr) return false;
	std::vector<Kept> list = it->second;
	std::erase_if(list, GuardGone);
	if (!list.empty() && list.front().cmd == CMD_PATROL) {   // DS-000244: its loop starts at the factory
		Doors::Order(u, CMD_PATROL, {fac->pos.x, fac->pos.y, fac->pos.z}, queued ? SHIFT_KEY : 0);
		queued = true;
	}
	for (const Kept& o : list) {
		Order(u, o, queued ? SHIFT_KEY : 0);
		queued = true;
	}
	return true;
}
std::vector<RA::ExitPoint> RallyApi::ExitPoints(const CUnit& factory, const CUnit& leaving) {
	const Rally* r = Rally::Find();
	return r != nullptr ? r->ExitPoints(factory, leaving) : std::vector<RA::ExitPoint>();
}
bool RallyApi::Give(int32_t unit, int32_t factory, bool queued) {
	Rally* r = Rally::Find();
	CUnit* u = Doors::Unit(unit);
	return r != nullptr && u != nullptr && r->GiveRally(*u, factory, queued);
}

// the whole queue is given once, on the release frame (docs/engine/PATHING-ROOT-CAUSE.md)
// the unit's queue holds only the engine's own factory steps (no AI's or other gadget's order)
bool Rally::EngineOnly(const CUnit& u, const CUnit& fac) const {
	std::vector<RA::QueuedView> view;
	const CCommandQueue& q = Doors::Queue(u);
	if (q.size() > EXIT_LOOK) return false;   // an unchecked tail may belong to the player
	for (size_t i = 0; i < q.size(); ++i) {
		const Command& c = q.at(i);
		const bool point = IsPoint(c);
		view.push_back({c.GetID() == CMD_MOVE, point, point ? c.GetParam(0) : 0.0f, point ? c.GetParam(2) : 0.0f});   // DESIGN: x, z
	}
	return RA::EngineStepsOnly(view, fac.pos.x, fac.pos.z);
}

void Rally::GroundExit(CUnit& u, const CUnit& fac, int32_t rest, const std::vector<Kept>* list) {
	if (!EngineOnly(u, fac)) return;   // an AI's or another gadget's order is left as it is
	// a ship keeps its dock exit: no side point (before R3d kept points inside the front step none reached it; FAC-002 C, D)
	const bool ship = Ship(u);
	const std::vector<RA::ExitPoint> points = ship ? std::vector<RA::ExitPoint>() : ExitPoints(fac, u);
	std::vector<RA::RallyOrder> orders;
	const size_t n = list != nullptr ? list->size() : 0;
	for (size_t i = 0; i < n; ++i) orders.push_back(CoreOf((*list)[i]));
	RA::GroundExitFacts f;
	f.fx = fac.pos.x; f.fz = fac.pos.z;
	f.facing = fac.buildFacing;
	f.facXsize = fac.unitDef->xsize; f.facZsize = fac.unitDef->zsize;
	f.unitXsize = u.unitDef->xsize; f.unitZsize = u.unitDef->zsize;
	f.points = points;
	f.rally = orders;
	f.exitSide = state.values.exitSide; f.exitFwd = state.values.exitFwd;
	const CUnit* r = Doors::Unit(rest);
	f.rest = r != nullptr;
	if (r != nullptr) { f.restX = r->pos.x; f.restZ = r->pos.z; f.restFacing = r->buildFacing; }
	std::vector<RA::ExitOrder> out;
	RA::GroundExit(f, out);
	struct Give { Kept k; int32_t options; bool anchor; };
	std::vector<Give> give;
	size_t kept = 0;
	for (const RA::ExitOrder& e : out) {
		Kept k;
		k.cmd = CMD_MOVE;
		k.x = e.order.x; k.z = e.order.z;
		if (e.anchor) {
			k.cmd = CMD_PATROL;
			k.y = CGround::GetHeightReal(k.x, k.z);
		} else if (n > 0 && !e.internal) {                                 // the rally's own orders, in their order
			k = (*list)[kept++];
		} else {
			k.y = CGround::GetHeightReal(k.x, k.z);
		}
		give.push_back({k, (e.shift ? SHIFT_KEY : 0) | (e.internal ? INTERNAL_ORDER : 0), e.anchor});
	}
	for (const Give& g : give) {
		// DS-000084: the start goes in as the rule's own order, so the command AI adds no second one at the exit point
		if (g.anchor) Doors::Order(u, g.k.cmd, {g.k.x, g.k.y, g.k.z}, g.options);
		else Order(u, g.k, g.options);
	}
}

// chosen once, as the build starts, and kept for it (SupComFactoryPad::BuildSpin reads it): the exit point GroundExit or
// SidePoint will pick with the rally as it is now
void Rally::Spin(const CUnit& u, CUnit& fac) {
	const int32_t assisted = state.AssistRoot(fac.id, Of(fac.id));
	const auto rally = state.rally.find(assisted != Doors::NO_UNIT ? assisted : fac.id);
	RA::RallyOrder first;
	RA::BuildSpinFacts f;
	f.winged = Winged(u) && fac.unitDef->IsImmobileUnit();
	if (rally != state.rally.end() && !PickupApi::Ferried(fac.id, u.id)) {   // one that will wait for a ferry leaves as with no rally
		const auto live = std::find_if_not(rally->second.begin(), rally->second.end(), GuardGone);
		if (live != rally->second.end()) {
			first = CoreOf(*live);
			f.first = &first;
		}
	}
	f.fx = fac.pos.x; f.fz = fac.pos.z;
	f.facing = fac.buildFacing;
	const std::vector<RA::ExitPoint> points = ExitPoints(fac, u);
	f.points = points;
	// a factory def with its own exit (eco_side_x) has no turns listed
	const bool ramps = Ramps(fac, u) != nullptr;
	const auto& table = ramps ? configRampSpins : configSpins;
	const auto spins = table.find(CodeOf(fac));
	if (spins != table.end() && (ramps || !fac.unitDef->customParams.contains("eco_side_x"))) f.spins = spins->second;
	const auto own = productSpins.find(CodeOf(u));
	if (own != productSpins.end()) f.own = &own->second;
	Doors::Param(fac, "supcom_build_spin", static_cast<float>(RA::BuildSpin(f)));
}

static bool OverFactory(const CUnit& u, const CUnit& fac) {
	constexpr float HALF = SQUARE_SIZE * 0.5f;
	return RA::OverFactory(u.pos.x - fac.pos.x, u.pos.z - fac.pos.z, fac.xsize * HALF, fac.zsize * HALF, std::max(u.xsize, u.zsize) * HALF);
}

bool RallyApi::Launching(const CUnit& u) {
	const Rally* r = Rally::Find();
	if (r == nullptr) return false;
	const auto it = r->state.launches.find(u.id);
	if (it == r->state.launches.end()) return false;
	const CUnit* fac = Doors::Living(it->second.fac);
	const CCommandQueue& q = Doors::Queue(u);
	return fac != nullptr && !q.empty() && static_cast<int32_t>(q.front().GetTag()) == it->second.tag && OverFactory(u, *fac);
}

// a launch is over once the plane is clear, its factory is gone, or its order is: done, replaced, stopped or put behind another
void Rally::LaunchFrame() {
	std::erase_if(state.launches, [](auto& pair) {
		RA::Launch& l = pair.second;
		const CUnit* u = Doors::Living(pair.first);
		const CUnit* fac = Doors::Living(l.fac);
		if (u == nullptr || fac == nullptr || !OverFactory(*u, *fac)) return true;
		const CCommandQueue& q = Doors::Queue(*u);
		const auto own = [&l](const Command& c) { return static_cast<int32_t>(c.GetTag()) == l.tag; };
		if (q.empty() || std::none_of(q.begin(), q.end(), own)) return true;
		const bool front = own(q.front());   // the engine's own launch steps are in front of it for its first frames (Rebuild)
		if (l.front && !front) return true;
		l.front = front;
		return false;
	});
}

void Rally::FromFactory(int32_t id, int32_t facId) {
	const SendingOff own;
	CUnit* u = Doors::Unit(id);
	const CUnit* fac = Doors::Unit(facId);
	if (u == nullptr || fac == nullptr) return;
	// REQ FAC-002 v10 R5: a ship leaves by the exit nearest its rally (SeaFactoryUnit.lua:17-72), below, not by the land path;
	// so does all else a yard builds beside its dock but aircraft (its hovering engineers): the land path starts at the centre
	const bool land = !u->unitDef->canfly && !Ship(*u) && u->unitDef->minWaterDepth <= 0 && !Shipyard(*fac);
	int32_t assisted = state.AssistRoot(facId, Of(facId));
	const int32_t home = assisted != Doors::NO_UNIT ? assisted : facId;
	const auto it = state.rally.find(home);
	std::vector<Kept> list = it != state.rally.end() ? it->second : std::vector<Kept>();
	// Exclude dead targets before choosing the exit. A missing first guard
	// leaves the next point in charge, or the default exit if none remain.
	std::erase_if(list, GuardGone);
	// a transport guards this factory and can carry the unit: it leaves the pad as one without a rally, and waits there
	const bool waits = land && EngineOnly(*u, *fac) && PickupApi::WaitForFerry(id, facId, list);
	if (waits) {
		list.clear();
		assisted = Doors::NO_UNIT;
	}
	// FAC-002 v8 R8d, v9 R8e: the default rally or a rally set by script, and no assist: driven out on a fixed path
	// (RallyDrive.cpp); a rally set by the player keeps ECO-012 v11 R3d (today's orders)
	const bool script = !list.empty() && ScriptRally(home);
	// an order an AI or another gadget gave the unit before this (its UnitFinished) is kept: not driven, not stopped (AI-004-B)
	if (land && (list.empty() || script) && assisted == Doors::NO_UNIT && EngineOnly(*u, *fac) && Drive(*u, *fac, script ? &list : nullptr)) return;
	if (land) Hold(*u);
	if (land) {
		GroundExit(*u, *fac, assisted, &list);
		return;
	}
	// no rally set: the factory's own, in place of the engine's search for an empty spot
	const bool ownRally = list.empty();
	if (ownRally) {
		const CUnit* from = Doors::Unit(home);
		if (from == nullptr || !from->unitDef->IsImmobileUnit() || !EngineOnly(*u, *fac)) return;   // PARITY:faf-re CFactoryBuildTask.cpp:311: a mobile factory hands on no rally
		const RA::RallyOrder o = RA::OwnRally(from->pos.x, from->pos.z, from->buildFacing, Shipyard(*from));
		Kept k;
		k.cmd = CMD_MOVE;
		k.point = true;
		k.x = o.x; k.z = o.z;
		k.y = CGround::GetHeightReal(k.x, k.z);
		list.push_back(k);
	}
	RA::Leaving p;
	static_assert(RA::PATROL_CMD == CMD_PATROL);
	if (list.front().cmd == CMD_PATROL) {
		// DS-000244: a rally that begins with Patrol loops from the factory whose rally it is, as GroundExit has it. Behind
		// a move the command AI adds the start at that move's point.
		const CUnit* from = Doors::Unit(home);
		const float3 start = from != nullptr ? from->pos : fac->pos;
		Doors::Order(*u, CMD_PATROL, {start.x, start.y, start.z}, SHIFT_KEY);
	}
	for (const Kept& o : list) {                                    // R7: the rally orders, queued behind the engine's steps
		Order(*u, o, SHIFT_KEY);
		p.given++;
	}
	if (ownRally && Winged(*u) && fac->unitDef->IsImmobileUnit()) {
		const CCommandQueue& q = Doors::Queue(*u);
		if (!q.empty() && q.back().GetID() == CMD_MOVE) state.launches[id] = {facId, static_cast<int32_t>(q.back().GetTag()), false};
	}
	p.fac = home;
	p.at = gs->GetLuaSimFrame() + REBUILD_F;
	p.till = gs->GetLuaSimFrame() + Core::Rate::Steps(WATCH_S);
	p.fx = fac->pos.x; p.fz = fac->pos.z;
	p.spot = fac->radius * 4.0f + u->radius * 4.0f;   // CFactory::SendToEmptySpot searchRadius
	// ECO-012 v10 R3d: first to the exit point nearest the rally. A naval factory's point takes the build point's lateral
	// (u->pos is still the build point here) and grows its forward with the built unit's length (SeaFactoryUnit.lua)
	const std::vector<RA::ExitPoint> points = ExitPoints(*fac, *u);
	RA::ExitCorrection roll;
	roll.fly = u->unitDef->canfly;
	roll.naval = Shipyard(*fac) && !u->unitDef->canfly;
	if (roll.naval) {
		RA::Num f1 = 0, f2 = 1;
		RA::Forward(fac->buildFacing, f1, f2);
		const RA::Num dx = u->pos.x - fac->pos.x, dz = u->pos.z - fac->pos.z;
		roll.lateral = (dx * f2 + dz * (-f1)) / static_cast<RA::Num>(SQUARE_SIZE);   // map units
		// PARITY: SeaFactoryUnit.lua:47 the exit grows with the hull's own length (units.nx2 UES0103 SizeZ 6, URS0303 17). The
		// footprint, once counted in single squares, is half of it: a long ship turned into the dock with its stern still beside it
		const float hull = u->model != nullptr ? u->model->maxs.z - u->model->mins.z : u->unitDef->zsize * float(SQUARE_SIZE);
		const float dock = fac->model != nullptr ? std::max(std::fabs(fac->model->mins.z), std::fabs(fac->model->maxs.z)) : 0.0f;
		roll.sizeZ = hull / SQUARE_SIZE;
		roll.clear = (dock + hull * 0.5f) / SQUARE_SIZE + 1;   // DESIGN: a map unit of open water behind the stern
	}
	p.hasSide = RA::SidePoint(p.fx, p.fz, fac->buildFacing, points, CoreOf(list[0]), roll, p.x, p.z);
	if (p.hasSide) p.y = CGround::GetHeightReal(p.x, p.z);
	state.leaving[id] = p;
	// a ship turns in its berth at once: two frames towards the engine's own first point were enough to touch the dock (L23891)
	if (roll.naval && p.hasSide) Look(id, gs->GetLuaSimFrame());
}

// the engine's free-spot step (and the waypoint made of it) is taken out; false: the queue's tail is not the rally any more
bool Rally::Rebuild(CUnit& u, RA::Leaving& p) {
	std::vector<int32_t> cmds, drop;
	const auto it = state.rally.find(p.fac);
	if (it != state.rally.end()) for (const Kept& o : it->second) if (!GuardGone(o)) cmds.push_back(o.cmd);
	const bool ownRally = cmds.empty();
	if (ownRally) cmds.push_back(CMD_MOVE);   // FromFactory gave the factory's own rally: one Move
	std::vector<RA::QueueEntry> view;
	const CCommandQueue& q = Doors::Queue(u);
	if (q.size() > static_cast<size_t>(std::max(p.given, 0)) + QUEUE_LOOK) return false;   // only the real tail can identify the inherited orders
	for (size_t i = 0; i < q.size(); ++i) {
		const Command& c = q.at(i);
		RA::QueueEntry e;
		e.cmd = c.GetID();
		e.move = e.cmd == CMD_MOVE;
		e.waypoint = e.cmd == WAYPOINT;
		e.point = IsPoint(c);
		if (e.point) { e.x = c.GetParam(0); e.z = c.GetParam(2); }   // DESIGN: x, z
		e.tag = static_cast<int32_t>(c.GetTag());
		view.push_back(e);
	}
	const bool launch = RA::KeepsLaunch(u.unitDef->canfly, ownRally);
	if (!RA::RebuildDrops(view, cmds, p.given, launch, p.hasSide || (u.unitDef->canfly && !launch), p.sideTag.has_value(), p.sideTag.value_or(0), p.fx, p.fz, drop, p.spot)) return false;
	if (!drop.empty()) Doors::Order(u, CMD_REMOVE, std::vector<float>(drop.begin(), drop.end()));
	return true;
}

void Rally::Look(int32_t id, int32_t f) {
	CUnit* u = Doors::Living(id);
	RA::Leaving p = state.leaving[id];
	if (u == nullptr || f >= p.till) {
		state.leaving.erase(id);
		return;
	}
	const bool ok = Rebuild(*u, p);
	u = Doors::Unit(id);
	if (ok && p.hasSide && !p.sideGiven && u != nullptr && state.leaving.contains(id)) {   // R3d: only while the rally still owns the queue
		p.sideGiven = true;
		Doors::Order(*u, CMD_INSERT, {0.0f, static_cast<float>(CMD_MOVE), 0.0f, p.x, p.y, p.z}, ALT_KEY);
		const CCommandQueue& q = Doors::Queue(*u);
		p.sideTag.reset();
		if (!q.empty()) p.sideTag = static_cast<int32_t>(q.front().GetTag());
	}
	p.at = f + Core::Rate::Of30(RECHECK_F);                                           // the engine's step may come later (aircraft)
	if (!ok || state.leaving.count(id) == 0) state.leaving.erase(id);
	else state.leaving[id] = p;
}

void Rally::Frame(int32_t f) {
	DriveFrame(f);
	LaunchFrame();
	for (auto it = state.held.begin(); it != state.held.end();) {
		CUnit* u = Doors::Unit(it->first);
		if (u != nullptr && f < it->second.at) {
			++it;
			continue;
		}
		if (u != nullptr) SetSpeed(*u, it->second.speed);
		it = state.held.erase(it);
	}
	std::vector<int32_t> due;
	for (const auto& [u, p] : state.leaving) if (f >= p.at) due.push_back(u);
	for (const int32_t u : due) if (state.leaving.count(u) > 0) Look(u, f);
}

} // namespace KT1

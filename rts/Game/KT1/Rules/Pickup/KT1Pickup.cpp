/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Pickup (version 2; LUA-FREE S15). Transport pickup: the pickup point, walking cargo, the hand-over to the load (REQ ORD-013).
//
// Replaces:   LuaRules/Gadgets/ord_pickup.lua. Its place is the pass "Transport pickup" (PickupLua.cpp).
// Switch:     mod option kt1_pickup (default off); needs kt1_carry on
// Config:     gamedata/kt1/pickup.lua; what it gives is saved
// Timer:      KT1::Pickup
// Lua:        Spring.KT1.Pickup (PickupLua.cpp)
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: none intended.
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>

#include "Game/KT1/Core/Orders/FerryJoin.h"
#include "Game/KT1/Core/Orders/OneCommand.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Pickup/AssistMove.h"
#include "Game/KT1/Core/Pickup/FactoryFerry.h"
#include "Game/KT1/Core/Pickup/LoadOnto.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Cargo/CargoApi.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Orders/OrdersApi.h"
#include "Game/KT1/Rules/Pickup/PickupApi.h"
#include "Game/KT1/Rules/Pickup/PickupRule.h"
#include "Game/KT1/Rules/Rally/RallyApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Lua/LuaPathFinder.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1 {

namespace PK = Core::Pickup;
namespace CO = Core::Orders;

namespace {
constexpr const char* NAME = "Pickup";
constexpr int32_t CMD_PICKUP = Core::Orders::CUSTOM_PICKUP;
constexpr float SAME = 1e-3f;              // DESIGN (ord_pickup.lua): the same point, elmos
constexpr float CLOSER = 0.5f;             // DESIGN (ord_pickup.lua): of the reach, what counts as getting closer
constexpr int FULL_FILL = 1000000;         // DESIGN (ord_pickup.lua): squares, so that a closed region is always filled
constexpr int32_t DIVE = 39403, FIRE = 39405;   // DESIGN: ord_orders' dive and fire state
constexpr float FERRY_BOARD_REACH = 4.0f;  // DESIGN (UI-GAP-024 v6 case H, ferry_board_done): a ferry rider is handed over within this many pickup reaches
                                           // (the walk's last map unit is a slow creep; 18 s on train-4, 8.1 s against 8 on train-5)
constexpr float FERRY_STILL = 0.1f;        // DESIGN: elmos a step of 30 a second; slower than this a ferry transport stands waiting (UI-GAP-024 v6 case I:
                                           // 0.05 missed a transport still settling as the order came; the case's own waiting bound)

bool Keeps(int32_t c) {   // states and toggles: they do not take a unit out of a load (R5)
	return c == CMD_FIRE_STATE || c == CMD_MOVE_STATE || c == CMD_ONOFF || c == CMD_REPEAT || c == CMD_CLOAK || c == CMD_TRAJECTORY
		|| c == CMD_IDLEMODE || c == CMD_SELFD || c == DIVE || c == FIRE;
}
bool Unreachable(const CUnit& u, float x, float z, int squares = UnitReachPoint::DEFAULT_SQUARES) {
	UnitReachPoint r;
	return GetUnitReach(u, x, z, squares, r) && !r.reached && !r.limited;
}
bool CanReachOver(const CUnit& t, float x, float z) { return t.unitDef->canfly || !Unreachable(t, x, z, FULL_FILL); }   // D2
float Dist(const CUnit* a, const CUnit* b) {
	if (a == nullptr || b == nullptr) return std::numeric_limits<float>::infinity();
	const float dx = a->pos.x - b->pos.x, dz = a->pos.z - b->pos.z;
	return math::sqrt(dx * dx + dz * dz);
}
PK::Facing Front(const CUnit& t) { return PK::PickupFacing(0, 0, t.frontdir.x, t.frontdir.z, {}); }   // level
// MO10: how far the rider is from where it is lifted
float BoardDist(const CUnit* t, const CUnit* c, const PK::Member& m) {
	if (t == nullptr || c == nullptr) return std::numeric_limits<float>::infinity();
	return PK::BoardDistance(c->pos.x, c->pos.z, t->pos.x, t->pos.z, Front(*t), m);
}
bool OurMoveFront(const CUnit& c, const PK::Member& m) {
	const CCommandQueue& q = Doors::Queue(c);
	if (q.empty() || !m.moving) return false;
	const Command& o = q.front();
	return o.GetID() == CMD_MOVE && o.GetNumParams() >= 3 && std::fabs(o.GetParam(0) - m.mx) < SAME   // DESIGN: x, y, z
		&& std::fabs(o.GetParam(2) - m.mz) < SAME;   // DESIGN: z
}
bool LoadsOnto(const Command& o, int32_t t) { return o.GetID() == CMD_LOAD_ONTO && o.GetNumParams() == 1 && static_cast<int32_t>(o.GetParam(0)) == t; }
bool HasLoadOnto(const CUnit& c, int32_t t) {
	const CCommandQueue& q = Doors::Queue(c);
	return std::any_of(q.begin(), q.end(), [t](const Command& o) { return LoadsOnto(o, t); });
}
PK::Weight WeightOf(const CUnit& transport, int32_t id) {
	const CUnit* c = Doors::Unit(id);
	return c != nullptr ? PK::Weight{Cargo::LoadMass(c->unitDef->id), c->pos.SqDistance2D(transport.pos)} : PK::Weight{};
}
bool LoadOf(const Command& o, int32_t& cargo) {   // a pickup or a load of one unit
	if ((o.GetID() != CMD_PICKUP && o.GetID() != CMD_LOAD_UNITS) || o.GetNumParams() != 1) return false;
	cargo = static_cast<int32_t>(o.GetParam(0));
	return true;
}
std::vector<PK::CargoOrder> CargoOrders(const CUnit& t) {
	std::vector<PK::CargoOrder> out;
	for (const Command& o : Doors::Queue(t)) {
		PK::CargoOrder c;
		c.loads = LoadOf(o, c.cargo);
		c.unloads = o.GetID() == CMD_UNLOAD_UNITS || o.GetID() == CMD_UNLOAD_UNIT;
		out.push_back(c);
	}
	return out;
}
// Keep the front order and all outstanding pickups. A long rally queue must not
// orphan a pickup beyond an arbitrary lookahead, or hand it off before its turn.
std::vector<std::pair<int32_t, Command>> Look(const CUnit& u, bool frontGroup = false) {
	std::vector<std::pair<int32_t, Command>> out;
	for (const Command& o : Doors::Queue(u)) {
		int32_t cargo = 0;
		if (!LoadOf(o, cargo)) {
			if (frontGroup) break;
			if (!out.empty()) continue;
		}
		out.emplace_back(static_cast<int32_t>(o.GetTag()), o);
	}
	return out;
}
// MO10: a transport in the air goes to its riders; one that stands down (and one on a ferry route, which waits beside its marker) may stay
bool Flying(const CUnit& t) {
	const auto* am = dynamic_cast<const AAirMoveType*>(t.moveType);
	return am != nullptr && am->aircraftState != AAirMoveType::AIRCRAFT_LANDED && !Orders::HasFerry(Doors::Now(), t.id);
}
bool Fits(const CUnit& t, const CUnit& c) { const Carry* r = Carry::Find(); return r == nullptr || r->FitsCargo(t, c); }
} // namespace

Pickup::Pickup() : Rule({NAME, 2, true, "LuaRules/Gadgets/ord_pickup.lua", false, false, true, Core::Registry::Persist::Saved}) {}

Pickup* Pickup::Find() {
	Rule* r = Registry::Get().Find(NAME);
	return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<Pickup*>(r) : nullptr;
}

void Pickup::Start() {
	CTimeProfiler::RegisterTimer("KT1::Pickup");
	for (unsigned id = 1; id <= unitDefHandler->NumUnitDefs(); ++id) {
		const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
		if (def == nullptr || (def->transportCapacity <= 0 && !def->IsTransportUnit())) continue;
		const auto code = def->customParams.find("eco_code");
		const auto k = configKinds.find(code != def->customParams.end() ? code->second : def->name);
		if (k != configKinds.end()) state.kinds[static_cast<int>(id)] = k->second;
	}
	if (Carry::Find() != nullptr) return;
	LOG_L(L_FATAL, "[KT1] kt1_pickup needs kt1_carry on");
	std::abort();
}

void Pickup::Save(Core::Registry::Writer& w) const {
	PK::State copy = state;
	Core::Registry::WalkOut a(w);
	a(copy);
}
bool Pickup::Load(Core::Registry::Reader& r, uint32_t version) {
	if (version != PK::SAVE_VERSION) return false;
	Core::Registry::WalkIn a(r);
	a(state);
	return a.Ok();
}

const PK::Kind* Pickup::KindOf(const CUnit* t) const {
	if (t == nullptr) return nullptr;
	const auto it = state.kinds.find(t->unitDef->id);
	return it != state.kinds.end() ? &it->second : nullptr;
}

void Pickup::Give(CUnit& u, int32_t cmd, const std::vector<float>& params, int32_t options) {
	giving = true;
	Doors::Order(u, cmd, params, options);
	giving = false;
}

std::string PickupApi::Dropped(int32_t unit) {
	const Pickup* r = Pickup::Find();
	const auto it = r != nullptr ? r->state.dropped.find(unit) : decltype(r->state.dropped.find(unit)){};
	return r != nullptr && it != r->state.dropped.end() ? it->second : "nil";
}

// ------------------------------------------------------------------ a load's units
void Pickup::Forget(int32_t t, int32_t c, bool stop) {   // attached, left, dropped or dead; stop: it was walking on our order
	const auto it = state.jobs.find(t);
	CUnit* u = Doors::Unit(c);
	bool keeps = false;   // it came by a queued order, which is still in its queue
	if (it != state.jobs.end()) {
		const PK::Member* m = it->second.Of(c);
		keeps = m != nullptr && m->batch > 0;
		if (m != nullptr && stop && u != nullptr) EndWalk(*u, *m);
		std::erase_if(it->second.seq, [&](const PK::Member& x) { return x.unit == c; });
	}
	const auto of = state.jobOf.find(c);
	if (of != state.jobOf.end() && of->second == t) state.jobOf.erase(of);
	// MO10 (PARITY:faf-re unit/tasks/CUnitCallTransport.cpp:217-219): aboard or out of the load its own order ends. Left there, the engine's own
	// boarding would run it: for one out of the load at once, for one aboard after a set-down that leaves its queue alone (Unit.cpp FallsOnRelease)
	if (!keeps || u == nullptr) return;
	for (const auto& [tag, o] : Look(*u))
		if (CUnit* now = Doors::Unit(c); now != nullptr && LoadsOnto(o, t)) Give(*now, CMD_REMOVE, {static_cast<float>(tag)});
}

void Pickup::EndIfEmpty(int32_t t) {
	const auto it = state.jobs.find(t);
	if (it != state.jobs.end() && !it->second.seq.empty()) return;
	state.jobs.erase(t);
	CUnit* u = Doors::Unit(t);
	// UI-GAP-024 v6 R9 (case L): a ferry transport keeps its route when its last rider is aboard; the route gives its own next order
	if (u != nullptr && Doors::Queue(*u).empty() && !Orders::HasFerry(Doors::Now(), t)) Give(*u, CMD_STOP, {});   // idle, the move goal cleared
}

void Pickup::Drop(int32_t t, int32_t c, const char* why, bool stop) {
	if (const CUnit* u = Doors::Unit(t)) {
		for (const auto& [tag, o] : Look(*u)) {
			int32_t cargo = 0;
			CUnit* now = Doors::Unit(t);
			if (now != nullptr && LoadOf(o, cargo) && cargo == c) Give(*now, CMD_REMOVE, {static_cast<float>(tag)});
		}
	}
	state.dropped[c] = why;
	Forget(t, c, stop);
	EndIfEmpty(t);
}

void Pickup::Strand(int32_t t, int32_t c) {   // D2
	const auto it = state.jobs.find(t);
	PK::Member* m = it != state.jobs.end() ? it->second.Of(c) : nullptr;
	CUnit* u = Doors::Unit(c);
	const CUnit* transport = Doors::Unit(t);
	if (m == nullptr) return;
	if (u == nullptr || transport == nullptr || !CanReachOver(*transport, u->pos.x, u->pos.z)) {
		Drop(t, c, "unreachable", true);
		return;
	}
	EndWalk(*u, *m);
	m->way = PK::STAY;
	m->moving = false;
}

// It walks on our order, or its last bit under the transport on a goal without one. Its load order goes in Forget
void Pickup::EndWalk(CUnit& c, const PK::Member& m) {
	const CCommandQueue& q = Doors::Queue(c);
	if (OurMoveFront(c, m) && q.size() > 1) Give(c, CMD_REMOVE, {static_cast<float>(q.front().GetTag())});
	else if (OurMoveFront(c, m) || (m.creep && q.empty())) Give(c, CMD_STOP, {}, INTERNAL_ORDER);
}
// A rider that came by a queued order keeps that until it is aboard, and what comes after it: our move goes before it
void Pickup::Send(CUnit& c, PK::Member& m, int32_t t, float x, float z) {
	const bool keeps = m.batch > 0 && HasLoadOnto(c, t);
	const float before = keeps && OurMoveFront(c, m) ? static_cast<float>(Doors::Queue(c).front().GetTag()) : -1.0f;   // DESIGN: -1 none
	m.moving = true;
	m.mx = x;
	m.mz = z;
	const float y = CGround::GetHeightReal(x, z);
	if (!keeps) {
		Give(c, CMD_MOVE, {x, y, z}, INTERNAL_ORDER);
		return;
	}
	if (before >= 0) Give(c, CMD_REMOVE, {before});
	Give(c, CMD_INSERT, {0.0f, static_cast<float>(CMD_MOVE), static_cast<float>(INTERNAL_ORDER), x, y, z}, ALT_KEY);
}

std::vector<int32_t>& Pickup::Joined(int32_t t) {
	return batch.Of(t, gs->frameNum, CO::OneCommand::Now());
}

// MO10 (PARITY:faf-re CUnitLoadUnits.cpp:404-435; CUnitCallTransport.cpp:217-218): when the riders of one command do not all fit, the
// lightest stay where they are. The command's riders come one by one here
bool Pickup::TakePlace(const CUnit& t, const CUnit& rider, bool fresh) {
	Carry* r = Carry::Find();
	if (r == nullptr) return true;
	std::vector<int32_t> pending, same;
	const auto job = state.jobs.find(t.id);
	if (job != state.jobs.end() && !fresh) pending = job->second.PendingBefore(rider.id);
	for (const int32_t u : Joined(t.id))
		if (u != rider.id && std::erase(pending, u) > 0) same.push_back(u);
	if (same.empty() || !Cargo::Ready() || !r->state.Of(t.unitDef->id).hasSlots) {
		pending.insert(pending.end(), same.begin(), same.end());
		return r->Reserve(t.id, pending, rider.id);
	}
	if (r->CommandBarred(t, rider)) return false;
	same.push_back(rider.id);
	std::vector<int32_t> taken, left;
	Cargo::SelectLoad(t.id, same, taken, left, pending);
	const int32_t transport = t.id, id = rider.id;   // an order below may change what the references stand for
	for (const int32_t u : left) {
		r->NoteRefused(transport, 1, true);   // DESIGN: one refused unit
		if (u != id) Drop(transport, u, "full", true);
	}
	return std::find(left.begin(), left.end(), id) == left.end();
}

// MO10: a load order with Shift. The rider keeps it in its queue and the transport gets its pickup, behind what each has to do. Who fits
// is settled when the command's turn comes (StartQueued), so nobody is refused for want of room here: an unload may come first
bool Pickup::Queue(CUnit& t, const CUnit& rider) {
	Carry* r = Carry::Find();
	if (r != nullptr && r->CommandBarred(t, rider)) {
		r->NoteRefused(t.id, 1, true);   // DESIGN: one refused unit
		return false;
	}
	PK::Job& job = state.jobs[t.id];
	if (job.Of(rider.id) != nullptr) return false;   // it has its place in this load, or waits for one
	std::vector<int32_t>& joined = Joined(t.id);
	PK::Member m;
	m.unit = rider.id;
	m.waits = true;
	m.batch = job.BatchOf(joined);
	joined.push_back(rider.id);
	job.seq.push_back(m);
	Give(t, CMD_PICKUP, {static_cast<float>(rider.id)}, SHIFT_KEY);
	return true;
}

void PickupApi::HeldLoads(int32_t transport, const std::vector<Core::Orders::FerryHeld>& held, bool run) {
	if (Pickup* r = Pickup::Find(); r != nullptr) r->HeldLoads(transport, held, run);
}
void Pickup::HeldLoads(int32_t t, const std::vector<Core::Orders::FerryHeld>& held, bool run) {
	for (size_t i = 0; i < held.size();) {
		const int32_t load = held[i].load;
		const CO::OneCommand one;   // MO10: the units of one command are one load
		for (; i < held.size() && held[i].load == load; ++i) {
			const CUnit* c = Doors::Unit(held[i].unit);
			CUnit* transport = Doors::Unit(t);
			if (c == nullptr || !HasLoadOnto(*c, t)) continue;   // it has had another order since
			const bool runs = run && transport != nullptr && transport->team == c->team;
			if (runs && KindOf(transport) == nullptr) continue;   // DS-000121: the engine's own order boards the unit
			if (runs && Queue(*transport, *c)) continue;
			std::vector<float> tags;
			for (const Command& o : Doors::Queue(*c)) if (LoadsOnto(o, t)) tags.push_back(static_cast<float>(o.GetTag()));
			for (const float tag : tags) if (CUnit* now = Doors::Unit(held[i].unit); now != nullptr) Give(*now, CMD_REMOVE, {tag});
		}
	}
}

// Its turn: the heaviest that fit are taken, as those of a command that is not queued; the others' orders end
bool Pickup::StartQueued(int32_t id, int32_t cargo) {
	const CUnit* t = Doors::Unit(id);
	const auto it = state.jobs.find(id);
	if (t == nullptr || it == state.jobs.end()) return false;
	const std::vector<int32_t> riders = it->second.ReadyLoad(cargo, [id](int32_t u) {
		const CUnit* c = Doors::Unit(u);
		return c != nullptr && c->GetTransporter() == nullptr && !Doors::Queue(*c).empty() && LoadsOnto(Doors::Queue(*c).front(), id);
	});
	if (riders.empty()) return false;
	std::vector<int32_t> taken, left;
	Carry* r = Carry::Find();
	if (r != nullptr && Cargo::Ready() && r->state.Of(t->unitDef->id).hasSlots) Cargo::SelectLoad(id, riders, taken, left, it->second.Placed());
	if (taken.empty() && left.empty()) taken = riders;
	for (const int32_t u : taken) {
		if (const auto of = state.jobOf.find(u); of != state.jobOf.end() && of->second != id) Drop(of->second, u, "moved", false);
		it->second.Of(u)->waits = false;
		state.jobOf[u] = id;
	}
	PK::HeavyFirst(it->second.seq, taken, [t](int32_t u) { return WeightOf(*t, u); });
	for (const int32_t u : left) {
		r->NoteRefused(id, 1, true);   // DESIGN: one refused unit
		Drop(id, u, "full", false);
	}
	Replan(id);
	return true;
}

void Pickup::Attach(const CUnit& t, const PK::Kind& kind, PK::Job& job) const {
	const Carry* carry = Carry::Find();
	std::vector<int> sizes;
	std::vector<PK::Member*> placed;   // a load that waits for its turn has no attach points yet
	for (PK::Member& m : job.seq) {
		if (m.Queued()) continue;
		placed.push_back(&m);
		const CUnit* c = Doors::Unit(m.unit);
		sizes.push_back(carry != nullptr && c != nullptr ? carry->SizeClass(c->unitDef->id) : 0);
	}
	const std::vector<float3> at = UnitScripts::AttachPlaces(t, sizes);
	for (size_t i = 0; i < at.size(); ++i) PK::SetAttach(*placed[i], at[i].x, at[i].z, kind);
}

void Pickup::Replan(int32_t t) {   // a unit joined: the point by D1, each walker sent to its place there
	const CUnit* transport = Doors::Unit(t);
	const PK::Kind* kind = KindOf(transport);
	if (kind == nullptr || state.jobs.count(t) == 0) return;
	PK::HeavyFirst(state.jobs[t].seq, Joined(t), [transport](int32_t id) { return WeightOf(*transport, id); });
	std::vector<std::pair<float, float>> at;
	for (const PK::Member& m : state.jobs[t].seq) {
		if (m.waits) continue;   // DS-000091: still busy elsewhere; it joins the plan when its orders are done
		const CUnit* c = Doors::Unit(m.unit);
		at.emplace_back(c != nullptr ? c->pos.x : 0.0f, c != nullptr ? c->pos.z : 0.0f);
	}
	if (at.empty()) return;
	const bool flying = Flying(*transport);
	const PK::Plan p = PK::PointFor(transport->pos.x, transport->pos.z, at, flying ? 0.0f : kind->walk);
	state.jobs[t].px = p.x;
	state.jobs[t].pz = p.z;
	// MO10: one that stays down is ready at once, so its riders go straight to the attach points
	const bool stays = !flying && p.x == transport->pos.x && p.z == transport->pos.z;
	const PK::Facing own = Front(*transport), pickup = PK::PickupFacing(transport->pos.x, transport->pos.z, p.x, p.z, own);
	const bool onePoint = UnitScripts::AttachPoints(*transport) == 1;
	if (p.way == PK::WALK) Attach(*transport, *kind, state.jobs[t]);
	for (size_t i = 0; state.jobs.count(t) > 0 && i < state.jobs[t].seq.size(); ++i) {
		PK::Member& m = state.jobs[t].seq[i];
		if (m.waits) continue;
		m.way = p.way;
		m.creep = false;
		CUnit* c = Doors::Unit(m.unit);
		if (c == nullptr) continue;
		if (p.way == PK::STAY) {
			if (!CanReachOver(*transport, c->pos.x, c->pos.z)) Drop(t, m.unit, "unreachable", false);   // D2
			continue;
		}
		auto [x, z] = stays ? PK::LiftPlace(p.x, p.z, own, m) : PK::WaitPlace(p.x, p.z, pickup, m, onePoint);
		if ((x != p.x || z != p.z) && Unreachable(*c, x, z)) { x = p.x; z = p.z; }   // DESIGN: beside a wall or water, the pickup point
		if (Unreachable(*c, x, z)) {
			Strand(t, m.unit);
		} else {
			Send(*c, m, t, x, z);
		}
	}
}

void Pickup::Take(int32_t t, int32_t c, bool shift, bool keepOrders) {
	bool walked = false;   // its front order is the walk another load gave it
	if (const auto of = state.jobOf.find(c); of != state.jobOf.end()) {
		const auto from = state.jobs.find(of->second);
		const PK::Member* m = from != state.jobs.end() ? from->second.Of(c) : nullptr;
		const CUnit* u = Doors::Unit(c);
		walked = m != nullptr && u != nullptr && OurMoveFront(*u, *m);
	}
	if (!shift && state.jobs.count(t) > 0) {
		std::vector<int32_t> old;
		for (const PK::Member& m : state.jobs[t].seq) old.push_back(m.unit);
		for (size_t i = old.size(); i-- > 0;) Forget(t, old[i], true);
		state.jobs.erase(t);
	}
	const auto prev = state.jobOf.find(c);
	if (prev != state.jobOf.end() && prev->second != t) Drop(prev->second, c, "moved", false);
	// the job first, then the order: the engine may run the order inside the call (engine run L1946)
	PK::Job& job = state.jobs[t];
	if (job.Of(c) == nullptr) {
		PK::Member m;
		m.unit = c;
		if (const CUnit* u = Doors::Unit(c)) m.waits = PK::Member::KeepsOrders(keepOrders, !Doors::Queue(*u).empty(), walked);
		job.seq.push_back(m);
		state.jobOf[c] = t;
	}
	// a rider ordered aboard twice keeps its one pickup (DS-000178: a queued order is no longer dropped as a repeat)
	if (CUnit* u = Doors::Unit(t); u != nullptr && !(shift && PK::LoadStands(CargoOrders(*u), c))) Give(*u, CMD_PICKUP, {static_cast<float>(c)}, shift ? SHIFT_KEY : 0);
	Replan(t);
}

// UI-GAP-024 v6 R7: the transport of the ferry route on `marker` if it stands waiting at its wait spot (no orders, or only its
// own pickups and loads; not moving; beside the marker); else null. The lowest id wins, so the scan order does not matter
const CUnit* Pickup::WaitingFerry(int32_t marker, const CUnit& rider) const {
	const CUnit* best = nullptr;
	const Carry* carry = Carry::Find();
	for (const CUnit* t : unitHandler.GetActiveUnits()) {
		if (t == nullptr || t->team != rider.team || (best != nullptr && t->id >= best->id)) continue;
		if (Orders::FerryMarker(Doors::Now(), t->id) != marker) continue;
		if (!Orders::FerryBeside(Doors::Now(), t->id)) continue;
		// already collecting beside the marker: its pickup moves and speed do not send the next rider to the marker (case I)
		const auto job = state.jobs.find(t->id);
		if (job == state.jobs.end()) {
			const CCommandQueue& q = Doors::Queue(*t);
			if (!q.empty() && q.front().GetID() != CMD_PICKUP && q.front().GetID() != CMD_LOAD_UNITS) continue;
			// without pickup values its collecting is the engine's own load at the front of its queue (DS-000121)
			const bool collecting = KindOf(t) == nullptr && !q.empty() && q.front().GetID() == CMD_LOAD_UNITS;
			if (!collecting && t->speed.SqLength2D() > Square(Core::Rate::Speed30(FERRY_STILL))) continue;
		}   // still on its way (not yet off the ground, case H): not waiting
		// A full ferry leaves this rider at the marker for the next trip or another transport.
		if (!Fits(*t, rider)) continue;
		if (carry != nullptr) {
			std::vector<int32_t> standing, taken, left;
			Orders::FerryStanding(Doors::Now(), t->id, standing);   // MO11: those who came first keep their places
			// without pickup values there is no job: those on their way aboard are the ones with an order onto it (L22247: not counted,
			// so each later rider seemed to leave the first its place, and four of them took all four)
			std::vector<int32_t> pending = job != state.jobs.end() ? job->second.PendingBefore(rider.id) : carry->Boarding(t->id, rider.id);
			std::erase_if(pending, [](int32_t p) { const CUnit* x = Doors::Unit(p); return x == nullptr || x->GetTransporter() != nullptr; });
			const std::vector<int32_t> candidates = PK::BoardingOrder(pending, standing, rider.id);
			carry->SelectLoad(t->id, candidates, taken, left);
			if (taken.empty() || taken.back() != rider.id) continue;
			if (PK::StandsWithEarlier(standing, pending, taken, rider.id)) continue;   // MO11: not ahead of those the route has yet to call
		}
		best = t;
	}
	return best;
}

// ------------------------------------------------------------------ call-ins
namespace { bool factoryOrders = false; }
void KT1::PickupApi::FactoryOrders(bool on) { factoryOrders = on; }
namespace { bool exitOrders = false; }
void KT1::PickupApi::ExitOrders(bool on) { exitOrders = on; }

bool Pickup::Allow(int32_t id, int32_t team, int32_t cmd, const std::vector<float>& p, bool shift, bool internal, bool ferry) {
	if (giving) return true;
	const CUnit* u = Doors::Unit(id);
	if (u == nullptr) return true;
	internal = PK::OwnStep(internal, cmd == CMD_INSERT, p, INTERNAL_ORDER);
	if (!internal && !Keeps(cmd) && (!shift || cmd == CMD_REMOVE || cmd == CMD_STOP)) {
		// A replacement issued before the next frame also cancels the pending assist.
		std::erase_if(assistOrders, [id](const AssistOrder& a) { return a.unit == id; });
		// A player removing a load (or replacing the queue) is not a failed boarding.
		if (auto it = state.jobs.find(id); it != state.jobs.end())
			for (PK::Member& m : it->second.seq) m.CancelRetry();
	}
	if (const auto r = state.ferryRiders.find(id); r != state.ferryRiders.end()
	    && PK::EndsWait(r->second, u->GetTransporter() != nullptr, exitOrders, !internal && !Keeps(cmd) && (!shift || cmd == CMD_STOP || cmd == CMD_REMOVE))) {
		if (const auto riders = state.factoryRiders.find(r->second.factory); riders != state.factoryRiders.end()) std::erase(riders->second, id);
		state.ferryRiders.erase(r);
	}
	const CUnit* other = p.size() == 1 ? Doors::Unit(static_cast<int32_t>(p[0])) : nullptr;
	// Q-PORT11D-A (PARITY:faf-re CUnitGuardTask, the transport's guard of a stationary factory): an air transport's guard
	// of its team's factory is the order to ferry that factory's output; any other order of the player's ends it
	if (!internal && !Keeps(cmd) && (!shift || cmd == CMD_STOP || cmd == CMD_REMOVE)) state.factoryFerry.erase(id);
	if (cmd == CMD_GUARD && other != nullptr && other->id != id && other->team == team && KindOf(u) != nullptr
	    && u->unitDef->canfly && other->unitDef->IsFactoryUnit() && !other->unitDef->canmove) {
		state.factoryFerry[id] = PK::FactoryFerry{other->id, false};
		return true;
	}
	if (cmd == CMD_LOAD_UNITS && p.size() == 1 && KindOf(u) != nullptr && !ferry) {
		// Replan gives the rider a move before the engine gets to validate the load.
		if (other != nullptr && other->team != team) return true;
		if (other == nullptr || other->unitDef->canfly || other->GetTransporter() != nullptr || !Fits(*u, *other)) return true;
		Take(id, other->id, shift, shift);
		return false;
	}
	// UI-GAP-024 v4 R7: a land unit's load order onto a ferry marker is the order to use it: it walks to the marker and
	// waits there (a guard of it), and the route loads it once its transport has stopped (KT1OrdersFerry.cpp)
	if (cmd == CMD_LOAD_ONTO && p.size() == 1 && other != nullptr && !u->unitDef->canfly && other->team == team
	    && Orders::UseFerry(Doors::Now(), id, other->id)) {
		// UI-GAP-024 v6 R7 (case I): the transport already waits beside the marker: the unit walks straight to it
		const CUnit* waiting = shift ? nullptr : WaitingFerry(other->id, *u);
		if (waiting != nullptr && KindOf(waiting) == nullptr) {
			Give(*const_cast<CUnit*>(u), CMD_LOAD_ONTO, {static_cast<float>(waiting->id)});   // the engine's own boarding
			return false;
		}
		if (waiting != nullptr) {
			Take(waiting->id, id, state.jobs.count(waiting->id) > 0);
			return false;
		}
		Give(*const_cast<CUnit*>(u), CMD_GUARD, {static_cast<float>(other->id)}, shift ? SHIFT_KEY : 0);
		return false;
	}
	// port 13-029: a factory rallied onto a ferry beacon gives each new unit a guard of the marker; that guard joins the
	// route, as the original's factory ferry. Only the factory's copy: a player's guard of a marker is unchanged (UI-GAP-024)
	if (factoryOrders && cmd == CMD_GUARD && p.size() == 1 && other != nullptr && !u->unitDef->canfly && other->team == team
	    && Orders::IsFerryMarker(Doors::Now(), other->id)) {
		Orders::UseFerry(Doors::Now(), id, other->id);
		return true;
	}
	// port 11-079 (PARITY:faf-re CUnitGuardTask): an air transport's guard of a ferry beacon, or of a transport that runs
	// a ferry, is the order to run that ferry too
	if (cmd == CMD_GUARD && p.size() == 1 && other != nullptr) {
		CO::FerryJoinFacts jf;
		jf.airTransport = KindOf(u) != nullptr && u->unitDef->canfly;
		jf.sameTeam = other->team == team;
		jf.self = other->id == id;
		jf.targetMarker = jf.airTransport && Orders::IsFerryMarker(Doors::Now(), other->id);
		jf.targetFerrying = jf.airTransport && Orders::HasFerry(Doors::Now(), other->id);
		const CO::FerryJoin join = CO::FerryJoinOf(jf);
		const int marker = join == CO::FerryJoin::Marker ? other->id
		                 : join == CO::FerryJoin::Transport ? Orders::FerryMarker(Doors::Now(), other->id) : -1;
		if (marker >= 0 && Orders::JoinFerry(Doors::Now(), id, marker)) return false;
	}
	// port 11-101 (ORD-007 R5): a move to transports and land units together; the pass at the next frame pairs them
	if (cmd == CMD_MOVE && p.size() >= 3 && !internal && !ferry && u->GetTransporter() == nullptr) {
		AssistOrder a;
		a.unit = id;
		a.team = team;
		a.x = p[0];
		a.y = p[1];
		a.z = p[2];
		a.shift = shift;
		a.transport = KindOf(u) != nullptr && u->unitDef->canfly;
		assistOrders.push_back(a);
	}
	if (cmd == CMD_LOAD_ONTO && p.size() == 1) {               // R1: the cargo's own order
		const PK::LoadOntoFacts lf{other != nullptr, other != nullptr && other->team == team, u->unitDef->canfly, KindOf(other) != nullptr};
		if (!PK::TouchesFerry(lf)) return true;
		// Reserve also rejects a full hold. Falling through to the stock order here sent the rider walking anyway.
		// UI-GAP-024 v6: a queued load onto a ferrying transport waits behind its ferry order (R8): the unit keeps the order and
		// stands at it (OntoAtFront). A load that replaces the queue ends the route (R10)
		if (shift && Orders::FerryHolds(Doors::Now(), other->id, id) && HasLoadOnto(*u, other->id)) return false;   // it waits there already
		if (Orders::FerryLoadHeld(Doors::Now(), other->id, id, shift, Joined(other->id))) {
			if (Carry* c = Carry::Find(); c != nullptr && c->CommandBarred(*other, *u)) {
				c->NoteRefused(other->id, 1, true);   // DESIGN: one refused unit
				return false;
			}
			Joined(other->id).push_back(id);
			return true;
		}
		if (!PK::TakenAsPickup(lf)) {   // DS-000121: the route is settled; the engine's own order boards the unit
			// DS-000257: with or without pickup values the transport keeps a place for each unit ordered aboard
			Carry* c = Carry::Find();
			return c == nullptr || c->Reserve(other->id, c->Boarding(other->id, id), id);
		}
		// port 13-077: the units already ordered aboard hold their places; one past the room is refused, not sent
		const bool route = Orders::HasFerry(Doors::Now(), other->id);
		if (shift && !route) return Queue(*const_cast<CUnit*>(other), *u);
		if (shift && !Doors::Queue(*u).empty()) return false;   // one of the route's own riders: the route calls it when it has come
		// DESIGN: a rider there is no place for changes nothing, so an order nobody can follow leaves the earlier load alone
		const bool fresh = PK::EndsEarlierLoad(shift, route, Joined(other->id).empty());
		if (!TakePlace(*other, *u, fresh)) return false;
		Joined(other->id).push_back(id);
		Take(other->id, id, !fresh && state.jobs.count(other->id) > 0);
		return false;
	}
	const auto it = state.jobOf.find(id);
	if (it != state.jobOf.end()
	    && PK::LeavesLoad(u->GetTransporter() != nullptr, internal, Keeps(cmd), shift, cmd == CMD_STOP || cmd == CMD_REMOVE))
		Drop(it->second, id, "left", false);   // R5: the cargo got another task
	return true;
}

bool Pickup::Loading(int32_t t, int32_t c) {
	const auto it = state.jobs.find(t);
	return it != state.jobs.end() && it->second.Of(c) != nullptr;
}

PK::OntoFront PickupApi::OntoAtFront(int32_t c, int32_t t) {
	const Pickup* r = Pickup::Find();
	const CUnit* u = Doors::Unit(c);
	const CUnit* transport = Doors::Unit(t);
	if (r == nullptr || u == nullptr) return PK::OntoFront::Engine;
	if (u->GetTransporter() == nullptr && Orders::FerryHolds(Doors::Now(), t, c)) return PK::OntoFront::Stand;   // UI-GAP-024 v6 R8
	PK::OntoFrontFacts f;
	f.pickup = PK::TakenAsPickup({transport != nullptr, transport != nullptr && transport->team == u->team, u->unitDef->canfly, r->KindOf(transport) != nullptr});
	f.aboard = transport != nullptr && u->GetTransporter() == transport;
	const auto it = r->state.jobs.find(t);
	if (it != r->state.jobs.end())
		for (const PK::Member& m : it->second.seq) {
			if (m.unit != c) continue;
			f.listed = true;
			f.stands = m.waits || m.Travel() == PK::STAY;
		}
	return PK::AtFront(f);
}

bool PickupApi::HandedOver(int32_t t, int32_t c) {
	Pickup* r = Pickup::Find();
	if (r == nullptr) return false;
	const auto it = r->state.jobs.find(t);
	const PK::Member* m = it != r->state.jobs.end() ? it->second.Of(c) : nullptr;
	const PK::Kind* kind = r->KindOf(Doors::Unit(t));
	return m != nullptr && kind != nullptr && m->Boarding() && BoardDist(Doors::Unit(t), Doors::Unit(c), *m) <= std::max(kind->reach, kind->board);
}

std::vector<int32_t> PickupApi::BoardWith(int32_t t, int32_t c) {
	std::vector<int32_t> out;
	Pickup* r = Pickup::Find();
	if (r == nullptr || !HandedOver(t, c)) return out;
	for (const PK::Member& m : r->state.jobs[t].seq) if (m.unit != c && HandedOver(t, m.unit)) out.push_back(m.unit);
	return out;
}

std::vector<int32_t> PickupApi::PlacedBefore(int32_t t, int32_t c) {
	std::vector<int32_t> out;
	Pickup* r = Pickup::Find();
	if (r == nullptr) return out;
	const auto job = r->state.jobs.find(t);
	if (job == r->state.jobs.end()) return out;
	for (const int32_t id : job->second.Placed()) {
		if (id == c) break;
		const CUnit* u = Doors::Unit(id);
		if (u != nullptr && u->GetTransporter() == nullptr) out.push_back(id);
	}
	return out;
}

bool Pickup::Loaded(int32_t c, int32_t t) {
	const auto it = state.jobOf.find(c);
	if (it == state.jobOf.end() || it->second != t) return false;
	Forget(t, c, false);
	return true;
}

void Pickup::Destroyed(int32_t u, bool given) {
	std::erase_if(assistOrders, [u](const AssistOrder& a) { return a.unit == u; });
	state.LeaveFactoryFerry(u);
	if (!given) PK::ForgetFerryTarget(state.ferryRiders, u);
	const auto it = state.jobOf.find(u);
	if (it != state.jobOf.end()) Drop(it->second, u, given ? "left" : "destroyed", false);   // R5: the rest are loaded
	const auto job = state.jobs.find(u);
	if (job == state.jobs.end()) return;
	std::vector<int32_t> seq;
	for (const PK::Member& m : job->second.seq) seq.push_back(m.unit);
	for (size_t i = seq.size(); i-- > 0;) Forget(u, seq[i], true);
	state.jobs.erase(u);
}

// ------------------------------------------------------------------ the step
// the transport's goal: the pickup point while walkers come, else the first unit that stays; true: it is there
bool Pickup::Goal(CUnit& t, PK::Job& job, float reach, int32_t f) {
	bool has = false;
	float gx = 0, gz = 0;
	for (const PK::Member& m : job.seq) if (m.way == PK::WALK && !m.waits) { has = true; gx = job.px; gz = job.pz; break; }
	if (!has) {
		for (const PK::Member& m : job.seq) {
			const CUnit* c = Doors::Unit(m.unit);
			if (m.way == PK::STAY && !m.waits && c != nullptr) { has = true; gx = c->pos.x; gz = c->pos.z; break; }
		}
	}
	if (!has) return false;
	const float dx = t.pos.x - gx, dz = t.pos.z - gz;
	if (!job.hasGoal || std::fabs(job.gx - gx) > SAME || std::fabs(job.gz - gz) > SAME || f % state.values.second == 0) {
		job.hasGoal = true;
		job.gx = gx;
		job.gz = gz;
		Doors::Goal(t, gx, CGround::GetHeightReal(gx, gz), gz, reach * state.values.creepShare);
	}
	return dx * dx + dz * dz <= reach * reach;
}

void Pickup::Walk(CUnit& t, int32_t id, bool there, float d, float reach, int32_t f, bool& ended) {
	PK::Job& job = state.jobs[t.id];
	PK::Member& m = *job.Of(id);
	CUnit* c = Doors::Unit(id);
	if (c == nullptr) return;
	const bool walking = OurMoveFront(*c, m);
	if (f % state.values.second == 0 && Unreachable(*c, m.moving ? m.mx : job.px, m.moving ? m.mz : job.pz)) {
		Strand(t.id, id);
		ended = true;
		return;
	}
	if (walking || !there) return;                             // else arrived (or stopped): the last bit under T
	if (!m.creep || d < m.best - CLOSER * reach) {
		m.creep = true;
		m.best = d;
		m.bestAt = f;
	}
	const auto [ax, az] = PK::LiftPlace(t.pos.x, t.pos.z, Front(t), m);
	if (f % state.values.creepEvery == 0) Doors::Goal(*c, ax, CGround::GetHeightReal(ax, az), az, reach * state.values.creepShare);
	if (static_cast<float>(f - m.bestAt) < state.values.strandSteps) return;
	Strand(t.id, id);                                           // D2: stands without getting closer
	ended = true;
}

void Pickup::Step(int32_t id, int32_t f) {
	CUnit* t = Doors::Unit(id);
	const PK::Kind* kind = KindOf(t);
	if (kind == nullptr) return;
	const float reach = kind->reach;
	std::vector<int32_t> queued;
	const std::vector<std::pair<int32_t, Command>> q = Look(*t);
	for (const auto& [tag, o] : q) {
		int32_t cargo = 0;
		if (LoadOf(o, cargo)) queued.push_back(cargo);
	}
	std::vector<int32_t> seq;
	for (const PK::Member& m : state.jobs[id].seq) seq.push_back(m.unit);
	const float handReach = Orders::HasFerry(Doors::Now(), id) ? reach * FERRY_BOARD_REACH : reach;
	int32_t front = Doors::NO_UNIT;
	const bool sameJob = q.empty() || (LoadOf(q.front().second, front) && state.jobs[id].Of(front) != nullptr);
	bool retried = false;
	for (size_t i = seq.size(); i-- > 0;) {                     // the player removed it, or the queue was replaced
		const CUnit* c = Doors::Living(seq[i]);
		const auto mine = state.jobs.find(id);
		if (const PK::Member* m = mine != state.jobs.end() ? mine->second.Of(seq[i]) : nullptr; m != nullptr && m->Queued()) {
			// MO10: it waits for its command's turn. Dead, given away or ordered elsewhere it is no longer waited for
			const bool stays = c != nullptr && c->team == t->team && HasLoadOnto(*c, id);
			if (!stays) Drop(id, seq[i], c == nullptr ? "destroyed" : "left", false);
			else if (std::find(queued.begin(), queued.end(), seq[i]) == queued.end()) Forget(id, seq[i], false);
			continue;
		}
		if (c == nullptr) Forget(id, seq[i], true);
		else if (c->GetTransporter() != nullptr && c->GetTransporter() != t) Drop(id, seq[i], "taken", false);
		else if (std::find(queued.begin(), queued.end(), seq[i]) == queued.end()) {
			const auto job = state.jobs.find(id);
			PK::Member* m = job == state.jobs.end() ? nullptr : job->second.Of(seq[i]);
			const bool eligible = c->GetTransporter() == nullptr && c->team == t->team && !c->beingBuilt && Fits(*t, *c);
			if (m != nullptr && m->Retry(sameJob, eligible, BoardDist(t, c, *m), std::max(handReach, kind->board))) {
				Give(*t, CMD_INSERT, {0.0f, static_cast<float>(CMD_LOAD_UNITS), 0.0f, static_cast<float>(seq[i])}, ALT_KEY);
				retried = true;
			} else Forget(id, seq[i], true);
		}
	}
	if (retried || state.jobs.count(id) == 0) return;   // a new order invalidates the queue snapshot
	if (state.jobs[id].seq.empty()) {
		EndIfEmpty(id);
		return;
	}
	for (PK::Member& m : state.jobs[id].seq) {   // DS-000091: a Shift-loaded unit sets out when its own orders are done
		const CUnit* c = Doors::Unit(m.unit);
		if (c == nullptr || !m.OrdersDone(Doors::Queue(*c).empty())) continue;
		Replan(id);
		return;   // its order may have changed the job
	}
	if (!q.empty() && q.front().second.GetID() == CMD_PICKUP && StartQueued(id, front)) return;
	if (q.empty() || q.front().second.GetID() != CMD_PICKUP) {   // a handed-over load runs in the engine
		if (q.empty() || !Orders::HasFerry(Doors::Now(), id)) return;
		// case H: while a ferry loads, the riders still walking keep coming in
		// (only the creep goal: no strand check here, so a rider waiting its turn never ends the job or the route)
		if (f % state.values.creepEvery != 0) return;
		for (const PK::Member& m : state.jobs[id].seq) {
			CUnit* c = Doors::Unit(m.unit);
			// A queued handoff changes the retry phase, not how the rider approaches the ferry.
			if (m.waits || m.Travel() != PK::WALK || c == nullptr || c->GetTransporter() != nullptr || OurMoveFront(*c, m)) continue;
			const auto [ax, az] = PK::LiftPlace(t->pos.x, t->pos.z, Front(*t), m);
			Doors::Goal(*c, ax, CGround::GetHeightReal(ax, az), az, reach * state.values.creepShare);
		}
		return;
	}
	const bool there = Goal(*t, state.jobs[id], reach, f);
	const bool ready = there || (Orders::HasFerry(Doors::Now(), id) && t->speed.SqLength2D() <= Square(Core::Rate::Speed30(FERRY_STILL)));
	seq.clear();
	for (const PK::Member& m : state.jobs[id].seq) seq.push_back(m.unit);
	// R3: below the transport, hand over; UI-GAP-024 v6 R7: every unit there in the same step, in job order, so the
	// loads run back to back instead of one per walk-and-return
	float handed = 0;
	std::vector<int32_t> handedNow;
	for (const int32_t c : seq) {
		const float d = Dist(t, Doors::Unit(c));
		const auto job = state.jobs.find(id);
		PK::Member* m = job == state.jobs.end() ? nullptr : job->second.Of(c);
		if (m == nullptr || m->waits) continue;
		if (!PK::MayHandOver(m->way == PK::WALK, ready)) continue;
		if (d > handReach && !kind->Boards(BoardDist(t, Doors::Unit(c), *m), ready)) continue;
		for (const auto& [tag, o] : Look(*t, true)) {
			if (o.GetID() != CMD_PICKUP || o.GetNumParams() != 1 || static_cast<int32_t>(o.GetParam(0)) != c) continue;
			m->HandedOver();
			attachDist[c] = d;
			handedNow.push_back(c);
			Give(*t, CMD_REMOVE, {static_cast<float>(tag)});
			Give(*t, CMD_INSERT, {handed, static_cast<float>(CMD_LOAD_UNITS), 0.0f, static_cast<float>(c)}, ALT_KEY);
			handed += 1;
			break;
		}
	}
	// a ferry keeps the riders not yet handed over walking in, so the last one is not left creeping (case H)
	if (handed > 0 && !Orders::HasFerry(Doors::Now(), id)) return;
	for (const int32_t c : seq) {
		const PK::Member* m = state.jobs[id].Of(c);
		if (m == nullptr || m->waits || m->way != PK::WALK || std::find(handedNow.begin(), handedNow.end(), c) != handedNow.end()) continue;
		const float d = BoardDist(t, Doors::Unit(c), *m);
		bool ended = false;
		Walk(*t, c, there, d, reach, f, ended);
		if (ended) return;
	}
}

// port 11-101 (ORD-007 R5; PARITY:faf-re AssistMove / CallTransport): the moves given since the last frame, grouped by
// team, goal and queueing (one player order). A group with transports and land units: the transports pick the land units
// up (PairAssist) and unload them at the goal. A land unit no transport takes keeps walking.
void Pickup::Assist() {
	if (assistOrders.empty()) return;
	std::vector<AssistOrder> orders;
	orders.swap(assistOrders);
	std::vector<bool> done(orders.size(), false);
	for (size_t i = 0; i < orders.size(); ++i) {
		if (done[i]) continue;
		const AssistOrder& g = orders[i];
		std::vector<PK::AssistCarrier> carriers;
		std::vector<int32_t> land;
		for (size_t j = i; j < orders.size(); ++j) {
			const AssistOrder& o = orders[j];
			if (o.team != g.team || o.shift != g.shift || o.x != g.x || o.z != g.z) continue;
			done[j] = true;
			const CUnit* u = Doors::Living(o.unit);
			if (u == nullptr || u->team != g.team || u->GetTransporter() != nullptr) continue;
			if (o.transport) {
				carriers.push_back({o.unit, std::max(0, u->unitDef->transportCapacity)});
			} else if (!u->unitDef->canfly) {
				land.push_back(o.unit);
			}
		}
		if (carriers.empty() || land.empty()) continue;
		const Carry* carry = Carry::Find();
		if (carry == nullptr) continue;
		std::map<int32_t, Core::Cargo::Transport> plans;
		const auto pairs = PK::PairAssist(carriers, land, [&](int32_t t, int32_t c) {
			const CUnit* tu = Doors::Unit(t);
			const CUnit* cu = Doors::Unit(c);
			if (tu == nullptr || cu == nullptr || cu->GetTransporter() != nullptr || carry->CommandBarred(*tu, *cu)) return false;
			auto [it, fresh] = plans.try_emplace(t);
			if (fresh) it->second = carry->View(*tu);
			return Core::Cargo::TakePlace(it->second, carry->state.Of(cu->unitDef->id).size, carry->state.room);
		});
		std::vector<int32_t> used;
		for (const auto& [t, c] : pairs) {
			const bool first = std::find(used.begin(), used.end(), t) == used.end();
			if (first) used.push_back(t);
			Take(t, c, first ? g.shift : true);
		}
		for (const int32_t t : used) {
			if (CUnit* tu = Doors::Unit(t))
				Give(*tu, CMD_UNLOAD_UNITS, {g.x, g.y, g.z, PK::ASSIST_UNLOAD_RADIUS}, SHIFT_KEY);
		}
	}
}

void KT1::PickupApi::FromFactory(int32_t unit, int32_t factory) {
	if (Pickup* r = Pickup::Find()) r->FromFactory(unit, factory);
}
void Pickup::FromFactory(int32_t unit, int32_t factory) {
	bool ferried = false;
	for (const auto& [t, ff] : state.factoryFerry) ferried = ferried || ff.factory == factory;
	const CUnit* c = Doors::Unit(unit);
	if (!ferried || c == nullptr || c->unitDef->canfly) return;   // PARITY:faf-re CUnitFerryTask FilterTransportableUnits: land units
	state.factoryRiders[factory].push_back(unit);
}

namespace {
// its guard of the factory still waits behind other orders: it does not ferry yet
bool GuardQueued(const CUnit& t, int32_t factory) {
	return CO::FindFerryGuard(Doors::Queue(t), [factory](const Command& command) {
		return command.GetID() == CMD_GUARD && command.GetNumParams() == 1 && command.GetParam(0) == static_cast<float>(factory);
	}, [](const Command& command) { return command.IsInternalOrder(); }) == CO::FerryGuard::Queued;
}
}

bool PickupApi::Ferried(int32_t factory, int32_t unit) {
	const Pickup* r = Pickup::Find();
	const CUnit* c = Doors::Unit(unit);
	return r != nullptr && c != nullptr && r->Ferried(factory, *c);
}
bool PickupApi::WaitForFerry(int32_t unit, int32_t factory, const std::vector<Core::Rally::KeptOrder>& rally) {
	Pickup* r = Pickup::Find();
	return r != nullptr && r->WaitForFerry(unit, factory, rally);
}
// a full transport counts, and one on its trip: it comes back for the unit
bool Pickup::Ferried(int32_t factory, const CUnit& c) const {
	if (c.unitDef->canfly) return false;
	const Carry* carry = Carry::Find();
	for (const auto& [id, ff] : state.factoryFerry) {
		const CUnit* t = Doors::Living(id);
		if (ff.factory != factory || t == nullptr || t->team != c.team || (!ff.onTrip && GuardQueued(*t, factory))) continue;
		if (carry == nullptr) return true;
		if (carry->CommandBarred(*t, c)) continue;
		Core::Cargo::Transport empty = carry->View(*t);
		empty.aboard.clear();
		empty.carriesCommand = false;
		if (Core::Cargo::TakePlace(empty, carry->state.Of(c.unitDef->id).size, carry->state.room)) return true;
	}
	return false;
}
bool Pickup::WaitForFerry(int32_t unit, int32_t factory, const std::vector<Core::Rally::KeptOrder>& rally) {
	const CUnit* c = Doors::Unit(unit);
	const auto riders = state.factoryRiders.find(factory);
	if (c == nullptr || riders == state.factoryRiders.end() || std::find(riders->second.begin(), riders->second.end(), unit) == riders->second.end()) return false;
	if (!Ferried(factory, *c)) return false;
	state.ferryRiders[unit] = PK::MakeFerryRider(factory, rally, CMD_MOVE);
	return true;
}

bool Pickup::HoldAdded(int32_t unit, const Command& c, const std::vector<float>& params) {
	const int32_t cmd = c.GetID();
	if (giving || c.IsInternalOrder() || (c.GetOpts() & SHIFT_KEY) == 0 || Keeps(cmd) || cmd == CMD_STOP || cmd == CMD_REMOVE || cmd == CMD_INSERT) return false;
	if (const auto t = state.jobOf.find(unit); t != state.jobOf.end() && cmd != CMD_LOAD_ONTO && !exitOrders
	    && Orders::KeepForRide(Doors::Now(), t->second, unit, cmd, c.GetOpts(), params)) return true;
	return PK::AddBehindWait(state.ferryRiders, unit, exitOrders, {cmd, c.GetOpts(), params});
}

void Pickup::FerryRidersStep() {
	std::vector<std::pair<int32_t, PK::FerryRider>> due;
	for (auto it = state.ferryRiders.begin(); it != state.ferryRiders.end();) {
		const CUnit* u = Doors::Living(it->first);
		PK::RiderFacts facts;
		facts.carried = u != nullptr && u->GetTransporter() != nullptr;
		facts.loading = state.jobOf.count(it->first) > 0;
		const CUnit* fac = Doors::Living(it->second.factory);
		facts.factory = u != nullptr && fac != nullptr && fac->team == u->team;
		facts.walking = u != nullptr && (u->UsingScriptMoveType() || !Doors::Queue(*u).empty());
		if (u != nullptr && !PK::RiderReleased(it->second, facts)) { ++it; continue; }
		if (u != nullptr) due.emplace_back(it->first, std::move(it->second));
		it = state.ferryRiders.erase(it);
	}
	for (const auto& [unit, r] : due) {   // last: a guard may join a ferry here
		RallyApi::GiveKept(unit, r.rest);
		for (const PK::AddedOrder& o : r.added)
			if (CUnit* u = Doors::Living(unit)) Doors::RallyOrder(*u, o.cmd, o.params, o.options);   // as the player whose order it is
	}
}

namespace {
bool RiderGoal(const PK::State& state, const CUnit& c, float& x, float& z) {   // of what it was kept back from, else the last point of its own orders
	if (const auto r = state.ferryRiders.find(c.id); r != state.ferryRiders.end()) return r->second.Goal(x, z);
	const CCommandQueue& q = Doors::Queue(c);
	for (size_t i = q.size(); i-- > 0;) {
		const Command& o = q.at(i);
		if (o.GetNumParams() >= 3 && (o.GetID() == CMD_MOVE || o.GetID() == CMD_FIGHT || o.GetID() == CMD_PATROL)) {
			x = o.GetParam(0);   // DESIGN: x, y, z
			z = o.GetParam(2);
			return true;
		}
	}
	return false;
}
}

void Pickup::FactoryFerries() {
	std::vector<int32_t> keys;
	for (const auto& [t, ff] : state.factoryFerry) keys.push_back(t);
	for (const int32_t id : keys) {
		PK::FactoryFerry& ff = state.factoryFerry[id];
		CUnit* t = Doors::Unit(id);
		const CUnit* fac = Doors::Unit(ff.factory);
		if (t == nullptr || fac == nullptr || fac->team != t->team) { state.factoryFerry.erase(id); continue; }
		std::vector<int32_t>& riders = state.factoryRiders[ff.factory];
		riders.erase(std::remove_if(riders.begin(), riders.end(), [t](int32_t c) {
			const CUnit* u = Doors::Unit(c);
			return u == nullptr || u->team != t->team || u->GetTransporter() != nullptr;
		}), riders.end());
		const CCommandQueue& q = Doors::Queue(*t);
		if (!ff.onTrip && GuardQueued(*t, ff.factory)) continue;
		const CCommandQueue& fq = fac->commandAI->commandQue;   // the build queue (Doors::Queue gives a factory's rally orders)
		PK::FerryFacts facts;
		facts.onTrip = ff.onTrip;
		facts.pickingUp = state.jobs.count(id) > 0;
		facts.guarding = !q.empty() && q.front().GetID() == CMD_GUARD && q.front().GetNumParams() == 1
		                 && static_cast<int32_t>(q.front().GetParam(0)) == ff.factory;
		facts.loaded = static_cast<int32_t>(t->transportedUnits.size());
		facts.room = std::max(0, t->unitDef->transportCapacity - facts.loaded);
		if (const Carry* carry = Carry::Find(); carry != nullptr && carry->Full(*t)) facts.room = 0;
		int32_t next = -1;
		for (const int32_t c : riders) {
			if (const CUnit* cu = Doors::Unit(c); cu != nullptr && Fits(*t, *cu)) { ++facts.waiting; if (next < 0) next = c; }
		}
		facts.factoryBuilding = !fq.empty() && fq.front().GetID() < 0;   // engine: a build order's id is minus the def id
		switch (PK::NextFerryStep(facts)) {
			case PK::FerryStep::Load:
				riders.erase(std::remove(riders.begin(), riders.end(), next), riders.end());
				state.factoryFerry[id].onTrip = false;
				if (const auto r = state.ferryRiders.find(next); r != state.ferryRiders.end()) r->second.called = true;
				Take(id, next, false);
				break;
			case PK::FerryStep::Go: {
				std::vector<std::pair<float, float>> goals;
				for (const CUnit::TransportedUnit& tu : t->transportedUnits) {
					float x = 0, z = 0;
					if (tu.unit != nullptr && RiderGoal(state, *tu.unit, x, z)) goals.emplace_back(x, z);
				}
				float gx = 0, gz = 0;
				if (!PK::MeanGoal(goals, gx, gz)) { gx = fac->pos.x; gz = fac->pos.z; }   // no goal: set down by the factory
				Give(*t, CMD_UNLOAD_UNITS, {gx, CGround::GetHeightReal(gx, gz), gz, PK::ASSIST_UNLOAD_RADIUS});
				Give(*t, CMD_GUARD, {static_cast<float>(ff.factory)}, SHIFT_KEY);
				state.factoryFerry[id].onTrip = true;
				break;
			}
			case PK::FerryStep::Back:
				state.factoryFerry[id].onTrip = false;
				break;
			case PK::FerryStep::Wait:
				if (!facts.onTrip && !facts.pickingUp && !facts.guarding && facts.loaded == 0 && q.empty())
					Give(*t, CMD_GUARD, {static_cast<float>(ff.factory)});   // a rider died before its pickup: guard again
				break;
		}
	}
	for (auto it = state.factoryRiders.begin(); it != state.factoryRiders.end();) {
		bool ferried = false;
		for (const auto& [t, ff] : state.factoryFerry) ferried = ferried || ff.factory == it->first;
		// no ferry any more: only those kept waiting for one stay, and the next transport to guard the factory finds them
		if (!ferried) std::erase_if(it->second, [this](int32_t c) { return state.ferryRiders.count(c) == 0; });
		it = (ferried || !it->second.empty()) ? std::next(it) : state.factoryRiders.erase(it);
	}
}

void Pickup::Frame(int32_t f) {
	Assist();
	FerryRidersStep();
	FactoryFerries();
	std::vector<int32_t> keys;
	for (const auto& [t, job] : state.jobs) keys.push_back(t);
	for (const int32_t t : keys) {
		if (state.jobs.count(t) == 0) continue;
		if (Doors::Unit(t) != nullptr) Step(t, f);
		else state.jobs.erase(t);
	}
}

// ORDER: 4795, after Carry (4760), whose room it asks
KT1_REGISTER_SYSTEM(Pickup, 4795, Pickup)

} // namespace KT1

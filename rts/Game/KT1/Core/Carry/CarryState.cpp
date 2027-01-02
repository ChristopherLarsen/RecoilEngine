/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: CarryState.h, as spc_cargo.lua and spc_staging.lua have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Carry/CarryState.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Carry {

namespace {
void Remove(std::vector<int32_t>& list, int32_t id) {   // the first, as the Lua's loop with a break
	const auto it = std::find(list.begin(), list.end(), id);
	if (it != list.end()) list.erase(it);
}
}

const Def& State::Of(int32_t def) const {
	static const Def& NONE = *new Def();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

int32_t State::StoredCount(int32_t carrier) const {
	const auto it = stored.find(carrier);
	return it == stored.end() ? 0 : static_cast<int32_t>(it->second.size());
}

std::vector<int32_t> State::HiddenUnits() const {
	std::vector<int32_t> out;
	for (const auto& [carrier, aircraft] : stored) out.insert(out.end(), aircraft.begin(), aircraft.end());
	return out;
}

bool State::Hidden(int32_t unit) const {
	const auto at = carrierOf.find(unit);
	const auto list = at == carrierOf.end() ? stored.end() : stored.find(at->second);
	return list != stored.end() && std::find(list->second.begin(), list->second.end(), unit) != list->second.end();
}

float State::FreePlaces(int32_t carrier, int32_t carrierDef) const {
	return Of(carrierDef).storage.value_or(0.0f) - static_cast<float>(StoredCount(carrier));
}

float State::UnreservedPlaces(int32_t carrier, int32_t carrierDef) const {
	const auto it = pending.find(carrier);
	const float inbound = it == pending.end() ? 0.0f : static_cast<float>(it->second.size());
	return std::max(0.0f, FreePlaces(carrier, carrierDef) - inbound);
}

int32_t State::Destination(int32_t aircraft) const {
	if (const auto at = padOf.find(aircraft); at != padOf.end()) return at->second;
	if (const auto at = carrierOf.find(aircraft); at != carrierOf.end()) return at->second;
	for (const auto& [carrier, list] : pending)
		if (std::find(list.begin(), list.end(), aircraft) != list.end()) return carrier;
	for (const auto& [pad, list] : waiting)
		if (std::find(list.begin(), list.end(), aircraft) != list.end()) return pad;
	if (const auto at = landing.find(aircraft); at != landing.end()) return at->second;   // a Dock that names no pad keeps its landing
	return -1;
}

bool State::Redirected(int32_t aircraft, int32_t platform) const {
	const auto it = landing.find(aircraft);
	return it != landing.end() && it->second != platform;
}

bool State::Inbound(int32_t carrier, int32_t aircraft) const {
	const auto it = pending.find(carrier);
	return it != pending.end() && std::find(it->second.begin(), it->second.end(), aircraft) != it->second.end();
}

// One approach per aircraft. Repeated fallbacks must not reset the landing timer.
bool State::QueueArrival(int32_t platform, int32_t aircraft, bool carrier, bool dock) {
	if (platform == aircraft || carrierOf.count(aircraft) || padOf.count(aircraft)) return false;
	auto& queues = carrier ? pending : waiting;
	const auto it = queues.find(platform);
	const bool queued = it != queues.end() && std::find(it->second.begin(), it->second.end(), aircraft) != it->second.end();
	if (!queued) {
		CancelArrival(aircraft);
		queues[platform].push_back(aircraft);
	}
	if (carrier && dock) dockOrdered.insert(aircraft);
	else dockOrdered.erase(aircraft);
	return !queued;
}

void State::NoteLoad(int32_t carrier, int32_t aircraft, bool queued, bool hasOrders) {
	if (queued && hasOrders && Destination(aircraft) == carrier) loadWaits.insert(aircraft);
	else loadWaits.erase(aircraft);
}

bool State::HoldsLoad(int32_t aircraft, bool hasOrders) {
	if (loadWaits.count(aircraft) == 0) return false;
	if (hasOrders) return true;
	loadWaits.erase(aircraft);
	return false;
}

void State::CancelArrival(int32_t aircraft) {
	loadWaits.erase(aircraft);
	for (auto it = waiting.begin(); it != waiting.end();) {
		std::erase(it->second, aircraft);
		if (it->second.empty()) it = waiting.erase(it);
		else ++it;
	}
	for (auto it = pending.begin(); it != pending.end();) {
		std::erase(it->second, aircraft);
		if (it->second.empty()) it = pending.erase(it);
		else ++it;
	}
	if (!carrierOf.count(aircraft)) dockOrdered.erase(aircraft);
}

float State::Bank(int32_t a, float share) {
	float& b = repairBank[a];
	b += share;
	if (b < 1.0f - 1e-4f) return 0.0f;
	b = std::max(0.0f, b - 1.0f);
	if (b < 1e-4f) repairBank.erase(a);
	return 1.0f;
}

void State::CancelRepair(int32_t aircraft) {
	repairBank.erase(aircraft);
	repairDue.erase(aircraft);
	extraDue.erase(aircraft);
	if (repPend.erase(aircraft) != 0)
		std::erase_if(asks, [aircraft](const auto& a) { return a.second.unit == aircraft; });
}

void State::QueueLaunch(int32_t carrier, const LaunchRequest& request, bool shift, int32_t frame) {
	auto [it, fresh] = launching.try_emplace(carrier);
	Launching& launch = it->second;
	if (fresh || !shift) {
		if (fresh) launch.next = frame;   // replacement retains any remaining deck cooldown
		static_cast<LaunchRequest&>(launch) = request;
		launch.queued.clear();
		return;
	}
	// A launch-all already covers every remaining aircraft. Never queue the same rider twice.
	if (launch.aircraft < 0 || launch.aircraft == request.aircraft) return;
	for (const auto& pending : launch.queued)
		if (pending.aircraft < 0 || pending.aircraft == request.aircraft) return;
	launch.queued.push_back(request);
}

// SPC-015 v11: the front aircraft leaves the deck, and with one still stored the next launch is due a def's interval later
int32_t State::LaunchFront(int32_t carrier, int32_t frame, float interval, int32_t stepsPerSecond) {
	const auto it = launching.find(carrier);
	if (it == launching.end() || frame < it->second.next) return -1;
	const auto list = stored.find(carrier);
	if (list == stored.end() || list->second.empty()) {
		launching.erase(it);
		return -1;
	}
	if (it->second.aircraft >= 0) {
		// A stale selection never falls back to launching the next aircraft.
		const int32_t aircraft = it->second.aircraft;
		const auto at = carrierOf.find(aircraft);
		const bool aboard = at != carrierOf.end() && at->second == carrier
			&& std::find(list->second.begin(), list->second.end(), aircraft) != list->second.end();
		if (aboard) Undock(carrier, aircraft);
		if (!StoredCount(carrier) || !it->second.Advance()) launching.erase(it);
		else if (aboard) it->second.next = frame + FramesOf(interval, stepsPerSecond);
		return aboard ? aircraft : -1;
	}
	const int32_t aircraft = list->second.front();
	CancelRepair(aircraft);
	list->second.erase(list->second.begin());
	carrierOf.erase(aircraft);
	dockOrdered.erase(aircraft);
	if (list->second.empty()) {
		stored.erase(list);
		launching.erase(carrier);
	} else {
		it->second.next = frame + FramesOf(interval, stepsPerSecond);
	}
	return aircraft;
}

std::vector<int32_t> State::Aboard(int32_t transport) const {
	std::vector<int32_t> out;
	const auto it = loadSeq.find(transport);
	if (it == loadSeq.end()) return out;
	for (const int32_t c : it->second) {
		const auto a = alloc.find(c);
		if (a != alloc.end()) out.push_back(a->second);
	}
	return out;
}

bool State::WaitsAt(int32_t pad, int32_t unit) const {
	const auto it = waiting.find(pad);
	return it != waiting.end() && std::find(it->second.begin(), it->second.end(), unit) != it->second.end();
}

void State::LeaveQueue(int32_t pad, int32_t unit) {
	const auto it = waiting.find(pad);
	if (it != waiting.end()) std::erase(it->second, unit);
}

void State::BeginLanding(int32_t pad, int32_t aircraft) {
	CancelArrival(aircraft);
	occupants[pad].push_back(aircraft);
	slotOf[aircraft] = FreeSlot(pad, aircraft);
	landing[aircraft] = pad;
}

int32_t State::FreeSlot(int32_t pad, int32_t aircraft) const {
	std::set<int32_t> taken;
	const auto it = occupants.find(pad);
	if (it != occupants.end()) {
		for (const int32_t x : it->second) {
			const auto s = slotOf.find(x);
			if (x != aircraft && s != slotOf.end()) taken.insert(s->second);
		}
	}
	int32_t k = 1;
	while (taken.count(k) != 0) ++k;
	return k;
}

void State::DropStored(int32_t carrier, int32_t aircraft) {
	const auto it = stored.find(carrier);
	if (it != stored.end()) Remove(it->second, aircraft);
}

// 11-046: the waiting list is gone without a store (carrier destroyed, unload ordered, no room); an aircraft
// still stored elsewhere keeps the marker its dock stands on
void State::DropPending(int32_t carrier) {
	const auto it = pending.find(carrier);
	if (it == pending.end()) return;
	for (const int32_t a : it->second) {
		loadWaits.erase(a);
		if (carrierOf.count(a) == 0) dockOrdered.erase(a);
	}
	pending.erase(it);
}

// 11-046: the aircraft leaves every book a docked carrier aircraft can be in; the empty list goes too
void State::Undock(int32_t carrier, int32_t aircraft) {
	const auto at = carrierOf.find(aircraft);
	if (at == carrierOf.end() || at->second != carrier) return;
	CancelRepair(aircraft);
	const auto it = stored.find(carrier);
	if (it != stored.end()) {
		Remove(it->second, aircraft);
		if (it->second.empty()) stored.erase(it);
	}
	carrierOf.erase(aircraft);
	dockOrdered.erase(aircraft);
}

void State::DropOccupant(int32_t pad, int32_t aircraft) {
	const auto it = occupants.find(pad);
	if (it != occupants.end()) Remove(it->second, aircraft);
}

void State::ForgetCargo(int32_t u) {
	CancelArrival(u);
	CancelRepair(u);
	runStart.erase(u);
	runCount.erase(u);
	firstDue.erase(u);
	refused.erase(u);
	DropPending(u);   // 11-046: a destroyed carrier's inbound aircraft leave their markers with its list
	nextNaval.erase(u);
	unloading.erase(u);
	loadSeq.erase(u);
	lastRelease.erase(u);
	launching.erase(u);
	alloc.erase(u);
	notes.erase(u);
	speedBase.erase(u);
	cargoFactor.erase(u);
	airPhase.erase(u);
	dockOrdered.erase(u);
	const auto c = carrierOf.find(u);
	if (c != carrierOf.end()) {
		const int32_t carrier = c->second;
		carrierOf.erase(c);
		DropStored(carrier, u);
		if (const auto launch = launching.find(carrier); launch != launching.end()) {
			std::erase_if(launch->second.queued, [u](const LaunchRequest& l) { return l.aircraft == u; });
			if (launch->second.aircraft == u && !launch->second.Advance()) launching.erase(launch);
		}
	}
	const auto s = stored.find(u);   // a destroyed carrier's docked aircraft leave the marker and their carrier behind with its list
	if (s != stored.end()) {
		for (const int32_t a : s->second) {
			CancelRepair(a);
			dockOrdered.erase(a);
			carrierOf.erase(a);
		}
		stored.erase(s);
	}
}

// SPC-012 R5/R9: damage during refuelling starts another repair, without a second attachment charge.
void State::CheckPadRepair(int32_t aircraft, float health, float maxHealth) {
	if (health < maxHealth - EPS_HEALTH && padOf.count(aircraft)) repairDue.insert(aircraft);
}

float State::RepairPart(int32_t a, float health, float maxHealth, float perFrame) const {
	const auto it = repPend.find(a);
	const float left = maxHealth - health - (it == repPend.end() ? 0.0f : it->second);
	if (left <= EPS_HEALTH || perFrame <= 0) return 0;
	return std::min(1.0f, left / perFrame);
}

void State::Asked(int32_t a, float amount) {
	const auto it = repPend.find(a);
	repPend[a] = (it == repPend.end() ? 0.0f : it->second) + amount;
}

void State::Settled(const Ask& ask, int32_t stepsPerSecond) {
	const auto it = repPend.find(ask.unit);
	if (it == repPend.end()) return;
	const float v = it->second - ask.rate * ask.part / static_cast<float>(stepsPerSecond);
	if (v > EPS_PEND) it->second = v;
	else repPend.erase(it);
}

// MOV-015 v5 (AirUnit.lua OnMotionVertEventChange): entering the descent stops the ambient loop; touchdown (any entry to
// Landed) takes the landed share and the ground volume; leaving the ground (any step out of Landed) restores whole vision
// and, where the def has a flying sphere, that sphere. An aborted descent (Landing back to Flying) restores nothing.
AirEdge State::AirStep(int32_t u, int32_t def, AirPhase now) {
	const auto it = airPhase.find(u);
	if (it == airPhase.end()) {
		airPhase[u] = now;
		// A factory launch or a direct spawn can already be airborne on the
		// first poll, with the unit definition's ground volume still installed.
		const auto sphere = Of(def).airSphere;
		if (now != AirPhase::Landed && sphere && *sphere > 0)
			return {AirAction::TakeOff, sphere, 1.0f};
		return {};
	}
	const AirPhase was = it->second;
	if (was == now) return {};
	it->second = now;
	if (was == AirPhase::Landed) return {AirAction::TakeOff, Of(def).airSphere, 1.0f};
	if (now == AirPhase::Landed) return {AirAction::Land, std::nullopt, LANDED_VISION};
	if (now == AirPhase::Landing && (was == AirPhase::Flying || was == AirPhase::TakeOff)) return {AirAction::StopLoop, std::nullopt, 1.0f};
	return {};
}

bool Before(const Waiting& a, const Waiting& b) {
	if (a.band != b.band) return a.band < b.band;
	if (a.health != b.health) return a.health < b.health;
	if (a.fuel != b.fuel) return a.fuel < b.fuel;
	return a.unit < b.unit;
}

float SpacingAt(const std::vector<float>& sp, int32_t k) {
	const int32_t n = static_cast<int32_t>(sp.size());
	if (k <= n) return sp[static_cast<size_t>(k - 1)];
	const float gap = n > 1 ? sp.back() - sp[static_cast<size_t>(n - 2)] : 0.0f;   // DESIGN: the list's last gap again
	return sp.back() + static_cast<float>(k - n) * gap;
}

float LoadTimeAt(const std::vector<float>& lt, float d) {
	constexpr float NEAR = 10, SPAN = 20;   // DESIGN: the pack's two points, map units (spc_cargo.lua LoadTimeAt)
	if (d <= NEAR) return lt[0];
	return lt[0] + (d - NEAR) * (lt[1] - lt[0]) / SPAN;
}

int32_t FramesOf(float seconds, int32_t sps) { return static_cast<int32_t>(std::floor(seconds * static_cast<float>(sps) + 0.5f)); }   // DESIGN: rounds as the Lua

float TransportSpeedFactor(float maxSpeed, float sumReduction, float capFraction) {
	if (maxSpeed <= 0) return 1.0f;
	const float capped = std::min(std::max(sumReduction, 0.0f), std::max(capFraction, 0.0f) * maxSpeed);
	return std::max(0.0f, 1.0f - capped / maxSpeed);
}

bool HoverInsteadOfLand(float hoverHeight, bool loading, int32_t loaded) {
	return hoverHeight > 0.0f && (loading || loaded > 0);
}

float IdleTargetHeight(float height, float hoverHeight) { return std::max(height, hoverHeight); }

bool ReadyToUndock(float fuelRatio, float health, float maxHealth) {
	return fuelRatio > UNDOCK_FUEL && health >= maxHealth;
}

bool PlatformFree(size_t queued, bool submerged, bool scan) {
	return queued == 0 && !(scan && submerged);
}

bool BreaksOffToPad(DockFront front, bool patrolQueued, bool internal, bool guardNext) {
	if (front == DockFront::Move) return internal && guardNext;
	if (front == DockFront::Guard) return true;
	return (front == DockFront::Patrol || (front == DockFront::Fight && internal)) && patrolQueued;
}

void PadChoice::Consider(PadSearch search, float scan, int32_t id, float range, bool room) {
	if (search != PadSearch::DockOrder && range > scan) return;   // low fuel too: one search for both (Unit.cpp:14690-14788)
	if (search != PadSearch::DockOrder && !room) return;
	if (unit >= 0) {
		if (available != room) {
			if (!room) return;
		} else if (search != PadSearch::DockOrder && range <= scan && distance <= scan) {
			// 13-003: retain the lowest-id local platform for automatic service.
			if (id >= unit) return;
		} else if (range > distance || (range == distance && id >= unit)) {
			return;   // R2: nearest available, then nearest busy. R8: nearest free beyond the scan.
		}
	}
	*this = {id, range, room};
}

float PadCost(const Def& pad, const Def& aircraft) {
	if (pad.padEach) return *pad.padEach;
	return aircraft.padSize.value_or(1.0f);
}
} // namespace KT1::Core::Carry

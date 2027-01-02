/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Queue editing, copied queues and refused ground orders (LuaUI/lib/queue_edit.lua, queue_copy.lua, move_reach.lua). No engine include.

#ifndef KT1_CORE_INPUT_QUEUE_H
#define KT1_CORE_INPUT_QUEUE_H

#include "../HudKit/UnitText.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Input {

// UI-139: a queued right-click before arming counts in the same Shift
// hold. Replacing an existing mode cancels that mode's pending release.
struct OrderHold {
	int armed = 0;
	bool held = false, queued = false;

	void ModeChanged(int id) {
		if (armed != 0 && id != armed) queued = false;
		armed = id;
	}
	bool Sample(int id, bool shift) {
		ModeChanged(id);
		const bool disarm = held && !shift && queued && id != 0;
		held = shift;
		if (!held) queued = false;
		return disarm;
	}
	bool Issued(int id, bool shift, bool append, bool click) {
		ModeChanged(id);
		if (append && (held || shift)) held = queued = true;
		if (!click || append || id == 0) return false;
		queued = false;
		armed = 0;
		return true;
	}
};

struct Order {
	int id = 0;
	unsigned tag = 0;
	std::vector<float> params;
	unsigned char options = 0;
};
using Queue = std::vector<Order>;

// Stop goes to every selected unit, factories included (owner 2026-12-19, C-STOP;
// replaces the 2026-11-11 "factories keep their queue" note). The original's hard
// Stop (community patch orders.lua Stop) issues Stop to the whole selection; only
// its optional soft-stop key leaves factories out.
// A plain (unshifted) Stop on a factory stops the current build and clears the
// build queue; a shifted Stop is a queued order and clears nothing.
// The rules' own stop (INTERNAL_ORDER) is not the player's: an army change gives one to
// drop the rally orders and must keep the item in progress.
// PARITY:FAF lua/SimUtils.lua FactoryRebuildUnits: a given factory's current build carries on
inline bool FactoryStopClearsQueue(bool shift, bool internal) { return !shift && !internal; }

// The current build survives soft stop only once work has begun. A
// paused factory's first waiting order is still cancellable.
template<class Orders>
std::vector<float> SoftStopTags(const Orders& orders, bool started) {
	std::vector<float> tags;
	for (const auto& o: orders) {
		if (o.id >= 0) continue;
		if (!started) tags.push_back(static_cast<float>(o.tag));
		started = false;
	}
	return tags;
}

// PARITY:orders.lua Stop of the original's interface (OR3a): a missile launcher that builds nothing else never gets the engine's
// Stop, which would throw the missile away. Its orders are cleared; a missile in the making is kept and the launcher paused,
// unless it is already. The pause is the wait at the front of the queue, so that one stays.
struct LauncherStop { std::vector<float> tags; bool pause = false; };
template<class Orders>
LauncherStop StopLauncher(const Orders& orders, bool building) {
	constexpr int WAIT = 5;               // DESIGN: the engine's order id
	LauncherStop out;
	bool front = true, paused = false;
	for (const auto& o: orders) {
		if (front && o.id == WAIT) paused = true;
		else out.tags.push_back(static_cast<float>(o.tag));
		front = false;
	}
	out.pause = building && !paused;
	return out;
}

// PARITY:faf-re lua/ui/game/orders.lua:337-342 (OR3a), the soft stop: a missile unit, a commander with a silo included, only
// has its orders cleared; a factory's or a structure's build queue is cut back to the job in progress, and a structure with
// a queued upgrade is not sent the Stop that would cancel it; everything else gets the real Stop.
enum class Soft { ClearOrders, ReduceQueue, Stop };
inline Soft SoftStopOf(bool silo, bool producer, bool upgrading) {
	if (silo) return Soft::ClearOrders;
	return (producer || upgrading) ? Soft::ReduceQueue : Soft::Stop;
}

inline bool NeedsDock(float health, float maxHealth) {
	return maxHealth > 0.0f && health / maxHealth < 0.9f;
}

// 17-039: tier is the zero-based build menu tab. Only a boosted T2
// extractor or radar progresses automatically to T3.
inline bool AssistUpgrade(int tier, const std::string& choice, bool adjacent, bool busy) {
	if (busy || (choice != "t1" && choice != "t2")) return false;
	return tier == 0 || (tier == 1 && choice == "t2" && adjacent);
}
inline bool AssistResumes(bool own, bool structure, bool waiting, bool enabled, bool startingUpgrade) {
	return own && structure && waiting && (enabled || startingUpgrade);
}
struct Point { float x = 0, y = 0, z = 0; };

// port 17-074 (PARITY:faf-re UiRuntimeTypes, CWldSession): with the queued orders shown, a queued attack under the pointer
// that no living selected unit has offers a coordinated attack, while a click there would attack
inline bool CoordinateOffered(bool attack, bool selected, bool shared, bool clickAttacks) {
	return attack && selected && !shared && clickAttacks;
}
// The second click of a double click on such an attack links the first click's order with it, and gives none of its own.
class CoordinateClicks {
public:
	void First(int button, float now, float x, float y) { first = Click{button, now, x, y}; }   // on an offered attack
	// Any press ends the wait: true when it is the second click, false when it may be a new first one.
	bool Second(int button, float now, float x, float y, float gap, float px) {
		const auto before = std::exchange(first, std::nullopt);
		return before && before->button == button && now - before->at <= gap && std::abs(x - before->x) <= px && std::abs(y - before->y) <= px;
	}
private:
	struct Click { int button = 0; float at = 0, x = 0, y = 0; };
	std::optional<Click> first;
};

namespace QueueDetail {
constexpr int MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, GUARD = 25, REPAIR = 40, UNLOAD = 80, RECLAIM = 90, CAPTURE = 130, STEP = 39401, AMOVE = 39404, GUARD_GROUND = 39415;   // DESIGN: the engine's order ids, and ours
constexpr size_t PLACE = 3;               // DESIGN: x, y, z
constexpr float SAME = 4.0f;              // DESIGN: elmos, waypoints closer than this are the same
// C-MIXED (parity: SplitSelectionByRallyPointCategory runs only for Move, Patrol and CallTransport): a factory in the
// selection takes these as its rally; any other order (attack-move) leaves the factory out
inline bool RallyOrder(int id) { return id == MOVE || id == PATROL; }
inline bool AtPoint(int id) { return id == MOVE || id == FIGHT || id == PATROL || id == AMOVE || id == GUARD_GROUND; }
enum class Want { None, Enemy, Friend, Any };
inline Want Target(int id) {
	switch (id) {
		case ATTACK: case CAPTURE: return Want::Enemy;
		case GUARD: case REPAIR: return Want::Friend;
		case RECLAIM: return Want::Any;
		default: return Want::None;
	}
}
// DS-000117 (PARITY:faf-re CommandModeData): an armed unit-target order over a picked unit takes the unit, never its point
inline bool ArmedTakesUnit(int cmd, bool allied) {
	if (cmd == ATTACK) return false;      // PARITY:worldview.lua (OR5b): an armed Attack is always on the ground, over an enemy too
	switch (Target(cmd)) {
		case Want::Enemy: return !allied;
		case Want::Friend: return allied;
		case Want::Any: return true;
		default: return false;
	}
}
// DS-000177 (parity: FAF's overview map resolves a right click as any world view does): the main view's smart order for the
// picked unit, when it takes a unit; none: a move to the point (no order there, a point order, or the lone selected unit)
inline std::optional<int> MapSmartOrder(bool onlySelf, std::optional<int> smart) {
	if (onlySelf || !smart || *smart <= 0 || AtPoint(*smart)) return std::nullopt;   // DESIGN: 0 is the engine's Stop, "no order"
	return smart;
}
} // namespace QueueDetail
using QueueDetail::ArmedTakesUnit;
using QueueDetail::MapSmartOrder;
using QueueDetail::RallyOrder;

// port 17-160 (PARITY:faf-re CWldSession CanRestartMoveCommandAsPatrol): the queued moves by the marker the player sees.
// `mark` gives an order's point its marker: a formation's shared centre for a slot, else the point itself.
template <typename MarkOf> bool HasMoveMark(const Order& c, const Point& mark, MarkOf markOf) {
	if (c.id != QueueDetail::MOVE || c.params.size() < QueueDetail::PLACE) return false;
	const Point p = markOf(Point{c.params[0], c.params[1], c.params[2]});   // DESIGN: x, y, z
	return std::abs(p.x - mark.x) <= QueueDetail::SAME && std::abs(p.z - mark.z) <= QueueDetail::SAME;
}
// how many moves with the marker come after place `index`: a route may visit a point twice, and units of one route have
// done different shares of it, so a visit is counted from the end
template <typename MarkOf> int MoveMarksAfter(const Queue& queue, size_t index, const Point& mark, MarkOf markOf) {
	int n = 0;
	for (size_t i = index + 1; i < queue.size(); ++i) n += HasMoveMark(queue[i], mark, markOf);
	return n;
}
// the place of the move with the marker that has `after` more of them behind it
template <typename MarkOf> std::optional<size_t> MoveAtMark(const Queue& queue, const Point& mark, int after, MarkOf markOf) {
	for (size_t i = queue.size(); i-- > 0;)
		if (HasMoveMark(queue[i], mark, markOf) && after-- == 0) return i;
	return std::nullopt;
}
// it can restart as a patrol from there: not the last order, and moves only (the rules' own route step counts as one)
template <typename MarkOf> bool RestartsAsPatrol(const Queue& queue, const Point& mark, int after, MarkOf markOf) {
	const auto i = MoveAtMark(queue, mark, after, markOf);
	return i && *i + 1 < queue.size() && std::all_of(queue.begin(), queue.end(), [](const Order& c) {
		return c.id == QueueDetail::MOVE || c.id == QueueDetail::STEP;
	});
}

inline bool Draggable(int id) { return id < 0 || QueueDetail::AtPoint(id) || QueueDetail::Target(id) != QueueDetail::Want::None; }
// PARITY:commandgraph.lua:8-10 (OR4b): the marker of an order on a map object (a feature, numbered from maxUnits) cannot be dragged
inline bool Grabbable(std::optional<float> target, int maxUnits) { return !target || *target < static_cast<float>(maxUnits); }
inline bool SamePlace(const std::vector<float>& params, const Point& p) {
	return std::abs(params[0] - p.x) <= QueueDetail::SAME && std::abs(params[2] - p.z) <= QueueDetail::SAME;   // DESIGN: x, y, z
}

// what a drop lands on; own: own or allied
struct Drop {
	enum class Kind { Unit, Feature, Ground } kind = Kind::Ground;
	int id = 0;
	Point at;
	bool own = false;
	bool reclaimable = true;   // a unit whose data flags it not reclaimable (eco_reclaimable "0") refuses a Reclaim drop
};
// the new params of an order that targets a unit or feature, dropped there; nothing: the order stays as it was (UI-151 v2 R5)
inline std::optional<std::vector<float>> Retarget(int cmd, const Drop& hit, int maxUnits) {
	using namespace QueueDetail;
	const auto want = cmd < 0 ? Want::None : Target(cmd);
	if (cmd < 0 || AtPoint(cmd)) {
		if (hit.kind == Drop::Kind::Ground) return std::vector<float>{hit.at.x, hit.at.y, hit.at.z};
		return std::nullopt;
	}
	if (want == Want::None) return std::nullopt;
	if (hit.kind == Drop::Kind::Unit) {
		if (cmd == RECLAIM && !hit.reclaimable) return std::nullopt;   // DS-000088: the refused drop leaves the order as it was
		if (want == Want::Any || (want == Want::Enemy) == !hit.own) return std::vector<float>{static_cast<float>(hit.id)};
		return std::nullopt;
	}
	if (hit.kind == Drop::Kind::Feature && cmd == RECLAIM) return std::vector<float>{static_cast<float>(maxUnits + hit.id)};
	return std::nullopt;
}
// PARITY:faf-re CWldSession.cpp:6083-6123 (OR4b): an order on a unit, its marker dropped anywhere, goes to the unit of the old
// target's army nearest the point; never to the unit that has the order. units: {id, x, z}
template <typename Units> std::optional<int> NearestOf(const Units& units, const Point& at, int but) {
	std::optional<int> best;
	float least = 0.0f;
	for (const auto& u: units) {
		const float d = (u.x - at.x) * (u.x - at.x) + (u.z - at.z) * (u.z - at.z);
		if (u.id == but || (best && (d > least || (d == least && u.id > *best)))) continue;
		best = u.id;
		least = d;
	}
	return best;
}
// the place (from 0) of the point waypoint at pos in a queue (UI-151 v2 R2 to R4)
// Distinct commands can share a location, such as a move to a queued build site.
// Editing one marker must leave coincident orders of other kinds intact.
inline std::optional<size_t> WaypointIn(const Queue& queue, const Point& pos, std::optional<int> command = std::nullopt) {
	for (size_t i = 0; i < queue.size(); ++i)
		if ((!command || queue[i].id == *command) && Draggable(queue[i].id) &&
			queue[i].params.size() >= QueueDetail::PLACE && SamePlace(queue[i].params, pos)) return i;
	return std::nullopt;
}
// Q1-H1/H2, W020: equal command ids are not a shared order. Match point orders by the marker they show.
// Different slots share a marker only when both have recorded formation centres. Count visits from the end
// as in MoveAtMark: some holders may already have completed the first part of the route.
struct WaypointKey {
	int command = 0;
	Point mark{};
	bool formation = false;
	size_t after = 0;

	template<class Centres> bool Matches(const Order& c, int unit, const Centres& centres, unsigned internal) const {
		if (!command || c.id != command || (c.options & internal) != 0 || c.params.size() < QueueDetail::PLACE) return false;
		if (!QueueDetail::AtPoint(command)) return SamePlace(c.params, mark);
		float x = c.params[0], z = c.params[2];
		if (centres.Centre(unit, x, z, x, z) != formation) return false;
		return std::abs(x - mark.x) <= QueueDetail::SAME && std::abs(z - mark.z) <= QueueDetail::SAME;
	}
};

template<class Centres> WaypointKey PointKey(const Queue& grabbed, size_t index, int unit, const Centres& centres, unsigned internal) {
	if (index >= grabbed.size()) return {};
	const auto& c = grabbed[index];
	if (c.params.size() < QueueDetail::PLACE || (c.options & internal) != 0) return {};
	WaypointKey key{c.id, {c.params[0], c.params[1], c.params[2]}};
	auto& p = key.mark;
	key.formation = QueueDetail::AtPoint(c.id) && centres.Centre(unit, p.x, p.z, p.x, p.z);
	for (size_t i = index + 1; i < grabbed.size(); ++i)
		if (key.Matches(grabbed[i], unit, centres, internal)) ++key.after;
	return key;
}

struct HeldPoint {
	int unit;
	size_t index;
	unsigned tag;
	Point slot;
	size_t later = 0;

	// Draw commands have no tags. Count exact later copies of this slot, not nearby points or other formation slots.
	static HeldPoint Capture(const Queue& queue, int unit, size_t i, unsigned internal) {
		const auto& c = queue[i];
		HeldPoint held{unit, i, c.tag, {c.params[0], c.params[1], c.params[2]}};
		for (++i; i < queue.size(); ++i) {
			const auto& next = queue[i];
			if (next.id == c.id && !(next.options & internal) && next.params.size() >= QueueDetail::PLACE &&
			    next.params[0] == held.slot.x && next.params[2] == held.slot.z) ++held.later;
		}
		return held;
	}

	// Tags belong to one unit. A replacement at the same index, even of the same kind, is not the held order.
	std::optional<size_t> Find(const Queue& queue, int command) const {
		for (size_t i = 0; i < queue.size(); ++i) {
			const auto& c = queue[i];
			if (c.tag == tag && c.id == command && c.params.size() >= QueueDetail::PLACE && SamePlace(c.params, slot)) return i;
		}
		return std::nullopt;
	}
};
template<class Centres> std::optional<HeldPoint> SharedWaypoint(const Queue& queue, int unit, const WaypointKey& key, const Centres& centres, unsigned internal) {
	size_t after = key.after;
	for (size_t i = queue.size(); i-- > 0;) {
		const auto& c = queue[i];
		if (!key.Matches(c, unit, centres, internal)) continue;
		if (after > 0) { --after; continue; }
		return HeldPoint::Capture(queue, unit, i, internal);
	}
	return std::nullopt;
}
// PARITY:DS-000208 the original gives a selection of factories one order, and a unit they make takes that same order, so
// an edit reaches every holder. Ours are copies at the same place: the holders of the order, by unit and place in its
// list. A list index says nothing here: a unit has already finished the orders in front.
// Published points are direct positions, even on mobile factories with formation slots of their own.
struct RallyPositions {
	bool Centre(int, float, float, float&, float&) const { return false; }
};
// Published factory rallies have no command tags. A guard can die during a drag and shift
// another order into the grabbed slot, even a later visit to the very same point.
struct HeldRally {
	int unit;
	size_t index;
	Queue orders;

	bool Unchanged(const Queue& now) const {
		if (index >= orders.size() || orders[index].params.size() < QueueDetail::PLACE || now.size() != orders.size()) return false;
		for (size_t i = 0; i < orders.size(); ++i)
			if (now[i].id != orders[i].id || now[i].params != orders[i].params) return false;
		return true;
	}
};
// An inherited move may drag the factory's marker, but deleting the product's copy keeps future launches intact.
inline bool EditsRallies(bool factoryMarker, bool removing) { return factoryMarker || !removing; }
inline std::optional<HeldRally> SharedRally(Queue orders, int unit, const WaypointKey& key) {
	if (const auto h = SharedWaypoint(orders, unit, key, RallyPositions{}, 0))
		return HeldRally{unit, h->index, std::move(orders)};
	return std::nullopt;
}
// Which marker a press takes: the nearest within reach; at the same distance the first one found. A ferry route's point goes before
// a queued order at the same place, such as its transport's own flight there (PARITY:faf-re CWldSession.cpp:4195-4265, a slight bonus)
struct NodePick {
	static constexpr float FERRY_BONUS = 1.0f;   // DESIGN: pixels
	float reach = 0.0f;
	std::optional<float> least;
	bool Takes(float distance, bool ferry = false) {
		const float d = ferry ? distance - FERRY_BONUS : distance;
		if (distance > reach || (least && d >= *least)) return false;
		least = d;
		return true;
	}
};
// A command of the same type elsewhere in the queue does not mean this
// unit already shares the dragged marker.
inline bool SharesWaypoint(const Queue& queue, int command, const Point& pos, std::optional<float> target) {
	if (!target) return WaypointIn(queue, pos, command).has_value();
	return std::any_of(queue.begin(), queue.end(), [&](const Order& c) {
		return c.id == command && c.params.size() == 1 && c.params[0] == *target;
	});
}

// Never send WAIT to a refused order or toggle a pre-existing pause off.
struct UpgradePause {
	int def = 0, issued = 0;
	bool shifted = false;
	std::optional<unsigned> queuedTag = {};
	enum class Step { Pending, Pause, Drop };
	Step Next(int frame, float fps, int ownedDef, bool started, bool paused) const {
		if (ownedDef != def || frame < issued || frame - issued > 2 * fps) return Step::Drop;
		if (frame == issued || !started) return Step::Pending;
		return paused ? Step::Drop : Step::Pause;
	}
	// Shift may leave the order behind a long build. Only the actual queued
	// command extends the wait. Once it disappears, unrelated jobs are safe.
	Step Observe(int frame, float fps, int ownedDef, bool started, bool paused, std::optional<unsigned> tag) {
		if (!shifted || (!queuedTag && !tag)) return Next(frame, fps, ownedDef, started, paused);
		if (ownedDef != def || frame < issued || (queuedTag && tag && *queuedTag != *tag)) return Step::Drop;
		if (started) return paused ? Step::Drop : Step::Pause;
		if (!tag) return Step::Drop;
		queuedTag = tag;
		return Step::Pending;
	}
};

template<class Available>
std::vector<int> UpgradeTargets(int hovered, const std::vector<int>& selected, Available canUpgrade) {
	if (hovered >= 0 && canUpgrade(hovered)) return {hovered};
	std::vector<int> out;
	for (const int id: selected) if (canUpgrade(id)) out.push_back(id);
	return out;
}

// Moving the marker changes only its position. Each unit keeps its own
// radius, facing or other trailing parameters and its command flags.
inline std::vector<float> MovedParams(const Order& order, const Point& p) {
	std::vector<float> params{p.x, p.y, p.z};
	if (order.params.size() > QueueDetail::PLACE)
		params.insert(params.end(), order.params.begin() + QueueDetail::PLACE, order.params.end());
	return params;
}
inline std::vector<float> InsertAt(size_t index, const Order& order, const std::vector<float>& params) {
	std::vector<float> insert{static_cast<float>(index), static_cast<float>(order.id), static_cast<float>(order.options)};
	insert.insert(insert.end(), params.begin(), params.end());
	return insert;
}
// UI-151 v2 R6: a waypoint dropped outside the playable area is brought back inside it
struct Area { float x0 = 0, z0 = 0, x1 = 0, z1 = 0; };
inline Point Inside(const Point& p, const Area& a) {
	constexpr float MARGIN = 8.0f;        // PARITY:faf-re CWldSession.cpp:6067-6081: elmos, one map unit from every side
	return {std::min(std::max(p.x, a.x0 + MARGIN), a.x1 - MARGIN), p.y, std::min(std::max(p.z, a.z0 + MARGIN), a.z1 - MARGIN)};
}

// UI-152: a queue copied to every target, or shared by consecutive groups of like orders
struct Given {
	int unit = 0;
	struct One {
		Order order;
		bool shift = false;
		unsigned char Options() const {
			// Preserve the player's modifiers, never a simulation-only internal
			// order bit. The new recipient's queue decides the Shift flag.
			constexpr unsigned char PLAYER = 128 | 64 | 16 | 4;  // Alt, Ctrl, right mouse, Meta
			constexpr unsigned char QUEUED = 32;
			return static_cast<unsigned char>((order.options & PLAYER) | (shift ? QUEUED : 0));
		}
	};
	std::vector<One> orders;
};
// PARITY:DS-000200 (community patch copy-queue, distribute-queue, their command table): a dock, a dive and a load are not
// given again (they have no reissue), and a pause is no order there: a copied WAIT would switch the new unit's own pause.
namespace QueueDetail {
constexpr int WAIT = 5, LOAD_UNITS = 75, LOAD_ONTO = 76, UNLOAD_UNIT = 81, MANUALFIRE = 105, TELEPORT = 39260, FERRY = 39402, DIVE = 39403,
	DOCK = 39500, TACTICAL = 39510, STRATEGIC = 39511;   // DESIGN: the engine's order ids, and ours
// spread one to a unit in turn (three for a patrol), however many there are
inline size_t InTurn(int id) {
	switch (id) {
		case PATROL: return 3;   // PARITY: the patrol's redundancy
		case UNLOAD: case UNLOAD_UNIT: case TELEPORT: case TACTICAL: case STRATEGIC: return 1;
		default: return 0;
	}
}
}
inline bool Reissued(int id) {
	using namespace QueueDetail;
	// PARITY:lua/sim/commands/shared.lua:237-361 (OR5a): a ferry and an overcharge have no reissue either
	return id != WAIT && id != LOAD_UNITS && id != LOAD_ONTO && id != DIVE && id != DOCK && id != FERRY && id != MANUALFIRE;
}
inline Queue Reissued(Queue queue) {
	// the same table: nor has the unload of one named passenger (x, y, z, unit)
	const auto named = [](const Order& o) { return o.id == QueueDetail::UNLOAD_UNIT && o.params.size() > QueueDetail::PLACE; };
	std::erase_if(queue, [&](const Order& o) { return !Reissued(o.id) || named(o); });
	return queue;
}
// PARITY:DS-000200 a distributed queue with a load order: the units board the transports of its last run of load orders at
// once, the orders up to it are left out, and only the rest is spread over the units aboard
struct LoadPhase {
	std::vector<int> transports;
	Queue rest;
};
inline std::optional<LoadPhase> LoadFirst(const Queue& queue) {
	size_t end = queue.size();
	while (end > 0 && queue[end - 1].id != QueueDetail::LOAD_ONTO) --end;
	if (end == 0) return std::nullopt;
	LoadPhase out;
	for (size_t i = end; i-- > 0 && queue[i].id == QueueDetail::LOAD_ONTO;) {
		if (queue[i].params.size() != 1) continue;
		const int t = static_cast<int>(queue[i].params[0]);
		if (std::find(out.transports.begin(), out.transports.end(), t) == out.transports.end()) out.transports.insert(out.transports.begin(), t);
	}
	out.rest.assign(queue.begin() + static_cast<std::ptrdiff_t>(end), queue.end());
	return out;
}
// the units of a plan that get the same orders, together: one message names them all. Order within each unit's queue stays
struct GivenAll {
	std::vector<int> units;
	std::vector<Given::One> orders;
};
inline std::vector<GivenAll> Together(const std::vector<Given>& plan) {
	const auto same = [](const Given::One& a, const Given::One& b) {
		return a.order.id == b.order.id && a.order.params == b.order.params && a.Options() == b.Options();
	};
	std::vector<GivenAll> out;
	for (const auto& g: plan) {
		if (g.orders.empty()) continue;
		const auto at = std::find_if(out.begin(), out.end(), [&](const GivenAll& all) {
			return std::equal(all.orders.begin(), all.orders.end(), g.orders.begin(), g.orders.end(), same);
		});
		if (at != out.end()) at->units.push_back(g.unit);
		else out.push_back({{g.unit}, g.orders});
	}
	return out;
}
inline std::vector<Given> CopyPlan(const Queue& queue, const std::vector<int>& targets, bool distribute, bool append) {
	using namespace QueueDetail;
	std::vector<Given> out;
	if (queue.empty() || targets.empty()) return out;
	for (const int t: targets) out.push_back({t, {}});
	const auto give = [&](size_t i, const Order& order) {
		auto& commands = out[i].orders;
		commands.push_back({order, append || !commands.empty()});
	};
	if (!distribute) {
		for (size_t i = 0; i < out.size(); ++i)
			for (const auto& order : queue) give(i, order);
		return out;
	}

	// 11-110: keep each phase of a mixed queue. Distribute consecutive moves, then
	// consecutive builds (irrespective of blueprint), etc.
	// PARITY:lua/sim/commands/distribute-queue.lua:84-122 (OR5a): an order on a target that the running phase already has is
	// left out, another command on it too, and it does not end the phase. A new phase knows only its own targets.
	const auto kind = [](int id) { return id < 0 ? -1 : id; };
	for (size_t first = 0; first < queue.size();) {
		const int cmd = kind(queue[first].id);
		std::vector<const Order*> group;
		std::set<float> seen;
		for (; first < queue.size(); ++first) {
			const Order& o = queue[first];
			const bool target = o.params.size() == 1 && Target(o.id) != Want::None;
			if (target && seen.contains(o.params[0])) continue;
			if (kind(o.id) != cmd) break;
			if (target) seen.insert(o.params[0]);
			group.push_back(&o);
		}

		const size_t n = group.size();
		const size_t units = out.size();
		if (const size_t turns = InTurn(cmd); turns > 0) {
			const size_t count = std::min(turns, n);
			size_t offset = 0;
			for (size_t i = 0; i < units; ++i)
				for (size_t j = 0; j < count; ++j) give(i, *group[offset++ % n]);
			continue;
		}
		// Keep contiguous runs together. The first batches take any surplus.
		const bool shared = cmd == REPAIR || cmd == ATTACK || cmd == CAPTURE;
		const size_t batches = shared ? n : std::min(n, units);
		const size_t total = shared ? units : std::max(n, units);
		size_t start = 0;
		for (size_t b = 0; b < batches && start < total; ++b) {
			const size_t end = start + total / batches + (b < total % batches);
			for (size_t i = start; i < end; ++i) {
				if (shared) {
					// Adjacent groups visit follow-up targets in opposite directions.
					size_t index = (b + 1) % n;
					for (size_t j = 0; j < std::min<size_t>(10, n); ++j) {
						give(i, *group[index]);
						index = (index + ((b % 2) ? n - 1 : 1)) % n;
					}
				} else if (units < n) give(b, *group[i]);
				else give(i, *group[b]);
			}
			start = end;
		}
	}
	return out;
}

// the refusal reason of a ground order at a point whose ground is at groundY; nothing: the order is given (UIA-027)
inline const char* Refusal(const HudKit::Def* d, float groundY) {
	if (d == nullptr || d->speed == 0.0f || d->canFly) return nullptr;
	const auto mode = d->Param("eco_mode");
	const bool naval = d->minWaterDepth > 0.0f || mode == "surface ship" || mode == "submarine";
	return naval && groundY >= 0.0f ? "ships cannot go on land" : nullptr;
}
// the point moved onto the map, the far edge left out
inline Point OnMap(const Point& p, float mapX, float mapZ) {
	return {std::min(std::max(p.x, 0.0f), mapX - 1.0f), p.y, std::min(std::max(p.z, 0.0f), mapZ - 1.0f)};
}

// 17-001: the drag threshold is measured on the map, independent of camera zoom, the height difference included.
inline std::optional<float> AreaRadius(const Point& centre, const std::optional<Point>& end) {
	constexpr float LEAST = 32.0f;  // PARITY: area-attack-order.lua:29, 4 map units, in elmos
	if (!end) return std::nullopt;
	const float r = std::hypot(end->x - centre.x, end->y - centre.y, end->z - centre.z);
	return r >= LEAST ? std::optional<float>(r) : std::nullopt;
}

// port 17-160: how a dragged queue marker ends. A drop moves only that marker and keeps its order (FAF 3840
// keeps A-B'-C as moves: Codex Shift-drag proof 2026-12-18). Over nothing at all it stays
// where it was and is never deleted (PARITY:faf-re CWldSession.cpp:6016-6018).
enum class DragEnd { Moved, Kept };
inline DragEnd WaypointDragEnd(bool onMap) { return onMap ? DragEnd::Moved : DragEnd::Kept; }

// port 17-160 (PARITY:faf-re UiRuntimeTypes, CWldSession): with the queued orders shown, a right click on a queued move that
// the selection can restart as a patrol does so in place of a move there, with no order armed and a move as the default
// order; the pointer over it shows the hint. PARITY:changelog 2023-02-25-3751.lua:51-52 (OR4b): the Move order armed by its key
// or button never makes a patrol, neither by a click nor by a drag; the unpatched engine did both.
inline bool PatrolOffered(int armed, int defaultOrder, bool canPatrol) {
	return canPatrol && armed == 0 && defaultOrder == QueueDetail::MOVE;
}

// PARITY-VALUES: the area ground attack's spread (FAF lua sim/commands/area-attack-ground-order.lua, read for reference).
// count points over a disc of the given radius: the outer ring holds about 2 sqrt(count) of them, the rest fill the inside
// evenly, each turned on from the last by the golden angle. y is left at 0 for the caller's ground height.
inline std::vector<Point> AreaSpread(const Point& centre, float radius, int count) {
	std::vector<Point> out;
	if (count <= 0) return out;
	constexpr double RING = 2.0;                              // PARITY:area-attack-ground-order, outer ring share 2 sqrt(n)
	constexpr double TURN = 2.6180339887498949;               // PARITY:area-attack-ground-order, golden ratio squared
	constexpr double FULL = 6.2831853071795865;               // DESIGN: radians in a turn
	const double n = count;
	const double ring = std::round(RING * std::sqrt(n));
	const double inner = n - (ring + 1.0) / 2.0;
	for (int k = 1; k <= count; ++k) {
		const double r = (k > n - ring || inner <= 0.0) ? 1.0 : std::sqrt(k - 0.5) / std::sqrt(inner);
		const double a = FULL * k / TURN;
		out.push_back({centre.x + static_cast<float>(radius * r * std::cos(a)), 0.0f,
		               centre.z + static_cast<float>(radius * r * std::sin(a))});
	}
	return out;
}

// The spread's points go out together: a message per point, each naming every unit, filled the player's share of the link (2 KB a
// second after the first 32), so that from 150 units on the next orders waited for many seconds (code review 2, D2-W1).
constexpr int AREA_POINTS = 200;       // DESIGN: most points of a spread; each unit gets one order a point, each checked against its queue
// how many orders with params floats each fit one message that names units units; 0: the units alone fill it
constexpr int OrdersPerMessage(int units, int params) {
	constexpr int MOST = 8192;         // DESIGN: SelectedUnitsHandler.cpp SendCommandsToUnits' limit in bytes
	constexpr int HEAD = 32;           // DESIGN: its fixed part (17) with room to spare
	constexpr int UNIT = 2, PARAM = 4, FIXED = 7;   // DESIGN: bytes of a unit's id, of a number, of an order's own fields
	const int left = MOST - HEAD - units * UNIT;
	return left > 0 ? left / (FIXED + params * PARAM) : 0;
}

// DS-000006 (faf-re UiRuntimeTypes/CWldSession: the command is built from the modifiers at the press and dispatched at the
// release): while a mouse press is held, the queue key (append or replace) is the one read at that press
inline bool QueueKeyFromPress(bool pressHeld, bool atPress, bool live) { return pressHeld ? atPress : live; }

// PARITY: faf-re sim/CWldSession.cpp:10647-10657 (OR16, SEL-023): a change of selection ends the armed order; it is armed again
// only when the selection shrank and is not empty. Both lists sorted.
inline bool KeepArmed(const std::vector<int>& before, const std::vector<int>& after) {
	if (after == before) return true;
	return !after.empty() && after.size() < before.size() && std::includes(before.begin(), before.end(), after.begin(), after.end());
}

} // namespace KT1::Core::Input

#endif

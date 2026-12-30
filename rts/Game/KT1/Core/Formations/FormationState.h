/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: formation moves and group guards (frm_formations.lua, frm_guard_rings.lua): what the rule keeps. No engine include.

#ifndef KT1_CORE_FORMATIONS_FORMATION_STATE_H
#define KT1_CORE_FORMATIONS_FORMATION_STATE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include "FormationHold.h"
#include "FormationLayout.h"
#include "FormationLeader.h"
#include "GuardRings.h"
#include "UnitMap.h"

namespace KT1::Core::Formations {

constexpr uint32_t SAVE_VERSION = 13;   // DESIGN: the save's format (2: a group's speed values, FRM-001 v8; 3: the back-up, v9 R15; 4: a group's leader and layer, FRM-002 v2; 5: a group's centre, facing, right and kind and a hold's offset, FRM-001 v10; 6: the holds of queued moves, DS-000128; 7: a formation move's leader and its followers' places, FRM-006; 8: the point a leader steers for; 9: a hold's wait for its row's turn, MO2b; 10: the guard formations, IN2; 11: how far from its place counts as there, by group, R9; 12: the orders that wait behind a batch, kt1orderspread; 13: a large group whose start is under way)
constexpr uint32_t SAVE_VERSION_NO_LAID = 12;   // still read: no start is under way
constexpr uint32_t SAVE_VERSION_NO_LATER = 11;  // still read: none waits
constexpr uint32_t SAVE_VERSION_NO_REACH = 10;  // still read: worked out again at the next leader step
constexpr uint32_t SAVE_VERSION_NO_FORMS = 9;  // still read: the guard formations are laid anew at the next update
constexpr uint32_t SAVE_VERSION_NO_ROWS = 8;   // still read: nobody waits for a turn
constexpr uint32_t SAVE_VERSION_NO_AIM = 7;    // still read: the leader's point is chosen again at the next step
constexpr uint32_t SAVE_VERSION_NO_LEAD = 6;   // still read: a save without leaders; its moves go on, each unit on its own path
constexpr uint32_t SAVE_VERSION_NO_NEXT = 5;   // still read: a save without the queued holds

struct Group {                         // the Lua's grp: one formation move's units in slot order, and the route
	std::vector<int32_t> ids;
	Num dx = 0, dz = 0;
	SpeedValues speed;                 // the layout's, when the move was given (FRM-001 v8 R11 to R14, v9 R15)
	int32_t orderFrame = 0;            // the frame the move was given
	bool backedUp = false;             // R15: at most once an order
	UnitId leader = -1;                // FRM-002 v2: the layer's leader (the air group's follows the ground's when merged)
	Layer layer = Layer::Ground;       // FRM-002 v2: this group's layer
	Num cx = 0, cz = 0;                // the centre the slots were laid around, elmos (FRM-001 v10)
	Num fx = 0, fz = 1;                // the facing, normalised
	Num rx = 1, rz = 0;                // right of the facing
	Kind kind = Kind::Line;
	template<class A> void Walk(A& a) {
		int32_t layerInt = static_cast<int32_t>(layer);   // the save walks numbers: the layer as its code (0/1)
		int32_t k = static_cast<int32_t>(kind);           // DESIGN: the save's code for kind
		a(ids, dx, dz, speed.paceFactor, speed.aheadShare, speed.waitingShare, speed.backupPeakShare, speed.backupDistance, speed.backupEndS,
		  orderFrame, backedUp, leader, layerInt, cx, cz, fx, fz, rx, rz, k);
		layer = static_cast<Layer>(layerInt);
		kind = static_cast<Kind>(k);
	}
};
struct Later {                         // kt1orderspread: an order queued (Shift) behind a batch that still waits, given once that has started
	int32_t unit = -1, cmd = 0, options = 0, player = -1;   // DESIGN: -1 none
	uint32_t issueLow = 0, issueHigh = 0;                   // the order's mark (GroupOrder.h)
	std::vector<float> params;
	template<class A> void Walk(A& a) { a(unit, cmd, options, player, issueLow, issueHigh, params); }
};
// kt1orderspread over SPREAD_SPLITS: a group too large for one step. Its places are worked out in one step; its units get them over the next ones
constexpr int32_t SPREAD_SPLITS = 10000;   // DESIGN: 10400: at most 400 units a step, also of one group; 400: whole groups, one at least
// The third rule (Christopher, 30 Dec 2026: "max 2 steps though, half + half"). 20400: when one army orders more than 400 units in a step, one
// group or many, every other unit starts now and all the others in the next step; an order to fewer starts at once
constexpr int32_t SPREAD_HALVES = 20000;   // DESIGN: 20001 on
constexpr int32_t SpreadHalvesOver(int32_t choice) { return choice > SPREAD_HALVES ? choice - SPREAD_HALVES : 0; }   // 0: another rule
constexpr bool SpreadSplits(int32_t choice) { return choice > SPREAD_SPLITS && choice <= SPREAD_HALVES; }
constexpr int32_t SpreadUnits(int32_t choice) { return SpreadSplits(choice) ? choice - SPREAD_SPLITS : choice; }
struct Planned {                       // a unit's place in the group, before its order is given
	Slot slot;
	int32_t group = 0;
	Num x = 0, z = 0;                  // where it goes: the slot, or the free place near it
	bool fallback = false;             // no free place: where it stands, or the group's point
	template<class A> void Walk(A& a) {
		int32_t cat = static_cast<int32_t>(slot.cat);
		a(cat, slot.id, slot.across, slot.behind, slot.x, slot.z, slot.front, slot.leaderPriority, slot.startRow, group, x, z, fallback);
		slot.cat = static_cast<Category>(cat);
	}
};
struct MoveFacts {                     // what all units of one move share
	Num groundSlowest = 0, airSlowest = 0, mergedSlowest = -1;   // DESIGN: -1 the layers go apart (03-035)
	Num faceX = 0, faceZ = 1;
	float meanX = 0, meanZ = 0;
	int32_t count = 0;                 // slots of the whole group
	uint32_t issueLow = 0, issueHigh = 0;   // the group's mark: one command, however many steps it takes
	template<class A> void Walk(A& a) { a(groundSlowest, airSlowest, mergedSlowest, faceX, faceZ, meanX, meanZ, count, issueLow, issueHigh); }
};
struct Batch {                         // the units that got the same order in one frame
	int32_t team = 0;
	bool shift = false;
	std::vector<float> params;
	std::vector<int32_t> units;        // in the order they came, each once
	std::vector<Later> after;          // of its units, in the order they came
	bool laid = false;                 // its start is under way: `units` are those still without their place, in the plan's order
	std::vector<Planned> plan;         // their places, in giving order; a unit that has left `units` gets none
	MoveFacts facts;
	template<class A> void Walk(A& a) { a(team, shift, params, units); a.Since(12, after); a.Since(13, laid, plan, facts); }   // DESIGN: SAVE_VERSION
	bool Has(int32_t id) const { return std::find(units.begin(), units.end(), id) != units.end(); }
	size_t Orders() const { return units.size() + after.size(); }   // what starting it gives
	FormationParams Params() const {
		constexpr size_t P_X = 0, P_Z = 2, P_FX = 3, P_FZ = 4, P_KIND = 5, P_TRAVEL = 6, P_ORDER = 7, P_LAY_X = 8, P_LAY_Z = 9;   // DESIGN: the order's parameters
		const auto at = [this](size_t i) { return i < params.size() ? params[i] : 0.0f; };
		return {at(P_X), at(P_Z), at(P_FX), at(P_FZ), at(P_KIND), at(P_ORDER), params.size() > P_TRAVEL, at(P_TRAVEL),
		        params.size() > P_LAY_Z, at(P_LAY_X), at(P_LAY_Z)};
	}
	BatchKey Key() const { return KeyOf(team, Params(), shift); }
};
// One army's big order while its first half starts. A unit's half is settled once, by the units before it in the plans, so it is the same on
// every machine; the halves stay equal through the ranks and over many small groups. A leader with followers is in the first
struct Halves {
	size_t now = 0, later = 0;
	std::map<int32_t, bool> first;     // a unit with two orders in the step (Shift) keeps their order: both in the same half
	bool Now(int32_t unit, bool leads) {
		const auto [it, fresh] = first.try_emplace(unit, leads || now <= later);
		if (fresh) ++(it->second ? now : later);
		return it->second;
	}
};
struct Guards {                        // one target's guard orders of a frame; in saves before 10 only
	int32_t frame = 0;
	std::vector<int32_t> units;
	template<class A> void Walk(A& a) { a(frame, units); }
};
// kt1orderspread: the order last given to a unit, when a player or the computer player chose it. If it replaces the unit's queue, the unit
// leaves the group orders that still wait. A toggle replaces nothing, and a rule's automatic order is not chosen: neither ends the wait
struct ChosenOrder {
	UnitId unit = -1;   // DESIGN: -1 none
	void Given(UnitId id, bool chosen) { unit = chosen ? id : -1; }
	bool Replaces(UnitId id) {
		const bool same = id >= 0 && unit == id;
		if (same) unit = -1;
		return same;
	}
};

struct State {
	UnitMap<HoldRecord> held;   // by unit
	std::map<int32_t, Group> groups;
	int32_t lastGroup = 0, served = 0;    // served: formation orders answered
	std::vector<Batch> batches;
	std::map<int32_t, Guards> guards;     // always empty: its place in the save
	UnitMap<std::vector<HoldRecord>> next;   // DS-000128: by unit, the holds of its queued formation moves, in order
	template<class A> void WalkNoNext(A& a) { a(held, groups, lastGroup, served, batches, guards); }
	std::map<int32_t, LeadState> leads;   // FRM-006: by group
	UnitMap<Follower> follow;   // FRM-006: by unit, held
	template<class A> void WalkNoLead(A& a) { WalkNoNext(a); a(next); }
	std::map<int32_t, LeadAim> aims;      // FRM-006: by group, while its leader steers
	template<class A> void WalkNoAim(A& a) { WalkNoLead(a); a(leads, follow); }
	std::map<int32_t, GuardForm> forms;   // IN2: by guarded unit
	template<class A> void WalkNoForms(A& a) { WalkNoAim(a); a(aims); }
	template<class A> void Walk(A& a) { WalkNoForms(a); a(forms); }

	// FRM-006: the group's leader record when its units move in formation, else null
	LeadState* FormOf(int32_t group) {
		const auto it = leads.find(group);
		return (it != leads.end() && it->second.form) ? &it->second : nullptr;
	}
	const LeadState* FormOf(int32_t group) const { return const_cast<State*>(this)->FormOf(group); }
	// the unit's hold of this group: the running one, or one still queued; null: it has left the formation
	const HoldRecord* HoldIn(UnitId id, int32_t group) const {
		const auto h = held.find(id);
		if (h != held.end() && h->second.group == group) return &h->second;
		const auto n = next.find(id);
		if (n == next.end()) return nullptr;
		for (const HoldRecord& m: n->second) {
			if (m.group == group) return &m;
		}
		return nullptr;
	}
	// FRM-006 R1, R2: the group's leader, another once it has died or left; -1 none
	template<class L> UnitId LeaderOf(int32_t group, const L& living) const {
		const auto it = groups.find(group);
		if (it == groups.end()) return -1;
		const Group& g = it->second;
		const LeadState* lead = FormOf(group);
		if (lead == nullptr) return g.leader;
		if (lead->arrived) return g.leader;   // the others finish at their own slots
		if (const UnitId over = LeaderOf(lead->follows, living); over != -1) return over;
		const auto in = [&](int32_t id) { return living(id) && HoldIn(id, group) != nullptr; };
		return in(g.leader) ? g.leader : NextLeader(lead->priority, in);
	}
	// the same, and the group keeps it
	template<class L> UnitId LeaderNow(int32_t group, const L& living) {
		const UnitId leader = LeaderOf(group, living);
		if (const auto it = groups.find(group); it != groups.end()) it->second.leader = leader;
		return leader;
	}
	// its order there is done and it goes on: a leader has arrived, and the leg no longer counts it
	void LeftDone(UnitId id, int32_t group) {
		LeadState* lead = FormOf(group);
		if (lead == nullptr) return;
		if (const auto it = groups.find(group); it != groups.end() && it->second.leader == id) lead->arrived = true;
		lead->Count(id);
	}
	// FRM-006 R10: a patrol's running leg is over and the queued hold at `index` begins; the one it leaves queues up again
	bool TakePatrolLeg(UnitId id, size_t index) {
		const auto h = held.find(id);
		const auto n = next.find(id);
		if (h == held.end() || n == next.end() || index >= n->second.size()) return false;
		const HoldRecord take = n->second[index];
		n->second.erase(n->second.begin() + index);
		n->second.push_back(h->second);
		n->second.back().start.Again();
		LeftDone(id, h->second.group);
		if (LeadState* on = FormOf(take.group); on != nullptr) std::erase(on->counted, id);
		h->second = take;
		follow.erase(id);
		return true;
	}

	// DS-000128 (each queued command has its own formation in the original): a formation move queued behind a running one
	// waits here, and the running one keeps its slot, group and pace until its order has left the unit's queue.
	// `inQueue(hold)`: the hold's order is still in the unit's queue.
	template<class Q> bool HoldRuns(UnitId id, const Q& inQueue) const {
		const auto it = held.find(id);
		return it != held.end() && inQueue(it->second);
	}
	// The next queued hold due now that the running one is over; the queued ones whose order was taken back go. Null: none.
	template<class Q> const HoldRecord* NextDue(UnitId id, const Q& inQueue) {
		const auto it = next.find(id);
		if (it == next.end() || HoldRuns(id, inQueue)) return nullptr;
		auto& list = it->second;
		list.erase(list.begin(), std::find_if(list.begin(), list.end(), inQueue));
		if (!list.empty()) return &list.front();
		next.erase(it);
		return nullptr;
	}
	void TakeNext(UnitId id) {
		const auto it = next.find(id);
		if (it == next.end()) return;
		if (const auto h = held.find(id); h != held.end()) LeftDone(id, h->second.group);
		held[id] = it->second.front();
		follow.erase(id);
		it->second.erase(it->second.begin());
		if (it->second.empty()) next.erase(it);
	}
	void DropHold(UnitId id) {
		held.erase(id);
		next.erase(id);
		follow.erase(id);
	}
	// FRM-006: cancelling the leader's leg is a departure, not arrival at
	// its slot. Keep the queued hold but skip TakeNext's LeftDone.
	void TakeAfterRemoval(UnitId id) {
		held.erase(id);
		TakeNext(id);
	}

	// UnitCommand sees the queue before ExecuteRemove. A held slot has no
	// persistent tag (a redirect or edit may already have inserted a new one).
	// Retire only a live player marker. Match visits in their pre-edit order:
	// a later return to A cannot keep the first A alive ahead of B.
	// Internal jobs do not own the marker and cannot keep it alive.
	enum class Removal { Keep, End, Advance };
	template<class Queue, class Selected, class Slot>
	Removal AfterRemoval(UnitId id, const Queue& q, Selected selected, Slot slot) {
		const auto it = held.find(id);
		if (it == held.end()) return Removal::Keep;
		// Check a multi-tag request once per real command, even if several
		// overlapping slot windows could match it.
		std::vector<uint8_t> erased(q.size());
		bool any = false;
		for (size_t i = 0; i < q.size(); ++i) {
			erased[i] = !q[i].IsInternalOrder() && selected(q[i]);
			if (erased[i]) any = true;
		}
		if (!any) return Removal::Keep;
		const auto n = next.find(id);
		const size_t count = 1 + (n == next.end() ? 0 : n->second.size());
		const auto matches = [&](size_t visit, size_t i) {
			return !q[i].IsInternalOrder() && slot(q[i], visit == 0 ? it->second : n->second[visit - 1]);
		};
		// Pair each tracked visit with its first possible marker in queue order.
		// Later selected visits must retire even when the active one survives.
		std::vector<size_t> first(count, q.size());
		size_t begin = 0;
		for (size_t v = 0; v < count; ++v) {
			for (size_t i = begin; i < q.size(); ++i) {
				if (!matches(v, i)) continue;
				first[v] = i;
				begin = i + 1;
				break;
			}
		}
		if (first.front() == q.size()) return Removal::Keep;
		// Bound each visit from the other end too. If an unheld order or a
		// replacement INSERT could still own this slot, preserve it. A later
		// A beyond a tracked B cannot stand in for the earlier A.
		std::vector<uint8_t> removed(count, false);
		size_t end = q.size();
		for (size_t v = count; v-- > 0;) {
			if (first[v] == q.size()) continue;
			size_t last = end - 1;
			while (last > first[v] && !matches(v, last)) --last;
			end = last;
			removed[v] = true;
			for (size_t i = first[v]; i <= last; ++i) {
				if (!erased[i] && matches(v, i)) {
					removed[v] = false;
					break;
				}
			}
		}
		if (n == next.end()) return removed.front() ? Removal::End : Removal::Keep;
		auto& list = n->second;
		size_t keep = 0;
		for (size_t v = 1; v < count; ++v) {
			if (removed[v]) continue;
			if (removed.front() && keep == 0 && first[v] == q.size()) continue;   // as NextDue, skip absent leading holds
			if (keep != v - 1) list[keep] = list[v - 1];
			++keep;
		}
		list.resize(keep);
		if (list.empty()) next.erase(n);
		if (!removed.front()) return Removal::Keep;
		return keep != 0 ? Removal::Advance : Removal::End;
	}

	// 11-017: a formation order waits for the next frame. A replacement before then
	// supersedes just this member's pending orders, including any queued waypoints.
	void CancelPending(UnitId id) {
		for (Batch& b: batches) {
			std::erase(b.units, id);
			std::erase_if(b.after, [id](const Later& o) { return o.unit == id; });
		}
		std::erase_if(batches, [](const Batch& b) { return b.units.empty(); });
	}
	// how many of the batches start this step, for at most `most` orders: whole groups in their order, one at least; 0 or less: all
	size_t BatchesDue(int32_t most) const {
		if (most <= 0) return batches.size();
		size_t n = 0;
		for (size_t units = 0; n < batches.size() && (n == 0 || units + batches[n].Orders() <= static_cast<size_t>(most)); ++n) units += batches[n].Orders();
		return n;
	}
	// the first `n` batches, out of the line
	std::vector<Batch> TakeFirst(size_t n) {
		std::vector<Batch> out(std::make_move_iterator(batches.begin()), std::make_move_iterator(batches.begin() + static_cast<std::ptrdiff_t>(n)));
		batches.erase(batches.begin(), batches.begin() + static_cast<std::ptrdiff_t>(n));
		return out;
	}
	// one batch, out of the line
	Batch TakeAt(size_t at) {
		Batch out = std::move(batches[at]);
		batches.erase(batches.begin() + static_cast<std::ptrdiff_t>(at));
		return out;
	}
	// The units of a laid batch that `pick` says yes to, with the orders queued behind them, as a batch of their own; the rest keep their place in
	// line. pick(place, orders): asked once for each unit still waiting, in the plan's order
	template<class Pick> Batch TakePart(size_t at, const Pick& pick) {
		Batch& b = batches[at];
		std::vector<UnitId> wait = b.units, now;   // sorted
		std::sort(wait.begin(), wait.end());
		std::map<UnitId, size_t> queued;
		for (const Later& o: b.after) ++queued[o.unit];
		Batch out{b.team, b.shift, b.params, {}};
		out.laid = true;
		out.facts = b.facts;
		std::vector<Planned> stay;
		for (const Planned& p: b.plan) {
			const UnitId id = p.slot.id;
			if (!std::binary_search(wait.begin(), wait.end(), id)) continue;
			const auto q = queued.find(id);
			if (pick(p, 1 + (q == queued.end() ? 0 : q->second))) {
				out.units.push_back(id);
				out.plan.push_back(p);
			} else {
				stay.push_back(p);
			}
		}
		b.plan = std::move(stay);
		now = out.units;
		std::sort(now.begin(), now.end());
		const auto taken = [&now](UnitId id) { return std::binary_search(now.begin(), now.end(), id); };
		std::erase_if(b.units, taken);
		for (const Later& o: b.after) if (taken(o.unit)) out.after.push_back(o);
		std::erase_if(b.after, [&](const Later& o) { return taken(o.unit); });
		if (b.plan.empty() || b.units.empty()) batches.erase(batches.begin() + static_cast<std::ptrdiff_t>(at));
		return out;
	}
	// the next units of the first batch, which is laid: at least one, at most `most` orders with those queued behind them
	Batch TakeChunk(size_t most) {
		size_t orders = 0;
		bool full = false;
		return TakePart(0, [&](const Planned&, size_t more) {
			full = full || (orders != 0 && orders + more > most);
			if (!full) orders += more;
			return !full;
		});
	}
	// the first half of a laid batch, one of the big order that `halves` counts
	Batch TakeHalf(size_t at, Halves& halves) {
		std::map<int32_t, size_t> size;
		for (const Planned& p: batches[at].plan) ++size[p.group];
		return TakePart(at, [&](const Planned& p, size_t) {
			const auto g = groups.find(p.group);
			return halves.Now(p.slot.id, size[p.group] > 1 && g != groups.end() && g->second.leader == p.slot.id);
		});
	}
	// units of this group still wait for their places
	bool Starting(int32_t group) const {
		for (const Batch& b: batches) {
			if (!b.laid) continue;
			size_t next = 0;   // `units` stands in the plan's order, without those that have left
			for (const Planned& p: b.plan) {
				if (next == b.units.size()) break;
				if (b.units[next] != p.slot.id) continue;
				if (p.group == group) return true;
				++next;
			}
		}
		return false;
	}
	// the batches the unit waits in, out of the line, with every earlier one that shares a unit with them: each unit keeps its own order of
	// orders. The other groups wait on
	std::vector<Batch> TakeFor(UnitId id) {
		std::vector<UnitId> ids{id};   // sorted
		std::vector<uint8_t> take(batches.size());
		bool any = false;
		for (size_t i = batches.size(); i-- > 0;) {
			const Batch& b = batches[i];
			if (!std::any_of(b.units.begin(), b.units.end(), [&](UnitId u) { return std::binary_search(ids.begin(), ids.end(), u); })) continue;
			take[i] = any = true;
			ids.insert(ids.end(), b.units.begin(), b.units.end());
			std::sort(ids.begin(), ids.end());
			ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
		}
		std::vector<Batch> out, rest;
		if (!any) return out;
		for (size_t i = 0; i < batches.size(); ++i) (take[i] ? out : rest).push_back(std::move(batches[i]));
		batches = std::move(rest);
		return out;
	}
	// an order queued behind the last batch its unit waits in; false: it waits in none
	bool Defer(Later order) {
		const auto b = std::find_if(batches.rbegin(), batches.rend(), [&](const Batch& x) { return x.Has(order.unit); });
		if (b == batches.rend()) return false;
		b->after.push_back(std::move(order));
		return true;
	}
	void QueueFormation(UnitId id, int32_t team, bool shift, std::vector<float> params) {
		if (!shift) CancelPending(id);
		Batch order{team, shift, std::move(params), {}};
		const BatchKey key = order.Key();
		// A queued return to A after B must follow B, even if A has a batch already.
		auto first = batches.begin();
		if (shift) {
			const auto prev = std::find_if(batches.rbegin(), batches.rend(), [id](const Batch& b) {
				return std::find(b.units.begin(), b.units.end(), id) != b.units.end();
			});
			const bool more = prev != batches.rend() && std::any_of(prev->after.begin(), prev->after.end(), [id](const Later& o) { return o.unit == id; });
			if (prev != batches.rend() && prev->Key() == key && !more) return;
			first = prev.base();
		}
		auto it = std::find_if(first, batches.end(), [&key](const Batch& b) { return !b.laid && b.Key() == key; });   // a start under way takes no more in
		if (it == batches.end()) it = batches.insert(it, std::move(order));
		it->units.push_back(id);
	}

	int32_t NewGroup(Num dx, Num dz, const SpeedValues& speed = {}, int32_t frame = 0, UnitId leader = -1, Layer layer = Layer::Ground) {
		groups[++lastGroup] = {{}, dx, dz, speed, frame, false, leader, layer};
		return lastGroup;
	}
	// FRM-001 v10 (CAiFormationInstance::SetCoords): the centre alone moves. False (nothing kept) when the group is
	// missing, the centre is the same (exact) or either coordinate is NaN. The stored offsets and so the
	// unit-to-slot assignment stay; each held member's slot is laid again from its offset round the new centre.
	bool SetGroupCentre(int32_t id, Num x, Num z, Num mu) {
		const auto it = groups.find(id);
		if (it == groups.end()) return false;
		if (std::isnan(x) || std::isnan(z)) return false;
		Group& g = it->second;
		if (x == g.cx && z == g.cz) return false;
		g.cx = x;
		g.cz = z;
		for (auto& kv: held) {
			HoldRecord& m = kv.second;
			if (m.group != id) continue;
			SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, m.across, m.behind, mu, m.x, m.z);
			m.settledSet = false;   // no longer settled on the slot it just left (CAiFormationInstance::ClearSlotCaches)
			m.retryAt = 0;
		}
		return true;
	}
	// PARITY:MOVE-ATK-2 (CAiFormationInstance::Update): a turn of the facing under 108 degrees (1.8849558 rad) turns
	// the whole template about the centre: the unit-to-slot assignment stays and each slot is laid again from its
	// offset round the new centre and facing. A larger turn lays a new plan. True when the turn is kept this way.
	static bool RigidTurn(Num ofx, Num ofz, Num nfx, Num nfz) {
		const Num dot = ofx * nfx + ofz * nfz;      // both normalised
		return dot > Num(-0.30901699f);              // cos(108 degrees)
	}
	// kt1orderspread: the same turn or shift as SetGroupPose, but as a new group with the old one's places, so that the units still on the old
	// order keep theirs until their turn; 0: it needs a new plan. Its leader is still to be chosen (LeadCopy)
	int32_t CopyGroupPose(int32_t id, Num x, Num z, Num fx, Num fz) {
		const auto it = groups.find(id);
		if (it == groups.end() || std::isnan(x) || std::isnan(z) || std::isnan(fx) || std::isnan(fz)) return 0;
		const bool turned = fx != it->second.fx || fz != it->second.fz;
		if (turned && !RigidTurn(it->second.fx, it->second.fz, fx, fz)) return 0;
		Group g = it->second;
		g.ids.clear();
		g.cx = x;
		g.cz = z;
		if (turned) {
			g.fx = fx;
			g.fz = fz;
			g.rx = fz;
			g.rz = -fx;
		}
		LeadState lead;
		if (const auto l = leads.find(id); l != leads.end()) lead.priority = l->second.priority;
		groups[++lastGroup] = std::move(g);
		leads[lastGroup] = std::move(lead);
		return lastGroup;
	}
	// the leader of a copy, before any unit holds a place in it: the old one while it is one of the members, else as when a leader is lost
	void LeadCopy(int32_t id, const std::vector<UnitId>& members) {   // members: sorted
		const auto in = [&members](UnitId u) { return std::binary_search(members.begin(), members.end(), u); };
		Group& g = groups[id];
		if (!in(g.leader)) g.leader = NextLeader(leads[id].priority, in);
	}
	// before more units get their places: the leader may be lost since the last ones did
	template<class L> void LeadStarted(int32_t id, const L& living) {
		if (LeaderOf(id, living) != -1) LeaderNow(id, living);   // DESIGN: -1 nobody holds a place yet: the planned one stays
	}
	bool SetGroupPose(int32_t id, Num x, Num z, Num fx, Num fz, Num mu) {
		const auto it = groups.find(id);
		if (it == groups.end()) return false;
		if (std::isnan(x) || std::isnan(z) || std::isnan(fx) || std::isnan(fz)) return false;
		Group& g = it->second;
		const bool turned = fx != g.fx || fz != g.fz;
		if (!turned) return SetGroupCentre(id, x, z, mu);
		if (!RigidTurn(g.fx, g.fz, fx, fz)) return false;
		g.cx = x;
		g.cz = z;
		g.fx = fx;
		g.fz = fz;
		g.rx = fz;                                   // across, to the right of the facing (as FormationLayout)
		g.rz = -fx;
		for (auto& kv: held) {
			HoldRecord& m = kv.second;
			if (m.group != id) continue;
			SlotWorld(g.cx, g.cz, g.fx, g.fz, g.rx, g.rz, m.across, m.behind, mu, m.x, m.z);
			m.fx = fx;
			m.fz = fz;
			m.settledSet = false;
			m.retryAt = 0;
		}
		return true;
	}
	// a group that no held unit is of any more goes
	void DropEmptyGroups() {
		for (auto it = groups.begin(); it != groups.end();) {
			bool used = false;
			for (const int32_t id : it->second.ids) {
				if (used) break;
				const auto h = held.find(id);
				used = used || (h != held.end() && h->second.group == it->first);
				const auto n = next.find(id);
				used = used || (n != next.end() && std::any_of(n->second.begin(), n->second.end(), [&](const HoldRecord& m) { return m.group == it->first; }));
			}
			used = used || (!batches.empty() && Starting(it->first));
			if (!used) {
				leads.erase(it->first);
				aims.erase(it->first);
			}
			it = used ? std::next(it) : groups.erase(it);
		}
	}
};

} // namespace KT1::Core::Formations

#endif

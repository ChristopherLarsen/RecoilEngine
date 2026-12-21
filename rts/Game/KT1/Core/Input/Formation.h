/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What a right press, drag and release on the ground orders (gamedata/frm_layout.lua L.Release; owner design 2026-10-27 F). No
// engine include.

#ifndef KT1_CORE_INPUT_FORMATION_H
#define KT1_CORE_INPUT_FORMATION_H

#include "../Formations/FormationLayout.h"
#include "../HudMarks/MarkHeight.h"
#include "Queue.h"

#include <cmath>
#include <numbers>

namespace KT1::Core::Input {

namespace F = Formations;

// Static unit models face +Z at zero yaw. A ghost uses the accepted formation
// direction, including while the cursor is waiting for the next facing update.
inline float GhostYaw(float fx, float fz) {
	return std::atan2(fx, fz) * (180.0f / std::numbers::pi_v<float>);
}
// PARITY: over water every unit's ghost stands on the surface, an amphibious walker's too
inline float GhostHeight(float ground, bool flying) {
	constexpr float clearance = 1.0f, airLift = 8.0f; // elmos above the placement plane
	return HudMarks::MarkHeight(ground) + (flying ? airLift : clearance);
}
inline float GhostOpacity(float iconAlpha, float orderOpacity) {
	constexpr float opacity = 0.42f;
	return opacity * std::clamp(1.0f - iconAlpha, 0.0f, 1.0f) * std::clamp(orderOpacity, 0.0f, 1.0f);
}

constexpr int CMD_FORMATION = 39410;      // DESIGN: the formation order's id
constexpr float TRAVEL_DRAG = 24.0f;      // DESIGN (2026-10-27): map units; a longer drag moves the group as one
constexpr float PREVIEW_ORIENT_S = 0.52f;         // DESIGN (03-037): seconds the drag preview keeps the press facing (original 0.5 s)
constexpr float PREVIEW_ORIENT_MIN_SQ = 0.0026f;  // DESIGN (03-037): elmos^2, the least move that re-orients the preview (original 0.0025)

struct PreviewFacing {
	float timeLeft = PREVIEW_ORIENT_S;   // the one-shot countdown; never re-armed on an accept
	Point last;                          // the last accepted mouse point; the press at first
};

// UI-149 R6/R7, UI-150 R4: the first placement appears as soon as the drag clears
// the click threshold. The one-shot timer (03-037) gates changes of facing after that.
// A point too close to the last acceptance or the destination never changes the facing.
inline bool TickPreviewFacing(PreviewFacing& state, float dt, const Point& finish, const Point& mouse, float& fx, float& fz, bool firstPlacement = false) {
	state.timeLeft -= dt;
	if (state.timeLeft < 0.0f) state.timeLeft = 0.0f;
	if (state.timeLeft > 0.0f && !firstPlacement) return false;
	const auto sq = [](const Point& a, const Point& b) {
		const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		return dx * dx + dy * dy + dz * dz;
	};
	if (sq(mouse, state.last) < PREVIEW_ORIENT_MIN_SQ || sq(mouse, finish) < PREVIEW_ORIENT_MIN_SQ) return false;
	state.last = mouse;
	F::Facing(mouse.x - finish.x, mouse.z - finish.z, fx, fz);
	return true;
}

struct FormationValues {
	F::LayoutValues layout;
	std::vector<F::RankPoint> ranks;
};
struct FormationUnit {
	F::Member member;
	bool transported = false, mobile = false;
};
struct Release {
	Point press;                          // the destination and the centre of the front rank
	std::optional<Point> release;         // the drag's end; none: a click
	bool ctrl = false;
	int pick = -1;                        // the shape toggle's choice, -1: none
	int order = 0;                        // the order the click would give
};
struct FormationOrder {
	std::vector<int> units;
	int cmd = 0;
	std::vector<float> params;
};
struct Decision {
	std::vector<FormationOrder> orders;   // in the order to give them
	std::optional<F::Plan> plan;
	bool travel = false;
	std::vector<int> sent, dropped;       // without a place: sent to the destination, left out
};

template<class CanStand>                  // canStand(unit, x, z)
Decision Decide(const Release& d, std::vector<FormationUnit> units, CanStand canStand, const FormationValues& values) {
	Decision out;
	std::erase_if(units, [](const FormationUnit& u) { return u.transported; });
	std::sort(units.begin(), units.end(), [](const auto& a, const auto& b) { return a.member.id < b.member.id; });
	std::vector<F::Member> mobile;
	std::vector<int> fixed;
	for (const auto& u: units) {
		if (u.mobile) mobile.push_back(u.member);
		else fixed.push_back(u.member.id);
	}
	const std::vector<float> dest{d.press.x, d.press.y, d.press.z};
	const auto order = [&](const std::vector<int>& ids, int cmd, const std::vector<float>& params) { if (!ids.empty()) out.orders.push_back({ids, cmd, params}); };
	// MOV-PAR M-2 (parity plan 3): a plain click with more than one mobile unit spreads them to formation slots round the
	// point, as Ctrl did (was: every unit to the point); a single unit still goes to the exact point
	if (mobile.empty() || (!d.release && mobile.size() == 1)) {     // the plain order at the point
		std::vector<int> ok;
		for (const auto& u: units) (!u.mobile || canStand(u.member.id, d.press.x, d.press.z) ? ok : out.dropped).push_back(u.member.id);
		order(ok, d.order, dest);
		return out;
	}
	float fx = 0.0f, fz = 0.0f;
	if (d.release) {
		const float dx = d.release->x - d.press.x, dz = d.release->z - d.press.z;
		F::Facing(dx, dz, fx, fz);
		out.travel = std::sqrt(dx * dx + dz * dz) / HudKit::ELMOS_PER_MU >= TRAVEL_DRAG;
	} else {                              // a click: facing from the group's centre towards the point; never travel (no speed matching)
		float cx = 0.0f, cz = 0.0f;
		for (const auto& m: mobile) {
			cx += m.x;
			cz += m.z;
		}
		const auto n = static_cast<float>(mobile.size());
		F::Facing(d.press.x - cx / n, d.press.z - cz / n, fx, fz);
	}
	const auto kind = F::Shape(mobile, d.pick);
	F::Plan plan;
	const auto rankWidth = [&](int32_t n) { return F::RankWidthTable(values.ranks, n); };
	// The preview, click centring and passability checks all use the same layer grids as Move.
	const auto layout = [&](const F::PlanOrder& o) {
		if (F::TypeOf(mobile) != F::FormationType::Mixed) {
			F::MakePlan(mobile, o, values.layout, rankWidth, plan);
			return;
		}
		F::LayerPlans layers;
		F::PlanLayers(mobile, o, values.layout, rankWidth, layers);
		plan = std::move(layers.ground);
		plan.type = F::FormationType::Mixed;
		plan.slot = std::max(plan.slot, layers.air.slot);
		plan.slots.insert(plan.slots.end(), layers.air.slots.begin(), layers.air.slots.end());
		std::sort(plan.slots.begin(), plan.slots.end(), [](const F::Slot& a, const F::Slot& b) { return a.id < b.id; });
	};
	Point at = d.press;                   // where the slots are laid from: a drag's front rank is at the press
	for (;;) {                            // until every slot is a place
		plan = {};
		F::PlanOrder o;
		o.x = d.press.x;
		o.z = d.press.z;
		o.fx = fx;
		o.fz = fz;
		o.kind = static_cast<float>(kind);
		o.mu = HudKit::ELMOS_PER_MU;
		layout(o);
		if (!d.release && !plan.slots.empty()) {
			// MOV-PAR M-2: a click's block is centred on the point (the slots' mean), not its front rank
			float sx = 0.0f, sz = 0.0f;
			for (const auto& s: plan.slots) {
				sx += s.x;
				sz += s.z;
			}
			const auto n = static_cast<float>(plan.slots.size());
			o.x = d.press.x + (d.press.x - sx / n);
			o.z = d.press.z + (d.press.z - sz / n);
			plan = {};
			layout(o);
			at.x = o.x;
			at.z = o.z;
		}
		std::vector<int> bad;
		for (const auto& s: plan.slots) if (!canStand(s.id, s.x, s.z)) bad.push_back(s.id);
		if (bad.empty()) break;
		std::erase_if(mobile, [&](const F::Member& m) {
			if (std::find(bad.begin(), bad.end(), m.id) == bad.end()) return false;
			(canStand(m.id, d.press.x, d.press.z) ? out.sent : out.dropped).push_back(m.id);
			return true;
		});
	}
	std::vector<int> ids;
	for (const auto& s: plan.slots) ids.push_back(s.id);
	// DS-000095: the order's point is the press, as the original's command target; the lines, the marker and a patrol use
	// it. A click whose slots are laid from another origin adds that origin (FormationParams).
	std::vector<float> params{d.press.x, d.press.y, d.press.z, fx, fz, static_cast<float>(kind), out.travel ? 1.0f : 0.0f, static_cast<float>(d.order)};
	constexpr float SAME_POINT = 0.01f;   // DESIGN: elmos; under it the two points are one
	if (std::abs(at.x - d.press.x) > SAME_POINT || std::abs(at.z - d.press.z) > SAME_POINT) params.insert(params.end(), {at.x, at.z});
	order(ids, CMD_FORMATION, params);
	std::sort(out.sent.begin(), out.sent.end());
	std::sort(out.dropped.begin(), out.dropped.end());
	order(out.sent, d.order, dest);
	order(fixed, d.order, dest);          // rally (structures)
	out.plan = std::move(plan);
	return out;
}

// cmd-form-attack-unit (the original's FormAttack): a right-press on an enemy unit with a group, nothing armed and
// Attack as the default command starts a formation attack
// DS-000052: Alt on a ground move is attack-move on the overview map too (REQ UI-141, as the main view)
inline int GroundMoveCommand(bool alt, int move, int fight) { return alt ? fight : move; }
inline bool FormAttackPress(size_t selected, bool armed, bool attackDefault, bool unitHit, bool allied) {
	return selected >= 2 && !armed && attackDefault && unitHit && !allied;
}
// the orders it gives: a drag is a formation fight to the slots (shift: appended) then the attack, queued after it;
// a click is the plain attack (shift: appended)
struct FormAttackPlan { bool fight; bool fightShift; bool attackShift; };
inline FormAttackPlan PlanFormAttack(bool dragged, bool shift) {
	return dragged ? FormAttackPlan{true, shift, true} : FormAttackPlan{false, false, shift};
}

} // namespace KT1::Core::Input

#endif

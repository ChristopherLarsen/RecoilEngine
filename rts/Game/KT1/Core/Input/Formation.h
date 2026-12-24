/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What a right press, drag and release on the ground orders (gamedata/frm_layout.lua L.Release; owner design 2026-10-27 F). No
// engine include.

#ifndef KT1_CORE_INPUT_FORMATION_H
#define KT1_CORE_INPUT_FORMATION_H

#include "../Formations/FormationLayout.h"
#include "../HudMarks/MarkHeight.h"
#include "Queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace KT1::Core::Input {

namespace F = Formations;

constexpr float GHOST_ALPHA = 0.2f;                                 // PARITY: effects/mesh.fx:3229 UnitPlacePS
constexpr std::array<float, 3> GHOST_COLOUR{216.0f / 255.0f, 216.0f / 255.0f, 0.0f};   // PARITY:faf-re CWldSession.cpp:11303, 11407: 0xD8D8D800, whatever the army or order
// Static unit models face +Z at zero yaw. A ghost uses the accepted formation
// direction, including while the cursor is waiting for the next facing update.
inline float GhostYaw(float fx, float fz) {
	return std::atan2(fx, fz) * (180.0f / std::numbers::pi_v<float>);
}
// PARITY:faf-re CWldSession.cpp:11364-11365: the ground or the water over it, plus the unit's height and its elevation: an
// aircraft's flying height, a submarine's depth below 0. No tilt on a slope (:11392).
inline float GhostHeight(float ground, float sizeY, float elevation) { return HudMarks::MarkHeight(ground) + sizeY + elevation; }
// the order opacity option is ours. No fade with the zoom: a copy goes at its model's own cut-off (PARITY:faf-re CWldSession.cpp:11329-11407)
inline float GhostOpacity(float orderOpacity) { return GHOST_ALPHA * std::clamp(orderOpacity, 0.0f, 1.0f); }

constexpr int CMD_FORMATION = 39410;      // DESIGN: the formation order's id
// OR10: only time tells a plain move from a formation move. A button let go before this is a plain move, however far the
// mouse went; held as long as this it is a formation move, also with the mouse at rest.
constexpr float PREVIEW_ORIENT_S = 0.5f;          // PARITY:faf-re CFormation.cpp:132, CWldSession.cpp:9461-9464: seconds
constexpr float PREVIEW_ORIENT_MIN_SQ = 0.16f;    // PARITY:faf-re CFormation.cpp:176: elmos^2, 0.05 map units, the least move that turns the group

struct PreviewFacing {
	float timeLeft = PREVIEW_ORIENT_S;   // the one-shot countdown; never re-armed on an accept
	Point last;                          // the last accepted mouse point; the press at first
};

// The one-shot timer (03-037) runs from the press. firstPlacement: an armed order's drag (UI-149 R3, ours) shows its first
// placement at once; the timer then gates changes of facing.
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

// the pointer is far enough from the press to choose a direction
inline bool Turns(const Point& press, const Point& at) {
	const float dx = at.x - press.x, dy = at.y - press.y, dz = at.z - press.z;
	return dx * dx + dy * dy + dz * dz >= PREVIEW_ORIENT_MIN_SQ;
}

struct FormationValues {
	F::LayoutValues layout;
	std::vector<F::RankPoint> ranks;
};
struct FormationUnit {
	F::Member member;
	bool transported = false, mobile = false;
	std::optional<std::array<float, 2>> queued{};   // x, z of its last queued place, with Shift: the heading starts there
};
struct Release {
	Point press;                          // the destination and the centre of the front rank
	std::optional<Point> release;         // the point a formation move faces; none: the way the group comes
	bool ctrl = false;
	int pick = -1;                        // the shape toggle's choice, -1: none
	int order = 0;                        // the order the click would give
	bool settled = false;                 // OR10: held for PREVIEW_ORIENT_S: a formation move (one pace, together), else a plain move
};
struct FormationOrder {
	std::vector<int> units;
	int cmd = 0;
	std::vector<float> params;
};
struct Decision {
	std::vector<FormationOrder> orders;   // in the order to give them
	std::optional<F::Plan> plan;
	std::optional<F::Plan> lone;          // a held move of one unit: its place and facing for the preview alone
	bool travel = false;
	std::vector<int> dropped;             // a lone unit that cannot stand at the point: left out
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
	// point, as Ctrl did (was: every unit to the point); a single unit always gets the plain order (PARITY:faf-re CWldSession.cpp:9608)
	float fx = 0.0f, fz = 0.0f;
	if (d.settled && d.release) F::Facing(d.release->x - d.press.x, d.release->z - d.press.z, fx, fz);
	else {                                // facing from the group's centre towards the point
		float cx = 0.0f, cz = 0.0f;
		for (const auto& u: units) if (u.mobile) {
			cx += u.queued ? (*u.queued)[0] : u.member.x;
			cz += u.queued ? (*u.queued)[1] : u.member.z;
		}
		const auto n = static_cast<float>(std::max<size_t>(mobile.size(), 1));
		F::Facing(d.press.x - cx / n, d.press.z - cz / n, fx, fz);
	}
	if (mobile.size() <= 1) {             // the plain order at the point
		std::vector<int> ok;
		for (const auto& u: units) (!u.mobile || canStand(u.member.id, d.press.x, d.press.z) ? ok : out.dropped).push_back(u.member.id);
		order(ok, d.order, dest);
		// PARITY:faf-re CWldSession.cpp:11329-11407 has no least number: one unit shows its copy too
		if (d.settled && !mobile.empty() && std::find(ok.begin(), ok.end(), mobile[0].id) != ok.end()) {
			out.lone.emplace();
			out.lone->fx = fx;
			out.lone->fz = fz;
			F::Slot s;
			s.id = mobile[0].id;
			s.x = d.press.x;
			s.z = d.press.z;
			out.lone->slots.push_back(s);
		}
		return out;
	}
	out.travel = d.settled;               // the formation move keeps one pace, whatever the drag's length
	const auto kind = F::Shape(mobile, d.pick);
	F::Plan plan;
	const auto rankWidth = [&](int32_t n) { return F::RankWidthTable(values.ranks, n); };
	// The preview and the passability checks use the same layer grids as Move.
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
	// MO3b: the front rank is at the press, for a click as for a formation move (PARITY:faf-re CAiFormationInstance.cpp:3059-3060, 3225-3270).
	// No unit is left out: one whose slot is blocked goes to the nearest free cell, which the rule finds (4052-4101)
	F::PlanOrder o;
	o.x = d.press.x;
	o.z = d.press.z;
	o.fx = fx;
	o.fz = fz;
	o.kind = static_cast<float>(kind);
	o.mu = HudKit::ELMOS_PER_MU;
	layout(o);
	std::vector<int> ids;
	for (const auto& s: plan.slots) ids.push_back(s.id);
	// DS-000095: the order's point is the press, as the original's command target; the lines, the marker and a patrol use
	// it.
	std::vector<float> params{d.press.x, d.press.y, d.press.z, fx, fz, static_cast<float>(kind), out.travel ? 1.0f : 0.0f, static_cast<float>(d.order)};
	order(ids, CMD_FORMATION, params);
	order(fixed, d.order, dest);          // rally (structures)
	out.plan = std::move(plan);
	return out;
}

// cmd-form-attack-unit (the original's FormAttack): a right-press on an enemy unit with a group, nothing armed and
// Attack as the default command starts a formation attack. One unit's press shows its copy at the press while held, but
// its order stays the plain attack (PARITY:faf-re CWldSession.cpp:10149-10150, 11358; CFormation.cpp:251, 312-315)
// DS-000052: Alt on a ground move is attack-move on the overview map too (REQ UI-141, as the main view)
inline int GroundMoveCommand(bool alt, int move, int fight) { return alt ? fight : move; }
inline bool FormAttackPress(size_t selected, bool armed, bool attackDefault, bool unitHit, bool allied) {
	return selected >= 1 && !armed && attackDefault && unitHit && !allied;
}
// the orders it gives: a settled press is a formation fight to the slots (shift: appended) then the attack, queued after it;
// a click is the plain attack (shift: appended)
struct FormAttackPlan { bool fight; bool fightShift; bool attackShift; };
inline FormAttackPlan PlanFormAttack(size_t units, bool settled, bool shift) {
	return settled && units > 1 ? FormAttackPlan{true, shift, true} : FormAttackPlan{false, false, shift};
}

} // namespace KT1::Core::Input

#endif

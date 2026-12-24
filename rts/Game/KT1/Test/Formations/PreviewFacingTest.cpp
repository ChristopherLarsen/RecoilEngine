/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 preview-facing cases (03-037): the timed re-orient gate of a right-drag formation preview
// (Core/Input/Formation.h TickPreviewFacing). finish and the press are (100, 0, 100) throughout; a far mouse
// at (103, 0, 104) faces (3, 4) normalised, exactly (0.6, 0.8).

#include "Game/KT1/Core/Input/Formation.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Input;

KT1_CASE("FORMATION-GHOST", "placement models follow accepted facing, clear water and fade at icon zoom") {
	KT1_CHECK(GhostYaw(0, 1) == 0 && std::fabs(GhostYaw(1, 0) - 90.0f) < 0.01f);
	KT1_CHECK(std::fabs(GhostYaw(-1, 0) + 90.0f) < 0.01f);
	KT1_CHECK(GhostHeight(-50, 4, 0) == 4 && GhostHeight(120, 4, 0) == 124);   // PARITY:faf-re CWldSession.cpp:11364-11365
	KT1_CHECK(GhostHeight(120, 4, 112) == 236 && GhostHeight(-50, 6, -12) == -6);
	KT1_CHECK(GhostOpacity(1, 1) == 0 && GhostOpacity(0, 0) == 0 && GhostOpacity(0.5f, 1) > 0);
	KT1_CHECK(GhostOpacity(0, 1) == 0.2f);                                // PARITY: effects/mesh.fx:3229
	KT1_CHECK(GHOST_COLOUR[0] == GHOST_COLOUR[1] && GHOST_COLOUR[2] == 0); // yellow for a red army too: no army colour
}

KT1_CASE("INPUT-OR10-LONE", "UI-149 R6: a held move of one unit shows its copy at the point, facing the mouse; a quick one shows none") {
	std::vector<FormationUnit> one(1);
	one[0].mobile = true;
	one[0].member.id = 7;
	const auto stands = [](int, float, float) { return true; };
	Release d;
	d.press = {100, 0, 100};
	d.release = Point{110, 0, 100};
	d.settled = true;
	const auto held = Decide(d, one, stands, {});
	KT1_CHECK(held.lone && !held.plan && held.lone->slots.size() == 1 && held.lone->slots[0].id == 7);
	KT1_CHECK(held.lone && held.lone->slots[0].x == 100 && held.lone->fx == 1 && held.lone->fz == 0);
	KT1_CHECK(held.orders.size() == 1 && held.orders[0].cmd == d.order && held.orders[0].params.size() == 3);   // still the plain order
	KT1_CHECK(!Decide(d, one, [](int, float, float) { return false; }, {}).lone);
	d.settled = false;
	KT1_CHECK(!Decide(d, one, stands, {}).lone);
}

KT1_CASE("INPUT-OR10-SHIFT", "a held or quick move faces from the last queued places, without them from the units") {
	std::vector<FormationUnit> two(2);
	for (int i = 0; i < 2; ++i) {
		two[i].mobile = true;
		two[i].member.id = i + 1;
		two[i].member.role = F::Role::Front;
		two[i].member.x = 100;
		two[i].member.z = 0;
	}
	const auto stands = [](int, float, float) { return true; };
	Release d;
	d.press = {100, 0, 100};
	d.settled = true;
	const auto rest = Decide(d, two, stands, {});
	KT1_CHECK(rest.plan && rest.plan->fx == 0 && rest.plan->fz == 1);
	for (auto& u: two) u.queued = std::array<float, 2>{0, 100};
	const auto queued = Decide(d, two, stands, {});
	KT1_CHECK(queued.plan && queued.plan->fx == 1 && queued.plan->fz == 0);
	d.settled = false;
	const auto quick = Decide(d, two, stands, {});                          // PARITY:faf-re CWldSession.cpp:9603-9606
	KT1_CHECK(quick.plan && !quick.travel && quick.plan->fx == 1 && quick.plan->fz == 0);
}

namespace {

// a press at (100, 0, 100): the countdown armed, the last accepted point at the press
PreviewFacing AtPress() {
	PreviewFacing s;
	s.last = {100, 0, 100};
	return s;
}

const Point FINISH{100, 0, 100};
const Point FAR{103, 0, 104};

} // namespace

KT1_CASE("FRM-PREVIEW-MIXED", "03-033/043: drag and click preview the same air and ground slots as the rule") {
	std::vector<FormationUnit> units(4);
	for (int i = 0; i < 4; ++i) {
		units[i].mobile = true;
		units[i].member.id = i + 1;
		units[i].member.role = F::Role::Front;
		units[i].member.fly = i % 2 == 0;
	}
	Release d;
	d.press = {300, 0, 400};
	d.order = 10;
	for (const bool drag: {false, true}) {
		if (drag) d.release = Point{300, 0, 700};
		d.settled = drag;
		const auto result = Decide(d, units, [](int, float, float) { return true; }, {});
		KT1_CHECK(result.plan && result.plan->type == F::FormationType::Mixed && result.plan->slots.size() == 4);
		KT1_CHECK(result.orders.size() == 1 && result.travel == drag);
		F::Batch batch;
		batch.params = result.orders.front().params;
		const auto p = batch.Params();
		KT1_CHECK(p.x == d.press.x && p.z == d.press.z);
		std::vector<F::Member> members;
		for (const auto& u: units) members.push_back(u.member);
		F::LayerPlans synced;
		F::PlanLayers(members, {p.LayX(), p.LayZ(), p.fx, p.fz, p.kind, 8}, {}, [](int n) { return n; }, synced);
		for (const auto& layer: {synced.ground, synced.air})
			for (const auto& s: layer.slots) KT1_CHECK(result.plan->slots[s.id - 1] == s);
		KT1_CHECK(p.LayX() == d.press.x && p.LayZ() == d.press.z);   // MO3b: the front rank on the point
	}
}

KT1_CASE("FRM-PREVIEW-FIRST", "UI-150-E: show the first drag mark immediately, then gate reorientation") {
	auto s = AtPress();
	float fx = 0, fz = 0;
	KT1_CHECK(!TickPreviewFacing(s, 0, FINISH, FINISH, fx, fz, true));
	KT1_CHECK(TickPreviewFacing(s, 0.01f, FINISH, FAR, fx, fz, true));
	KT1_CHECK(fx == 0.6f && fz == 0.8f && s.timeLeft > 0.0f);
	const Point east{110, 0, 100};
	KT1_CHECK(!TickPreviewFacing(s, 0.1f, FINISH, east, fx, fz));
	KT1_CHECK(fx == 0.6f && fz == 0.8f && s.last.x == FAR.x);
	KT1_CHECK(TickPreviewFacing(s, 0.42f, FINISH, east, fx, fz));
	KT1_CHECK(fx == 1.0f && fz == 0.0f);
}

KT1_CASE("FRM-PREVIEW-GATE", "03-037: no re-orient while the 0.5 s countdown runs (0.30 + 0.19 s); the next tick accepts with facing (0.6, 0.8)") {
	auto s = AtPress();
	float fx = -1.0f, fz = -1.0f;
	KT1_CHECK(!TickPreviewFacing(s, 0.30f, FINISH, FAR, fx, fz) && fx == -1.0f && fz == -1.0f);
	KT1_CHECK(!TickPreviewFacing(s, 0.19f, FINISH, FAR, fx, fz) && fx == -1.0f && fz == -1.0f);   // 0.49 s in all
	KT1_CHECK(s.timeLeft > 0.0f && s.last.x == 100.0f && s.last.z == 100.0f);
	KT1_CHECK(TickPreviewFacing(s, 0.02f, FINISH, FAR, fx, fz));
	KT1_CHECK(fx == 0.6f && fz == 0.8f);
	KT1_CHECK(s.timeLeft == 0.0f && s.last.x == 103.0f && s.last.z == 104.0f);
}

KT1_CASE("FRM-PREVIEW-MINMOVE", "03-037: a mouse 0.3 elmos from the last accepted point (under 0.05 map units, 0.4 elmos) is refused, last unchanged; 0.5 elmos accepts") {
	auto s = AtPress();
	float fx = -1.0f, fz = -1.0f;
	KT1_CHECK(TickPreviewFacing(s, PREVIEW_ORIENT_S, FINISH, FAR, fx, fz));   // last = (103, 0, 104), timer spent
	fx = -1.0f;
	fz = -1.0f;
	KT1_CHECK(!TickPreviewFacing(s, 0.1f, FINISH, {103.3f, 0, 104}, fx, fz));
	KT1_CHECK(fx == -1.0f && fz == -1.0f && s.last.x == 103.0f && s.last.z == 104.0f);
	KT1_CHECK(TickPreviewFacing(s, 0.1f, FINISH, {103.5f, 0, 104}, fx, fz));
	KT1_CHECK(s.last.x == 103.5f && s.last.z == 104.0f && s.timeLeft == 0.0f);
}

KT1_CASE("FRM-PREVIEW-FINISH", "03-037: a mouse 0.3 elmos from the finish point is refused however far from last; a far mouse accepts at once next tick (the timer is one-shot, never re-armed)") {
	auto s = AtPress();
	float fx = -1.0f, fz = -1.0f;
	KT1_CHECK(TickPreviewFacing(s, PREVIEW_ORIENT_S, FINISH, FAR, fx, fz));   // last = (103, 0, 104), timer spent
	fx = -1.0f;
	fz = -1.0f;
	KT1_CHECK(!TickPreviewFacing(s, 0.01f, FINISH, {100.3f, 0, 100}, fx, fz));
	KT1_CHECK(fx == -1.0f && fz == -1.0f && s.last.x == 103.0f && s.last.z == 104.0f);
	KT1_CHECK(TickPreviewFacing(s, 0.01f, FINISH, {110, 0, 110}, fx, fz));   // 0.01 s << 0.5 s: not re-armed
	KT1_CHECK(s.last.x == 110.0f && s.last.z == 110.0f && s.timeLeft == 0.0f);
}

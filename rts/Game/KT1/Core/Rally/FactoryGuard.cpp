/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core: fac_guard.lua's decisions (FactoryGuard.h). No engine include.

#include "FactoryGuard.h"

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Rally {

namespace {
constexpr float WAIT_S = 3.0f;           // DESIGN (fac_guard.lua WAIT_F): seconds to wait for a removal from B's queue to show
constexpr float LOOK_S = 0.1f;           // DESIGN (fac_guard.lua LOOK_F): seconds between looks
constexpr int32_t GUARD_GRACE_F = 2;     // DESIGN (fac_guard.lua `f > s.at + 2`): the guard reaches A's queue after the click
} // namespace

GuardAllow AllowGuard(const GuardFacts& f) {
	if (!f.guard || !f.orderedFactory || !f.hasTarget || !f.targetFactory) return GuardAllow::Pass;
	if (f.fromLua) return GuardAllow::Refuse;      // REQ FAC-002 v5 R9: a script's order is not taken
	if (f.targetSelf) return GuardAllow::Pass;
	return GuardAllow::Assist;                     // REQ FAC-002 v5 R10
}

int32_t StartFrames(Num assistStartS, int32_t fps) {
	return static_cast<int32_t>(DetMath::RoundHalfUp(assistStartS * static_cast<Num>(fps)));
}

int32_t LookFrames() { return Rate::Every(LOOK_S); }

void Waiting(std::span<const int32_t> queueCmds, bool building, std::vector<int32_t>& out) {
	out.clear();
	bool skip = building;
	for (const int32_t c: queueCmds) {
		if (c >= 0) continue;
		if (skip) skip = false;
		else out.push_back(c);
	}
}

SpareItems SpareOf(std::span<const int32_t> queueCmds, bool building, bool repeat, bool assists) {
	SpareItems out;
	Waiting(queueCmds, building, out.cmds);
	if (!out.cmds.empty() || !building || !repeat || assists) return out;
	Waiting(queueCmds, false, out.cmds);
	out.copyRunning = !out.cmds.empty();
	return out;
}

AssistAct AssistStep(AssistRecord& r, const AssistFacts& facts, int32_t f, int32_t startFrames) {
	if (!facts.alive) return AssistAct::Release;
	if (!facts.ownGuard && f > r.at + GUARD_GRACE_F) return AssistAct::Release;   // a new order of the player replaced it
	if (r.waiting) {
		// a removal from B's queue shows a frame or up to a second later (L7374, L7376); A starts only once B lost one (L7371)
		if (facts.targetQueue < r.n0) {
			r.waiting = false;
			return AssistAct::GiveAssistant;
		}
		if (f >= r.waitAt + Rate::Steps(WAIT_S)) {
			r.waiting = false;
			return AssistAct::WaitExpired;
		}
		return AssistAct::None;
	}
	// REQ FAC-002 v10 R10: the first start follows the click by the pack window whether B is mid-unit or holding its exit between
	// units (requiring B to be building let a longer exit hold push A's first start past the window, L15871, L15943)
	if (f >= r.at + startFrames && !facts.assistantBuilding && !facts.assistantHasBuild && facts.firstWaiting != 0) {
		r.waiting = true;
		r.n0 = facts.targetQueue;
		r.def = facts.firstWaiting;
		r.waitAt = f;
		return AssistAct::AskRemove;
	}
	return AssistAct::None;
}

} // namespace KT1::Core::Rally

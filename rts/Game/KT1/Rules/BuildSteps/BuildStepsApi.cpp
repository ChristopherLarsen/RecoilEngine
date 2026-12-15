/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: BuildStepsApi.h.

#include "BuildStepsSystem.h"

#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/SimContext.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::BuildSteps {

bool Active() { return Live() != nullptr; }

bool Working(const SimContext& context, int builder, int& target, bool& isFeature) {
	System* system = Live();
	return system != nullptr && system->Core().Working(builder, context.frame, target, isFeature);
}

bool Paused(const SimContext&, int unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return Live() != nullptr && u != nullptr && Paused(*u);
}

bool CaptureProgress(const SimContext&, int target, float& out) {
	System* system = Live();
	return system != nullptr && system->Core().CaptureProgress(target, out);
}

int BuiltBy(const SimContext&, int target) {
	System* system = Live();
	return system != nullptr ? system->Core().BuiltBy(target) : CB::NONE;
}

bool Paid(const SimContext&, int target, Core::Economy::Amounts& out) {
	System* system = Live();
	return system != nullptr && system->Core().PaidOf(target, out);
}

void ForgetPaid(const SimContext&, int target) {
	System* system = Live();
	if (system != nullptr && Check::MayWrite()) system->Do(System::Change(CB::Op::ForgetPaid, target));
}

bool FixedTime(int team) {
	const System* system = Live();
	return system != nullptr && system->Core().FixedTime(team);
}

void SetCheatFixed(int team, float seconds) {
	System* system = Live();
	if (system == nullptr || !Check::MayWrite()) return;
	CB::Input in = System::Change(CB::Op::CheatFixed, -1);
	in.other = team;
	in.value = seconds;
	system->Do(in);
}

std::span<const StepEvent> Events(const SimContext&) {
	System* system = Live();
	return system != nullptr ? system->Events() : std::span<const StepEvent>{};
}

} // namespace KT1::BuildSteps

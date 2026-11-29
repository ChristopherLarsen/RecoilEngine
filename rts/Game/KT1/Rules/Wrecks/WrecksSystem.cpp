/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: the system around the Core book, and where its reported values go. See WrecksSystem.h and KT1Wrecks.cpp.

#include "WrecksSystem.h"

#include <utility>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Sim/Misc/GlobalSynced.h"

namespace KT1::Wrecks {

void Give(bool checking, const char* column, int id, int index, int count, float value) {
	if (checking) {
		Check::Native(NAME, column, id, index, count, value);
	} else if (Trace::On(NAME)) {
		// in check mode the recorder takes Lua's answers (Check::Lua) under the same keys instead
		Trace::Output(NAME, column, {id, index, count}, {&value, 1});
	}
}

bool System::Checking() const { return Check::InCheck(NAME); }

void System::Reset(bool rateFix, float damageScale) {
	CW::Settings settings;
	settings.stepsPerSecond = Core::Rate::StepsPerSecond();
	settings.rateFix = rateFix;
	settings.damageScale = damageScale;
	settings.poseHold = config.pose_hold_s;
	settings.posePeriod = config.pose_period_s;
	bool hasWreckFeature = false;
	std::vector<CW::DefFacts> defs = ReadDefs(hasWreckFeature);
	book.Reset(settings, std::move(defs), hasWreckFeature, gs->frameNum);
	world.Reset(Checking());
	ready = true;
}

void System::EnsureReady() {
	if (!ready) Reset(true, config.explosion_damage_scale);
}

} // namespace KT1::Wrecks

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: the system around the Core book, and where its reported values go. See WrecksSystem.h and KT1Wrecks.cpp.

#include "WrecksSystem.h"

#include <utility>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Wrecks/WrecksSave.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/KT1Trace.h"
#include "Sim/Misc/GlobalConstants.h"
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
	settings.maxWrecks = config.max_wrecks;
	bool hasWreckFeature = false;
	std::vector<CW::DefFacts> defs = ReadDefs(hasWreckFeature);
	book.Reset(settings, std::move(defs), hasWreckFeature, gs->GetLuaSimFrame());
	book.SetValues(values);
	poses.clear();
	world.Reset(Checking());
	ready = true;
}

void System::EnsureReady() {
	if (!ready) Reset(config.rate_fix, config.explosion_damage_scale);
}

void System::Save(Core::Registry::Writer& out) const {
	out.Bool(ready);
	if (!ready) return;
	CW::SaveAccess::Save(book, out);
	out.U32(static_cast<uint32_t>(poses.size()));
	for (const auto& [feature, a] : poses) {
		out.I32(feature);
		for (const float v : a) out.F32(v);
	}
}

// a loaded save runs no gadget code, so no Reset came; the rate fix and damage scale are the save's
bool System::Load(Core::Registry::Reader& in) {
	if (!in.Bool()) return in.Ok();
	Reset(config.rate_fix, config.explosion_damage_scale);
	if (!CW::SaveAccess::Load(book, MAX_UNITS, MAX_FEATURES, gs->GetLuaSimFrame(), in)) return false;
	for (uint32_t n = in.U32(); n > 0 && in.Ok(); --n) {
		const int feature = in.I32();
		for (float& v : poses[feature]) v = in.F32();
	}
	return in.Ok();
}

} // namespace KT1::Wrecks

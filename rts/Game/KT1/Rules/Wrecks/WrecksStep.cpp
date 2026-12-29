/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: the call-ins and the step of eco_wrecks.lua, and its pass (WrecksSystem.h).

#include "Game/GameSetup.h"
#include "Game/KT1/Core/FxEvents/FxTypes.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Rules/BuildSteps/BuildStepsApi.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/MatchFreeze/MatchFreezeApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "WrecksSystem.h"

namespace KT1::Wrecks {

namespace {

// REQ ORD-014: what the cargo's fate says of its wreck
CW::Cargo CargoOf(int unit, int weaponDef) {
	namespace CD = Core::CargoDeath;
	CW::Cargo out;
	CargoDeath* rule = CargoDeath::Find();
	const CargoDeath::Fate* fate = rule != nullptr ? rule->FateOf(unit, weaponDef) : nullptr;
	if (fate == nullptr) return out;
	const CargoDeath::Fate f = *fate;
	rule->Flush();
	switch (f.kind) {
		case CD::REMOVE:
		case CD::COMMAND: out.kind = CW::Cargo::Kind::None; break;
		case CD::HOLD: out.kind = CW::Cargo::Kind::Hold; break;
		default:
			out.kind = CW::Cargo::Kind::At;
			out.x = f.x;
			out.z = f.z;
	}
	return out;
}

// port 02-053: a map prop (never a wreck of ours) made to hold this share of what it held
void Fade(CFeature& f, float share) {
	f.defResources.metal *= share;    // KT1 lint: allow direct-write callers test the mode first
	f.defResources.energy *= share;   // KT1 lint: allow direct-write callers test the mode first
	f.resources.metal *= share;       // KT1 lint: allow direct-write callers test the mode first
	f.resources.energy *= share;      // KT1 lint: allow direct-write callers test the mode first
}

// a damaged map prop: its full value falls with its health; what a builder already took counts towards that (ECO-008 v4)
void Wear(CFeature& f, float share) {
	f.defResources.metal *= share;    // KT1 lint: allow direct-write callers test the mode first
	f.defResources.energy *= share;   // KT1 lint: allow direct-write callers test the mode first
	f.resources.metal = std::min(f.resources.metal, f.defResources.metal);      // KT1 lint: allow direct-write callers test the mode first
	f.resources.energy = std::min(f.resources.energy, f.defResources.energy);   // KT1 lint: allow direct-write callers test the mode first
}

// port 02-053: the match option kt1_natural_reclaim scales every map prop once, as the match starts
void ScaleProps(const CW::Book& book) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find("kt1_natural_reclaim");
	if (it == options.end() || it->second.empty()) return;
	const float share = std::max(0.0f, static_cast<float>(std::atof(it->second.c_str())));
	for (const int id : featureHandler.GetActiveFeatureIDs()) {
		CFeature* f = featureHandler.GetFeature(id);
		if (f != nullptr && !book.Ours(id)) Fade(*f, share);
	}
}

} // namespace

const CW::Angles* System::PoseOf(int feature) const {
	const auto it = poses.find(feature);
	return it != poses.end() ? &it->second : nullptr;
}

void System::UnitDamaged(int unit, float damage, bool paralyzer) {
	EnsureReady();
	const Check::Running scope(NAME, false);
	book.Damaged(unit, damage, paralyzer, world);
}

void System::UnitDestroyed(int unit, int def, int weaponDef) {
	EnsureReady();
	const CW::Cargo cargo = CargoOf(unit, weaponDef);
	const Check::Running scope(NAME, false);
	CW::Death death;
	death.unit = unit;
	death.def = def;
	death.frame = gs->GetLuaSimFrame();
	death.inFactory = BuildSteps::BuiltBy(Doors::Now(), unit) >= 0;
	death.cargo = cargo;
	const CW::Result result = book.Died(death, world);
	made.erase(unit);
	if (keepMade && result.outcome != CW::Outcome::Pending) {
		const char* why = result.outcome == CW::Outcome::Held ? "held" : CW::Reason(result.outcome);
		made[unit].why = why != nullptr ? why : "cargo";
	}
}

float System::FeatureDamaged(int feature, float damage, int weaponDef) {
	EnsureReady();
	const Check::Running scope(NAME, Checking());
	if (MatchFreezeApi::Frozen()) damage = 0.0f;
	CFeature* f = book.Ours(feature) ? nullptr : featureHandler.GetFeature(feature);
	if (f != nullptr && f->health > 0.0f && damage > 0.0f && Check::MayWrite())
		Wear(*f, std::max(0.0f, f->health - damage) / f->health);   // port 02-053
	return book.FeatureDamaged(feature, damage, weaponDef >= 0, world);
}

void System::FeatureDestroyed(int feature) {
	EnsureReady();
	book.FeatureDestroyed(feature);
	if (poses.erase(feature) > 0) Fx::ClearWreckPose(feature);
}

void System::Step(int frame) {
	EnsureReady();
	const Check::Running scope(NAME, Checking());
	if (frame == 1 && Check::MayWrite()) ScaleProps(book);   // DESIGN: the first step, every map prop is placed; port 02-053: not in check mode
	book.Begin(frame);
	CW::DeathPose pose;
	for (CW::Pause pause = book.Next(world); pause.kind != CW::Pause::Kind::None; pause = book.Next(world)) {
		if (pause.kind == CW::Pause::Kind::Poses) {
			std::vector<CW::PoseNow> answers(pause.features.size());
			for (size_t i = 0; i < answers.size(); ++i) {
				const CW::Angles* a = PoseOf(pause.features[i]);
				if (a == nullptr) continue;
				answers[i].has = true;
				answers[i].angles = *a;
				answers[i].moving = Fx::WreckMoving(pause.features[i]);
			}
			book.Poses(answers, world);
		} else if (pause.kind == CW::Pause::Kind::Pose) {
			pose = {};
			float rx = 0, rz = 0;
			if (UnitScripts::TakeDeathPose(pause.unit, rx, rz)) pose = {true, rx, rz};
			book.Pose(pose, world);
		} else {
			const CW::Placed p = pause.placed;
			if (keepMade) made[p.wreck.unit] = {"", p, pose, frame};
			if (CFeature* f = featureHandler.GetFeature(p.feature); f != nullptr && Check::MayWrite())
				UnitScripts::PoseWreck(p.wreck.unit, p.wreck.def, *f);   // it lies as its model's own death clip left it
			if (p.posed) {
				poses[p.feature] = p.laid;
				Fx::SetWreckPose(p.feature, p.laid[0], p.laid[1], p.laid[2]);   // DESIGN (engine order): pitch, yaw, roll
			}
			Fx::WreckPlaced(p.feature, p.wreck.unit, p.wreck.fxDeathStep);   // it may slide, and be pushed
		}
	}
}

} // namespace KT1::Wrecks

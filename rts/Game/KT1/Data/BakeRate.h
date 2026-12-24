/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data: the step rate a baked file was made for (SIM-10HZ-PLAN step 2a). A baked definition holds values a step (turn
// rates, accelerations, gravity), so a file made for 30 steps a second gives wrong units in an engine of 10. The root key
// "#rate" names the rate; a file without one was made before the key and is of 30. Engine-free.
//
// Effect data is written in frames of 1/30 s for an engine of any rate, and the engine converts it when an effect is
// made (Core/Projectiles/EffectRate.h, ExpGenSpawnable::FramesToSteps). Its stamp is 30 always; sounds
// hold no steps, so theirs is too (ANY).

#ifndef KT1_DATA_BAKE_RATE_H
#define KT1_DATA_BAKE_RATE_H

#include <cstdint>
#include <string>
#include <string_view>

#include "Game/KT1/Core/Common/PerStep.h"
#include "Json.h"

namespace KT1::Data::BakeRate {

constexpr const char* KEY = "#rate";
constexpr int32_t OLD = Core::PerStep::SET_AT;   // a file without the key
constexpr std::string_view ANY[] = {"gamedata/explosions.lua", "gamedata/fx_move.lua", "gamedata/sounds.lua"};

// the rate a parser file's baked form is made for, in an engine of so many steps a second
constexpr int32_t Of(std::string_view parserFile, int32_t stepsPerSecond) {
	for (const std::string_view any: ANY)
		if (parserFile == any) return Core::PerStep::SET_AT;
	return stepsPerSecond;
}

// Whether the file is made for `wanted` steps a second; if not, `error` names both rates.
inline bool Fits(const Node& root, int32_t wanted, std::string& error) {
	const Node* stamp = root.Find(KEY);
	if (stamp != nullptr && stamp->kind != Node::Kind::Number) {
		error = std::string(KEY) + " is not a number";
		return false;
	}
	const std::string made = stamp != nullptr ? stamp->text : std::to_string(OLD);
	if (made == std::to_string(wanted))
		return true;
	error = "baked for " + made + " steps a second" + (stamp == nullptr ? " (it names no rate)" : "") + ", this engine needs "
		+ std::to_string(wanted) + ": bake it again for that rate (docs/engine/rules/bake.md)";
	return false;
}

} // namespace KT1::Data::BakeRate

#endif

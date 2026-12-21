/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudClockbarReads.h"

#include <algorithm>

#include "Lua/LuaHandleSynced.h"
#include "Lua/LuaRulesParams.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

std::optional<float> FrozenSeconds(lua_State* L) {
	// Spring.GetGameRulesParam reads the same map for every viewer.
	const auto& params = CSplitLuaHandle::GetGameParams();
	const auto found = params.find("mch_frozen_frame");
	if (found == params.end() || !(found->second.los & LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK))
		return std::nullopt;

	const auto& value = found->second.value;
	if (const auto* number = std::get_if<float>(&value)) return *number / float(GAME_SPEED);
	// Lua arithmetic also coerces a valid numeric string. The ordinary freeze writer always publishes a number.
	if (const auto* text = std::get_if<std::string>(&value)) {
		lua_pushlstring(L, text->data(), text->size());
		const auto result = lua_isnumber(L, -1) ? std::optional<float>(lua_tonumber(L, -1) / float(GAME_SPEED)) : std::nullopt;
		lua_pop(L, 1);
		return result;
	}
	return std::nullopt;
}

// Match clock epoch (plan item 5): the frame the start commanders became controllable, set by the Commander rule.
// Absent (old recordings, rule off): nullopt, the clock counts raw sim time. Negative: arrival pending, the clock shows 0.
std::optional<float> ControlFrame() {
	const auto& params = CSplitLuaHandle::GetGameParams();
	const auto found = params.find("mch_control_frame");
	if (found == params.end()) return std::nullopt;
	if (const auto* number = std::get_if<float>(&found->second.value)) return *number;
	return std::nullopt;
}

float MatchSeconds(float frame, const std::optional<float>& epoch) {
	if (!epoch) return frame * INV_GAME_SPEED;
	if (*epoch < 0.0f) return 0.0f;
	return std::max(0.0f, frame - *epoch) * INV_GAME_SPEED;
}

} // namespace

std::optional<Core::HudClockbar::Input> ReadHudClockbar(lua_State* L, bool canChangeSpeed) {
	if (gs == nullptr) return std::nullopt;
	const std::optional<float> epoch = ControlFrame();
	const float live = MatchSeconds(static_cast<float>(gs->GetLuaSimFrame()), epoch);
	std::optional<float> frozen = FrozenSeconds(L);
	if (frozen) frozen = MatchSeconds(*frozen * float(GAME_SPEED), epoch);
	return Core::HudClockbar::Input{live, frozen, gs->wantedSpeedFactor, gs->speedFactor, gs->paused, canChangeSpeed};
}

float MatchClockSeconds(float rawSeconds) {
	return MatchSeconds(rawSeconds * float(GAME_SPEED), ControlFrame());
}

} // namespace KT1

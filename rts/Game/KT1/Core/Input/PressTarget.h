/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The target of a right click: the unit or wreck under the pointer as the button goes down, whatever is there as it comes up.
// PARITY:faf-re ui/UiRuntimeTypes.cpp:21717-21768 (the press keeps the order and the cursor's facts, the release gives them) and
// sim/CWldSession.cpp DispatchOrderCommandMode: once the entity is gone, an attack is an attack-move to the pressed ground, a guard
// is a guard of that spot, and a reclaim, repair, capture or load gives nothing. No engine include.

#pragma once

#include <optional>

#include "Game/KT1/Core/Orders/OrderTypes.h"

namespace KT1::Core::Input {

// DESIGN: the engine's ids (static_assert in Game/UI/GuiHandler.cpp)
namespace PressOrder { constexpr int FIGHT = 16, ATTACK = 20, GUARD = 25; }

enum class AtRelease { Trace, Target, Ground, Nothing };   // Trace: no target was taken, the engine looks under the pointer itself

class PressTarget {
public:
	struct At { float x = 0.0f, y = 0.0f, z = 0.0f; };

	// feature: a wreck, tree or rock; -1 for none, as the unit
	void Take(int order, int unit, int feature, const std::optional<At>& ground) {
		*this = {};
		if (order <= 0 || (unit < 0) == (feature < 0)) return;
		this->order = order;
		this->unit = unit;
		this->feature = feature;
		this->ground = ground;
	}
	bool Held() const { return order != 0; }
	// once dead or out of the player's sight it stays lost, also when it is seen again before the release
	void Look(bool there) { lost = lost || !there; }
	int Unit() const { return unit; }
	int Feature() const { return feature; }
	const std::optional<At>& Spot() const { return ground; }
	// the order at the pressed ground in place of one on a lost target; 0: none
	int SpotOrder() const {
		if (!ground) return 0;
		return order == PressOrder::ATTACK ? PressOrder::FIGHT : order == PressOrder::GUARD ? Orders::CUSTOM_GUARD_GROUND : 0;
	}
	AtRelease Release(int given) const {
		if (!Held() || given != order) return AtRelease::Trace;
		if (!lost) return AtRelease::Target;
		return SpotOrder() != 0 ? AtRelease::Ground : AtRelease::Nothing;
	}

private:
	int order = 0, unit = -1, feature = -1;
	bool lost = false;
	std::optional<At> ground;
};

} // namespace KT1::Core::Input

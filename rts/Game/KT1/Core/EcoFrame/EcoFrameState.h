/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: what the rule EcoFrame keeps (game_eco.lua, eco_upgrade.lua, cmb_charge.lua): the requests that wait for the economy's
// answer, the units that go without a death blast, fixed-time armies. No engine include.

#ifndef KT1_CORE_ECOFRAME_STATE_H
#define KT1_CORE_ECOFRAME_STATE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>

namespace KT1::Core::EcoFrame {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: the save's format

enum AskCode : int32_t { UPGRADE = 1, SHIELD = 2, CHARGE = 3 };   // DESIGN: codes

struct Ask {                           // one request, until its grant
	int32_t kind = 0;                  // AskCode
	int32_t unit = 0;                  // the upgraded structure; the shielded unit; the charged unit
	int32_t other = 0;                 // UPGRADE: the task's serial; CHARGE: the weapon
	float amount = 0;                  // UPGRADE: the progress the whole makes; SHIELD: the shield's; CHARGE: the energy asked
	template<class A> void Walk(A& a) { a(kind, unit, other, amount); }
};

struct State {
	std::map<int32_t, Ask> asked;      // by tag
	int32_t lastTag = 0;
	std::set<int32_t> noBlast;         // removed units: no death blast
	std::map<int32_t, float> fixed;    // by army: seconds a build takes, free (development gadgets)

	int32_t Keep(const Ask& ask) {     // the request's tag
		constexpr int32_t TAGS = 1 << 24;   // DESIGN: tags come round
		lastTag = lastTag % TAGS + 1;
		asked[lastTag] = ask;
		return lastTag;
	}
	// A grant may arrive after its recipient has left. Drop the tag now so a
	// later reuse of the same unit ID cannot inherit the old request.
	void Forget(int32_t unit) {
		std::erase_if(asked, [unit](const auto& item) { return item.second.unit == unit; });
	}
	bool Take(int32_t tag, Ask& out) {
		const auto it = asked.find(tag);
		if (it == asked.end()) return false;
		out = it->second;
		asked.erase(it);
		return true;
	}
	float Pending(AskCode kind, int32_t unit, int32_t other = 0) const {
		float total = 0;
		for (const auto& [tag, ask] : asked)
			if (ask.kind == kind && ask.unit == unit && ask.other == other) total += ask.amount;
		return total;
	}
	bool Free(int32_t team) const { return fixed.count(team) != 0; }
	template<class A> void Walk(A& a) { a(asked, lastTag, noBlast, fixed); }
};

inline int32_t SettleSteps(int32_t stepsPerSecond) {   // game_eco.lua SETTLE: ten settles a second
	constexpr int32_t SETTLES = 10;    // DESIGN (game_eco.lua): settles in a second
	return std::max<int32_t>(1, static_cast<int32_t>(std::floor(static_cast<float>(stepsPerSecond) / SETTLES + 0.5f)));   // DESIGN: half up
}

} // namespace KT1::Core::EcoFrame

#endif

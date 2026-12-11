/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders core: the state the rule keeps between calls, and its part of a saved game (LUA-FREE H06 part 2).
// No engine include.
//
// Kept: which unit defs count as factories, as game_eco pushed them once (SetFactoryDefs, from its Initialize). The gadget
// does not push them again in a loaded game it has already set up, so they are saved. Everything else Busy() uses is read
// from the sim at the call.
//
// Also kept (10-028, Cybran build bots): per def, whether its def carries build bots, the bot total override and the bot
// unit def the game data named; and per builder unit, its bot slots, when its count was fixed, the target its live bots
// guard, and the frames of its return poll and staggered death-kill. BotCount and SlotsToSpawn are the pure sums the
// rule and the tests share; the timings and distances live in the rule's config (BuildersConfig.h).

#ifndef KT1_CORE_BUILDERS_BUILDERSSTATE_H
#define KT1_CORE_BUILDERS_BUILDERSSTATE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Builders {

constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when what State::Save writes changes (v2 adds the bot defs and builders)

// DESIGN: the bot count definition, min(ceil((BASE + buildRate) / DIV), CAP) cast to int (caps at 10); an override wins
constexpr float BOT_COUNT_BASE = 10.5f, BOT_COUNT_DIV = 15.5f, BOT_COUNT_CAP = 10.5f;
// DESIGN: the largest override anyone may set (the hive's 12 is the largest legitimate one); bounds the slot
// allocation a bad customParam or save chunk can demand
constexpr int32_t BOT_TOTAL_MAX = 32;

struct DefInfo {   // a unit def's build bots (10-028), from its customParams at Start
	int32_t botTotal = 0;      // kt1_buildbot_total override, 0: none (the count comes from the build rate)
	int32_t botDefId = 0;      // kt1_buildbot_def resolved, 0: no bot def (the rule no-ops for the def)
	bool botEnabled = false;   // kt1_buildbots=1 (only the Arachnid defs carry it; every other race has none)
	template<class A> void Walk(A& a) { a(botTotal, botDefId, botEnabled); }
};

struct Builder {   // one builder unit's bots (10-028)
	std::vector<int32_t> slots;   // slot -> bot unit id, -1: empty; sized to total when the count is fixed
	int32_t total = 0;            // BotCount, computed once at first sight
	int32_t guardTarget = -1;     // the target the live bots guard, -1: none (a new target retasks them)
	int32_t returnAt = -1;        // frame the return starts, -1: not returning
	int32_t nextCheck = 0;        // frame of the next return poll
	int32_t killAt = -1;          // frame the next bot dies with its builder, -1: none scheduled
	float threshold = 0;          // the return poll's distance-squared threshold, grown per bot per check
	bool returning = false;       // the bots are being ordered home and polled
	template<class A> void Walk(A& a) { a(slots, total, guardTarget, returnAt, nextCheck, killAt, threshold, returning); }
};

// the bot total for one builder: its def's override when it has one, else the count definition above
int32_t BotCount(int32_t overrideTotal, float buildRate);
// the slots that need a bot: every slot past `alive` or marked dead; a live slot is reused, never respawned
std::vector<int32_t> SlotsToSpawn(const std::vector<bool>& alive, int32_t total);

struct State {
	std::vector<char> factoryDef;      // per unit def id (0 .. number of defs): the gadget's isFactoryDef
	std::vector<DefInfo> defs;         // per unit def id: its build bots
	std::map<int32_t, Builder> builders;   // builder unit id -> its bot slots
	std::map<int32_t, int32_t> botOwner;   // bot unit id -> builder unit id

	// def count + 1 entries (def ids start at 1), none a factory and no bots: before the gadget and Start fill them
	void Reset(size_t defCount) {
		factoryDef.assign(defCount + 1, 0);
		defs.assign(defCount + 1, DefInfo{});
		builders.clear();
		botOwner.clear();
	}
	// the gadget's list replaces the last one; ids outside the defs are ignored
	void SetFactories(const std::vector<int>& ids) {
		std::fill(factoryDef.begin(), factoryDef.end(), 0);
		for (const int d : ids)
			if (d >= 0 && d < static_cast<int>(factoryDef.size())) factoryDef[d] = 1;
	}
	bool IsFactory(int d) const { return d >= 0 && d < static_cast<int>(factoryDef.size()) && factoryDef[d] != 0; }

	const DefInfo& Of(int32_t def) const;

	void Save(Registry::Writer& out) const;
	// the saved list, into a state Reset to the same number of defs; false (refused) on another def count or bad data
	bool Load(Registry::Reader& in);
};

} // namespace KT1::Core::Builders

#endif

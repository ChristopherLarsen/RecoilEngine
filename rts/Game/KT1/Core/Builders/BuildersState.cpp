/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders core: its saved state (BuildersState.h). No engine include.

#include "Game/KT1/Core/Builders/BuildersState.h"

#include <cmath>

#include "Game/KT1/Core/Registry/SaveWalk.h"

namespace KT1::Core::Builders {

const DefInfo& State::Of(int32_t def) const {
	static const DefInfo& NONE = *new DefInfo();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

int32_t BotCount(int32_t overrideTotal, float buildRate) {
	if (overrideTotal > 0) return std::min(overrideTotal, BOT_TOTAL_MAX);
	const float v = std::min(std::ceil((BOT_COUNT_BASE + buildRate) / BOT_COUNT_DIV), BOT_COUNT_CAP);
	return std::max<int32_t>(0, static_cast<int32_t>(v));
}

std::vector<int32_t> SlotsToSpawn(const std::vector<bool>& alive, int32_t total) {
	std::vector<int32_t> out;
	for (int32_t i = 0; i < total; ++i)
		if (static_cast<size_t>(i) >= alive.size() || !alive[static_cast<size_t>(i)]) out.push_back(i);
	return out;
}

void State::Save(Registry::Writer& w) const {
	w.U32(static_cast<uint32_t>(factoryDef.size()));
	uint32_t n = 0;
	for (const char f : factoryDef) n += f ? 1 : 0;
	w.U32(n);
	for (size_t d = 0; d < factoryDef.size(); ++d)
		if (factoryDef[d]) w.I32(static_cast<int32_t>(d));
	Registry::WalkOut a(w);
	auto defsCopy = defs;   // the walk takes mutable refs
	auto buildersCopy = builders;
	auto botOwnerCopy = botOwner;
	a(defsCopy, buildersCopy, botOwnerCopy);
}

bool State::Load(Registry::Reader& r) {
	// the defs are the game's: a save made with another def count is refused
	if (r.U32() != static_cast<uint32_t>(factoryDef.size()) || !r.Ok()) return false;
	const uint32_t n = r.U32();
	if (!r.Ok() || n > factoryDef.size() || !r.Fits(n, 4)) return false;   // DESIGN: one def id is 4 bytes
	std::fill(factoryDef.begin(), factoryDef.end(), 0);
	int64_t last = -1;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t d = r.I32();
		if (!r.Ok() || d <= last || static_cast<size_t>(d) >= factoryDef.size()) return false;   // ascending, each once
		last = d;
		factoryDef[d] = 1;
	}
	Registry::WalkIn a(r);
	a(defs, builders, botOwner);
	if (!a.Ok() || defs.size() != factoryDef.size()) return false;   // the bot defs are the game's too
	for (const DefInfo& d : defs)
		if (d.botTotal < 0 || d.botTotal > BOT_TOTAL_MAX) return false;   // no override demands more slots than the cap
	for (const auto& kv : builders)   // a builder's slots are its total long; anything else spawns out of bounds, and no legit total passes the cap
		if (kv.second.total < 0 || kv.second.total > BOT_TOTAL_MAX || kv.second.slots.size() != static_cast<size_t>(kv.second.total)) return false;
	return r.Ok();
}

} // namespace KT1::Core::Builders

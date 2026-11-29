/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders core: its saved state (BuildersState.h). No engine include.

#include "Game/KT1/Core/Builders/BuildersState.h"

namespace KT1::Core::Builders {

void State::Save(Registry::Writer& w) const {
	w.U32(static_cast<uint32_t>(factoryDef.size()));
	uint32_t n = 0;
	for (const char f : factoryDef) n += f ? 1 : 0;
	w.U32(n);
	for (size_t d = 0; d < factoryDef.size(); ++d)
		if (factoryDef[d]) w.I32(static_cast<int32_t>(d));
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
	return r.Ok();
}

} // namespace KT1::Core::Builders

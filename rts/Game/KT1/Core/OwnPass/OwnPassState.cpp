/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass core: its saved state (OwnPassState.h). No engine include.

#include "Game/KT1/Core/OwnPass/OwnPassState.h"

namespace KT1::Core::OwnPass {

void State::Save(Registry::Writer& w, const std::vector<char>& held) const {
	w.U32(static_cast<uint32_t>(Size()));
	uint32_t n = 0;
	for (size_t id = 0; id < Size() && id < held.size(); ++id) n += held[id] ? 1 : 0;
	w.U32(n);
	for (size_t id = 0; id < Size() && id < held.size(); ++id) {
		if (!held[id]) continue;
		w.I32(static_cast<int32_t>(id));
		w.Bool(moveRead[id] != 0);
		w.Bool(isOpen[id] != 0);
		w.I32(movingAt[id]);
	}
	w.U32(static_cast<uint32_t>(events.size()));
	for (const int32_t e : events) w.I32(e);
}

bool State::Load(Registry::Reader& r, size_t maxUnits, std::vector<int32_t>& heldIds) {
	heldIds.clear();
	const uint32_t size = r.U32();
	if (!r.Ok() || (size != 0 && size != maxUnits)) return false;   // the vectors are empty before the first frame, else the unit limit
	moveRead.assign(size, 0);
	isOpen.assign(size, 0);
	movingAt.assign(size, -1);
	events.clear();
	const uint32_t n = r.U32();
	if (!r.Ok() || n > size || !r.Fits(n, 4 + 1 + 1 + 4)) return false;   // DESIGN: bytes of one held id (id, two flags, frame)
	int64_t last = -1;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		const uint8_t move = r.U8(), open = r.U8();
		const int32_t at = r.I32();
		if (!r.Ok() || id <= last || static_cast<uint32_t>(id) >= size || move > 1 || open > 1 || at < -1) return false;
		last = id;
		moveRead[id] = static_cast<char>(move);
		isOpen[id] = static_cast<char>(open);
		movingAt[id] = at;
		heldIds.push_back(id);
	}
	const uint32_t e = r.U32();
	if (!r.Ok() || e > MAX_EVENTS || e % 2 != 0 || !r.Fits(e, 4)) return false;   // DESIGN: one pair is 2 numbers, one number 4 bytes
	events.resize(e);
	for (int32_t& id : events) {
		id = r.I32();
		if (id < 0 || static_cast<uint32_t>(id) >= size) return false;
	}
	return r.Ok();
}

} // namespace KT1::Core::OwnPass

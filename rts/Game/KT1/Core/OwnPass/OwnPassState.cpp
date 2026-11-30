/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OwnPass core: its saved state (OwnPassState.h). No engine include.

#include "Game/KT1/Core/OwnPass/OwnPassState.h"

namespace KT1::Core::OwnPass {
namespace {

constexpr uint8_t HELD = 1, MOVING = 2, OPEN = 4;   // DESIGN: the flag bits of one id's record
constexpr size_t RECORD_BYTES = 4 + 1 + 4 + 4;     // DESIGN: id, flags, moving frame, listed place

} // namespace

void State::Save(Registry::Writer& w, const std::vector<char>& held) const {
	w.Bool(luaDriven);
	w.I32(stepped);
	w.I32(appeared);
	w.U32(static_cast<uint32_t>(Size()));
	// an id is written when it is held or any of its values is not what a never-used id has
	const auto written = [&](size_t id) {
		return (id < held.size() && held[id]) || moveRead[id] != 0 || isOpen[id] != 0 || movingAt[id] != -1 || listed[id] != 0;
	};
	uint32_t n = 0;
	for (size_t id = 0; id < Size(); ++id) n += written(id) ? 1 : 0;
	w.U32(n);
	for (size_t id = 0; id < Size(); ++id) {
		if (!written(id)) continue;
		w.I32(static_cast<int32_t>(id));
		w.U8(static_cast<uint8_t>(((id < held.size() && held[id]) ? HELD : 0) | (moveRead[id] ? MOVING : 0) | (isOpen[id] ? OPEN : 0)));
		w.I32(movingAt[id]);
		w.I32(listed[id]);
	}
	w.U32(static_cast<uint32_t>(walk.size()));
	for (const int32_t id : walk) w.I32(id);
	w.U32(static_cast<uint32_t>(events.size()));
	for (const int32_t e : events) w.I32(e);
}

bool State::Load(Registry::Reader& r, size_t maxUnits, std::vector<int32_t>& heldIds) {
	heldIds.clear();
	const uint8_t driven = r.U8();
	stepped = r.I32();
	appeared = r.I32();
	const uint32_t size = r.U32();
	// the vectors are empty before the first use, else the unit limit
	if (!r.Ok() || driven > 1 || stepped < -1 || appeared < 0 || (size != 0 && size != maxUnits)) return false;
	luaDriven = driven != 0;
	moveRead.clear(); isOpen.clear(); movingAt.clear(); listed.clear(); walkAt.clear();
	Grow(size);
	walk.clear();
	events.clear();

	const uint32_t n = r.U32();
	if (!r.Ok() || n > size || !r.Fits(n, RECORD_BYTES)) return false;
	int64_t last = -1;
	uint32_t listedCount = 0;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		const uint8_t flags = r.U8();
		const int32_t at = r.I32(), place = r.I32();
		// a place is one of the first `appeared` (List counts them up from 1)
		if (!r.Ok() || id <= last || static_cast<uint32_t>(id) >= size || (flags & ~(HELD | MOVING | OPEN)) != 0 || at < -1
			|| place < 0 || place > appeared)
			return false;
		last = id;
		moveRead[id] = (flags & MOVING) ? 1 : 0;
		isOpen[id] = (flags & OPEN) ? 1 : 0;
		movingAt[id] = at;
		listed[id] = place;
		listedCount += place != 0 ? 1 : 0;
		if (flags & HELD) heldIds.push_back(id);
	}

	// the list holds every listed id once and no other (List and Unlist keep the two together)
	const uint32_t nw = r.U32();
	if (!r.Ok() || nw != listedCount || !r.Fits(nw, 4)) return false;   // DESIGN: one id is 4 bytes
	walk.resize(nw);
	for (uint32_t i = 0; i < nw; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || id < 0 || static_cast<uint32_t>(id) >= size || listed[id] == 0 || walkAt[id] != 0) return false;
		walk[i] = id;
		walkAt[id] = static_cast<int32_t>(i + 1);
	}

	const uint32_t e = r.U32();
	if (!r.Ok() || e > MAX_EVENTS || e % 2 != 0 || !r.Fits(e, 4)) return false;   // DESIGN: one pair is 2 numbers, one number 4 bytes
	events.resize(e);
	for (int32_t& id : events) {
		id = r.I32();
		if (!r.Ok() || id < 0 || static_cast<uint32_t>(id) >= size) return false;
	}
	return r.Ok();
}

} // namespace KT1::Core::OwnPass

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel core: its saved state (FuelState.h). No engine include.

#include "Game/KT1/Core/Fuel/FuelState.h"

namespace KT1::Core::Fuel {

void State::Save(Registry::Writer& w, const std::vector<char>& held) const {
	w.F32(lowDefault);
	w.U32(static_cast<uint32_t>(Size()));
	uint32_t n = 0;
	for (size_t id = 0; id < Size() && id < held.size(); ++id) n += held[id] ? 1 : 0;
	w.U32(n);
	for (size_t id = 0; id < Size() && id < held.size(); ++id) {
		if (!held[id]) continue;
		w.I32(static_cast<int32_t>(id));
		w.F32(fuel[id]);
		w.F32(sent[id]);
		w.F32(mult[id]);
		w.Bool(empty[id] != 0);
	}
	w.U32(static_cast<uint32_t>(events.size()));
	for (const float e : events) w.F32(e);
}

bool State::Load(Registry::Reader& r, size_t maxUnits, std::vector<int32_t>& heldIds) {
	heldIds.clear();
	lowDefault = r.F32();
	const uint32_t size = r.U32();
	if (!r.Ok() || (size != 0 && size != maxUnits)) return false;   // the vectors are empty before the first use, else the unit limit
	fuel.assign(size, 0.0f);
	sent.assign(size, -1.0f);
	mult.assign(size, -1.0f);
	empty.assign(size, 0);
	events.clear();
	const uint32_t n = r.U32();
	if (!r.Ok() || n > size || !r.Fits(n, 4 + 4 + 4 + 4 + 1)) return false;   // DESIGN: bytes of one held id (id, three floats, flag)
	int64_t last = -1;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		const float f = r.F32(), s = r.F32(), m = r.F32();
		const uint8_t e = r.U8();
		// fuel is never below 0 (every write clamps); the multiplier is -1 or at least 0 (Dock clamps)
		if (!r.Ok() || id <= last || static_cast<uint32_t>(id) >= size || !(f >= 0.0f) || !(m == -1.0f || m >= 0.0f) || e > 1)
			return false;
		last = id;
		fuel[id] = f;
		sent[id] = s;
		mult[id] = m;
		empty[id] = static_cast<char>(e);
		heldIds.push_back(id);
	}
	const uint32_t count = r.U32();
	if (!r.Ok() || count > MAX_EVENTS || count % 3 != 0 || !r.Fits(count, 4)) return false;   // DESIGN: one event is 3 floats of 4 bytes
	events.resize(count);
	for (uint32_t i = 0; i < count; i += 3) {
		const float kind = r.F32(), id = r.F32(), v = r.F32();
		// kind and unit are whole numbers written as floats (Push)
		if (!r.Ok() || !(kind >= 1.0f && kind <= static_cast<float>(EVENT_KINDS)) || kind != static_cast<float>(static_cast<int>(kind))
			|| !(id >= 0.0f && id < static_cast<float>(size)) || id != static_cast<float>(static_cast<int32_t>(id)))
			return false;
		events[i] = kind;
		events[i + 1] = id;
		events[i + 2] = v;
	}
	return r.Ok();
}

} // namespace KT1::Core::Fuel

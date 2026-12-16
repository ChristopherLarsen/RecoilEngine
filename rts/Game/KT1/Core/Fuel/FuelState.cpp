/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Fuel core: its saved state (FuelState.h). No engine include.

#include "Game/KT1/Core/Fuel/FuelState.h"

#include <algorithm>
#include <cstring>

namespace KT1::Core::Fuel {
namespace {

constexpr uint8_t HELD = 1, EMPTY = 2, TRACKED = 4;   // DESIGN: the flag bits of one id's record
constexpr size_t RECORD_BYTES = 4 + 1 + 3 * 4 + 2 * 4; // DESIGN: id, flags, three floats, two frames

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }
bool IsWhole(float v, float lo, float hi) { return v >= lo && v < hi && v == static_cast<float>(static_cast<int64_t>(v)); }

} // namespace

float Advance(float level, float capacity, int32_t frames, int32_t fps, float undockedRate, float padRate) {
	if (frames <= 0 || fps <= 0) return level;
	const bool docked = padRate >= 0;
	const int32_t prior = frames - (docked ? 1 : 0);
	if (prior > 0) level = std::clamp(level + undockedRate * static_cast<float>(prior) / static_cast<float>(fps), 0.0f, capacity);
	return docked ? std::min(capacity, level + padRate / static_cast<float>(fps)) : level;
}

bool AboveSurface(float height, float terrain, float clearance) {
	return height - std::max(terrain, 0.0f) > clearance;
}

int32_t SetFrame(int32_t at, int32_t stepped) { return stepped < 0 ? at : std::max(at, stepped); }

void State::Save(Registry::Writer& w, const std::vector<char>& held) const {
	w.F32(lowDefault);
	w.Bool(luaDriven);
	w.I32(stepped);
	w.U32(static_cast<uint32_t>(Size()));
	// an id is written when it is held or any of its values is not what a never-used id has (bit for bit)
	const auto written = [&](size_t id) {
		return (id < held.size() && held[id]) || !SameBits(fuel[id], 0.0f) || !SameBits(sent[id], -1.0f) || !SameBits(mult[id], -1.0f)
			|| empty[id] != 0 || at[id] != NO_FRAME || begun[id] != NO_FRAME || tracked[id] != 0;
	};
	uint32_t n = 0;
	for (size_t id = 0; id < Size(); ++id) n += written(id) ? 1 : 0;
	w.U32(n);
	for (size_t id = 0; id < Size(); ++id) {
		if (!written(id)) continue;
		w.I32(static_cast<int32_t>(id));
		w.U8(static_cast<uint8_t>(((id < held.size() && held[id]) ? HELD : 0) | (empty[id] ? EMPTY : 0) | (tracked[id] ? TRACKED : 0)));
		w.F32(fuel[id]);
		w.F32(sent[id]);
		w.F32(mult[id]);
		w.I32(at[id]);
		w.I32(begun[id]);
	}
	w.U32(static_cast<uint32_t>(ord.size()));
	for (const int32_t id : ord) w.I32(id);
	w.U32(static_cast<uint32_t>(events.size()));
	for (const float e : events) w.F32(e);
}

bool State::Load(Registry::Reader& r, size_t maxUnits, std::vector<int32_t>& heldIds) {
	heldIds.clear();
	lowDefault = r.F32();
	const uint8_t driven = r.U8();
	stepped = r.I32();
	const uint32_t size = r.U32();
	// the vectors are empty before the first use, else the unit limit
	if (!r.Ok() || driven > 1 || stepped < -1 || (size != 0 && size != maxUnits)) return false;
	luaDriven = driven != 0;
	fuel.clear(); sent.clear(); mult.clear(); empty.clear(); at.clear(); begun.clear(); tracked.clear();
	Grow(size);
	ord.clear();
	events.clear();

	const uint32_t n = r.U32();
	if (!r.Ok() || n > size || !r.Fits(n, RECORD_BYTES)) return false;
	int64_t last = -1;
	for (uint32_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		const uint8_t flags = r.U8();
		const float f = r.F32(), s = r.F32(), m = r.F32();
		const int32_t a = r.I32(), b = r.I32();
		// fuel is never below 0 (every write clamps); the gauge and the multiplier are -1 or at least 0; a frame is NO_FRAME or
		// not negative; a held id has fuel state (only Begin sets the pointer, only Forget clears both)
		if (!r.Ok() || id <= last || static_cast<uint32_t>(id) >= size || (flags & ~(HELD | EMPTY | TRACKED)) != 0
			|| !(f >= 0.0f) || !(s == -1.0f || s >= 0.0f) || !(m == -1.0f || m >= 0.0f)
			|| (a != NO_FRAME && a < 0) || (b != NO_FRAME && b < 0) || ((flags & HELD) && !(flags & TRACKED)))
			return false;
		last = id;
		fuel[id] = f;
		sent[id] = s;
		mult[id] = m;
		empty[id] = (flags & EMPTY) ? 1 : 0;
		at[id] = a;
		begun[id] = b;
		tracked[id] = (flags & TRACKED) ? 1 : 0;
		if (flags & HELD) heldIds.push_back(id);
	}

	const uint32_t no = r.U32();
	if (!r.Ok() || !r.Fits(no, 4)) return false;   // DESIGN: one id is 4 bytes
	ord.resize(no);
	for (int32_t& id : ord) {
		id = r.I32();
		if (!r.Ok() || id < 0 || static_cast<uint32_t>(id) >= size) return false;
	}

	const uint32_t count = r.U32();
	if (!r.Ok() || count > MAX_EVENTS || count % 3 != 0 || !r.Fits(count, 4)) return false;   // DESIGN: one event is 3 floats of 4 bytes
	events.resize(count);
	for (uint32_t i = 0; i < count; i += 3) {   // DESIGN: one event is 3 numbers (kind, unit, value)
		const float kind = r.F32(), id = r.F32(), v = r.F32();
		// kind and unit are whole numbers written as floats (Push)
		if (!r.Ok() || !IsWhole(kind, 1.0f, static_cast<float>(EVENT_KINDS) + 1.0f) || !IsWhole(id, 0.0f, static_cast<float>(size)))
			return false;
		events[i] = kind;
		events[i + 1] = id;
		events[i + 2] = v;
	}
	return r.Ok();
}

} // namespace KT1::Core::Fuel

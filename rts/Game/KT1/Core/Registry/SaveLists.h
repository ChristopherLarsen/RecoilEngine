/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core: what the rules' saved-game code shares: counted lists, ascending ids and optional numbers, read back
// with their checks (LUA-FREE H06 part 2). A read that answers false makes the caller refuse the chunk. No engine include.

#ifndef KT1_CORE_REGISTRY_SAVELISTS_H
#define KT1_CORE_REGISTRY_SAVELISTS_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Registry {

constexpr size_t SAVED_NUMBER_BYTES = 4;   // DESIGN: a saved id, count or float

inline void PutCount(Writer& w, size_t n) { w.U32(static_cast<uint32_t>(n)); }

// a count of items of at least `each` bytes; false past the bytes left, so a corrupt count cannot allocate without end
inline bool GetCount(Reader& r, size_t& n, size_t each = SAVED_NUMBER_BYTES) {
	n = r.U32();
	return r.Ok() && r.Fits(n, each);
}

// ids read in strictly ascending order
class Ascending {
public:
	bool Next(int32_t id) {
		if (!first && id <= last) return false;
		first = false;
		last = id;
		return true;
	}

private:
	bool first = true;
	int32_t last = 0;
};

// an id that indexes something of `size` entries
inline bool InRange(int32_t id, size_t size) { return id >= 0 && static_cast<size_t>(id) < size; }

// any ascending list of ids (SortedIdList, std::set)
template<class Ids> void PutIds(Writer& w, const Ids& ids) {
	size_t n = 0;
	for ([[maybe_unused]] const int32_t id : ids) ++n;
	PutCount(w, n);
	for (const int32_t id : ids) w.I32(id);
}

// take(id) for each; false: out of order, cut, or refused by take
template<class Take> bool GetIds(Reader& r, Take&& take) {
	size_t n = 0;
	if (!GetCount(r, n)) return false;
	Ascending order;
	for (size_t i = 0; i < n; ++i) {
		const int32_t id = r.I32();
		if (!r.Ok() || !order.Next(id) || !take(id)) return false;
	}
	return true;
}

// the entries of a vector by id that `set(entry)` says hold something: put(entry) after each id
template<class T, class IsSet, class Put> void PutSparse(Writer& w, const std::vector<T>& all, IsSet&& set, Put&& put) {
	size_t n = 0;
	for (const T& entry : all) n += set(entry) ? 1 : 0;
	PutCount(w, n);
	for (size_t i = 0; i < all.size(); ++i) {
		if (!set(all[i])) continue;
		w.I32(static_cast<int32_t>(i));
		put(all[i]);
	}
}

// the same read back into `all`, which keeps its size; get(entry): false refuses
template<class T, class Get> bool GetSparse(Reader& r, std::vector<T>& all, Get&& get) {
	return GetIds(r, [&](int32_t id) { return InRange(id, all.size()) && get(all[static_cast<size_t>(id)]) && r.Ok(); });
}

// a std::map with an int32_t key
template<class Map, class Put> void PutMap(Writer& w, const Map& map, Put&& put) {
	PutCount(w, map.size());
	for (const auto& [key, value] : map) {
		w.I32(key);
		put(value);
	}
}

// the same read back; get(key, value): false refuses
template<class Map, class Get> bool GetMap(Reader& r, Map& map, Get&& get) {
	map.clear();
	return GetIds(r, [&](int32_t key) { return get(key, map[key]) && r.Ok(); });
}

inline void PutOptional(Writer& w, const std::optional<float>& v) {
	w.Bool(v.has_value());
	if (v) w.F32(*v);
}

inline std::optional<float> GetOptional(Reader& r) {
	if (!r.Bool()) return std::nullopt;
	return r.F32();
}

} // namespace KT1::Core::Registry

#endif

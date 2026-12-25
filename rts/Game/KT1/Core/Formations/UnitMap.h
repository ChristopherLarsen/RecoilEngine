/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: a std::map by unit id that finds an entry at once. The formation passes look up each of a few thousand units many times a
// step (L21959). Same order, same save bytes and the same rules for references and iterators as the map. No engine include.

#ifndef KT1_CORE_FORMATIONS_UNIT_MAP_H
#define KT1_CORE_FORMATIONS_UNIT_MAP_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace KT1::Core::Formations {

template<class T> class UnitMap {
	using Map = std::map<int32_t, T>;

public:
	using iterator = typename Map::iterator;
	using const_iterator = typename Map::const_iterator;

	UnitMap() = default;
	UnitMap(const UnitMap& other) : map(other.map) { Index(); }
	UnitMap(UnitMap&&) = default;
	UnitMap& operator=(const UnitMap& other) {
		if (this != &other) {
			map = other.map;
			Index();
		}
		return *this;
	}
	UnitMap& operator=(UnitMap&&) = default;

	iterator begin() { return map.begin(); }
	iterator end() { return map.end(); }
	const_iterator begin() const { return map.begin(); }
	const_iterator end() const { return map.end(); }
	size_t size() const { return map.size(); }
	bool empty() const { return map.empty(); }

	iterator find(int32_t id) {
		if (id < 0) return map.find(id);
		const size_t i = static_cast<size_t>(id);
		return i < at.size() && at[i] ? *at[i] : map.end();
	}
	const_iterator find(int32_t id) const { return const_cast<UnitMap*>(this)->find(id); }
	// ids 0 .. IdSpan() - 1 hold every entry, but for a negative id's
	int32_t IdSpan() const { return static_cast<int32_t>(at.size()); }
	bool AnyNegative() const { return !map.empty() && map.begin()->first < 0; }
	bool contains(int32_t id) const { return find(id) != map.end(); }
	size_t count(int32_t id) const { return contains(id) ? 1 : 0; }

	T& operator[](int32_t id) {
		if (const iterator it = find(id); it != map.end()) return it->second;
		const iterator it = map.try_emplace(id).first;
		Note(it);
		return it->second;
	}
	iterator erase(iterator it) {
		if (it->first >= 0) at[static_cast<size_t>(it->first)].reset();
		return map.erase(it);
	}
	size_t erase(int32_t id) {
		const iterator it = find(id);
		if (it == map.end()) return 0;
		erase(it);
		return 1;
	}
	void clear() {
		map.clear();
		at.clear();
	}

	template<class A> void Walk(A& a) {
		a(map);
		Index();
	}

private:
	void Note(iterator it) {
		if (it->first < 0) return;
		const size_t i = static_cast<size_t>(it->first);
		if (i >= at.size()) at.resize(i + 1);
		at[i] = it;
	}
	void Index() {
		at.clear();
		for (iterator it = map.begin(); it != map.end(); ++it) Note(it);
	}

	Map map;
	std::vector<std::optional<iterator>> at;   // by unit id
};

} // namespace KT1::Core::Formations

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cstddef>
#include <unordered_map>

// KT1 engine-free (march-speed 2026-12-22): finds the queued path request of one caller without scanning every request.
// The scan it replaces walks all queued requests for each order given (n orders cost n*n steps in a large group order) and
// returns the first request whose caller matches. A caller has at most one queued request (both creation sites look first),
// so the index returns the same request. The index only ever answers from entities that still exist and still name the
// caller (the `alive` check), and it knows how many requests it has seen: when that differs from the registry's count
// (a load, a clear, a creation site that forgot to tell it) the owner rebuilds it by one scan, which is the old cost once.
namespace KT1::Core::CallerIndex {

template<typename Id>
class Index {
public:
	// A request was created. A null caller counts toward the total but cannot be looked up (as in the scan's null guard).
	void Add(const void* caller, Id id) {
		++count;
		if (caller != nullptr) byCaller[caller] = id;
	}

	// A request was destroyed. Only drops the entry when it still points at this request.
	void Remove(const void* caller, Id id) {
		if (count > 0) --count;
		if (caller == nullptr) return;
		const auto it = byCaller.find(caller);
		if (it != byCaller.end() && it->second == id) byCaller.erase(it);
	}

	void Clear() { byCaller.clear(); count = 0; }

	// Whether the index has seen exactly the requests the registry holds.
	bool InSync(std::size_t registrySize) const { return count == registrySize; }

	// One scan in registry order; the first request of a caller wins, as the old scan's first match did.
	template<typename Range, typename CallerOf>
	void Rebuild(const Range& ids, CallerOf callerOf) {
		Clear();
		for (const auto id : ids) {
			++count;
			const void* caller = callerOf(id);
			if (caller != nullptr) byCaller.emplace(caller, id);
		}
	}

	// The request of `caller`, if the index has one and `alive(id)` still holds for it.
	template<typename Alive>
	bool Find(const void* caller, Alive alive, Id& out) const {
		if (caller == nullptr) return false;
		const auto it = byCaller.find(caller);
		if (it == byCaller.end() || !alive(it->second)) return false;
		out = it->second;
		return true;
	}

	std::size_t Count() const { return count; }

private:
	std::unordered_map<const void*, Id> byCaller;
	std::size_t count = 0;
};

} // namespace KT1::Core::CallerIndex

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: one named entry of a table, looked up once per build of the table and kept until the next build. For a name that is asked
// about per unit or per shot: the lookup by name costs tens of times the kept pointer.
// `build` numbers the table's builds; 0 is a table that is not whole (being filled, or emptied): the name is looked up and nothing is kept.
// Several threads may ask at once: they all store the same pointer. A new build may not start while one of them asks.
#ifndef KT1_CORE_REGISTRY_KEPT_ENTRY_H
#define KT1_CORE_REGISTRY_KEPT_ENTRY_H

#include <atomic>
#include <cstdint>

namespace KT1::Core::Registry {

template<typename T>
class KeptEntry {
public:
	constexpr explicit KeptEntry(const char* name): name(name) {}
	template<typename Find> T* Get(uint32_t build, Find&& find) const {
		if (build != 0 && keptOf.load(std::memory_order_acquire) == build) return kept.load(std::memory_order_relaxed);
		T* found = find(name);
		if (build == 0) return found;
		kept.store(found, std::memory_order_relaxed);
		keptOf.store(build, std::memory_order_release);
		return found;
	}

private:
	const char* name;
	mutable std::atomic<T*> kept{nullptr};
	mutable std::atomic<uint32_t> keptOf{0};   // the build `kept` was read from
};

} // namespace KT1::Core::Registry

#endif

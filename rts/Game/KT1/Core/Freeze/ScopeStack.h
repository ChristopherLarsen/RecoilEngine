/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 freeze recorder: the names of the parts the main thread is inside of, for another thread to look at any time. Opening and
// closing one are a few plain stores: no clock, no lock. A look that falls between two of them may see one name too many.

#ifndef KT1_CORE_FREEZE_SCOPE_STACK_H
#define KT1_CORE_FREEZE_SCOPE_STACK_H

#include <algorithm>
#include <array>
#include <atomic>
#include <compare>
#include <cstdint>

namespace KT1::Core::Freeze {

inline constexpr int DEEPEST = 12;   // DESIGN: parts in parts that are kept; deeper ones count to the last kept

struct Path {
	std::array<const char*, DEEPEST> name{};   // outermost first
	auto operator<=>(const Path&) const = default;
};

class ScopeStack {
public:
	// the watched thread; a name must live as long as the process
	void Open(const char* part) {
		const int d = depth.load(std::memory_order_relaxed);
		if (d < DEEPEST) names[d].store(part, std::memory_order_relaxed);
		depth.store(d + 1, std::memory_order_release);
		opened.store(opened.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
	}
	void Close() { depth.store(depth.load(std::memory_order_relaxed) - 1, std::memory_order_release); }

	// any thread
	Path Look() const {
		Path p;
		const int d = std::min(depth.load(std::memory_order_acquire), DEEPEST);
		for (int i = 0; i < d; ++i) p.name[i] = names[i].load(std::memory_order_relaxed);
		return p;
	}
	uint32_t Opened() const { return opened.load(std::memory_order_relaxed); }

private:
	std::array<std::atomic<const char*>, DEEPEST> names{};
	std::atomic<int> depth{0};
	std::atomic<uint32_t> opened{0};
};

} // namespace KT1::Core::Freeze

#endif

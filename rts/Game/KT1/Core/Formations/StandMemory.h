/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core, engine-free (match option kt1findplace 2): whether a path class can stand on a map square, asked once. When a group
// order puts 2,000 units in one place, the searches for free places ask about the same squares over and over. It lives for one order:
// no order changes the ground, so the answer is the same as a fresh one.

#ifndef KT1_CORE_FORMATIONS_STAND_MEMORY_H
#define KT1_CORE_FORMATIONS_STAND_MEMORY_H

#include <array>
#include <cstdint>
#include <unordered_map>

namespace KT1::Core::Formations {

class StandMemory {
public:
	// x, z: the square, 0 or more; ask(): the plain answer
	template<class Ask> bool Stands(uint32_t pathType, int32_t x, int32_t z, const Ask& ask) {
		const uint64_t key = (static_cast<uint64_t>(pathType) << 32) | (static_cast<uint64_t>(z >> SHIFT) << 16) | static_cast<uint64_t>(x >> SHIFT);   // DESIGN: fields of 64 bits
		if (page == nullptr || key != pageKey) {
			page = &pages[key];   // a map's elements stay where they are
			pageKey = key;
		}
		uint8_t& known = (*page)[((z & MASK) << SHIFT) | (x & MASK)];
		if (known == UNKNOWN) known = ask() ? YES : NO;
		return known == YES;
	}
	size_t Pages() const { return pages.size(); }

private:
	static constexpr int32_t SHIFT = 6, SIDE = 1 << SHIFT, MASK = SIDE - 1;   // DESIGN: 64 squares a side
	enum : uint8_t { UNKNOWN, NO, YES };
	using Page = std::array<uint8_t, SIDE * SIDE>;
	std::unordered_map<uint64_t, Page> pages;
	Page* page = nullptr;
	uint64_t pageKey = 0;
};

} // namespace KT1::Core::Formations

#endif

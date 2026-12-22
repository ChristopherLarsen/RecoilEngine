/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <cstdint>

namespace KT1::Core::DrawHost {
	// Where the next block goes in a buffer that is filled over and over: behind the last one, from the start when it does not fit.
	// Writing over a part that a draw call still reads makes the driver wait or copy, so a part is reused as late as possible.
	struct RingRange {
		uint32_t next = 0;

		uint32_t Take(uint32_t count, uint32_t size) {   // count <= size
			if (next > size || count > size - next) next = 0;
			const uint32_t at = next;
			next += count;
			return at;
		}
	};
}

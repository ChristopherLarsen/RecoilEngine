/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 check mode (match option kt1stepreads): copies of what the ground steps worked out ahead have read (StepAhead.h), compared word by
// word later in the same ground step. A difference that nobody counted (CrowdOutside.h, StepAhead::Stale) is a flaw: a step may be given
// that its unit would not take in its turn. The engine's side is Host/StepReadsCheck.cpp. Engine-free.

#ifndef KT1_CORE_MOVE_STEP_READS_H
#define KT1_CORE_MOVE_STEP_READS_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace KT1::Core::Move {

class ReadCopies {
public:
	void Clear() { copies.clear(); }

	// the copy's place, for Look
	size_t Keep(const void* now, size_t bytes)
	{
		const size_t at = copies.size();
		copies.resize(at + bytes);
		std::memcpy(copies.data() + at, now, bytes);
		return at;
	}

	// differs(offset) for each word of 4 bytes that is another one now; the copy takes it, so it is told once. skip: bytes that say nothing
	struct Skip { size_t from = 0, to = 0; };
	template<class Differs> int Look(size_t place, const void* now, size_t bytes, Skip skip, const Differs& differs)
	{
		unsigned char* const was = copies.data() + place;
		const unsigned char* const is = static_cast<const unsigned char*>(now);
		int count = 0;
		constexpr size_t LINE = 4096;
		for (size_t line = 0; line < bytes; line += LINE) {
			const size_t end = std::min(line + LINE, bytes);
			if (std::memcmp(was + line, is + line, end - line) == 0)
				continue;
			for (size_t i = line; i < end; i += 4) {
				const size_t size = std::min<size_t>(4, end - i);
				if ((i >= skip.from && i < skip.to) || std::memcmp(was + i, is + i, size) == 0)
					continue;
				std::memcpy(was + i, is + i, size);
				differs(i);
				count++;
			}
		}
		return count;
	}

private:
	std::vector<unsigned char> copies;
};

// Whether a difference found now was counted. The count is looked at after the difference, so one that was written and counted within the
// same turn is counted: no step is given in between
struct StepCount {
	uint32_t outside = 0;   // CrowdOutside.h at the start of the loop
	bool Counted(uint32_t now, bool stale) const { return stale || now != outside; }
};

} // namespace KT1::Core::Move

#endif

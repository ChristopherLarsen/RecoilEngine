/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1, engine-free (test: Test/DrawHost/UploadMarksTest.cpp): which slots of a mirrored buffer go to the graphics card.
// A mark is a byte: how many of the buffers in turn still lack the slot's value.
#ifndef KT1_UPLOAD_MARKS_H
#define KT1_UPLOAD_MARKS_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace KT1 {

// After an allocation of count slots at first, in a store that now holds size slots. Values already there have not moved, so
// only the new slots are marked; the store grows by exactly these, or a gap was filled. Without onlyNew every slot is marked.
inline void MarkAllocated(std::vector<uint8_t>& marks, size_t first, size_t count, size_t size, uint8_t mark, bool onlyNew) {
	marks.resize(size, mark);
	if (!onlyNew) {
		first = 0;
		count = size;
	}
	for (size_t i = first; i < first + count && i < size; ++i) marks[i] = mark;
}

// The first marked slot from at on, or size. Skips eight unmarked slots at a time: nearly all are.
inline size_t NextMarked(const uint8_t* marks, size_t at, size_t size) {
	for (uint64_t eight; at + sizeof(eight) <= size; at += sizeof(eight)) {
		std::memcpy(&eight, marks + at, sizeof(eight));
		if (eight != 0) break;
	}
	while (at < size && marks[at] == 0) ++at;
	return at;
}

} // namespace KT1

#endif

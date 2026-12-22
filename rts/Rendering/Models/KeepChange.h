/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1, engine-free (test: KT1/Test/DrawHost/KeepChangeTest.cpp): write a slot of a mirrored buffer and mark it for upload only when its bytes differ.
// Holds as long as every other write to the slot (add, delete, direct access) marks it too.
#ifndef KT1_KEEP_CHANGE_H
#define KT1_KEEP_CHANGE_H

#include <cstring>

namespace KT1 {

// change(T&) edits a copy of held; the copy is kept and mark() called when it differs, or always without onlyChanged.
// Bytes are compared, so a NaN that stays the same is no change. True: marked.
template<typename T, typename Change, typename Mark>
bool KeepChange(T& held, bool onlyChanged, Change&& change, Mark&& mark) {
	T next = held;
	change(next);
	if (onlyChanged && std::memcmp(&next, &held, sizeof(T)) == 0)
		return false;
	held = next;
	mark();
	return true;
}

} // namespace KT1

#endif

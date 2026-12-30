/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a draw system's look through all units, made on all threads (setting KT1DrawReadAhead). The threads only read, each row by
// its index; the main thread then takes the rows in their order, so what is drawn is the same. Draw side only: nothing here reaches the match.

#ifndef KT1_HOST_READ_AHEAD_H
#define KT1_HOST_READ_AHEAD_H

#include <cstddef>

#include "System/Threading/ThreadPool.h"

namespace KT1::ReadAhead {

constexpr size_t FEW = 256;     // DESIGN: fewer units cost less than waking the threads
constexpr int CHUNK = 64;       // DESIGN: the least units a thread takes

void NextPicture();             // main thread: reads the setting
bool For(size_t units);         // whether a look through so many units goes over all threads
bool Checks();                  // each such look is made the plain way too, and compared
void Mismatch(const char* look, size_t at);

// read(i) for every i below n; it writes nothing but row i
template<class Read> void Each(size_t n, Read read) {
	for_mt_chunk(0, static_cast<int>(n), [&read](const int i) { read(static_cast<size_t>(i)); }, CHUNK);
}

} // namespace KT1::ReadAhead

#endif

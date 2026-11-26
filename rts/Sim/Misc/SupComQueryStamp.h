/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
/* SupCom (PERF-REVIEW-C C-1, 2026-11-25): the per-thread "already visited" stamps of the multithreaded quadfield and
 * blocking-map queries, kept per thread in rows indexed by the object's blocking-map id (a unit's id; a feature's id plus
 * the unit limit), instead of in each object's mtTempNum array. The old array put every pool thread's stamp for an object
 * in the same cache line, so parallel queries that met the same units (dense quads) wrote one line from many cores.
 * A row is written only by its own thread. The stamp values are the same gs->GetMtTempNum(thread) numbers as before, and
 * a stamp equals the current number only if it was written in the current query or series, so every query sees exactly
 * the objects it saw before, in the same order. Included only by the files that stamp (QuadField.cpp, MoveMath.cpp,
 * SupComPathFast.cpp). */
#ifndef SUPCOM_QUERY_STAMP_H
#define SUPCOM_QUERY_STAMP_H

#include <array>
#include <vector>

#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Objects/SolidObject.h"
#include "System/Threading/ThreadPool.h"

namespace SupComQueryStamp {
	// one row per pool thread, MAX_UNITS + MAX_FEATURES entries (blocking-map ids are below that)
	extern std::array<std::vector<int>, ThreadPool::MAX_THREADS> rows;

	/// size the rows (CQuadField::Init, single-threaded); stamps start at 0, below every issued number (>= 1)
	void Init();

	inline int& At(int thread, int blockingMapID) { return rows[thread][blockingMapID]; }
	/// a unit's blocking-map id is its id
	inline int& Unit(int thread, int unitID) { return rows[thread][unitID]; }
	/// any solid object (unit or feature), by its blocking-map id
	inline int& Solid(int thread, const CSolidObject* o) { return rows[thread][o->GetBlockingMapID()]; }
}

#endif

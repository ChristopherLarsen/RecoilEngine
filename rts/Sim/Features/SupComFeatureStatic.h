/* SupCom: skip the per-frame previous-transform save for features that did not move (render-only, 2026-11-19).
 * CFeatureHandler::UpdatePreFrame saved every feature every sim frame (72 % of sim time with 32k static props).
 * Skipping is exact: if the synced matrix, position and every piece transform equal what was saved, the save would
 * write the same values. Nothing synced reads preFrameTra or prevModelSpaceTra (interpolation only). */
#ifndef SUPCOM_FEATURE_STATIC_H
#define SUPCOM_FEATURE_STATIC_H

#include <cstring>
#include "Feature.h"

inline bool SupComFeatureUnchanged(CFeature* f)
{
	const CMatrix44f& m = f->GetTransformMatrixRef(true);
	static_assert(sizeof(m) == sizeof(f->supcomSavedMat), "CMatrix44f is 16 floats");
	if (std::memcmp(&m, f->supcomSavedMat, sizeof(m)) != 0) {
		std::memcpy(f->supcomSavedMat, &m, sizeof(m));
		return false;
	}
	if (std::memcmp(&f->pos, &f->preFrameTra.t, sizeof(float3)) != 0)
		return false;
	for (const auto& lmp: f->localModel.pieces) {
		if (!lmp.SupComPrevSame())
			return false;
	}
	return true;
}


/* supcom 2026-11-21: features unchanged for QUIET frames are tested only every 16th frame ((frame + id) & 15), so a field
 * of static props costs one byte read each instead of a matrix compare (vision-rebuild L8924: 1.3 ms per drawn frame at
 * 8,692 features). ForcedMove wakes a feature at once. preFrameTra is read for interpolation only (render), so a missed
 * piece change shows at most 15 frames late as an interpolation, never in the simulation. */
#include <vector>
#include <cstdint>
namespace SupComFeaturePre {
	constexpr uint8_t QUIET = 30;
	inline std::vector<uint8_t>& Quiet() { static std::vector<uint8_t> q; return q; }
	inline void Wake(int id) { auto& q = Quiet(); if (id >= 0 && id < int(q.size())) q[id] = 0; }
	// true when the feature is quiet and not on its every-16th-frame check: its synced matrix, position, pieces and
	// (with the Lua setters that wake it) its rules params are as at its last check (RND-003-A, 2026-12-05)
	inline bool Resting(int id, int frame) {
		const auto& q = Quiet();
		return id >= 0 && id < int(q.size()) && q[id] >= QUIET && ((frame + id) & 15) != 0;
	}

	/* RND-003-A (2026-12-05): the active feature ids as a dense array, so UpdatePreFrame walks contiguous ints instead
	 * of a hash set (0.35 ms a frame at 9,000 idle features). Order does not matter: each feature's save is its own.
	 * Not saved state: rebuilt from the handler's id set when the counts differ (a loaded game). */
	inline std::vector<int>& Dense() { static std::vector<int> d; return d; }
	inline std::vector<int>& DensePos() { static std::vector<int> p; return p; }
	inline void Add(int id) {
		auto& d = Dense(); auto& p = DensePos();
		if (id < 0) return;
		if (id >= int(p.size())) p.resize(id + 1, -1);
		if (p[id] >= 0) return;
		p[id] = int(d.size()); d.push_back(id);
		Wake(id);   // a reused id must not inherit the dead feature's quiet count
	}
	inline void Remove(int id) {
		auto& d = Dense(); auto& p = DensePos();
		if (id < 0 || id >= int(p.size()) || p[id] < 0) return;
		const int at = p[id], last = d.back();
		d[at] = last; p[last] = at;
		d.pop_back(); p[id] = -1;
	}
	inline void Clear() { Dense().clear(); DensePos().clear(); Quiet().clear(); }
}

#endif

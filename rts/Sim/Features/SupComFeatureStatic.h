/* SupCom: skip the per-frame previous-transform save for features that did not move (render-only, 2026-11-19).
 * CFeatureHandler::UpdatePreFrame saved every feature every sim frame (72 % of sim time with 32k static props).
 * Skipping is exact: if the synced matrix, position and every piece transform equal what was saved, the save would
 * write the same values. Nothing synced reads preFrameTra or prevModelSpaceTra (interpolation only). */
#ifndef SUPCOM_FEATURE_STATIC_H
#define SUPCOM_FEATURE_STATIC_H

#include "Rendering/Models/SupComPiecesSame.h"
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
	return SupComPiecesSame(f->localModel, f->id);
}


/* supcom 2026-11-21: features unchanged for QUIET steps are tested only every 16th frame ((frame + id) & 15), so a field
 * of static props costs one byte read each instead of a matrix compare (vision-rebuild L8924: 1.3 ms per drawn frame at
 * 8,692 features). ForcedMove wakes a feature at once. preFrameTra is read for interpolation only (render), so a missed
 * piece change shows at most 15 frames late as an interpolation, never in the simulation. */
#include <vector>
#include <cstdint>
#include "Sim/Misc/GlobalConstants.h"
namespace SupComFeaturePre {
	constexpr uint8_t QUIET = GAME_SPEED;   // 1 s
	inline std::vector<uint8_t>& Quiet() { static std::vector<uint8_t> q; return q; }

	/* RND-003-A (2026-12-05, second cut): wake-only scan. A feature is "awake" from its creation or any change until it
	 * has been found unchanged QUIET times; only awake features are visited, by UpdatePreFrame (prev-frame transform save)
	 * and by the FX publisher (its sample). No periodic re-check: every change of a feature's synced matrix, position or
	 * rules params must wake it (CFeature::UpdateTransform, the update list, ForcedMove, the synced Lua feature setters,
	 * KT1 PlantFall). Render-only: nothing synced reads this. Not saved state: a loaded game wakes every feature once. */
	inline std::vector<int>& Hot() { static std::vector<int> h; return h; }
	inline std::vector<uint8_t>& InHot() { static std::vector<uint8_t> f; return f; }
	inline bool& Seeded() { static bool s = false; return s; }
	inline void Wake(int id) {
		if (id < 0) return;
		auto& q = Quiet(); auto& in = InHot();
		if (id >= int(q.size())) q.resize(id + 1, 0);
		if (id >= int(in.size())) in.resize(id + 1, 0);
		q[id] = 0;
		if (!in[id]) { in[id] = 1; Hot().push_back(id); }
	}
	inline bool Awake(int id) { const auto& in = InHot(); return id >= 0 && id < int(in.size()) && in[id] != 0; }
	inline void Add(int id) { Wake(id); }   // a reused id must not inherit the dead feature's quiet count
	inline void Clear() { Quiet().clear(); Hot().clear(); InHot().clear(); Seeded() = false; }
}

#endif

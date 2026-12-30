/* SupCom: skip the per-frame previous-transform save for units that did not move (render-only, 2026-11-20).
 * CUnitHandler::UpdatePreFrame saved every active unit every sim frame (1.6 ms with 4,000 idle units). Skipping is exact:
 * if the synced matrix, position and every piece transform equal what was saved, the save would write the same values.
 * Nothing synced reads preFrameTra or prevModelSpaceTra (interpolation only). Same test as SupComFeatureStatic.h. */
#ifndef SUPCOM_UNIT_STATIC_H
#define SUPCOM_UNIT_STATIC_H

#include "Sim/Units/SupComUnitState.h"
#include "Rendering/Models/SupComPiecesSame.h"
#include <cstring>
#include "System/Log/ILog.h"
#include "System/Transform.hpp"
#include "Unit.h"

inline bool SupComUnitUnchanged(CUnit* u)
{
	const CMatrix44f m = u->GetTransformMatrix(true);   // what UpdatePrevFrameTransform reads
	static_assert(sizeof(m) == sizeof(u->supcomState->supcomSavedMat), "CMatrix44f is 16 floats");
	if (std::memcmp(&m, u->supcomState->supcomSavedMat, sizeof(m)) != 0) {
		std::memcpy(u->supcomState->supcomSavedMat, &m, sizeof(m));
		return false;
	}
	if (std::memcmp(&u->pos, &u->preFrameTra.t, sizeof(float3)) != 0)
		return false;
	return SupComPiecesSame(u->localModel, u->id);
}

// KT1 (kt1steplight 32): what UpdatePrevFrameTransform does, for a unit that moved but whose pieces did not stir since their last save:
// only its place is saved. Each piece's save would write the same values again
inline void Kt1SavePrevFrame(CUnit* u, bool light, bool check)
{
	LocalModel& lm = u->localModel;
	if (light && lm.Kt1ArePiecesSaved()) {
		if (check) {
			for (const auto& lmp: lm.pieces)
				if (!lmp.SupComPrevSame()) { LOG_L(L_ERROR, "[KT1Light] MISMATCH saved pieces of unit %d", u->id); break; }
		}
		u->preFrameTra = Transform{ CQuaternion::MakeFrom(u->GetTransformMatrix(true)), u->pos };
		return;
	}
	u->UpdatePrevFrameTransform();
	lm.Kt1PiecesSaved();   // every piece was brought up to date by its save
}

#endif

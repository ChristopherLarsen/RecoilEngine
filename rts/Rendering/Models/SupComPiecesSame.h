/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
/* SupCom: is every piece as the pre-frame pass last saved it? A piece's transform changes only after SetDirty, which marks the
 * model as stirred (and on a load, LocalModel::SetModel), so a model found at rest is not read piece by piece again until
 * something marks it. Mod option supcompiecesrest (default on; 0: every piece compared every frame). */
#pragma once

#include "LocalModel.hpp"
#include "System/SupComExactVerify.h"
#include "System/SupComSimSwitch.h"

inline bool SupComPiecesSame(LocalModel& lm, int id)
{
	static const bool on = SupComSimSwitch::Get("SupComPiecesRest", true);
	const bool rest = on && !lm.SupComPiecesStirred();
	if (rest && !SupComExactVerify::On())
		return true;
	bool same = true;
	for (const auto& lmp: lm.pieces) {
		if (!lmp.SupComPrevSame()) { same = false; break; }
	}
	if (rest)
		SupComExactVerify::Check(SupComExactVerify::PIECES, same, id);
	else if (same)
		lm.SupComPiecesAtRest();
	return same;
}

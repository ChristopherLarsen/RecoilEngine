/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: the end of a unit script's saved record, by its version (Rules/UnitScript/UnitScriptSave.cpp has the rest). No
// engine include.

#ifndef KT1_CORE_UNITSCRIPT_SAVE_TAIL_H
#define KT1_CORE_UNITSCRIPT_SAVE_TAIL_H

#include <cstdint>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"
#include "Game/KT1/Core/UnitAnim/DeathClip.h"
#include "Game/KT1/Core/UnitAnim/FoldArm.h"

namespace KT1::Core::UnitScript::SaveTail {

constexpr uint32_t FOLD_ARM = 6, CLIP = 7, DEATH = 8;   // DESIGN: the record version each came with
constexpr uint32_t MIN_VERSION = 5;          // DESIGN: the oldest read, the 1226 and 1227 releases'

// `a` writes or reads (I, F, B). What an older record lacks starts as in a new unit: the arm folded, no clip playing.
// Version 7 knew a clip by its role, time and pose alone.
template<class A> void Walk(A& a, uint32_t version, UnitAnim::FoldArm::Track& arm, UnitAnim::ClipPlayer::Head& clip,
		UnitAnim::DeathClip::Fall& fall) {
	if (version >= FOLD_ARM) { a.F(arm.open); a.F(arm.phase); }
	else arm = {};
	if (version >= DEATH) {
		UnitAnim::ClipPlayer::Walk(a, clip);
		UnitAnim::DeathClip::Walk(a, fall);
		return;
	}
	if (version < CLIP) clip = {};
	else { a.I(clip.role); a.F(clip.time); a.B(clip.posed); clip.held = false; clip.from.clear(); }
	fall = {};
}

} // namespace KT1::Core::UnitScript::SaveTail

#endif

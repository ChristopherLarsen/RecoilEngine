/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript core: one weapon's part of a unit script's saved record, and the record's end by its version
// (Rules/UnitScript/UnitScriptSave.cpp has the rest). No engine include.

#ifndef KT1_CORE_UNITSCRIPT_SAVE_TAIL_H
#define KT1_CORE_UNITSCRIPT_SAVE_TAIL_H

#include <cstdint>

#include "Game/KT1/Core/SubDive/SubDiveHeight.h"
#include "Game/KT1/Core/UnitAnim/AraCommander.h"
#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"
#include "Game/KT1/Core/UnitAnim/DeathClip.h"
#include "Game/KT1/Core/UnitAnim/FoldArm.h"
#include "Game/KT1/Core/UnitAnim/Hatches.h"
#include "Game/KT1/Core/UnitAnim/LayerClips.h"
#include "Game/KT1/Core/UnitScript/Shots.h"

namespace KT1::Core::UnitScript::SaveTail {

constexpr uint32_t FOLD_ARM = 6, CLIP = 7, GAIT = 8, DEATH = 9, LAYERS = 10, HULL_SHIFT = 11, HULL_DIVE = 12, CARGO_FOLD = 13, HATCHES = 14;   // DESIGN: the record version each came with; 7 (the 1228 release's) has the clip's place alone
constexpr uint32_t MIN_VERSION = 5;          // DESIGN: the oldest read, the 1226 and 1227 releases'

template<class A> void Walk(A& a, ShotState& s) {
	a.I(s.chargeTarget); a.I(s.readyAt); a.B(s.windSent); a.I(s.pulseTarget); a.I(s.cycle); a.I(s.waitUntil);
	a.I(s.cstart); a.I(s.ctarget); a.I(s.cseen); a.F(s.deploy); a.I(s.shots);
}

// `a` writes or reads (I, F, B). What an older record lacks starts as in a new unit: the arm folded, no clip playing or held,
// the walk clips at their start, no hull sinking, no layers (the script then sets each where the unit's state has it).
template<class A> void Walk(A& a, uint32_t version, UnitAnim::FoldArm::Track& arm, UnitAnim::ClipPlayer::Head& clip, UnitAnim::AraCommander::Gait& gait,
		UnitAnim::DeathClip::Fall& fall, UnitAnim::LayerClips::State& layers, SubDive::HullDive& hull,
		std::vector<UnitAnim::Hatches::Hatch>& hatches) {
	if (version >= FOLD_ARM) { a.F(arm.open); a.F(arm.phase); }
	else arm = {};
	if (version >= GAIT) {
		UnitAnim::ClipPlayer::Walk(a, clip);
		UnitAnim::AraCommander::Walk(a, gait);
	} else {
		if (version >= CLIP) UnitAnim::ClipPlayer::WalkPlace(a, clip);
		else clip = {};
		clip.held = false;
		clip.from.clear();
		gait = {};
	}
	if (version >= DEATH) UnitAnim::DeathClip::Walk(a, fall);
	else fall = {};
	if (version >= LAYERS) UnitAnim::LayerClips::Walk(a, layers, version >= HATCHES ? UnitAnim::LayerClips::N_ROLE
		: version >= CARGO_FOLD ? UnitAnim::LayerClips::ROLES_BEFORE_CARGO : UnitAnim::LayerClips::ROLES_BEFORE_FOLD);
	else layers = {};
	if (version >= HULL_SHIFT) a.F(fall.shift);
	else fall.shift = 0;
	if (version >= HULL_DIVE) { a.B(hull.following); a.B(hull.spent); }
	else hull = {};
	if (version >= HATCHES) UnitAnim::Hatches::Walk(a, hatches);
	else hatches.clear();
}

} // namespace KT1::Core::UnitScript::SaveTail

#endif

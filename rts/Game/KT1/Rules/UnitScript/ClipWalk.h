/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: a walker that plays its own model's Walk, TurnLeft and TurnRight clips (customParams kt1_walk_clips, the clip
// file's name, and kt1_walk_stride, the elmos one Walk cycle covers). The Grey and Hadean commanders.
#ifndef KT1_UNITSCRIPT_CLIPWALK_H
#define KT1_UNITSCRIPT_CLIPWALK_H

#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/AraCommander.h"

class CUnit;
class CUnitScript;
struct S3DModel;
struct UnitDef;

namespace KT1::UnitScripts {

struct ClipWalk {
	struct Track { int piece, axis; bool rotation; std::vector<KT1::Core::UnitAnim::AraCommander::Key> keys; };
	struct Clip { float seconds = 0; std::vector<Track> tracks; };
	Clip walk, left, right;
	float stride = 0;
	bool Active() const { return !walk.tracks.empty(); }
};

// empty without kt1_walk_clips; content_error on a bad file or a missing piece
ClipWalk ReadClipWalk(const UnitDef& def, const S3DModel& model);
// After a TurnNow or MoveNow of every step: the piece is shown on its way between two steps. Else its turn is a step ahead of its place
// and the foot stands off the leg.
void ShowBetweenSteps(CUnitScript& script, int piece);
// one sim frame of the pose. `still`: the unit is moved, it does not walk; the clip fades out
void StepClipWalk(CUnitScript& script, const CUnit& unit, const ClipWalk& clips, KT1::Core::UnitAnim::AraCommander::Gait& gait, bool still = false);

} // namespace KT1::UnitScripts

#endif

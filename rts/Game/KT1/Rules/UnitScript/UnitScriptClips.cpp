/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the model's own clips for a job (customParams clips, clip_seconds, clip_aim). Core/UnitAnim/ClipPlayer.h keeps the
// time and the rules; this reads the sim and moves the pieces. A piece with a track belongs to the clip: the generic work motion
// (UnitScriptWork.cpp) leaves it alone, but for a build arm's aim, which is added to the unfolded pose.
#pragma GCC optimize("fp-contract=off")

#include <iterator>
#include <utility>
#include <vector>

#include "streflop_cond.h"

#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"

using namespace KT1::UnitScripts;
namespace UA = KT1::Core::UnitAnim;
namespace CP = KT1::Core::UnitAnim::ClipPlayer;

namespace {
constexpr int X = 0, Y = 1;   // DESIGN: the engine's axes
}

void CKT1UnitScript::ClipFrame() {
	const CP::Set& set = definition->roleClips;
	State& s = *state;
	CP::Head& h = s.clip;
	probe.clipDir = 0;
	if (s.dead && h.role != CP::DEATH) return;   // a build clip stops where the unit died
	const CP::Role role = h.role == CP::DEATH ? CP::DEATH : set.Pick(unit->beingBuilt);
	if (role != h.role) {
		// a finished build stands at its clip's end, whatever share the last frame showed
		if (h.role == CP::BUILD_PROGRESS && set.Has(h.role)) PoseClip(set.clips[h.role], set.clips[h.role].seconds);
		CP::Start(h, role);
	}
	if (!set.Has(role)) return;
	const CP::Clip& clip = set.clips[role];
	const float before = h.time;
	const float step = CP::Pace(clip, role == CP::DEATH ? 0.0f : set.playS) / GAME_SPEED;
	const bool building = s.building && !unit->beingBuilt;
	switch (role) {
		case CP::BUILD_OPEN:
			if (building) CP::StepOnce(h, clip, step, true);
			else if (h.time > 0.0f && (!set.aims || ArmsAreHome())) CP::StepOnce(h, clip, step, false);
			break;
		case CP::BUILD_LOOP:   // a pause stops it, a stall does not; an upgrade does not play it
			CP::StepLoop(h, clip, step, building && !KT1::Doors::Paused(*unit) && !KT1::EcoFrameApi::Upgrading(unit->id));
			break;
		case CP::BUILD_PROGRESS: CP::Follow(h, clip, unit->buildProgress); break;
		case CP::DEATH: CP::StepOnce(h, clip, step, true); break;
		default: break;
	}
	if (h.posed && h.time == before) return;
	if (h.time != before) probe.clipDir = (role == CP::BUILD_LOOP || h.time > before) ? 1 : -1;
	PoseClip(clip, h.time);
	h.posed = true;
}

// set, not turned: the clip has its own time, and the pieces are drawn between the frames
void CKT1UnitScript::PoseClip(const CP::Clip& clip, float time) {
	for (size_t i = 0; i < clip.tracks.size(); ++i) {
		const CP::Track& t = clip.tracks[i];
		LocalModelPiece* p = pieces[t.piece];
		const float offset = CP::Shown(state->clip, i, UA::AraCommander::Sample(t.keys, time));
		if (t.turn) {
			float3 rotation = p->GetRotation();
			rotation[t.axis] = Rad(offset);
			p->SetRotation(rotation);
			p->SetRotationNoInterpolation(false);
		} else {
			float3 position = p->GetPosition();
			position[t.axis] = p->original->offset[t.axis] + offset;
			p->SetPosition(position);
			p->SetPositionNoInterpolation(false);
		}
	}
}

// The hook of the death rule, for Killed: everything the unit was doing stops where it is, and the model's Death clip starts from that
// pose. NativeFrame plays it on while the hull is held; it plays once and keeps its last pose.
bool CKT1UnitScript::PlayDeathClip() {
	if (!definition->roleClips.Has(CP::DEATH)) return false;
	const CP::Clip& clip = definition->roleClips.clips[CP::DEATH];
	while (!anims.empty()) RemoveAnim(anims.back().animType, std::prev(anims.end()));
	std::vector<float> from;
	from.reserve(clip.tracks.size());
	for (const CP::Track& t : clip.tracks) {
		const LocalModelPiece* p = pieces[t.piece];
		from.push_back(t.turn ? p->GetRotation()[t.axis] / Rad(1.0f) : p->GetPosition()[t.axis] - p->original->offset[t.axis]);
	}
	CP::StartFrom(state->clip, CP::DEATH, clip, std::move(from));
	return true;
}

// For the death rule: a clip stops for good in the pose it shows (a sinking hull that touches the floor)
void CKT1UnitScript::HoldClip() { CP::Hold(state->clip); }

// a loop moves the arms itself; a build arm aims once it has unfolded (PARITY: ConstructionUnit.lua OnPrepareArmToBuild)
bool CKT1UnitScript::ArmsMayAim() const {
	if (!definition->hasRoleClips) return true;
	const CP::Set& set = definition->roleClips;
	if (set.Has(CP::BUILD_LOOP)) return false;
	return !set.aims || !set.Has(CP::BUILD_OPEN) || CP::AtEnd(state->clip, set.clips[CP::BUILD_OPEN]);
}

// PARITY: ConstructionUnit.lua OnStopBuilderTracking, the arm folds when it has turned back
bool CKT1UnitScript::ArmsAreHome() {
	const UA::WorkSaved& work = state->work;
	if (work.w.armWas) return false;   // the next Tick sends it home
	const auto turning = [this](int piece, int axis) { return piece >= 0 && IsInAnimation(ATurn, piece, axis); };
	return !turning(work.armYaw, Y) && !turning(work.arm, X) && !turning(definition->secondArmYaw, Y) && !turning(definition->secondArm, X)
		&& !turning(definition->thirdArmYaw, Y) && !turning(definition->thirdArm, X);
}

float CKT1UnitScript::ClipArmBase(int piece, int axis) const {
	if (!definition->hasRoleClips) return 0.0f;
	const CP::Track* t = CP::Find(definition->roleClips.clips[CP::BUILD_OPEN], piece, axis, true);
	return t != nullptr ? Rad(t->keys.back().value) : 0.0f;
}

void CKT1UnitScript::AimArm(int piece, int axis, float speed, float angle) {
	if (ClipOwns(piece) && !definition->roleClips.aims) return;
	Turn(piece, axis, speed, ClipArmBase(piece, axis) + angle);
}

// PARITY: UEL0401_script.lua, the product is attached to the bay's build point and hidden until the open clip has ended
bool CKT1UnitScript::ProductBay(float3& at, bool& open) const {
	if (definition->productPad < 0) return false;
	at = unit->GetObjectSpacePos(pieces[definition->productPad]->GetAbsolutePos());
	open = state->clip.role == CP::BUILD_OPEN && CP::AtEnd(state->clip, definition->roleClips.clips[CP::BUILD_OPEN]);
	return true;
}

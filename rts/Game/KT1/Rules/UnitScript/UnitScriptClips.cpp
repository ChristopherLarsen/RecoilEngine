/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the model's own clips for a job or a death (customParams clips, clip_seconds, clip_aim). Core/UnitAnim/ClipPlayer.h keeps the
// time and the rules; this reads the sim and moves the pieces. A piece with a track belongs to the clip: the generic work motion
// (UnitScriptWork.cpp) leaves it alone, but for a build arm's aim, which is added to the unfolded pose.
#pragma GCC optimize("fp-contract=off")

#include "streflop_cond.h"

#include <algorithm>
#include <iterator>
#include <vector>

#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

using namespace KT1::UnitScripts;
namespace UA = KT1::Core::UnitAnim;
namespace CP = KT1::Core::UnitAnim::ClipPlayer;
namespace US = KT1::Core::UnitScript;

namespace {
constexpr int X = 0, Y = 1;   // DESIGN: the engine's axes
}

void CKT1UnitScript::ClipFrame() {
	const CP::Set& set = definition->roleClips;
	State& s = *state;
	CP::Head& h = s.clip;
	probe.clipDir = 0;
	if (UA::DeathClip::Is(h.role)) {   // it holds its last pose, the hull goes on down
		if (s.deathFrame < 0) return;   // its time is over, the engine takes it away in a step or two
		const CP::Clip& fall = set.clips[h.role];
		// asked anew each step: nothing of it is saved
		const float seconds = definition->deathDraws.empty() ? 0.0f : PlayedDeath(UA::DeathClip::KilledAt(s.fall, s.deathFrame, GAME_SPEED)).seconds;
		CP::StepOnce(h, fall, UA::DeathClip::Pace(fall, h.role, seconds) / GAME_SPEED, true);
		PoseDeath(fall, h.time, LoweredNow(gs->GetLuaSimFrame()));
		h.posed = true;
		probe.clipDir = 1;
		return;
	}
	if (s.dead) return;   // a build clip stops where the unit died
	const bool upgraded = Upgraded();
	const bool building = s.building && !unit->beingBuilt && !upgraded;   // the Upgrade clip has the arms
	CP::Role role = set.Pick(unit->beingBuilt);
	if (definition->armsDeploy && role == CP::BUILD_LOOP) {
		role = upgraded ? CP::ARMS_DEPLOY : CP::ArmsRole(h, set, building);
		if (upgraded) { CP::Start(h, role); h.posed = true; return; }   // from rest again, if the upgrade is given up
	}
	if (role == CP::ARMS_STOW && h.role == CP::BUILD_LOOP) CP::StartFrom(h, role, set.clips[role], Offsets(set.clips[role]));   // from wherever the loop stood
	else if (role != h.role) {
		// a finished build stands at its clip's end, whatever share the last frame showed
		if (h.role == CP::BUILD_PROGRESS && set.Has(h.role)) PoseClip(set.clips[h.role], set.clips[h.role].seconds);
		CP::Start(h, role);
	}
	if (!set.Has(role)) return;
	const CP::Clip& clip = set.clips[role];
	const float before = h.time;
	bool forwardLoop = false;
	const float step = CP::Pace(clip, role == CP::ARMS_DEPLOY || role == CP::ARMS_STOW ? 0.0f : set.playS) / GAME_SPEED;
	switch (role) {
		case CP::BUILD_OPEN:
			if (building && definition->foldsWhenPaused && KT1::Doors::Paused(*unit)) {
				constexpr float SLOW = 0.25f;   // PARITY: CConstructionStructureUnit.lua OnPaused, the rate
				CP::StepOnce(h, clip, step * SLOW, false);
			} else if (building) CP::StepOnce(h, clip, step, true);
			else if (h.time > 0.0f && (!set.aims || ArmsAreHome())) CP::StepOnce(h, clip, step, false);
			break;
		case CP::BUILD_LOOP:   // a pause stops it, a stall does not; an upgrade does not play it
			if (building) {
				forwardLoop = !KT1::Doors::Paused(*unit) && !RunningUpgrade();
				CP::StepLoop(h, clip, step, forwardLoop);
			} else if (definition->parkBerthLoop && h.time > 0.0f && !s.building && !unit->beingBuilt &&
			           !Upgraded() && !KT1::Doors::Paused(*unit) && !RunningUpgrade()) {
				forwardLoop = CP::ParkLoop(h, clip, step, 1.0f / GAME_SPEED);
			}
			break;
		case CP::ARMS_DEPLOY: if (building || h.time > 0.0f) CP::StepOnce(h, clip, step, building); break;
		case CP::ARMS_STOW: CP::StepOnce(h, clip, step, true); break;
		case CP::BUILD_PROGRESS: CP::Follow(h, clip, unit->buildProgress); break;
		case CP::UNPACK: {   // PARITY: DefaultProjectileWeapon.lua WeaponUnpackingState and WeaponPackingState play the one clip on and back
			float share = 0.0f, unpackS = 0.0f;
			for (size_t i = 0; i < s.shots.size(); ++i) {
				const US::ShotDef& shot = definition->weapons[i].shot;
				if (!shot.unpack) continue;
				share = std::max(share, s.shots[i].deploy);
				unpackS = std::max(unpackS, shot.unpackS);
			}
			// a silo's launch goes by its order, not by the weapon's aim: its clip opens with the launch door
			if (definition->launchDoor && unit->unitDef->IsImmobileUnit()) share = std::max(share, s.func.s.doorOpen);
			CP::Approach(h, clip, share, clip.seconds / ((unpackS > 0.0f ? unpackS : UA::Function::OpenSeconds(s.func.d)) * GAME_SPEED));
			break;
		}
		default: break;
	}
	if (h.posed && h.time == before) return;
	if (h.time != before) probe.clipDir = (forwardLoop || h.time > before) ? 1 : -1;
	PoseClip(clip, h.time);
	h.posed = true;
}

// set, not turned: the clip has its own time, and the pieces are drawn between the frames
void CKT1UnitScript::PoseClip(const CP::Clip& clip, float time) {
	for (size_t i = 0; i < clip.tracks.size(); ++i) {
		const CP::Track& t = clip.tracks[i];
		LocalModelPiece* p = pieces[t.piece];
		const float offset = CP::Shown(state->clip, clip, i, time);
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

// what each track's piece stands off its rest pose now
std::vector<float> CKT1UnitScript::Offsets(const CP::Clip& clip) const {
	std::vector<float> now;
	now.reserve(clip.tracks.size());
	for (const CP::Track& t : clip.tracks) {
		const LocalModelPiece* p = pieces[t.piece];
		now.push_back(t.turn ? Deg(p->GetRotation()[t.axis]) : p->GetPosition()[t.axis] - p->original->offset[t.axis]);
	}
	return now;
}

int CKT1UnitScript::RootIndex() const {
	const auto root = std::find(pieces.begin(), pieces.end(), rootPiece);
	return root != pieces.end() ? static_cast<int>(root - pieces.begin()) : -1;
}

KT1::Core::Wrecks::DeathVariants::Played CKT1UnitScript::PlayedDeath(int killedAt) const {
	return KT1::Core::Wrecks::DeathVariants::Of(definition->deathDraws, KT1::Wrecks::DeathDraw(unit->id, killedAt), definition->deathAnimS);
}

// The model's own death clip starts now and plays while the hull is held (Killed says how long); no piece is thrown or hidden.
// `depth`: how far a sinking hull has to go, elmos.
bool CKT1UnitScript::PlayDeathClip(const UA::DeathClip::Facts& facts, float depth) {
	if (!definition->hasRoleClips) return false;
	const CP::Set& set = definition->roleClips;
	const CP::Role role = UA::DeathClip::Pick(set, facts);
	if (role == CP::NONE) return false;
	// every turn, move and spin stops where it is, a build or walk clip too
	while (!anims.empty()) RemoveAnim(anims.back().animType, std::prev(anims.end()));
	// a sensor head goes back to its rest, or half a turn from it, before the mast lies down: it is long one way and would end under it
	if (const int head = definition->sensorPiece; definition->sensorSpin && head >= 0 && unit->unitDef->IsImmobileUnit() &&
			CP::Find(set.clips[role], head, Y, true) == nullptr) {
		const auto [rest, speed] = US::HeadHome(pieces[head]->GetRotation().y);
		if (speed > 0.0f) Turn(head, Y, speed, rest);
	}
	State& s = *state;
	s.fall = {};
	s.fall.depth = facts.sinks ? depth : 0.0f;
	if (const int root = RootIndex(); facts.sinks && root >= 0) s.fall.shift = pieces[root]->GetPosition().y - pieces[root]->original->offset.y;
	namespace CW = KT1::Core::Wrecks;
	s.fall.start = facts.naval ? CW::DeathVariants::Touch(definition->floorTouch, PlayedDeath(gs->GetLuaSimFrame())).start
		: -CW::Timing::SinkWait(CW::Timing::SinkScale(unit->unitDef->xsize, unit->unitDef->zsize));   // a hover: its clip plays, and it sinks as one without
	CP::StartFrom(s.clip, role, set.clips[role], Offsets(set.clips[role]));
	return true;
}

float CKT1UnitScript::LoweredNow(int frame) const {
	const State& s = *state;
	return UA::DeathClip::Lowered(s.fall, s.fall.seconds - static_cast<float>(std::max(0, s.deathFrame - frame)) / GAME_SPEED);
}

void CKT1UnitScript::PoseDeath(const CP::Clip& clip, float time, float lowered) {
	PoseClip(clip, time);
	const int root = state->fall.depth > 0 ? RootIndex() : -1;
	if (root < 0) return;
	LocalModelPiece* p = pieces[root];
	float3 position = p->GetPosition();
	position.y = p->original->offset.y - lowered;
	for (size_t i = 0; i < clip.tracks.size(); ++i) {
		const CP::Track& t = clip.tracks[i];
		if (t.piece == root && t.axis == Y && !t.turn) position.y += CP::Shown(state->clip, clip, i, time);
	}
	p->SetPosition(position);
	p->SetPositionNoInterpolation(false);
}

// The pose the hull lies in now, for its wreck: every piece as it stands, without the way a sinking hull was lowered (the wreck is
// made on the floor). Empty: no death clip.
std::vector<float> CKT1UnitScript::WreckPose() const {
	std::vector<float> out;
	const State& s = *state;
	if (!s.dead || !UA::DeathClip::Is(s.clip.role)) return out;
	const int root = s.fall.depth > 0 ? RootIndex() : -1;
	const float lowered = root >= 0 ? LoweredNow(gs->GetLuaSimFrame()) : 0.0f;
	out.reserve(pieces.size() * WRECK_POSE_EACH);
	for (int i = 0; i < static_cast<int>(pieces.size()); ++i) {
		const float3 position = pieces[i]->GetPosition(), rotation = pieces[i]->GetRotation();
		for (const float v : {position.x, position.y + (i == root ? lowered : 0.0f), position.z, rotation.x, rotation.y, rotation.z}) out.push_back(v);
	}
	return out;
}

// a loop moves the arms itself; a build arm aims once it has unfolded (PARITY: ConstructionUnit.lua OnPrepareArmToBuild)
bool CKT1UnitScript::ArmsMayAim() const {
	if (!definition->raisedArms.empty()) return false;   // RaisedArmFrame has them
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

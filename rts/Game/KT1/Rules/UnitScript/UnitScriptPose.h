/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the locomotion, body, trails and aim rest of one tick (scripts/pm/loco.lua Tick, pm/aim.lua Tick, anim.lua
// Sense), taken from the rule UnitAnim. One short-lived object per tick; the state is the unit's (Core/UnitAnim/UnitAnimState.h).

#ifndef KT1_RULES_UNITSCRIPT_POSE_H
#define KT1_RULES_UNITSCRIPT_POSE_H

#include "streflop_cond.h"
#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/UnitAnim/Transform.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/SpeedChoices.h"
#include "Game/KT1/Core/UnitScript/AimRest.h"
#include "Game/KT1/Core/UnitScript/Burster.h"
#include "Game/KT1/Core/UnitScript/FootPlant.h"
#include "Game/KT1/Rules/UnitScript/GroundStance.h"
#include "Game/KT1/Core/UnitScript/Locomotion.h"
#include "Game/KT1/Core/UnitScript/MovingParts.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Game/KT1/Core/Recoil/RecoilTilt.h"   // 03-089: TurnRoll, after the engine's creg declarations

namespace KT1::UnitScripts {

using namespace Core::UnitAnim;

constexpr float TAU = 2.0f * 3.14159265358979323846f;   // DESIGN: math constant
constexpr float PI = TAU / 2.0f;                         // DESIGN: math constant
// a NaN, an infinity or a value too large for -= TAU to change made the loops below spin forever (sim hang): fold
// those first, and a non-finite angle becomes 0
inline float Wrap(float a) {
	if (!(a > -1024.0f && a < 1024.0f)) { a = math::fmod(a, TAU); if (!(a == a)) return 0.0f; }
	while (a > PI) a -= TAU;
	while (a < -PI) a += TAU;
	return a;
}
inline float LuaMod(float a, float b) { return a - math::floor(a / b) * b; }   // Lua's %
inline float Rad(float d) { return d * math::DEG_TO_RAD; }
inline float Deg(float r) { return r / math::DEG_TO_RAD; }

// KT1 lint: allow frame-literal speeds of scripts/pm/loco.lua, not frame counts
constexpr float PROP_MAX = 30;     // DESIGN: loco.lua prop spin cap, rad/s
// KT1 lint: allow frame-literal speeds of scripts/pm/loco.lua, not frame counts
constexpr float TILT_DEG_S = 30;   // DESIGN: loco.lua nacelle tilt speed, degrees per second

struct Pose {
	using MoveKind = Core::Fx::MoveKind;
	int restDelay = 0;                 // frames with no aim before a mount turns to rest
	int reaim = 0;                     // frames between two asks of a gun that holds its target
	float restRate = 0, rollEps = 0, spinRate = 0;
	int wakeEvery = 1;
	Core::Fx::SizeBucket size = Core::Fx::SizeBucket::M;

	void Event(MoveKind kind, float x, float y, float z) const {
		if (Fx::Active()) Fx::Move(kind, size, float3(x, y, z));
	}

	// airfx-hover-naval-bones: one event on each bone, at the water (y 0) or the ground under it; none found: one at the centre
	const std::vector<int>* wakeBones = nullptr;
	const std::vector<int>* kickBones = nullptr;
	void BoneEvents(MoveKind kind, const CUnit* u, const std::vector<int>* bones, bool water, const UnitState& U) const {
		int n = 0;
		if (bones != nullptr && Fx::Active()) {
			for (const int b : *bones) {
				Core::UnitScript::FootPoint w;
				if (!PiecePos(u, b, w)) continue;
				const float y = water ? 0.0f : std::max(CGround::GetHeightReal(w.x, w.z, false), 0.0f);
				const bool quadPads = !water && U.loco == L_HOVER && kind == MoveKind::Downwash && bones->size() == 4;
				Fx::Move(kind, size, float3(w.x, y, w.z), quadPads);
				++n;
			}
		}
		if (n == 0) Event(kind, U.px, water ? 0.0f : std::max(U.gh, 0.0f), U.pz);
	}

	// takeoff, landing, submerging and surfacing each throw up one burst
	void LayerChange(UnitState& U, int was) const {
		U.transWant = Transform::WantForLayer(U.layer);   // MOV-009 v9: a layer change re-aims the fold pose from wherever it has reached
		const bool wet = U.layer == Y_UNDER || U.layer == Y_FLOOR;
		const bool wasWet = was == Y_UNDER || was == Y_FLOOR;
		if (U.layer == Y_AIR || was == Y_AIR) {
			const int ground = U.layer == Y_AIR ? was : U.layer;
			if (ground == Y_LAND) { Event(MoveKind::Downwash, U.px, U.gh, U.pz); Event(MoveKind::Dust, U.px, U.gh, U.pz); }
			else Event(MoveKind::Spray, U.px, 0, U.pz);
		} else if (wet != wasWet && (U.layer == Y_SURFACE || was == Y_SURFACE)) {
			Event(MoveKind::Spray, U.px, 0, U.pz);
			Event(MoveKind::Bubbles, U.px, -6, U.pz);   // DESIGN: bubble depth of scripts/pm/loco.lua
		}
	}

	static float Heading(const CUnit* u) {
		return float(u->heading) * TAU / 65536.0f;   // DESIGN: engine heading units per turn
	}

	void Sense(UnitState& U, CUnit* u, int f) {
		const float dt = std::max(1, f - U.lastFrame) / float(GAME_SPEED);
		U.dt = dt;
		U.lastFrame = f;
		if (u->GetTransporter() != nullptr) {
			Core::UnitScript::HoldCarriedMotion(U);
			return;
		}
		const float x = u->pos.x, y = u->pos.y, z = u->pos.z;
		const float hd = Heading(u);
		const bool known = U.sensed;
		const int was = U.layer;
		if (!U.sensed) { U.sensed = true; U.px = x; U.py = y; U.pz = z; U.hd = hd; U.vs = 0; }
		const float dx = x - U.px, dz = z - U.pz;
		const float dist = math::sqrt(dx * dx + dz * dz);
		const float along = dx * math::sin(hd) + dz * math::cos(hd);
		const float vsPrev = U.vs;
		U.vsPrev = vsPrev;
		U.vs = (along >= 0 ? dist : -dist) / dt;
		U.speed = dist / dt;
		U.turn = Wrap(hd - U.hd) / dt;
		U.acc = (U.vs - vsPrev) / dt;
		U.px = x; U.py = y; U.pz = z; U.hd = hd;
		if (!U.ghSet || dx != 0 || dz != 0) { U.gh = (float)CGround::GetHeightReal((float)x, (float)z, true); U.ghSet = true; }
		U.agl = y - U.gh;
		U.inAir = U.air && U.agl > 3;                // anim.lua Sense: canFly and agl > 3 is "air", else gh >= 0 is "land"; PLACEHOLDER: air threshold of scripts/pm/anim.lua Sense (no label there)
		U.land = !U.inAir && U.gh >= 0;
		// below that, y < -2.5 is "sea floor" (agl < 3) or "under water", else "water surface"; DESIGN: layer thresholds of scripts/pm/anim.lua Sense
		U.layer = U.inAir ? Y_AIR : (U.land ? Y_LAND : (y < -2.5f ? (U.agl < 3 ? Y_FLOOR : Y_UNDER) : Y_SURFACE));
		if (known && U.layer != was) LayerChange(U, was);
		else if (!known) { U.transP = 0; U.transWant = Transform::WantForLayer(U.layer); }   // first sense (built in water): the pose starts unfolded, wanted from the starting layer
	}

	// loco.lua SpinTo: a Spin only when the target moved by SPIN_EPS (0.5 rad/s), or to stop
	static void SpinTo(CUnitScript* S, int p, int axis, float speed, float acc, float& last, char& set, int twin = -1) {   // twin: a second piece, the other way round
		if (p < 0) return;
		if (set && math::fabs(last - speed) < 0.5f && (speed != 0 || last == 0)) return;   // DESIGN: animation tuning of scripts/pm/loco.lua
		if (speed == 0) S->StopSpin(p, axis, acc); else S->Spin(p, axis, speed, acc);
		if (twin >= 0) { if (speed == 0) S->StopSpin(twin, axis, acc); else S->Spin(twin, axis, -speed, acc); }
		last = speed; set = 1;
	}

	// a piece's emit point in the world (Rules/FxEvents/FxEventsPublishWork.cpp PiecePos); false: no such piece
	static bool PiecePos(const CUnit* u, int p, Core::UnitScript::FootPoint& out) {
		if (u == nullptr || p < 0 || p >= static_cast<int>(u->localModel.pieces.size())) return false;
		float3 pos, dir;
		if (!u->localModel.pieces[p].GetEmitDirPos(pos, dir)) return false;
		const float3 w = u->GetObjectSpacePos(pos);
		out = {w.x, w.y, w.z};
		return true;
	}

	// pm/loco.lua Tick, the parts an engine unit has (Turn(p, axis, dest, speed) in Lua is S->Turn(p, axis, speed, dest))
	// KT1 lint: allow function-size one ported block, scripts/pm/loco.lua Tick
	// a carried walker folds its legs under it; set down, it unfolds them slowly. True while carried. `tucks` false: the model's Fold clip has them
	bool Carry(UnitState& U, CUnitScript* S, bool carried, bool tucks) const {
		if (!tucks) return carried;
		constexpr float TUCK_DEG = 55;      // DESIGN: how far the legs fold in a transport
		constexpr float FOLD_DEG_S = 120;   // DESIGN: fold speed
		constexpr float DROP_DEG_S = 80;    // DESIGN: unfold speed after the drop
		const float tuck = Rad(TUCK_DEG);
		for (size_t i = 0; i < U.legs.size(); ++i) {
			if (carried == (U.legAng[i] == tuck)) continue;
			if (carried) {
				// Discard the last planted pose before folding the hips.
				if (i < U.plantHip.size()) U.plantHip[i] = 0;
				if (i < U.kneeAng.size()) U.kneeAng[i] = 0;
				if (i < U.knees.size() && U.knees[i] >= 0) S->Turn(U.knees[i], 0, Rad(FOLD_DEG_S), 0);
				if (i < U.feet.size() && U.feet[i] >= 0) S->Turn(U.feet[i], 0, Rad(FOLD_DEG_S), 0);
			}
			U.legAng[i] = carried ? tuck : 0.0f;
			S->Turn(U.legs[i], 0, Rad(carried ? FOLD_DEG_S : DROP_DEG_S), U.legAng[i]);
		}
		return carried;
	}

	const Core::UnitScript::Burster::Rig* burster = nullptr;

	void BursterPose(const UnitState& U, CUnitScript* S, Core::UnitScript::Burster::Motion motion) const {
		// Reach each sample in one tick. Turn and Move retain renderer interpolation
		// and replace pending targets on a pickup, drop or stop.
		constexpr float angular = PI * GAME_SPEED, linear = 2.0f * GAME_SPEED;
		const Core::UnitScript::Burster::Trig trig{
			[](float a) { return math::sin(a); }, [](float a) { return math::cos(a); },
			[](float a) { return math::asin(a); }, [](float a) { return math::acos(a); },
			[](float a, float b) { return math::atan2(a, b); }
		};
		const auto p = Core::UnitScript::Burster::Sample(trig, motion, U.phase);
		S->Move(U.base, 0, linear, p.x);
		S->Move(U.base, 1, linear, p.y);
		for (int i = 0; i < 2; ++i) {
			const auto& leg = p.legs[i];
			const auto& jack = burster->jacks[i];
			S->Turn(U.legs[i], 0, angular, leg.hip.x);
			S->Turn(U.legs[i], 1, angular, leg.hip.y);
			S->Turn(U.legs[i], 2, angular, leg.hip.z);
			S->Turn(U.knees[i], 0, angular, leg.knee);
			S->Turn(U.feet[i], 0, angular, leg.ankle.x);
			S->Turn(U.feet[i], 1, angular, leg.ankle.y);
			S->Turn(U.feet[i], 2, angular, leg.ankle.z);
			S->Turn(jack.sleeve, 0, angular, leg.sleeve);
			S->Turn(jack.ram, 0, angular, leg.ram);
			S->Move(jack.stage, 1, linear, leg.stageY);
			S->Move(jack.stage, 2, linear, leg.stageZ);
		}
	}

	bool clipsOff = false;    // the walk and turn clips do not play now
	bool clipsKeep = false;   // standing still they leave the pieces to another clip
	// the model's own clips on the pieces they name; with none picked the pieces go back to rest
	void ClipPose(const UnitState& U, CUnitScript* S, const CUnit* u, const Core::UnitScript::WalkClips::Set& set, bool moving, bool turning, float dt) {
		const auto which = Core::UnitScript::WalkClips::Pick(moving, turning, U.turn);
		ClipPoseAt(U, S, u, set, which, U.phase, U.t, set.Fine(which) ? 1.0f / GAME_SPEED : dt);   // DESIGN: a fine clip is posed again next frame
	}
	// the same at a phase and a clock of its own, reached in dt
	void ClipPoseAt(const UnitState& U, CUnitScript* S, const CUnit* u, const Core::UnitScript::WalkClips::Set& set,
			Core::UnitScript::WalkClips::Which which, float phase, float clock, float dt) {
		namespace WC = Core::UnitScript::WalkClips;
		if (clipsOff || (clipsKeep && which == WC::REST)) return;
		const WC::Clip& clip = set.clips[which == WC::REST ? WC::WALK : which];
		const float time = which == WC::REST ? 0.0f : WC::TimeIn(clip, which, phase, clock, set.TurnPace());
		const bool table = Core::Move::Light(Core::Move::LIGHT_CLIPS);
		if (table) S->PoseBegin();
		const auto put = [&](const auto& tr, float offset) {   // tr: a track or a joint
			const LocalModelPiece& piece = u->localModel.pieces[tr.piece];
			if (tr.turn) {
				const float to = Rad(offset);
				const float speed = std::max(1.0f, WC::TurnWay(to, piece.GetRotation()[tr.axis]) / dt * 1.2f);   // DESIGN: the leg swing's margin
				if (table) S->PoseTurn(tr.piece, tr.axis, speed, to); else S->Turn(tr.piece, tr.axis, speed, to);
			} else {
				const float now = piece.GetPosition()[tr.axis] - piece.original->offset[tr.axis];
				const float speed = std::max(1.0f, math::fabs(offset - now) / dt * 1.2f);   // DESIGN: the leg swing's margin
				if (table) S->PoseMove(tr.piece, tr.axis, speed, offset); else S->Move(tr.piece, tr.axis, speed, offset);
			}
		};
		if (set.HasWater()) {
			for (const WC::Joint& joint : set.joints) put(joint, WC::Offset(set, joint, which, time, phase, U.transP));
			return;
		}
		if (table && which != WC::REST) {
			size_t hint = 0;
			for (const WC::Track& tr : clip.tracks) put(tr, Core::UnitAnim::AraCommander::SampleNear(tr.keys, time, hint));
			return;
		}
		for (const WC::Track& tr : clip.tracks) put(tr, which == WC::REST ? 0.0f : Core::UnitAnim::AraCommander::Sample(tr.keys, time));
	}

	int prop2 = -1;            // a ship's second propeller
	float wheelTrack = 0;      // how far out the wheels stand
	const std::vector<int>* nacelleBlades = nullptr;   // the propeller on each tilting nacelle
	// fold: the wheels are on their way into or out of the folded pose, and are posed even when they stand
	void Wheels(UnitState& U, CUnitScript* S, bool lock, bool fold, float foldRad) const {
		for (size_t i = 0; i < U.wheels.size(); ++i) {
			const float rate = Core::UnitScript::WheelRate(U, U.wside[i], wheelTrack, lock);
			if (rate == 0 && !fold) continue;
			U.wang[i] += rate * U.dt;
			const float dest = Transform::BlendAngle(U.wang[i], foldRad, U.transP);   // the wheel turn, wrapped, blended toward the fold by the pose
			S->Turn(U.wheels[i], 0, 40.0f, (float)dest);   // DESIGN: animation tuning of scripts/pm/loco.lua
		}
	}

	void Loco(UnitState& U, CUnitScript* S, const CUnit* u, bool lock, bool submarine, const Core::UnitScript::WalkClips::Set& clips) {
		const float dt = U.dt;
		U.t += dt;
		const float foldRad = Rad(U.transDeg);
		const bool moving = math::fabs(U.vs) > 0.3f;   // DESIGN: animation tuning of scripts/pm/loco.lua
		const bool turning = math::fabs(U.turn) > 0.05f;   // DESIGN: animation tuning of scripts/pm/loco.lua
		const auto cycle = Core::UnitScript::StepLandCycle(U, moving, turning, lock, spinRate, clips.HasWater());
		const bool folding = U.transDeg != 0 && U.transP > 0;
		int touchdown = -1;
		if (burster != nullptr) {
			// Use the measured deltas even on the first tick after an idle sleep.
			const auto motion = lock ? Core::UnitScript::Burster::Motion{} :
				Core::UnitScript::Burster::Drive(U.vs, U.turn);
			U.rate = motion.rate;
			for (int i = 0; i < 2; ++i) {
				const float contact = 0.25f + 0.5f*i;   // DESIGN: left then right
				const float distance = LuaMod(contact - U.phase, 1.0f);
				if (distance > 0 && distance <= U.rate*dt) touchdown = burster->jacks[i].sole;
			}
			U.phase = LuaMod(U.phase + U.rate * dt, 1.0f);
			U.cycle += U.rate * dt;
			if (U.rate != 0 || cycle.stopped) BursterPose(U, S, motion);
		} else if (Core::UnitScript::HasLandCycle(U.loco)) {
			const float rate = U.rate;
			U.phase = LuaMod(U.phase + rate * dt, 1.0f);
			U.cycle = U.cycle + rate * dt;
			if (clips.Active()) ClipPose(U, S, u, clips, rate != 0 && moving, Core::UnitScript::LegsTurn(U, turning, clips.HasWater()), dt);
			if (U.loco != L_LEGS) {
				Wheels(U, S, lock, folding || cycle.finishUnfold, foldRad);
			} else if (!clips.Active()) {
				Wheels(U, S, lock, false, 0.0f);
				float bobAmp = 0;
				if (rate != 0 || folding) {
					if (U.plantHip.size() != U.legs.size()) U.plantHip.assign(U.legs.size(), 0.0f);
					if (U.kneeAng.size() != U.legs.size()) U.kneeAng.assign(U.legs.size(), 0.0f);
					for (size_t i = 0; i < U.legs.size(); ++i) {
						const float ph = LuaMod(U.phase + U.legOff[i], 1.0f);
						float a = rate == 0 ? 0.0f : math::sin(ph * TAU) * U.swing;
						// foot planting, on the gait angle: a leg with a knee (and a foot) plants on land. The solver's
						// rolls are residuals from the sampled pose, which already carries last tick's plant (Turn
						// targets persist), so they accumulate: plantHip rides on the gait target, kneeAng is the knee
						// destination. An unplanted leg (not land, no knee, no sample) decays both back to rest.
						// StraightLegs is effectively always true in the original.
						const bool hasKnee = i < U.knees.size() && U.knees[i] >= 0 && i < U.feet.size() && U.feet[i] >= 0;
						bool planted = false;
						if (rate != 0 && U.land && hasKnee && !GroundStance::SetsFeet(*u)) {   // GroundStance sets the feet itself
							Core::UnitScript::FootPoint hip, knee, foot;
							if (PiecePos(u, U.legs[i], hip) && PiecePos(u, U.knees[i], knee) && PiecePos(u, U.feet[i], foot)) {
								const float groundY = (float)CGround::GetHeightReal(foot.x, foot.z, true);
								const float fx = math::sin(U.hd), fz = math::cos(U.hd);
								const Core::UnitScript::FootPlantDelta plant =
									Core::UnitScript::FootPlant(hip, knee, foot, groundY, U.plantFall, true, fx, fz);
								U.plantHip[i] += plant.hipDelta;
								U.kneeAng[i] += plant.kneeDelta;
								a += U.plantHip[i];
								S->Turn(U.knees[i], 0, (float)std::max(1.0f, math::fabs(plant.kneeDelta) / dt * 1.5f), (float)U.kneeAng[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
								planted = true;
							}
						}
						if (!planted) {
							const float wasKnee = U.kneeAng[i];
							U.plantHip[i] = 0.0f; U.kneeAng[i] = 0.0f;
							if (hasKnee && wasKnee != 0.0f)
								S->Turn(U.knees[i], 0, (float)std::max(1.0f, math::fabs(wasKnee) / dt * 1.5f), 0.0f);   // DESIGN: animation tuning of scripts/pm/loco.lua
						}
						const float dest = Transform::BlendAngle(a, foldRad, U.transP);   // blend the leg swing toward the fold by the pose (as Carry folds a carried walker)
						S->Turn(U.legs[i], 0, (float)std::max(1.0f, math::fabs(dest - U.legAng[i]) / dt * 1.2f), (float)dest);   // DESIGN: animation tuning of scripts/pm/loco.lua
						U.legAng[i] = dest;
						if ((rate != 0 || cycle.stopped) && i < U.feet.size() && U.feet[i] >= 0) {
							const float l = !hasKnee ? Core::UnitScript::LevelFoot(dest) : std::max(0.0f, math::cos(ph * 2.0f * PI)) * U.lift * cycle.gaitWeight;   // Gait.Lift: cos(ph * 2 * math.pi), two roundings; DESIGN: animation tuning of scripts/pm/loco.lua
							S->Turn(U.feet[i], 0, (float)std::max(1.0f, Core::UnitScript::WalkClips::TurnWay(l, u->localModel.pieces[U.feet[i]].GetRotation()[0]) / dt * 1.5f), (float)l);   // DESIGN: animation tuning of scripts/pm/loco.lua
						}
					}
					if (rate != 0 && !(U.legs.empty() && !U.wheels.empty())) bobAmp = U.bob * U.h * math::fabs(math::sin(U.phase * TAU * U.bobMul)) * cycle.gaitWeight;
				} else {
					// recheck 03-061 #1: stopped or held (no gait step, no fold): the original drops the walk animator and every bone
					// returns to its rest transform, so the legs, feet and knees settle back instead of keeping the last swing
					constexpr float REST_DEG_S = 120;   // DESIGN: how fast a stopped walker's legs settle to rest
					for (size_t i = 0; i < U.legs.size(); ++i) {
						const bool hasKnee = i < U.knees.size() && U.knees[i] >= 0;
						const float wasKnee = i < U.kneeAng.size() ? U.kneeAng[i] : 0.0f;
						// At phase zero the foot is fully raised even though the hip and knee can both be at rest.
						if (!cycle.stopped && U.legAng[i] == 0.0f && wasKnee == 0.0f) continue;
						S->Turn(U.legs[i], 0, Rad(REST_DEG_S), 0.0f);
						if (i < U.feet.size() && U.feet[i] >= 0) S->Turn(U.feet[i], 0, Rad(REST_DEG_S), 0.0f);
						if (hasKnee) S->Turn(U.knees[i], 0, Rad(REST_DEG_S), 0.0f);
						U.legAng[i] = 0.0f;
						if (i < U.kneeAng.size()) U.kneeAng[i] = 0.0f;
						if (i < U.plantHip.size()) U.plantHip[i] = 0.0f;
					}
				}
				if (U.base >= 0) S->Move(U.base, 1, 20.0f, (float)bobAmp);   // DESIGN: animation tuning of scripts/pm/loco.lua
			}
		} else if (clips.Active() && !lock) {
			// own clips on a unit with no land cycle (a ship whose legs only its clips move): the walk follows the speed
			U.rate = moving && U.stride > 0 ? U.speed / U.stride : 0.0f;
			U.phase = LuaMod(U.phase + U.rate * dt, 1.0f);
			U.cycle += U.rate * dt;
			ClipPose(U, S, u, clips, U.rate != 0, turning, dt);
		}
		// the body (R8)
		float tp = 0, tr = 0;
		// a body that follows the terrain (B_TERRAIN) takes no tilt here: the unit's own axes lie on the slope already (AdjustCornersToWaterLine),
		// and one that stands upright stays so, on legs that reach for the ground (GroundStance.h)
		if (Core::UnitScript::RockBody(U)) {                  // gentle rock (R5, R7): ROCK[band], more while moving
			const float a = U.rockAmp * (moving ? 1.3f : 1.0f);   // DESIGN: animation tuning of scripts/pm/loco.lua
			tr = a * math::sin(U.t * 1.7f); tp = a * 0.6f * math::sin(U.t * 1.2f + 1);   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (Core::UnitScript::SurfaceTurn(U, submarine))
				tr += Core::Recoil::TurnRoll(U.turn, U.cap, U.bankRate);
		}
		else if (U.body == B_BANK) {
			const float share = std::min(1.0f, math::fabs(U.turn) / U.bankRate);
			tr = (U.turn > 0 ? -1 : 1) * U.cap * share;
			if (math::fabs(U.turn) < 0.01f) tr = 0;   // DESIGN: animation tuning of scripts/pm/loco.lua
		}
		if (U.pfwd && U.loco == L_ROTOR) {                // nose down while speeding up
			const float pit = (U.acc > 0.5f) ? -std::min(U.cap > 0 ? U.cap : 10.0f, U.acc * 1.2f) : 0.0f;   // DESIGN: animation tuning of scripts/pm/loco.lua
			tp = tp + pit;
		}
		const float k = std::min(1.0f, dt / 0.25f);   // DESIGN: animation tuning of scripts/pm/loco.lua
		U.pitch = U.pitch + (tp - U.pitch) * k;
		U.roll = U.roll + (tr - U.roll) * k;
		if (U.base >= 0) {
			if (!(U.rollSentSet && math::fabs(U.roll - U.rollSent) < rollEps && math::fabs(U.pitch - U.pitchSent) < rollEps)) {
				U.rollSentSet = true; U.rollSent = U.roll; U.pitchSent = U.pitch;
				S->Turn(U.base, 2, 6.0f, (float)Rad(U.roll));   // DESIGN: animation tuning of scripts/pm/loco.lua
				S->Turn(U.base, 0, 6.0f, (float)(-Rad(U.pitch)));   // DESIGN: animation tuning of scripts/pm/loco.lua
			}
		}
		// parts per kind (loco.lua Tick): hover (R5), rotor and jet aircraft (R6), ships (R7)
		const int effLoco = cycle.effective;
		if (effLoco == L_HOVER) {
			if (U.loco == L_HOVER) Wheels(U, S, lock, false, 0.0f);
			if (U.base >= 0) S->Move(U.base, 1, 6.0f, U.hoverH);   // level and still (owner 2026-12-26); DESIGN: the speed it settles at
			for (size_t i = 0; i < U.fans.size(); ++i)
				SpinTo(S, U.fans[i], 1, moving ? 40.0f : 14.0f, 10.0f, U.fanSpun[i], U.fanSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
		} else if (effLoco == L_WAKE) {
			const bool strides = clips.HasWater() && (moving || turning);   // the water walk rolls the body itself
			if (U.base >= 0 && U.body != B_ROCK && !strides)
				S->Turn(U.base, 2, 1.0f, (float)Rad(U.layer == Y_SURFACE ? (submarine ? 0.2f : 0.8f) * math::sin(U.t * 1.3f) : 0.0f));   // the wake sway 0.8; DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.prop >= 0)
				SpinTo(S, U.prop, 2, moving ? (U.vs >= 0 ? std::min(PROP_MAX, 6 + math::fabs(U.vs) * 0.9f) : -10.0f) : 0.0f, 8.0f, U.propSpun, U.propSet, prop2);   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.wakeP >= 0) S->SetVisibility(U.wakeP, Core::UnitScript::ShowWake(U, moving));
			if (U.loco != L_WAKE && !strides) U.rollSentSet = false;   // the wake sway overrode the cached roll
		} else if (U.locoWater == L_WAKE) {
			if (U.propSet && U.propSpun != 0) SpinTo(S, U.prop, 2, 0, 8.0f, U.propSpun, U.propSet, prop2);   // DESIGN: same ramp as the water propeller
			if (U.wakeP >= 0) S->SetVisibility(U.wakeP, false);
		}
		if (U.loco == L_ROTOR || U.loco == L_JET) {
			const bool up = U.inAir || U.agl > 1;
			const float target = up ? 1.0f : 0.0f;
			U.liftSpin = U.liftSpin + (target - U.liftSpin) * std::min(1.0f, dt / (up ? 0.4f : 1.5f));   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.tilt) {
				// descriptor tilt=x:<deg> (owner 2026-11-05): the rotor pieces are nacelles that never spin; below 25% of vmax, or
				// landed, they swing <deg> about x at 30 deg/s (PLACEHOLDER: the owner's bug report, no requirement id)
				const bool slow = (!up) || U.speed < 0.25f * std::max(U.vmax, 1.0f);   // PLACEHOLDER: as loco.lua
				const float want = slow ? U.tiltWant : 0.0f;
				const float step = TILT_DEG_S * dt;   // PLACEHOLDER: as loco.lua
				if (!U.tiltDegSet) { U.tiltDeg = want; U.tiltDegSet = true; }
				U.tiltDeg = U.tiltDeg + std::max(-step, std::min(step, want - U.tiltDeg));
				U.tiltStill = (U.tiltDeg == want);
				for (size_t i = 0; i < U.rotors.size(); ++i) {
					const bool blades = nacelleBlades != nullptr && i < nacelleBlades->size();   // its blades turn about its own length, each side its own way
					const float spin = blades && U.liftSpin > 0.02f ? (i % 2 == 0 ? 38.0f : -38.0f) * U.liftSpin : 0.0f;   // DESIGN: as the rotors below
					SpinTo(S, blades ? (*nacelleBlades)[i] : U.rotors[i], blades ? 2 : 1, spin, spin != 0 ? 8.0f : 6.0f, U.rotSpun[i], U.rotSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
					S->Turn(U.rotors[i], 0, (float)Rad(TILT_DEG_S), (float)Rad(U.tiltDeg));   // DESIGN: animation tuning of scripts/pm/loco.lua
				}
			} else for (size_t i = 0; i < U.rotors.size(); ++i)
				SpinTo(S, U.rotors[i], 1, U.liftSpin > 0.02f ? 38 * U.liftSpin : 0.0f, U.liftSpin > 0.02f ? 8.0f : 6.0f, U.rotSpun[i], U.rotSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
			// the engines swing with the motion: back to push off, forward to brake, and into a turn
			const float swing = std::clamp(U.acc * 1.5f, -20.0f, 20.0f);   // DESIGN: degrees per unit of acceleration, and the limit
			const float steer = std::clamp(U.turn * 12.0f, -12.0f, 12.0f);   // DESIGN: degrees per rad/s of turn, and the limit
			for (size_t i = 0; i < U.jets.size(); ++i) {
				S->Turn(U.jets[i], 0, Rad(TILT_DEG_S), up ? Rad(swing) : 0.0f);
				S->Turn(U.jets[i], 1, Rad(TILT_DEG_S), up ? Rad(steer) : 0.0f);
			}
			for (size_t i = 0; i < U.jets.size(); ++i)
				SpinTo(S, U.jets[i], 2, moving ? 60.0f : 8.0f, 20.0f, U.jetSpun[i], U.jetSet[i]);   // DESIGN: animation tuning of scripts/pm/loco.lua
			if (U.wings && up) {
				const float a = Rad(28) * math::sin(U.t * (moving ? 9 : 6));   // DESIGN: animation tuning of scripts/pm/loco.lua
				S->Turn(U.wingL, 2, 8.0f, (float)a);   // DESIGN: animation tuning of scripts/pm/loco.lua
				S->Turn(U.wingR, 2, 8.0f, (float)(-a));   // DESIGN: animation tuning of scripts/pm/loco.lua
			}
		}
		// trails (loco.lua Trails): the active kinds, then dust and rotor downwash every wake_every moving ticks
		int on = 0;
		for (int b = 0; b < N_TRAIL; ++b) {
			const int kind = 1 << b;
			if (!(U.trails & kind)) continue;
			bool ok = false;
			if (kind == T_DUST || kind == T_TREADS || kind == T_FEET) ok = U.land;
			else if (kind == T_SPRAY) ok = U.layer == Y_SURFACE;
			else if (kind == T_SILT) ok = U.layer == Y_FLOOR;
			else if (kind == T_BUBBLES) ok = U.layer == Y_UNDER || U.layer == Y_FLOOR;
			else if (kind == T_CONTRAIL) ok = U.inAir && U.speed > 0.5f * std::max(U.vmax, 10.0f);   // DESIGN: animation tuning of scripts/pm/loco.lua
			else ok = U.inAir;   // exhaust, thruster_glow
			if (ok) {
				if (moving) U.trailTk[b] = U.t;
				if (U.t - U.trailTk[b] < 1.0f) on |= kind;
			}
		}
		U.trailOn = on;
		if (burster != nullptr && touchdown >= 0 && (on & T_DUST)) {
			Core::UnitScript::FootPoint foot;
			if (PiecePos(u, touchdown, foot)) Event(MoveKind::Dust, foot.x, U.gh, foot.z);
		}
		if (moving) {
			++U.wakeTick;
			if (U.wakeTick % wakeEvery == 0) {   // loco.lua Trails' fxMove order: dust, spray (and wake), bubbles, silt, downwash
				if (burster == nullptr && (on & T_DUST)) Event(MoveKind::Dust, U.px, U.gh, U.pz);
				if (on & T_SPRAY) { Event(MoveKind::Spray, U.px, 0, U.pz); BoneEvents(MoveKind::Wake, u, wakeBones, true, U); ++U.wakes; }   // the original: three wakes on named bones
				if (U.loco == L_HOVER) BoneEvents(U.gh < 0 ? MoveKind::Spray : MoveKind::Downwash, u, kickBones, U.gh < 0, U);   // the original: hover kick-up on the exhaust bones
				if (on & T_BUBBLES) { Event(MoveKind::Bubbles, U.px, -6, U.pz); ++U.bubbles; }   // DESIGN: bubble depth of scripts/pm/loco.lua
				if (on & T_SILT) Event(MoveKind::Silt, U.px, U.gh + 3, U.pz);   // DESIGN: silt height of scripts/pm/loco.lua
				if (U.loco == L_ROTOR && U.inAir && U.agl < U.washAgl) Event(MoveKind::Downwash, U.px, U.gh, U.pz);
			}
		} else if (U.loco == L_HOVER || (U.loco == L_ROTOR && U.inAir && U.agl < U.washAgl)) {
			// standing still, a hovering unit still stirs the surface, less often
			constexpr int IDLE_SLOW = 3;   // DESIGN: idle bursts come this many times slower than moving ones
			if (++U.wakeTick % (wakeEvery * IDLE_SLOW) == 0)
				BoneEvents(U.gh < 0 ? MoveKind::Spray : MoveKind::Downwash, u, (U.loco == L_HOVER) ? kickBones : nullptr, U.gh < 0, U);   // airfx-hover-naval-bones
		}
	}

	// pm/aim.lua Tick: the rest pose (R9)
	void AimTick(UnitState& U, CUnitScript* S, int f, bool stunned, int pairedYaw) {
		const auto delayOf = [this](const Weapon& w) { return KT1::Core::UnitScript::RestDelayFor(w.restDelayS > 0 ? KT1::Core::Rate::Steps(w.restDelayS) : 0, restDelay, reaim); };
		for (size_t i = 0; i < U.W.size(); ++i) {
			Weapon& w = U.W[i];
			if (w.glow >= 0) S->SetVisibility(w.glow, w.charging);   // R8: the glow shows while charging
			const KT1::Core::UnitScript::AimRestStep step = KT1::Core::UnitScript::AimRestTick(f, w.aimFrame, w.rested, delayOf(w), stunned);
			if (step == KT1::Core::UnitScript::AimRestStep::Rest) {
				if (KT1::Core::UnitScript::MountInUse(U.W, i, f, delayOf)) continue;   // N45: the other gun has the mount
				w.rested = true;
				// PARITY (torso-rest): the original tracks straight ahead at the weapon's own turret rates (faf-re
				// CAimManipulator.cpp:927-929, Track); restRate only for a weapon that states none, as KT1UnitAnim
				const float yr = w.yawRate > 0 ? w.yawRate : restRate, pr = w.pitchRate > 0 ? w.pitchRate : restRate;
				if (w.turret >= 0) S->Turn(w.turret, 1, yr, 0.0f);
				if (pairedYaw >= 0) S->Turn(pairedYaw, 1, yr, 0.0f);
				if (w.barrel >= 0) S->Turn(w.barrel, 0, pr, 0.0f);
				if (w.barrelb >= 0) S->Turn(w.barrelb, 0, pr, 0.0f);
			} else if (step == KT1::Core::UnitScript::AimRestStep::Clear) w.rested = false;
		}
	}
	static bool AimIdle(const UnitState& U) {
		for (const Weapon& w : U.W) if (!(w.rested || w.aimFrame <= -9000) || w.charging) return false;   // DESIGN: never-aimed sentinel
		return true;
	}
};

} // namespace KT1::UnitScripts

#endif

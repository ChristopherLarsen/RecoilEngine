/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the model's clips that run beside its main one (Core/UnitAnim/LayerClips.h keeps the time and the rules). This reads
// the sim, says which clip is wanted, and moves the pieces. It runs last in the script's frame, so a clip that moves has its pieces
// to itself; one that stands leaves them to whoever moves them next (an aim, a walk), and fades in from there when it goes on.
#pragma GCC optimize("fp-contract=off")

#include "streflop_cond.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/EconomyRules/Upgrade.h"
#include "Game/KT1/Core/UnitAnim/RadarClip.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/KT1/Rules/OrbitBase/OrbitBaseApi.h"
#include "Game/KT1/Rules/Settle/SettleApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptSim.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"

using namespace KT1::UnitScripts;
namespace UA = KT1::Core::UnitAnim;
namespace CP = KT1::Core::UnitAnim::ClipPlayer;
namespace LC = KT1::Core::UnitAnim::LayerClips;

namespace {
constexpr float STEP = 1.0f / GAME_SPEED;   // clip seconds a frame: these clips play as authored
}

// DS-000018: the current product keeps the arms until UpgradeWorld::Producing clears.
bool CKT1UnitScript::RunningUpgrade() const {
	if (!KT1::EcoFrameApi::Upgrading(unit->id)) return false;
	const CFactory* f = dynamic_cast<const CFactory*>(unit);
	return KT1::Core::EconomyRules::Upgrade::UpgradeRuns(f != nullptr && f->curBuild != nullptr && f->curBuild->beingBuilt);
}

bool CKT1UnitScript::Upgraded() const {
	const Definition& d = *definition;
	if (!d.hasLayers || !d.layers.Has(LC::UPGRADE) || unit->beingBuilt) return false;
	const LC::State& L = state->layers;
	return RunningUpgrade() || (!L.layers.empty() && L.layers[LC::UPGRADE].time > 0.0f);
}

// PARITY: URL0402_script.lua and XRL0403_script.lua OnStopBeingBuilt: no orders while it rises
bool CKT1UnitScript::Waking() const {
	const Definition& d = *definition;
	if (!d.hasLayers || state->layers.layers.empty()) return false;
	// PARITY: URS0201_script.lua TransformThread: SetImmobile until the animation has ended
	if (d.layers.Has(LC::TRANSFORM) && LC::LegsOf(state->layers.layers[LC::TRANSFORM].time, d.layers.clips[LC::TRANSFORM].seconds) == LC::Legs::MOVING) return true;
	if (d.layers.drives[LC::ACTIVATE] != LC::Drive::ONCE) return false;
	return state->layers.layers[LC::ACTIVATE].time < d.layers.clips[LC::ACTIVATE].seconds;
}

bool CKT1UnitScript::Striding() const {
	const UA::UnitState& U = state->unit;
	constexpr float SPEED = 0.3f, TURN = 0.05f;   // DESIGN: UnitScriptPose.h Loco, the least that walks and turns
	return math::fabs(U.vs) > SPEED || math::fabs(U.turn) > TURN;
}

bool CKT1UnitScript::Folds() const { return definition->hasLayers && definition->layers.Has(LC::FOLD); }

bool CKT1UnitScript::Stowed() const {
	if (!Folds()) return false;
	const std::vector<LC::Layer>& layers = state->layers.layers;
	return unit->GetTransporter() != nullptr || (!layers.empty() && (layers[LC::FOLD].time > 0.0f || layers[LC::UNFOLD].time > 0.0f));
}

bool CKT1UnitScript::LayerDown() const {
	if (state->layers.bay) return true;   // the cargo doors are this clip's
	const float agl = unit->pos.y - CGround::GetHeightAboveWater(unit->pos.x, unit->pos.z);
	const auto* air = dynamic_cast<const AAirMoveType*>(unit->moveType);
	if (air != nullptr) {
		if (air->aircraftState == AAirMoveType::AIRCRAFT_LANDED || air->aircraftState == AAirMoveType::AIRCRAFT_LANDING) return true;
		if (air->aircraftState == AAirMoveType::AIRCRAFT_TAKEOFF) return false;
	}
	return agl < UA::Function::GEAR_LOW;
}

// a unit that makes its income only while settled shows its light only then: every frame, so a sleeping Tick cannot hold it back
void CKT1UnitScript::SettleFrame() {
	if (definition->settleLight >= 0) SetVisibility(definition->settleLight, KT1::SettleApi::Settled(unit->id));
	if (definition->spinners && (state->spinState == 1) != KT1::SettleApi::Settled(unit->id)) Wake();
}

bool CKT1UnitScript::LayerWants(int role) const {
	const Definition& d = *definition;
	const bool built = !unit->beingBuilt;
	switch (role) {
		case LC::PERM_OPEN: return built;
		case LC::ACTIVATE:
		case LC::OPEN:
			if (!built) return false;
			if (role == LC::ACTIVATE && d.settles) return KT1::SettleApi::Settled(unit->id);   // down while settled, up again on the way
			if (d.orbitBase) return KT1::OrbitBaseApi::WayOf(*unit) >= (role == LC::OPEN ? KT1::Core::OrbitBase::Way::OPEN : KT1::Core::OrbitBase::Way::CLEAR);
			if (role == LC::ACTIVATE && (d.radarClip || d.radarIdle) && KT1::IntelCoverageApi::Active()) {
				// DESIGN: use the last stamp for this unit, including recharge and averaged power.
				KT1::Core::IntelCoverage::RingRadii radii{};
				return KT1::IntelCoverageApi::ReadRadii(unit->id, unit->allyteam, radii) && radii.radar > 0.0f;
			}
			if (d.layers.drives[role] == LC::Drive::ONCE) return role != LC::OPEN || state->layers.aimed;
			if (d.layers.drives[role] == LC::Drive::HELD) {
				if (d.hasShield) return ParamIs1(unit, "shield_up");
				if (unit->unitDef->canfly) return true;   // PARITY: URA0104_script.lua, it opens when it is built and never closes
			}
			return PartsRun();
		case LC::WATER: return built && unit->GetTransporter() == nullptr && CGround::GetHeightReal(unit->pos.x, unit->pos.z) < 0.0f;
		// PARITY: Unit.lua OnStartTransportBeamUp: a KT1 transport takes its cargo when the rise begins (Carry::Board), not at its end
		// PermOpen may have the same pieces: it ends first
		case LC::CARGO: return built && state->layers.bay && (!d.layers.Has(LC::PERM_OPEN) || state->layers.layers[LC::PERM_OPEN].time >= d.layers.clips[LC::PERM_OPEN].seconds);
		case LC::DECK: return built && state->layers.deck;
		case LC::FOLD: return built && unit->GetTransporter() != nullptr;
		case LC::TRANSFORM: return built && CGround::GetHeightReal(unit->pos.x, unit->pos.z) >= 0.0f;   // ashore
		case LC::FINISH_LAND: {   // until the product is off the pad or the next one is begun
			const CUnit* out = state->layers.leaving >= 0 ? unitHandler.GetUnit(state->layers.leaving) : nullptr;
			if (out == nullptr || out->isDead || state->building) return false;
			constexpr float HALF = SQUARE_SIZE * 0.5f;   // DESIGN: half a square, elmos
			return math::fabs(out->pos.x - unit->pos.x) < unit->xsize * HALF && math::fabs(out->pos.z - unit->pos.z) < unit->zsize * HALF;
		}
		default: return false;
	}
}

// from the dive order until the hull is up again
static bool BelowSurface(const CUnit& unit) {
	const auto* boat = dynamic_cast<const CSupComGroundMoveType*>(unit.moveType);
	return boat != nullptr && boat->BelowSurface();
}

// every clip where the unit's state has it now: a new unit, or one of a save older than these clips
void CKT1UnitScript::LayerStart() {
	const LC::Set& set = definition->layers;
	std::vector<LC::Layer>& layers = state->layers.layers;
	layers.assign(LC::N_ROLE, {});
	for (int role = 0; role < LC::N_ROLE; ++role) {
		if (!set.Has(role)) continue;
		LC::Layer& l = layers[role];
		const float end = set.clips[role].seconds;
		if (set.drives[role] == LC::Drive::LOOP || (role == LC::ACTIVATE && definition->radarClip)) continue;
		if (role == LC::RELOAD || (role == LC::SURFACE && unit->beingBuilt) || role == LC::UPGRADE || role == LC::TAKE_OFF || role == LC::FINISH_LAND || role == LC::FOLD || role == LC::UNFOLD || role == LC::CARGO || role == LC::DECK) l.posed = true;
		if (role == LC::RELOAD) l.time = end;
		else if (role == LC::SURFACE) l.time = unit->beingBuilt || BelowSurface(*unit) ? 0.0f : end;   // PARITY: Unit.lua OnStopBeingBuilt plays it from its first pose; one made complete stands open
		else if (set.drives[role] == LC::Drive::BUILT) l.time = unit->beingBuilt ? LC::BuiltTime(unit->buildProgress, end) : end;
		else if (role == LC::LAND) l.time = LayerDown() ? end : 0.0f;
		else if (role != LC::UPGRADE && LayerWants(role)) l.time = end;
	}
	state->layers.folds = layers[LC::FOLD].time > 0.0f;
	state->layers.foldWait = 0.0f;
}

void CKT1UnitScript::LayerFrame() {
	const LC::Set& set = definition->layers;
	LC::State& L = state->layers;
	if (L.layers.size() != LC::N_ROLE) LayerStart();
	const bool resumed = L.layers[LC::UPGRADE].live;
	if (set.Has(LC::UPGRADE)) {
		LC::Layer& l = L.layers[LC::UPGRADE];
		if (Upgraded()) {
			const bool on = RunningUpgrade();
			l.time = LC::UpgradeTime(l.time, set.clips[LC::UPGRADE].seconds, STEP, on, StructureUpgrade(unit));
			for (int role = 0; role < LC::UPGRADE; ++role) L.layers[role].live = false;
			if (definition->radarClip && (!l.live || !L.layers[LC::ACTIVATE].posed)) {
				StopSpin(definition->sensorPiece, UA::RadarClip::UP, 0);
				// PM saves omitted spin1 from Upgrade. Take the current pose once, including that axis.
				l.live = false;
				L.layers[LC::ACTIVATE].posed = true;
			}
			if (!l.live && state->foldArm.open > 0.0f) RestRaisedArms();   // the clip starts from rest, not from the raised pose, which RaisedArmFrame lays over it on the way down
			LayerPose(LC::UPGRADE, true);
			return;
		}
		if (l.live) {   // cancelled, and back at its first pose: the other looks go on from here
			l.live = false;
			state->clip.posed = false;
			if (definition->hasRadar) RadarAdvance(gs->GetLuaSimFrame(), true);
		}
	}
	// PARITY: UEB2401_script.lua OnGotTarget: the gun opens at its first target and never shuts
	if (!L.aimed && !unit->beingBuilt && set.drives[LC::OPEN] == LC::Drive::ONCE)
		L.aimed = std::any_of(unit->weapons.begin(), unit->weapons.end(), [](const CWeapon* w) { return w->HaveTarget(); });
	for (const int role : {LC::ACTIVATE, LC::OPEN, LC::PERM_OPEN, LC::WATER, LC::FINISH_LAND, LC::TRANSFORM, LC::CARGO, LC::DECK}) {
		if (!set.Has(role)) continue;
		if (role == LC::ACTIVATE && definition->radarClip) { RadarLayer(resumed); continue; }
		LC::Layer& l = L.layers[role];
		const float before = l.time;
		if (set.drives[role] == LC::Drive::BUILT) l.time = unit->beingBuilt ? LC::BuiltTime(unit->buildProgress, set.clips[role].seconds) : set.clips[role].seconds;
		else {
			const bool want = LayerWants(role);
			if (role == LC::ACTIVATE && (definition->radarIdle || definition->idleLoop)) {
				// Idle starts away from rest. Hold the actual pose while dark, even mid-fade, and blend in on restart.
				l.posed = true;
				if (!want) { l.live = false; continue; }
			}
			l.time = LC::Next(set.drives[role], before, set.clips[role].seconds, STEP * set.Pace(role), want);
		}
		if (role == LC::DECK && l.time >= set.clips[role].seconds) L.deck = false;   // and back
		// on the water the wheels and legs are the clip's; a loop's arms are shared with the way out of the factory
		if (role == LC::TRANSFORM && LC::LegsOf(l.time, set.clips[role].seconds) == LC::Legs::STANDING && Striding()) {   // the walk clips have it
			l.live = false;
			continue;
		}
		const bool stays = (role == LC::WATER || role == LC::FINISH_LAND || role == LC::TRANSFORM) ? l.time > 0.0f : ((set.drives[role] == LC::Drive::ONCE || set.drives[role] == LC::Drive::BUILT) && unit->beingBuilt);
		LayerPose(role, stays || l.time != before);
	}
	if (set.Has(LC::SURFACE) && !unit->beingBuilt) {
		LC::Layer& l = L.layers[LC::SURFACE];
		const float before = l.time;
		l.time = LC::SurfaceTime(before, set.clips[LC::SURFACE].seconds, STEP * set.Pace(LC::SURFACE), BelowSurface(*unit));
		LayerPose(LC::SURFACE, l.time != before || l.time <= 0.0f);
	}
	if (set.Has(LC::LAND)) {
		LC::Layer& land = L.layers[LC::LAND];
		LC::Layer& up = L.layers[LC::TAKE_OFF];
		const float before = land.time, upBefore = up.time;
		const float upS = set.Has(LC::TAKE_OFF) ? set.clips[LC::TAKE_OFF].seconds : 0.0f;
		const LC::Gear g = LC::GearStep({before, upBefore, upBefore > 0.0f}, set.clips[LC::LAND].seconds, upS, STEP, LayerDown());
		land.time = g.land;
		up.time = g.takeOff;
		const int role = g.rising ? LC::TAKE_OFF : LC::LAND;
		L.layers[g.rising ? LC::LAND : LC::TAKE_OFF].live = false;
		LayerPose(role, land.time != before || up.time != upBefore);
	}
	ReloadStep();
	if (set.Has(LC::FOLD)) FoldStep();
}

void CKT1UnitScript::RadarLayer(bool resumed) {
	namespace R = UA::RadarClip;
	LC::Layer& layer = state->layers.layers[LC::ACTIVATE];
	const int dish = definition->sensorPiece;
	const float end = definition->layers.clips[LC::ACTIVATE].seconds;
	const bool emitting = LayerWants(LC::ACTIVATE);
	if (R::TakeLegacy(layer, state->radar.s, end, emitting || resumed)) {
		StopSpin(dish, R::UP, 0);
		LayerPose(LC::ACTIVATE, true);
		return;
	}
	const bool spinning = FindAnim(ASpin, dish, R::UP) != anims.end();
	const bool turning = FindAnim(ATurn, dish, R::UP) != anims.end();
	const float before = layer.time;
	switch (R::Step(layer, end, STEP, emitting, spinning, turning, resumed)) {
		case R::Action::Pose: LayerPose(LC::ACTIVATE, resumed || layer.time != before); break;
		case R::Action::Sweep:
			if (!spinning) Spin(dish, R::UP, Rad(UA::Radar::SWEEP_DPS), 0);
			layer.live = false;
			break;
		case R::Action::Home: Turn(dish, R::UP, Rad(UA::Radar::FWD_DPS), 0); break;   // supersedes Spin
		case R::Action::Wait: break;
	}
}

// The cargo folds, stays folded, and unfolds once it is down. Last of the layers: while it holds the pieces they are nobody else's.
// Without an Unfold clip it is open at once (LayerClips.h, CargoStep).
void CKT1UnitScript::FoldStep() {
	const LC::Set& set = definition->layers;
	LC::State& L = state->layers;
	LC::Layer& fold = L.layers[LC::FOLD];
	LC::Layer& unfold = L.layers[LC::UNFOLD];
	const float before = fold.time, unfoldBefore = unfold.time;
	const float unfoldS = set.Has(LC::UNFOLD) ? set.clips[LC::UNFOLD].seconds : 0.0f;
	L.folds = LC::FoldTurns(L.folds, L.foldWait, STEP, LayerWants(LC::FOLD));
	const LC::Gear g = LC::CargoStep({before, unfoldBefore, unfoldBefore > 0.0f}, set.clips[LC::FOLD].seconds, unfoldS, STEP, L.folds);
	fold.time = g.land;
	unfold.time = g.takeOff;
	const bool away = fold.time > 0.0f || unfold.time > 0.0f, moved = fold.time != before || unfold.time != unfoldBefore;
	if (away) for (int role = 0; role < LC::FOLD; ++role) L.layers[role].live = false;   // they fade in from the fold's pose afterwards
	L.layers[g.rising ? LC::FOLD : LC::UNFOLD].live = false;
	LayerPose(g.rising ? LC::UNFOLD : LC::FOLD, away || moved);
	if (moved && !away) state->clip.posed = false;   // open again: the unit's main clip has its pieces back
}

float CKT1UnitScript::LayerBase(int role, const CP::Track& t) const {
	if (role != LC::FINISH_LAND || !definition->hasRoleClips || !definition->roleClips.Has(state->clip.role)) return 0.0f;
	const CP::Track* under = CP::Find(definition->roleClips.clips[state->clip.role], t.piece, t.axis, t.turn);
	return under != nullptr ? UA::AraCommander::Sample(under->keys, state->clip.time) : 0.0f;
}

// moves the layer's pieces to its time; `moves`: it went on, or holds them against the rest
void CKT1UnitScript::LayerPose(int role, bool moves) {
	const CP::Clip& clip = definition->layers.clips[role];
	LC::State& L = state->layers;
	LC::Layer& l = L.layers[role];
	if (!moves && l.posed && !(l.live && LC::Fading(l))) { l.live = false; return; }
	const auto held = [&](int piece) {   // a clamp with its missile still in it
		if (role != LC::RELOAD) return false;
		for (size_t k = 0; k < definition->clamps.size(); ++k) if (definition->clamps[k] == piece && (L.still >> k & 1) != 0) return true;
		return false;
	};
	const auto now = [&](const CP::Track& t) {
		const LocalModelPiece* p = pieces[t.piece];
		return t.turn ? Deg(p->GetRotation()[t.axis]) : p->GetPosition()[t.axis] - p->original->offset[t.axis];
	};
	if (!l.live) {
		std::vector<float> off;
		if (l.posed)
			for (const CP::Track& t : clip.tracks) off.push_back(now(t) - LayerBase(role, t));
		CP::NearerAngles(clip, l.time, off);
		for (size_t i = 0; i < off.size(); ++i) off[i] -= UA::AraCommander::Sample(clip.tracks[i].keys, l.time);
		LC::Take(l, clip, std::move(off));
	} else {
		l.age += STEP;
	}
	if (!LC::Fading(l)) l.from.clear();
	for (size_t i = 0; i < clip.tracks.size(); ++i) {
		const CP::Track& t = clip.tracks[i];
		if (held(t.piece)) continue;
		const AnimType type = t.turn ? ATurn : AMove;
		if (const auto anim = FindAnim(type, t.piece, t.axis); anim != anims.end()) RemoveAnim(type, anim);
		LocalModelPiece* p = pieces[t.piece];
		const float offset = LayerBase(role, t) + LC::Shown(l, clip, i);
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
	l.posed = true;
}

// PARITY: FactoryUnit.lua FinishBuildThread plays the clip for categories.LAND only
int CKT1UnitScript::LetOut(const CUnit& product) {
	const LC::Set& set = definition->layers;
	if (!definition->hasLayers || !set.Has(LC::FINISH_LAND) || definition->launches || product.unitDef->canfly) return 0;
	if (product.moveDef == nullptr || product.moveDef->speedModClass == MoveDef::Ship) return 0;
	state->layers.leaving = product.id;
	return static_cast<int>(std::lround(set.clips[LC::FINISH_LAND].seconds * GAME_SPEED));
}

// a shot of the reload weapon leaves: the missile that carried it may be gone with it
void CKT1UnitScript::ReloadFired(int weapon) {
	const Definition& d = *definition;
	LC::State& L = state->layers;
	const bool clip = d.layers.Has(LC::RELOAD);
	if (weapon != d.reloadWeapon || (!clip && d.carried.empty()) || L.layers.empty()) return;
	const CWeapon* gun = unit->weapons[weapon];
	const int size = std::max(1, gun->salvoSize), gone = std::clamp(size - gun->salvoLeft, 1, size);
	if (L.reloading) {   // the next salvo cuts the clip short
		L.reloading = false;
		L.layers[LC::RELOAD].live = false;
		L.layers[LC::RELOAD].time = d.layers.clips[LC::RELOAD].seconds;
		LayerPose(LC::RELOAD, true);
	}
	if (gone == 1) ShowCarried();
	const int32_t hidden = L.hidden | LC::Fired(gone, size, static_cast<int>(d.carried.size()));
	for (size_t k = 0; k < d.carried.size(); ++k) if (((hidden & ~L.hidden) >> k & 1) != 0) SetVisibility(d.carried[k], false);
	L.hidden = hidden;
	L.salvo = true;
}

void CKT1UnitScript::ShowCarried() {
	LC::State& L = state->layers;
	for (size_t k = 0; k < definition->carried.size(); ++k) if ((L.hidden >> k & 1) != 0) SetVisibility(definition->carried[k], true);
	L.hidden = 0;
}

void CKT1UnitScript::ReloadStep() {
	const Definition& d = *definition;
	LC::State& L = state->layers;
	const bool clip = d.layers.Has(LC::RELOAD);
	if ((!clip && d.carried.empty()) || d.reloadWeapon >= static_cast<int>(unit->weapons.size())) return;
	const CWeapon* gun = unit->weapons[d.reloadWeapon];
	LC::Layer& l = L.layers[LC::RELOAD];
	if (L.salvo && gun->salvoLeft <= 0) {   // its last shot, or it was cut short
		L.salvo = false;
		if (clip) {
			L.reloading = true;
			L.still = ~L.hidden;
			l.time = 0.0f;
			l.live = false;
		}
	}
	if (!clip) {
		if (!L.salvo && L.hidden != 0 && gun->reloadStatus <= gs->frameNum) ShowCarried();
		return;
	}
	const bool runs = L.reloading;
	if (runs) l.time = LC::Toward(l.time, d.layers.clips[LC::RELOAD].seconds, STEP, true);
	LayerPose(LC::RELOAD, runs);
	if (runs && l.time >= d.layers.clips[LC::RELOAD].seconds) {
		L.reloading = false;
		ShowCarried();
	}
}

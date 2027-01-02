/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the unit's life and its tick (scripts/pm/anim.lua Attach and Loop, m2_builder.lua, m2_factory.lua).
#pragma GCC optimize("fp-contract=off")

#include "Sim/Units/Scripts/NullUnitScript.h"
#include "streflop_cond.h"
#include <algorithm>
#include <array>
#include <limits>
#include <span>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Move/LayerTransition.h"
#include "Game/KT1/Host/DrawWrites.h"
#include "Game/KT1/Core/SubDive/SubDiveHeight.h"
#include "Game/KT1/Core/UnitScript/TreadScroll.h"
#include "Game/KT1/Core/UnitScript/Locomotion.h"
#include "Game/KT1/Core/UnitScript/NamedPieces.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Common/MusterGate.h" // KT1 hook: Muster Gate R3
#include "Game/KT1/Rules/Pickup/PickupApi.h"
#include "Game/KT1/Rules/Settle/SettleApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/UnitScript/CommanderAim.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptSim.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Scripts/CobDefines.h"
#include "Sim/Units/Scripts/UnitScriptEngine.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "System/creg/ISerializer.h"

using namespace KT1::UnitScripts;
namespace US = KT1::Core::UnitScript;
namespace UA = KT1::Core::UnitAnim;

CR_BIND_DERIVED(CKT1UnitScript, CNullUnitScript, (nullptr))
CR_REG_METADATA(CKT1UnitScript, (
	CR_IGNORED(definition), CR_IGNORED(state),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(RestoreModel),
	CR_PREALLOC(GetUnit)
))

namespace {
constexpr int NEVER = std::numeric_limits<int>::max();
constexpr float STEP_US = 1000000.0f, US_PER_MS = 1000.0f;   // DESIGN: microseconds per second and per millisecond
const float FRAME_LEN = math::floor(STEP_US / GAME_SPEED) / US_PER_MS;   // anim.lua STAGGER_MS
} // namespace

CKT1UnitScript::CKT1UnitScript(CUnit* unit) : CNullUnitScript(unit) {
	state = std::make_unique<State>();
	if (unit == nullptr) return;
	definition = &DefinitionFor(*unit->unitDef);
	const Definition& d = *definition;
	State& s = *state;
	s.unit = d.unit;
	s.stage = d.stage;
	s.work = d.work;
	s.func = d.func;
	s.ram = d.ram;
	s.radar = d.radar;
	s.link = d.link;
	s.shots.resize(d.weapons.size());
	Bind();   // the weapon loader asks AimFromWeapon before Create
}

CKT1UnitScript::~CKT1UnitScript() {
	if (unitScriptEngine != nullptr) unitScriptEngine->RemoveNativeInstance(this);
}

void CKT1UnitScript::RestoreModel() {
	if (unit == nullptr) return;
	definition = &DefinitionFor(*unit->unitDef);
	if (state) {   // knees and plantFall are derived from the definition, not saved with the unit state
		state->unit.knees = definition->unit.knees;
		state->unit.plantFall = definition->unit.plantFall;
		state->unit.walksBack = definition->unit.walksBack;
		// Unpack runs before the unit definition is bound. Restore derived weapon delays here.
		auto& weapons = state->unit.W;
		for (size_t i = 0; i < weapons.size() && i < definition->weapons.size(); ++i)
			weapons[i].restDelayS = definition->weapons[i].restDelayS;
	}
	Bind();
}

void CKT1UnitScript::Bind() {
	pieces.clear();
	pieces.reserve(unit->localModel.pieces.size());
	rootPiece = nullptr;
	for (auto& p : unit->localModel.pieces) {
		pieces.push_back(&p);
		if (!p.parent) rootPiece = &p;
	}
	// work.lua gives every animated unit StartBuilding; the plain structure script has none
	hasStartBuilding = definition->animated || definition->kind != Base::Static;
}

void CKT1UnitScript::Created() {
	const Definition& d = *definition;
	const int f = gs->GetLuaSimFrame();
	if (d.animated) {
		constexpr float PHASE_S = 6;   // DESIGN: loco.lua, the body clock starts 0 to 6 s in
		state->unit.t = gsRNG.NextFloat() * PHASE_S;
		state->unit.lastFrame = gs->frameNum;
		if (d.hasRoleClips) ClipFrame();   // the clip's first pose, before anyone sees the unit
		if (d.tacticalRear >= 0) TacticalLids(true);
		Tick(f);   // the Loop thread runs to its first Sleep inside Create
		if (d.hasRam) RamStart(f);
		if (d.hasRadar) RadarStart(f);
	}
	if (d.settles) SettleFrame();
	if (d.hasLayers) LayerFrame();
	if (d.commandUnit) HoldToTolerance(*unit);
	state->started = true;
	if (d.animated || d.kind == Base::Combat || d.hasRoleClips || d.hasLayers || d.settles || d.walk.Active()) unitScriptEngine->AddNativeInstance(this);
}

void CKT1UnitScript::NativeFrame(int f) {
	State& s = *state;
	if (definition->hasRoleClips) ClipFrame();   // every frame, asleep or not; a death clip goes on while the hull is held
	if (s.deathFrame >= 0) {
		if (f >= s.deathFrame - KT1::Core::Wrecks::Timing::HullLead(GAME_SPEED)) unit->KilledScriptFinished(0);   // it goes one tick after its wreck comes
		if (f < s.deathFrame) return;
		s.deathFrame = -1;
		KeepWreckPose(*unit, WreckPose());   // a wreck that comes later this frame, or after it
		return;
	}
	if (!s.homes.empty()) {
		for (const Home& h : s.homes) {
			if (f < h.frame) continue;
			Move(h.piece, 2, h.speed, 0);   // DESIGN: the z axis
			if (h.side != 0) Move(h.piece, 1, h.side, 0);
		}
		std::erase_if(s.homes, [f](const Home& h) { return f >= h.frame; });
	}
	if (s.dead) return;
	ShowReloaded();
	if (definition->animated) {
		// A resting walker can sleep across an entire pickup or drop.
		const bool changePose = s.func.d.cpose && ((unit->GetTransporter() != nullptr) != (s.func.s.carried != 0));
		// The Burster covers a step in about three sim frames at full speed. A
		// normal animation sleep can swallow a step, including the start of a pivot.
		const auto& u = s.unit;
		const bool striding = definition->burster.active && u.sensed && f > u.lastFrame &&
			(u.rate != 0 || u.px != unit->pos.x || u.pz != unit->pos.z || u.hd != Pose::Heading(unit));
		if (f >= s.unit.wakeAt || changePose || striding) Tick(f);
		else StrideFrame(f);
		if (definition->tacticalRear >= 0) TacticalLids(false);
		if (definition->tiltedGauge) GaugeFrame();   // reveal arrivals during the existing sweep, even while asleep
		if (definition->hasFoldArm) FoldArmFrame();   // every frame: it folds before the product may leave
		if (!Upgraded()) {   // their pieces are the clip's
			if (definition->hasRam) RamFrame(f);
			if (definition->hasRadar) RadarFrame(f);
		}
		Scrollers(f);   // every frame, not Tick: its idle back-off would stall manual and ping-pong
		FireSpins();    // every frame too: a sleeping unit's salvo must start and stop its barrels
	}
	if (definition->hullFloor > 0.0f) HullFrame(f);
	if (definition->walk.Active()) KT1::UnitScripts::StepClipWalk(*this, *unit, definition->walk, s.gait, Stowed());
	if (definition->vtol.Twin()) FollowCheeks();
	if (!definition->followParts.empty()) FollowGuns();
	if (definition->hatches.Active()) HatchFrame();
	if (definition->settles) SettleFrame();
	if (definition->hasLayers) LayerFrame();   // last: it moves its pieces whatever the rest asked of them
	if (!definition->raisedArms.empty()) RaisedArmFrame();   // after the layers: it lowers the arms into the Upgrade clip's first pose
	if (!definition->animated && definition->commandUnit) RestCommandTorso(f);
	if (!s.aims.empty()) PollAims(f);
	PollCharges(f);
}

// PARITY (torso-rest, Core/UnitScript/AimRest.h TorsoRestDue): a command unit on the plain combat script (m3_unit.lua had no rest
// pose) turns its mounts home as the animated units do, each weapon after its own TargetCheckInterval, at its own turret rates
void CKT1UnitScript::RestCommandTorso(int f) {
	if (TorsoAtWork()) {   // the rest delay counts from the end of the work, as after an aim
		state->unit.W[0].aimFrame = f;
		state->unit.W[0].rested = false;
	}
	const KT1::UnitAnimConfig& cfg = Config();
	Pose pose;
	pose.restDelay = KT1::Core::Rate::Steps(cfg.restDelayS);
	for (const CWeapon* gun : unit->weapons) pose.reaim = std::max(pose.reaim, gun->reaimTime);
	pose.restRate = cfg.restRate;
	pose.AimTick(state->unit, this, f, unit->IsStunned(), definition->pairedYaw);
}

// PARITY:UAS0401_script.lua:134-152, UES0401_script.lua:92-110 (row MO6): the hull slides, with the guns and what it carries; the unit,
// its depth and what hits it stay. A hull at rest looks each step, so it sets out as the dive ends. The slide is an animation: saved as one
void CKT1UnitScript::HullFrame(int f) {
	namespace SD = KT1::Core::SubDive;
	constexpr int Y = 1;   // DESIGN: the axis index
	const int root = RootIndex();
	if (root < 0) return;
	const LocalModelPiece& piece = *pieces[root];
	const float now = piece.GetPosition()[Y] - piece.original->offset[Y];
	const bool sliding = FindAnim(AMove, root, Y) != anims.end();
	if ((sliding || now != 0.0f) && f % definition->hullEvery != 0) return;
	const auto* move = dynamic_cast<const CSupComGroundMoveType*>(unit->moveType);
	const bool down = state->hull.Follows(move != nullptr && move->IsDived());
	const float goal = SD::HullShift(down, down ? CGround::GetHeightReal(unit->pos.x, unit->pos.z) : 0.0f, unit->pos.y,
		definition->hullFloor, definition->hullDrop);
	if (sliding || goal != now) Move(root, Y, SD::HULL_SPEED, goal);
}

// No state of its own: a repeated Spin or StopSpin only restates the speed the piece goes to
void CKT1UnitScript::FireSpins() {
	const Definition& d = *definition;
	const State& s = *state;
	for (size_t i = 0; i < d.weapons.size() && i < unit->weapons.size(); ++i) {
		const WeaponDef& w = d.weapons[i];
		if (w.fireSpin < 0) continue;
		// several weapons may share one barrel cluster: its last one answers for all of them
		bool firing = false, last = true;
		for (size_t k = 0; k < d.weapons.size() && k < unit->weapons.size(); ++k) {
			if (d.weapons[k].fireSpin != w.fireSpin) continue;
			last = last && k <= i;
			firing = firing || unit->weapons[k]->salvoLeft > 0 || (k < s.unit.W.size() && (s.unit.W[k].charging
				|| (d.weapons[k].fireSpinAfter > 0 && gs->GetLuaSimFrame() - s.unit.W[k].aimFrame < d.weapons[k].fireSpinAfter)));
		}
		if (!last) continue;
		if (firing) Spin(w.fireSpin, w.fireSpinAxis, w.fireSpinSpeed, w.fireSpinAccel);
		else StopSpin(w.fireSpin, w.fireSpinAxis, w.fireSpinAccel);
	}
}

// NativeFrame precedes TickAllAnims. Follow the next actual yaw step, including
// the return to rest and reversals, instead of extending to a distant target.
void CKT1UnitScript::FollowCheeks() {
	const auto& rig = definition->vtol;
	const int yaw = definition->weapons[0].yaw;
	const auto turn = FindAnim(ATurn, yaw, 1);
	if (turn == anims.end()) return;
	float next = SafeGetPiece(yaw)->GetRotation().y;
	TurnToward(next, turn->dest, turn->speed / float(GAME_SPEED), turn->way);
	const float angle = Deg(Wrap(next));
	Turn(rig.otherYaw, 1, turn->speed, next);
	const auto guide = [&](int feed, int slide, float outward) {
		const float travel = US::RocketVtol::Guide(outward) * definition->scale;
		// DESIGN: reach the sampled guide position in this step with interpolation.
		constexpr int Z = 2;
		Move(feed, Z, float(GAME_SPEED), travel);
		Move(slide, Z, float(GAME_SPEED), travel);
	};
	guide(rig.feed, rig.slide, angle);
	guide(rig.feedB, rig.slideB, -angle);
}

// anim.lua Wake: an idle unit's loop starts again, its first tick now
void CKT1UnitScript::Wake() {
	State& s = *state;
	if (!definition->animated || s.dead || !s.unit.sleeping) return;
	s.unit.sleeping = false;
	s.unit.idleTicks = 0;
	s.unit.first = true;
	Tick(gs->GetLuaSimFrame());
}

void CKT1UnitScript::BuildStarted() {
	const Definition& d = *definition;
	if (d.kind == Base::Combat || d.kind == Base::Builder) SetUnitVal(INBUILDSTANCE, 1);
	state->building = true;
	Wake();
}

// Playtest 1291, item 5: the Hadean commander's torso turns to its work, as CommanderScript's StartBuilding does for the others.
// PARITY: lua/sim/units/CommandUnit.lua OnPrepareArmToBuild, the same for all four command units
void CKT1UnitScript::TorsoToWork(float heading) {
	const Definition& d = *definition;
	if (d.animated || !d.commandUnit || d.weapons.empty() || state->unit.W.empty()) return;
	const WeaponDef& gun = d.weapons[0];
	std::erase_if(state->aims, [&](const AimWait& a) { return d.weapons[a.weapon].yaw == gun.yaw; });   // those aims are off
	float yaw = 0, pitch = 0;
	Reach(gun, Wrap(heading), 0.0f, yaw, pitch);
	TurnYaw(gun, yaw);
}

bool CKT1UnitScript::TorsoAtWork() const {
	return !definition->animated && definition->commandUnit && !definition->weapons.empty() && !state->unit.W.empty()
		&& AtWork(*unit, state->building);
}

void CKT1UnitScript::StopBuilding() {
	state->building = false;
	if (definition->kind == Base::Combat || definition->kind == Base::Builder) SetUnitVal(INBUILDSTANCE, 0);
}

// m2_factory.lua: the engine opens the yard; nothing asks a unit to step aside (PTH-002 v6 R3)
void CKT1UnitScript::Activate() {
	if (definition->kind != Base::Factory) return;
	SetUnitVal(YARD_OPEN, 1);
	SetUnitVal(INBUILDSTANCE, 1);
}
void CKT1UnitScript::Deactivate() {
	if (definition->kind != Base::Factory) return;
	SetUnitVal(YARD_OPEN, 0);
	SetUnitVal(INBUILDSTANCE, 0);
}

int CKT1UnitScript::QueryNanoPiece() { return definition->nano; }
int CKT1UnitScript::QueryBuildInfo() {
	if (definition->kind != Base::Factory) return -1;
	if (definition->padPiece >= 0) return definition->padPiece;
	const int pad = KT1::MusterGate::Pad(unit);
	return pad >= 0 ? pad : definition->base;
}

bool CKT1UnitScript::ClipsWait() const {
	return definition->hasRoleClips && state->clip.role == UA::ClipPlayer::UNPACK && state->clip.time > 0.0f;
}

// The legs go on from the last tick at its rate. Nothing is stored: the next tick counts the whole way itself.
void CKT1UnitScript::StrideFrame(int f) {
	namespace WC = US::WalkClips;
	const Definition& d = *definition;
	const UA::UnitState& U = state->unit;
	if (!d.clips.Active() || d.clips.HasWater() || d.burster.active || !US::HasLandCycle(U.loco)) return;
	if (!U.sensed || state->lockMotion || !Striding()) return;
	const WC::Which which = WC::Pick(U.rate != 0 && math::fabs(U.vs) > 0.3f, US::LegsTurn(U, math::fabs(U.turn) > 0.05f, false), U.turn);   // DESIGN: UnitScriptPose.h Loco
	if (which == WC::REST || !d.clips.Fine(which)) return;
	if (unit->GetTransporter() != nullptr || ClipsWait() || Stowed()) return;
	const float since = (f - U.lastFrame) / static_cast<float>(GAME_SPEED);
	Pose pose;
	pose.ClipPoseAt(U, this, unit, d.clips, which, WC::PhaseAfter(U.phase, U.rate, since), U.t + since, 1.0f / GAME_SPEED);
}

void CKT1UnitScript::Tick(int f) {
	const Definition& d = *definition;
	const KT1::UnitAnimConfig& cfg = Config();
	State& s = *state;
	UA::UnitState& U = s.unit;
	Pose pose;
	pose.restDelay = KT1::Core::Rate::Steps(cfg.restDelayS);
	for (const CWeapon* gun : unit->weapons) pose.reaim = std::max(pose.reaim, gun->reaimTime);
	pose.restRate = cfg.restRate;
	pose.rollEps = cfg.rollEps;
	pose.spinRate = cfg.spinRate;
	pose.wakeEvery = std::max(1, cfg.wakeEvery);
	pose.size = d.size;
	pose.prop2 = d.prop2; pose.wheelTrack = d.wheelTrack;
	if (!d.nacelleBlades.empty()) pose.nacelleBlades = &d.nacelleBlades;
	pose.wakeBones = &d.wakeBones; pose.kickBones = &d.kickBones;   // airfx-hover-naval-bones
	{   // the walk clips wait while a weapon stands unpacked, and for a ship's legs to be out
		namespace LC = UA::LayerClips;
		pose.clipsOff = ClipsWait();
		if (d.hasLayers && d.layers.Has(LC::TRANSFORM)) {
			const float at = s.layers.layers.empty() ? 0.0f : s.layers.layers[LC::TRANSFORM].time;
			pose.clipsOff = LC::LegsOf(at, d.layers.clips[LC::TRANSFORM].seconds) != LC::Legs::STANDING;
			pose.clipsKeep = true;
		}
	}
	U.sleeping = false;
	if (d.burster.active) {
		pose.burster = &d.burster;
		// Clear the last stride before the ordinary transport fold takes the hips.
		if (unit->GetTransporter() != nullptr && U.rate != 0) pose.BursterPose(U, this, {});
	}
	const bool dropped = !U.sensed && !U.first && unit->GetTransporter() == nullptr;
	pose.Sense(U, unit, f);
	if (d.clips.HasWater() && unit->GetTransporter() == nullptr) {
		// the water clips begin where the hull goes afloat, which is not where the ground meets the water
		if (const auto* ground = dynamic_cast<const CSupComGroundMoveType*>(unit->moveType); ground != nullptr)
			U.transWant = KT1::Core::Move::LayerTransition::Wet(U.gh, ground->GetLayerChangeOffset());
		if (dropped) U.transP = U.transWant ? 1.0f : 0.0f;   // PARITY: SRL0310_script.lua OnLayerChange: at once when it comes from the air
	}
	const bool carried = unit->GetTransporter() != nullptr;
	if (Stowed()) {   // the legs are the Fold clip's; what else a walk moved goes back to rest
		if (carried && d.clips.Active()) pose.ClipPose(U, this, unit, d.clips, false, false, U.dt);
		pose.clipsOff = true;
	}
	if (!pose.Carry(U, this, carried, !Folds())) pose.Loco(U, this, unit, s.lockMotion, d.submarine, d.clips);
	if (d.vtol.Active()) {
		const float forward = (unit->speed.x * unit->frontdir.x + unit->speed.z * unit->frontdir.z) * GAME_SPEED;
		const bool flying = U.inAir && unit->GetTransporter() == nullptr;
		const float target = US::RocketVtol::Outlet(flying, forward, U.vmax);
		for (int outlet : {d.vtol.left, d.vtol.right})
			Turn(outlet, 0, US::RocketVtol::QUARTER, target);
	}
	Crawlers();
	FlightParts();
	Fins();
	WorkTick(f);
	AimPose(f);
	pose.AimTick(U, this, f, unit->IsStunned(), d.pairedYaw);   // DS-000044: a stun holds the mount
	if (d.hasLink) LinkTick();
	U.wakeAt = f + US::SleepFrames(NextSleep(f), GAME_SPEED);
}

// pm/loco.lua AdvanceCrawlers; the way gone is the cycle times the stride, so a save needs nothing more
void CKT1UnitScript::Crawlers() {
	constexpr int Z = 2;   // DESIGN: the axis index
	const UA::UnitState& U = state->unit;
	if (definition->crawlers.empty() || U.rate == 0 || (U.loco != UA::L_TREADS && U.loco != UA::L_WHEELS)) return;
	const float phase = US::CrawlerPhase(U.cycle * U.stride / definition->scale), way = phase * definition->scale;   // the belt is the model's
	for (const US::CrawlerRun& run : definition->crawlers) {
		MoveNow(run.lower, Z, -way);
		MoveNow(run.upper, Z, way);
		TurnNow(run.front, 0, phase / US::CRAWLER_RADIUS);
		TurnNow(run.back, 0, phase / US::CRAWLER_RADIUS);
	}
}

// ANM-001 v4: the texture scroller, stepped every frame and written to the model's user slots 0..5 on a lane
// change (slots 12..15 stay the tint); the shader adds start..end mixed by the beat offset to uv.xy (20-015)
void CKT1UnitScript::Scrollers(int f) {
	const US::ScrollerDef& d = definition->scroller;
	if (d.mode == US::ScrollMode::None) return;
	US::ScrollerTrack& tr = state->scroller;
	const float hd = float(unit->heading) * TAU / 65536.0f;   // DESIGN: engine heading units per turn, as Sense
	if (!tr.seeded) { tr.prevX = unit->pos.x; tr.prevZ = unit->pos.z; tr.prevHeading = hd; tr.lastFrame = f; tr.seeded = true; }
	const int elapsed = std::max(0, f - tr.lastFrame);
	tr.lastFrame = f;
	const float start[2] = {tr.start[0], tr.start[1]}, end[2] = {tr.end[0], tr.end[1]};
	US::Step(d, tr, {unit->pos.x, unit->pos.z, hd, unit->GetTransporter() != nullptr}, elapsed * US::SCROLL_RATE / GAME_SPEED);
	if (tr.sent && tr.start[0] == start[0] && tr.start[1] == start[1] && tr.end[0] == end[0] && tr.end[1] == end[1]) return;
	const bool treads = d.mode == US::ScrollMode::Thread && d.treadMask != 0;   // 20-015: slot 4 mode, slot 5 the tread pieces
	const bool belts = d.mode == US::ScrollMode::Thread && d.pitch > 0;
	const float values[7] = {tr.start[0], tr.start[1], tr.end[0], tr.end[1], belts ? US::SCROLL_BELTS : (treads ? US::SCROLL_TREADS : US::SCROLL_ALL),
		static_cast<float>(treads || belts ? d.treadMask : 0u), static_cast<float>(d.leftMask)};
	KT1::DrawWrite::SetUnitUniforms(unit->id, 0, std::span(values, belts ? 7 : 6));
	tr.sent = true;
}

// Called in the same animation step as the pitch turn, including the last step back
// to rest. The two slides have no queued animations or independent clock.
void CKT1UnitScript::PitchUpdated(int piece, float angle) {
	const auto& rig = definition->crane;
	if (piece != rig.pivot) return;
	const float elevation = -Wrap(angle);
	const auto stroke = US::CraneBattery::Hydraulics(math::sin(elevation), math::cos(elevation),
		[](float v) { return math::sqrt(v); }, [](float y, float z) { return math::atan2(y, z); });
	for (const auto& arm : rig.arms) {
		auto* lift = pieces[arm.lift];
		lift->SetRotation(float3(stroke.rotation, 0, 0));
		lift->SetRotationNoInterpolation(false);
		for (const int slide : {arm.stage, arm.rod}) {
			auto* p = pieces[slide];
			p->SetPosition(p->original->offset + float3(0, stroke.y, stroke.z) * definition->scale);
			p->SetPositionNoInterpolation(false);
		}
	}
}

// DESIGN: both model manifests specify raised at rest in the mesh and opposite X turns to close.
// Read the accepted launch even when Tick sleeps. The saved rear pose is the only travel state.
void CKT1UnitScript::TacticalLids(bool spawn) {
	const Definition& d = *definition;
	const float closed = Rad(95.0f);   // DESIGN: Human R3 and Grey R2 model manifests, closed X angle
	const bool open = !spawn && !unit->beingBuilt && KT1::SiloApi::Launching(unit->id, d.holdS, unit->creationFrame);
	const float step = closed / std::max(1, KT1::Core::Rate::Steps(d.func.d.openS));
	const float current = pieces[d.tacticalRear]->GetRotation().x;
	const float angle = spawn ? closed : (open ? std::max(0.0f, current - step) : std::min(closed, current + step));
	for (const int index : {d.weapons.front().lid, d.tacticalRear}) {
		auto* p = pieces[index];
		float3 rotation = p->GetRotation();
		const float x = index == d.tacticalRear ? angle : -angle;
		if (rotation.x == x) continue;
		rotation.x = x;
		p->SetRotation(rotation);
		p->SetRotationNoInterpolation(spawn);
	}
}

// pm/aim.lua Tick, R7: a weapon that unpacks before it fires
void CKT1UnitScript::AimPose(int f) {
	constexpr float LID = 1.4f, LID_SPEED = 4;   // DESIGN: the lid's turn; the unpack and repack times are per weapon (ShotDef)
	State& s = *state;
	s.lockMotion = Waking();
	for (size_t i = 0; i < s.shots.size(); ++i) {
		const WeaponDef& w = definition->weapons[i];
		if (i < s.unit.W.size() && s.unit.W[i].charging && US::ChargeExpired(s.shots[i], f)) {
			s.unit.W[i].charging = false;
			s.shots[i].cstart = US::UNSET;
		}
		if (!w.shot.unpack) continue;
		float& deploy = s.shots[i].deploy;
		const bool want = f - s.unit.W[i].aimFrame < US::RepackFrames(w.shot.repackS, s.unit.dt, GAME_SPEED, i < unit->weapons.size() ? unit->weapons[i]->reaimTime : 0);
		deploy = US::DeployStep(deploy, want, s.unit.dt, w.shot.unpackS);
		const auto& rig = definition->crane;
		const bool clip = definition->roleClips.Has(UA::ClipPlayer::UNPACK);   // the model's own clip opens it: ClipFrame
		if (rig.Active() && clip) SetVisibility(rig.secondGlow, s.unit.W[i].charging);
		else if (rig.Active()) {
			const float angle = -deploy * US::CraneBattery::LID_OPEN;
			for (const int lid : {w.lid, rig.secondLid}) Turn(lid, 0, US::CraneBattery::LID_OPEN / std::max(w.shot.unpackS, s.unit.dt), angle);
			SetVisibility(rig.secondGlow, s.unit.W[i].charging);
		} else if (w.lid >= 0 && !clip && definition->tacticalRear < 0) Turn(w.lid, 0, LID_SPEED, -deploy * LID);
		// CO1: the unit is busy while a weapon unpacks, and from the loss of its target until it is packed
		if (i < unit->weapons.size() && deploy > 0 && (deploy < 1 || !unit->weapons[i]->HaveTarget()))
			unit->weapons[i]->Kt1HoldBusy(gs->frameNum + 2);
		if (w.unpackLocks && deploy > 0) s.lockMotion = true;   // 06-029: held from unpack start until fully repacked
	}
	if (definition->settles && KT1::SettleApi::Held(unit->id)) s.lockMotion = true;   // its body comes up first
	unit->kt1MotionLock = s.lockMotion;   // 06-029: the sim hold; the pose's rate 0 alone left the unit walking
}

bool CKT1UnitScript::AimIdle() const {
	const State& s = *state;
	if (!Pose::AimIdle(s.unit)) return false;
	for (size_t i = 0; i < s.shots.size(); ++i) if (definition->weapons[i].shot.unpack && s.shots[i].deploy != 0) return false;
	return true;
}

// the tail of anim.lua Loop: how long to sleep, in ms (the idle back-off, the first tick's stagger)
float CKT1UnitScript::NextSleep(int f) {
	// PLACEHOLDER: the idle thresholds and times of scripts/pm/anim.lua (no label there)
	constexpr float QUIET_MS = 1000, FULL_MS = 100, SLOW = 0.3f, TURN = 0.05f, LOW = 1, SPUN = 0.02f, LEVEL = 0.05f, IDLE_MS = 2000, IDLE_MAX_MS = 8000, PER_UNIT = 2;
	const Definition& d = *definition;
	State& s = *state;
	UA::UnitState& U = s.unit;
	float ms = U.quiet ? QUIET_MS : float(TickMs());
	const bool calm = math::fabs(U.vs) <= SLOW && math::fabs(U.turn) <= TURN && !US::TransformPending(U) && AimIdle() && !unit->beingBuilt;
	if (U.canIdle && ms > FULL_MS) {
		const bool work = !d.builder || (s.workState == UA::WK_IDLE && !s.building && FirstCommand(unit) == nullptr);
		const bool landed = !d.landedOnly || (U.tiltStill && U.land && U.agl <= LOW && U.liftSpin < SPUN && math::fabs(U.pitch) < LEVEL && math::fabs(U.roll) < LEVEL);
		U.idleTicks = (calm && !s.lockMotion && s.stage.pieces.empty() && work && landed) ? U.idleTicks + 1 : 0;
		if (U.idleTicks >= Config().idleTicks) {
			ms = std::min(IDLE_MAX_MS, std::max(IDLE_MS, PER_UNIT * UnitCount()));
			U.sleeping = true;
		}
	} else if (U.slowIdle && ms > FULL_MS && calm) {
		ms = std::max(ms, QUIET_MS);
	}
	if (U.first) {
		U.first = false;
		const int frames = static_cast<int>(math::floor(ms / FRAME_LEN));
		if (frames > 1) ms = std::max(1.0f, ms - (unit->id % frames) * FRAME_LEN);
	}
	return ms;
}

void CKT1UnitScript::AnimFinished(AnimType type, int piece, int axis) {
	if (!definition->hasRadar || state->dead || axis != 1 || Upgraded()) return;
	const UA::RadarSaved& r = state->radar;
	const bool waits = (type == AMove && r.s.wait == UA::DW_MOVE) || (type == ATurn && r.s.wait == UA::DW_TURN);
	if (waits && r.pieces[r.s.waitSlot] == piece) RadarAdvance(gs->GetLuaSimFrame(), false);
}

// named pieces: cargo on attach_point_NN, bay doors; a model without them keeps no doors
// port 13-067: cargo hangs on a piece, so it is drawn under the transport (the engine voids cargo given -1). A transport
// with internal storage (spc_carry_storage_slots) keeps -1: its cargo is inside. No attach point free or none in the
// model: the root piece 0 (DESIGN fallback until every transport model has attach_point_NN pieces).
int CKT1UnitScript::QueryTransport(const CUnit* rider) {
	if (unit->unitDef->customParams.find("spc_carry_storage_slots") != unit->unitDef->customParams.end()) return -1;
	if (definition->attachPoints.empty()) return 0;   // DESIGN: the root piece
	const KT1::Carry* carry = KT1::Carry::Find();
	const int size = carry != nullptr && rider != nullptr ? carry->SizeClass(rider->unitDef->id) : 0;
	// PARITY:faf-re unit/tasks/CUnitLoadUnits.cpp:404-435 a load's places are given heaviest first, before anyone rises: a rider that comes
	// up before one ahead of it leaves that one's place free
	std::vector<int> sizes;
	if (rider != nullptr)
		for (const int32_t id : KT1::PickupApi::PlacedBefore(unit->id, rider->id))
			if (const CUnit* u = unitHandler.GetUnit(id); u != nullptr)
				sizes.push_back(carry != nullptr ? carry->SizeClass(u->unitDef->id) : 0);
	sizes.push_back(size);
	int piece = FreeAttachPieces(sizes).back();
	if (piece < 0) piece = FreeAttachPieces(std::array{size}).front();   // DESIGN: those ahead would fill it; it is here now
	return std::max(0, piece);   // DESIGN: all taken, the root piece
}

// the attach piece each of these riders takes, one after the other, beside those aboard; -1: none left
std::vector<int> CKT1UnitScript::FreeAttachPieces(std::span<const int> sizes) {
	namespace NP = KT1::Core::UnitScript;
	std::vector<int> used, out;
	for (const auto& t : unit->transportedUnits) used.push_back(t.piece);
	NP::AttachSpots spots;
	const std::vector<int>* lists[3] = {&definition->attachPoints, &definition->attachMedium, &definition->attachLarge};
	for (int k = 0; k < 3; ++k)
		for (const int p : *lists[k]) {
			const float3 at = GetPiecePos(p);
			spots[k].push_back({p, at.x, at.y, at.z});
		}
	for (const int size : sizes) {
		out.push_back(NP::PickAttachPoint(spots, size, used));
		if (out.back() >= 0) used.push_back(out.back());
	}
	return out;
}

std::vector<float3> CKT1UnitScript::AttachPlaces(std::span<const int> sizes) {
	std::vector<float3> out(sizes.size(), ZeroVector);
	if (definition->attachPoints.empty() || unit->unitDef->customParams.contains("spc_carry_storage_slots")) return out;
	const std::vector<int> pieces = FreeAttachPieces(sizes);
	for (size_t i = 0; i < out.size(); ++i) if (pieces[i] >= 0) out[i] = GetPiecePos(pieces[i]);
	return out;
}

void CKT1UnitScript::BayDoors(bool open) {
	namespace NP = KT1::Core::UnitScript;
	const auto& bay = definition->bay;
	const float a = open ? bay.angle : 0.0f;
	state->layers.bay = open;
	if (definition->hasLayers && (definition->layers.Moves(UA::LayerClips::CARGO, bay.left) || definition->layers.Moves(UA::LayerClips::LAND, bay.left) || definition->layers.Moves(UA::LayerClips::OPEN, bay.left))) return;
	if (bay.left >= 0) Turn(bay.left, 2, NP::BAY_DOOR_SPEED, a);
	if (bay.right >= 0) Turn(bay.right, 2, NP::BAY_DOOR_SPEED, -a);
}

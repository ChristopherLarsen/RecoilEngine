/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the work, function, link, ram and radar looks and the death (scripts/pm/work.lua, link.lua, ram.lua,
// radar.lua, death.lua). The steps are Core/UnitAnim's; this reads the sim and moves the pieces.
#pragma GCC optimize("fp-contract=off")

#include "streflop_cond.h"
#include <algorithm>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Touches/TouchesState.h"
#include "Game/KT1/Core/UnitAnim/Death.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/Rules/CargoDeath/CargoDeathRule.h"
#include "Game/KT1/Rules/Carry/CarryRule.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Settle/SettleApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Game/KT1/Rules/Silo/SiloApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptSim.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Projectiles/PieceProjectile.h"
#include "Sim/Units/Scripts/UnitScriptEngine.h"
#include "Sim/Units/UnitDef.h"
#include "Game/KT1/Core/Common/Rate.h"

using namespace KT1::UnitScripts;
namespace US = KT1::Core::UnitScript;
namespace UA = KT1::Core::UnitAnim;

namespace {
constexpr int MS = 1000;                       // DESIGN: milliseconds per second
constexpr int FRAME_MS = MS / GAME_SPEED;      // the base framework's Sleep
constexpr int Y = 1;                           // DESIGN: the engine's y axis
static_assert(UA::Death::SHATTER == PF_Shatter && UA::Death::FALL == PF_Fall
	&& UA::Death::NO_TRAIL == PF_NoCEGTrail && UA::Death::NO_HEAT == PF_NoHeatCloud);

// the criteria effects are on unless the match turns them off (mod option crit_fx_off "1")
bool CriteriaOn() {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find("crit_fx_off");
	return it == options.end() || it->second != "1";
}
} // namespace

bool CKT1UnitScript::PartsRun() const {
	namespace M = UA::Misc;
	using KT1::Core::Toggles::Cap;
	const M::Parts kind = definition->parts;
	const auto switched = [&](Cap cap) { return !KT1::Toggles::Active() || KT1::Toggles::Working(unit->id, cap); };
	M::PartsFacts f;
	f.built = !unit->beingBuilt;
	f.activated = unit->activated;
	if (kind == M::Parts::Plain) f.operating = Operating(unit);
	else if (kind == M::Parts::Shield) f.shieldUp = ParamIs1(unit, "shield_up");
	else if (kind == M::Parts::Extractor) {
		f.switchedOn = switched(Cap::Production);
		f.upgrading = KT1::EcoFrameApi::Upgrading(unit->id);
	} else {
		f.switchedOn = switched(KT1::Toggles::Test(unit->id, Cap::Intel) ? Cap::Intel : Cap::Stealth);
		f.starved = IntelStarved(unit);
	}
	return M::PartsRun(kind, f, definition->partsStopInUpgrade);
}

// ---- pm/work.lua Tick
void CKT1UnitScript::WorkTick(int f) {
	const Definition& d = *definition;
	if (!state->stage.pieces.empty()) StageTick();
	if (d.hasWork) WorkBlock(f);
	if (d.hasMisc) MiscTick(f);
	const bool operating = d.needsOperating && PartsRun();
	if (d.hasFunc) FuncTick(operating);
	else if (d.shield >= 0) SetVisibility(d.shield, ParamIs1(unit, "shield_up"));
	if (d.hasShield) ShieldLook();
}

// ANM-004 v2 R5: pm/work.lua ShieldTick. The shield state stays in the Shields rule; the script takes this unit's new log events and
// the health share, and steps the look (the opacity, the flash count, the last impact mark) as the Lua did
void CKT1UnitScript::ShieldLook() {
	const Definition& d = *definition;
	UA::ShieldTrack& t = state->shield;
	std::vector<KT1::ShieldsApi::LookEvent> events;
	KT1::ShieldsApi::TakeLook(unit->id, events);
	for (const KT1::ShieldsApi::LookEvent& e : events) {
		if (e.kind == 1) UA::Shield::Hit(t, e.x, e.y, e.z, e.frame);
	}
	UA::ShieldLook look;
	look.idle = d.shieldIdle; look.life = d.shieldLife;
	UA::Shield::Step(t, ParamIs1(unit, "shield_up"), KT1::ShieldsApi::Fraction(unit->id), gs->frameNum, float(GAME_SPEED), look);
}

void CKT1UnitScript::StageTick() {
	std::vector<UA::StageCall> calls;
	UA::Stage::Update(state->stage.s, UA::Stage::Of(unit->beingBuilt, unit->buildProgress), state->stage.pieces, state->stage.groups, calls);
	for (const UA::StageCall& c : calls) SetVisibility(c.piece, c.show);
}

void CKT1UnitScript::FactoryArmsWork(float beat, bool sweeps) {
	const auto& arms = definition->factoryArms;
	const float sinBeat = math::sin(beat), cosTwice = math::cos(beat * 2.0f);   // DESIGN: the lift goes twice a sweep
	for (size_t i = 0; i < arms.size(); ++i) {
		const UA::FactoryArm::Pose pose = UA::FactoryArm::At(arms[i], i, sweeps, sinBeat, cosTwice);
		Turn(arms[i].yaw, Y, UA::FactoryArm::SPEED, pose.yaw);
		Turn(arms[i].pitch, arms[i].axis, UA::FactoryArm::SPEED, pose.pitch);
		if (arms[i].yaw != state->work.armYaw) continue;
		probe.workAim = true;
		probe.workYaw = pose.yaw; probe.workPitch = pose.pitch;
	}
}

// ANM-003: the work state, the arm, the product on the pad, the work cycle
// KT1 lint: allow function-size one ported block, the rule UnitAnim's WorkTick
void CKT1UnitScript::WorkBlock(int f) {
	State& s = *state;
	UA::WorkSaved& M = s.work;
	UA::WorkTrack& w = M.w;
	const CUnit* tgt; bool holding, keyNil, hasVal; float key, val;
	const CSolidObject* aim;
	WorkHeld(unit, tgt, aim, holding, keyNil, key, hasVal, val);
	const float bp = (holding && !hasVal) ? BuildPower(unit) : 1.0f;
	int st = UA::Work::Step(w, holding, keyNil, key, hasVal, val, bp, s.unit.t);
	if (M.kind == UA::WKD_NONE) st = UA::WK_IDLE;
	w.state = st;
	w.hasTarget = tgt != nullptr;
	w.target = tgt != nullptr ? tgt->id : 0;
	probe.workAim = false;
	s.workState = st;
	s.workTarget = tgt != nullptr ? tgt->id : -1;
	const float weaveRate = UA::Work::WeaveRate(definition->buildS, float(GAME_SPEED));
	const bool mayAim = ArmsMayAim();
	if (M.kind == UA::WKD_DOCK || !mayAim) {
		// the cranes: MiscTick; the model's own clip has the arms: ClipFrame
	} else if (!definition->factoryArms.empty()) {
		if (aim != nullptr && !Upgraded()) FactoryArmsWork(float(f) * weaveRate, st == UA::WK_ACTIVE);
		else if (aim == nullptr && w.armWas) {
			for (const UA::FactoryArm::Arm& arm : definition->factoryArms) {
				Turn(arm.yaw, Y, UA::FactoryArm::SPEED, 0);
				Turn(arm.pitch, arm.axis, UA::FactoryArm::SPEED, 0);
			}
		}
	} else if (M.armfix) {
		if (M.armYaw >= 0) {
			const float weave = st == UA::WK_ACTIVE ? Rad(UA::Work::WEAVE_DEG) * math::sin(float(f) * weaveRate) : 0.0f;
			Turn(M.armYaw, Y, UA::Work::ARM_FIX_SPEED, Rad(UA::Work::FIX_NEUTRAL_DEG) + weave);
		}
	} else if (M.armYaw >= 0 && aim != nullptr && st != UA::WK_IDLE) {
		const float3 o = unit->pos, m = aim->midPos;
		const float rel = Wrap(math::atan2(m.x - o.x, m.z - o.z) - s.unit.hd);
		const float hor = math::sqrt(math::pow(m.x - o.x, 2.0f) + math::pow(m.z - o.z, 2.0f));   // DESIGN: Lua's ^ 2 (pow)
		// a unit set to a work cycle but with no spinner piece sweeps the arm over the work instead
		const float weave = (M.wcyc && M.act < 0 && st == UA::WK_ACTIVE) ? Rad(UA::Work::TRACK_WEAVE_DEG) : 0.0f;
		const float beat = float(f) * weaveRate;
		const float pitch = -math::atan((m.y - (o.y + M.h * UA::Work::ARM_TOP)) / std::max(hor, 1.0f));
		probe.workAim = true;
		probe.workYaw = rel + ClipArmBase(M.armYaw, Y);
		probe.workPitch = pitch + ClipArmBase(M.arm, 0);
		// the product stands at the factory's centre, so its direction is no direction: stay near the rest pose, with room for the sweep
		constexpr float SWEEP = UA::Work::TRACK_WEAVE_DEG * UA::Work::ARM_PI / 180.0f;
		const auto& stops = definition->armLimits;
		const float yawTo = definition->hatchery ? UA::Work::SweepBase(rel, SWEEP, stops.yaw) : rel;
		const float pitchTo = definition->hatchery ? UA::Work::SweepBase(pitch, SWEEP * 0.5f, stops.pitch) : pitch;
		const auto pose = UA::Work::ArmPose(yawTo, pitchTo, weave * math::sin(beat), weave * 0.5f * math::cos(beat * 2.0f), definition->armLimits);
		AimArm(M.armYaw, Y, UA::Work::ARM_SPEED, pose.yaw);
		if (M.arm >= 0) AimArm(M.arm, 0, UA::Work::ARM_SPEED, pose.pitch);
		if (definition->secondArmYaw >= 0) {
			AimArm(definition->secondArmYaw, Y, UA::Work::ARM_SPEED, pose.secondYaw);
			AimArm(definition->secondArm, 0, UA::Work::ARM_SPEED, pose.secondPitch);
		}
		if (definition->thirdArmYaw >= 0) {
			AimArm(definition->thirdArmYaw, Y, UA::Work::ARM_SPEED, pose.yaw);
			AimArm(definition->thirdArm, 0, UA::Work::ARM_SPEED, pose.pitch);
		}
	} else if (M.armYaw >= 0 && w.armWas && aim == nullptr) {
		AimArm(M.armYaw, Y, UA::Work::ARM_REST_SPEED, 0);
		if (M.arm >= 0) AimArm(M.arm, 0, UA::Work::ARM_REST_SPEED, 0);
		if (definition->secondArmYaw >= 0) {
			AimArm(definition->secondArmYaw, Y, UA::Work::ARM_REST_SPEED, 0);
			AimArm(definition->secondArm, 0, UA::Work::ARM_REST_SPEED, 0);
		}
		if (definition->thirdArmYaw >= 0) {
			AimArm(definition->thirdArmYaw, Y, UA::Work::ARM_REST_SPEED, 0);
			AimArm(definition->thirdArm, 0, UA::Work::ARM_REST_SPEED, 0);
		}
	}
	w.armWas = aim != nullptr;
	if (M.kind == UA::WKD_PAD) {
		if (tgt != nullptr) {
			w.visible = tgt->buildProgress;
			w.hasProduct = true;
			w.product = tgt->id;
			w.hasRel = false;
			if (M.pspin) {
				w.prodYaw = LuaMod(w.prodYaw + Rad(UA::Work::PSPIN_DEG_S) * s.unit.dt, TAU);
				w.yawDeg = Deg(w.prodYaw);
				float3 angles;
				angles[CMatrix44f::ANGLE_P] = 0; angles[CMatrix44f::ANGLE_Y] = -w.prodYaw; angles[CMatrix44f::ANGLE_R] = 0;
				unitHandler.GetUnit(tgt->id)->SetDirVectorsEuler(angles);
			}
		} else if (w.hasProduct) {
			const CUnit* p = unitHandler.GetUnit(w.product);
			if (p != nullptr && !p->beingBuilt && M.prel) { w.hasRel = true; w.relT0 = float(f); w.visible = 1; }
			if (p != nullptr && !p->beingBuilt && definition->launches && p->unitDef->canfly) s.layers.leaving = p->id;
			w.hasProduct = false;
		}
		const auto rp = unit->modParams.find("anm_release");   // the frame the finished product is held on the pad (anm_hold.lua)
		const float* v = rp != unit->modParams.end() ? std::get_if<float>(&rp->second.value) : nullptr;
		if (M.prel && v != nullptr && (!w.hasLastRel || *v != w.lastRel)) { w.hasLastRel = true; w.lastRel = *v; w.hasRel = true; w.relT0 = *v; }
		if (M.prel && w.hasRel && definition->factoryArms.empty()) {   // those go home, off the product
			const bool hold = UA::Work::ReleaseActive(w, float(f), static_cast<float>(KT1::Core::Rate::Steps(KT1::Core::Touches::RELEASE_HOLD_S)));
			if (M.arm >= 0 && !w.hasProduct && mayAim && !ClipOwns(M.arm))
				Turn(M.arm, 0, UA::Work::RELEASE_ARM_SPEED, hold ? UA::Work::RELEASE_ARM : 0.0f);
		}
	}
	if (M.wcyc && M.act >= 0 && !ClipOwns(M.act)) {
		if (st == UA::WK_ACTIVE) Spin(M.act, Y, UA::Work::CycleSpeed(definition->buildS), UA::Work::WCYC_ACCEL);
		else StopSpin(M.act, Y, UA::Work::WCYC_STOP);
	}
}

// the T3 Arachnid land factory's third arm. Factories finish their product before the scripts run, so the fold starts in the same frame
void CKT1UnitScript::FoldArmFrame() {
	struct Maths {
		float Sin(float v) const { return math::sin(v); }
		float Cos(float v) const { return math::cos(v); }
		float Asin(float v) const { return math::asin(v); }
		float Atan2(float y, float x) const { return math::atan2(y, x); }
	};
	UA::FoldArm::Track& t = state->foldArm;
	const auto* factory = dynamic_cast<const CFactory*>(unit);
	const bool holding = factory != nullptr && factory->curBuild != nullptr;
	if (!holding && t.open <= 0.0f) return;
	UA::FoldArm::Step(t, holding, state->workState == UA::WK_ACTIVE, UA::Work::WeaveRate(definition->buildS, float(GAME_SPEED)), float(GAME_SPEED));
	for (int k = 0; k < UA::FoldArm::N_PIECE; ++k) {
		const UA::FoldArm::Angles a = UA::FoldArm::Pose(t, k, Maths{});
		auto* p = pieces[definition->foldArm[k]];
		p->SetRotation(float3(a.x, a.y, a.z));
		p->SetRotationNoInterpolation(false);
	}
}

// The Grey's land factories. An engineer's site keeps the model's rest pose; the finished factory raises its arms once and leaves them
// up between products, so none comes down on a unit that is still on its way out.
void CKT1UnitScript::RaisedArmFrame() {
	namespace RA = UA::RaisedArm;
	struct Maths {
		float Sin(float v) const { return math::sin(v); }
		float Cos(float v) const { return math::cos(v); }
		float Asin(float v) const { return math::asin(v); }
		float Atan2(float y, float x) const { return math::atan2(y, x); }
	};
	const Maths m;
	const Definition& d = *definition;
	RA::Track& t = state->foldArm;
	const bool up = !unit->beingBuilt && !Upgraded();
	if (!up && t.open <= 0.0f) return;   // the rest pose, or the Upgrade clip's
	RA::Step(t, up, state->workState == UA::WK_ACTIVE, UA::Work::WeaveRate(d.buildS, float(GAME_SPEED)), float(GAME_SPEED));
	const bool oneArm = d.raisedArms.size() == 1;
	const auto turn = [this](int piece, const RA::Angles& a) {
		pieces[piece]->SetRotation(float3(a.x, a.y, a.z));
		pieces[piece]->SetRotationNoInterpolation(false);
	};
	for (const auto& arm : d.raisedArms) {
		const float3& corner = pieces[arm[RA::YAW]]->original->offset;
		const float sideX = corner.x < 0.0f ? -1.0f : 1.0f, sideZ = corner.z < 0.0f ? -1.0f : 1.0f;   // DESIGN: the corner's signs
		for (int k = 0; k < RA::N_PIECE; ++k) turn(arm[k], RA::Pose(t, k, oneArm, sideX, sideZ, m));
		if (!oneArm || d.ramBody < 0 || d.ramRod < 0) continue;
		constexpr float HALF_ROOT = 0.70710678f;   // DESIGN: the corners lie on the diagonals
		const auto spot = [&](int piece) {
			const float3& o = pieces[piece]->original->offset;
			return RA::Spot{(o.x * sideX + o.z * sideZ) * HALF_ROOT, o.y};
		};
		const RA::Spot rod = spot(d.ramRod);
		const RA::Ram ram = RA::Cylinder(spot(d.ramBody), rod, spot(arm[RA::ARM3]), RA::Turn(t, RA::ARM3, oneArm, sideX, sideZ, m), m);
		const RA::Angles along = RA::Hinge(ram.turn, sideX, sideZ, m);
		turn(d.ramBody, along);
		turn(d.ramRod, along);
		const float out = (ram.rod.out - rod.out) * HALF_ROOT;
		pieces[d.ramRod]->SetPosition(pieces[d.ramRod]->original->offset + float3(out * sideX, ram.rod.up - rod.up, out * sideZ));
		pieces[d.ramRod]->SetPositionNoInterpolation(false);
	}
}

void CKT1UnitScript::RestRaisedArms() {
	for (const auto& arm : definition->raisedArms)
		for (const int piece : arm) pieces[piece]->SetRotation(ZeroVector);
}

// the dock's busy slots as bits (slot k: bit k - 1)
uint32_t CKT1UnitScript::DockBusy() const {
	const KT1::Carry* carry = KT1::Carry::Find();
	if (carry == nullptr) return 0;
	const auto it = carry->state.occupants.find(unit->id);
	if (it == carry->state.occupants.end()) return 0;
	uint32_t bits = 0;
	for (const int32_t a : it->second) {
		const auto slot = carry->state.slotOf.find(a);
		if (slot != carry->state.slotOf.end() && slot->second >= 1 && slot->second <= UA::Misc::N_CRANE) bits |= 1u << (slot->second - 1);
	}
	return bits;
}

// the upgrade, the sensor, the spinners and the dock cranes
void CKT1UnitScript::MiscTick(int f) {
	const Definition& d = *definition;
	State& s = *state;
	std::vector<UA::MiscCall> calls;
	if (d.dock) {
		const UA::Misc::CraneRad cr{Rad(UA::Misc::CRANE_OUT_DEG), Rad(UA::Misc::CRANE_WEAVE_DEG), Rad(UA::Misc::CRANE_DROOP_DEG),
			Rad(UA::Misc::CRANE_YAW_SPEED_DEG), Rad(UA::Misc::CRANE_ARM_SPEED_DEG)};
		constexpr int WEAVE_S = 6;   // DESIGN: work.lua, a 6 s weave
		UA::Misc::Cranes(d.craneYaw, d.craneArm, DockBusy(), math::sin(float(f) * 2 * PI / (WEAVE_S * GAME_SPEED)), cr, calls, d.craneWays.empty() ? nullptr : d.craneWays.data());   // DESIGN: a full turn
	}
	if (d.upgrade && !d.layers.Has(UA::LayerClips::UPGRADE)) {   // the model's own clip moves that piece itself. ANM-003 R6: the change's completion matches the upgrade's progress
		UA::Misc::Upgrade(d.upgradePiece, StructureUpgrade(unit), s.unit.h, calls);
	}
	if (d.sensor) {
		constexpr float SWEEP_DEG = 55, SWEEP_RATE = 1.5f, SPIN_DPS = 60;   // PARITY: work.lua
		UA::Misc::Sensor(d.sensorPiece, d.sensorSpin, PartsRun(), Rad(SPIN_DPS), Rad(SWEEP_DEG) * math::sin(s.unit.t * SWEEP_RATE), calls);
	}
	// a structure's or shield generator's; any other mobile unit's spinners stop only with the unit, as before
	const bool spin = d.settles ? KT1::SettleApi::Settled(unit->id) : unit->unitDef->IsImmobileUnit() || d.parts != UA::Misc::Parts::Plain ? PartsRun() : !unit->beingBuilt && unit->activated;
	if (d.spinners) UA::Misc::Spinners(s.spinState, spin, d.spinPieces, d.spinAxes, d.spinRads, calls);
	for (const UA::MiscCall& c : calls) {
		switch (c.op) {
			case UA::MSC_MOVE: Move(c.piece, c.axis, c.speed, c.dest); break;
			case UA::MSC_TURN: Turn(c.piece, c.axis, c.speed, c.dest); break;
			case UA::MSC_SPIN: Spin(c.piece, c.axis, c.dest, c.speed); break;
			case UA::MSC_STOP_SPIN: StopSpin(c.piece, c.axis, c.speed); break;
		}
	}
}

namespace {
// Allow round-off at the first slot. Stop an unrequested bar distinctly short
// of it even when the fraction is just one float below a count threshold.
constexpr float GAUGE_EPS = 0.00001f, GAUGE_HIDDEN = 0.0001f;
}

// The top bar records the last positive request. An arriving lower bar must
// have both its current pose and its destination on the panel. Never resample
// storage here or revive a slot already dismissed by a downward reversal.
void CKT1UnitScript::GaugeFrame() {
	const auto& bars = definition->gaugeBars;
	if (!pieces[bars.back()]->GetScriptVisible()) return;
	const float bottom = pieces[bars.front()]->original->offset.y - GAUGE_EPS;
	for (int i = static_cast<int>(bars.size()) - 2; i >= 0; --i) {
		const int piece = bars[i];
		const auto* p = pieces[piece];
		if (p->GetScriptVisible()) continue;
		if (p->GetPosition().y < bottom) break;
		const auto move = FindAnim(AMove, piece, Y);
		if (move != anims.end() && move->dest < bottom) break;
		SetVisibility(piece, true);
	}
}

// 21-025: a structure's lamp blinks; a storage's stays lit for as long a share of the blink as the team's store is full
void CKT1UnitScript::Blink(UA::FuncIn& in) {
	const int PERIOD = KT1::Core::Rate::Every(1.5);       // DESIGN: seconds a blink
	constexpr float LIT = 0.7f, LEAST = 0.1f;        // DESIGN: lit share; an empty storage still winks
	constexpr float STORE = 100.0f;                  // DESIGN: a structure holding this much and building nothing is a storage
	const int phase = (gs->frameNum + unit->id) % PERIOD;
	in.blinkAt = static_cast<float>(phase) / PERIOD;
	in.blinkLit = LIT;
	const UnitDef* def = unit->unitDef;
	if (!def->IsImmobileUnit() || def->buildSpeed > 0.0f) return;
	const CTeam* team = teamHandler.Team(unit->team);
	const bool material = def->storage.metal >= STORE;
	if (!material && def->storage.energy < STORE) return;
	const float capacity = material ? team->resStorage.metal : team->resStorage.energy;
	const float stored = material ? team->res.metal : team->res.energy;
	if (capacity > 0.0f) {
		in.blinkLit = std::clamp(stored / capacity, LEAST, 1.0f);
		// Only catch a missed sample. Piece visibility must never change hit or selection volumes.
		if (in.blinkAt >= in.blinkLit && !unit->collisionVolume.DefaultToPieceTree() && !unit->selectionVolume.DefaultToPieceTree())
			UA::Function::CatchStorageWink(in, phase, KT1::Core::Rate::Steps(in.dt), PERIOD);
	}

	const int count = static_cast<int>(definition->gaugeBars.size());
	if (count == 0) return;
	const float span = definition->gaugeSpan;
	const auto gauge = UA::Function::StorageGauge(count, span, in.built ? stored : 0.0f, capacity);
	constexpr float TRAVEL_S = 0.3f;   // DESIGN: time for a full sweep
	if (definition->tiltedGauge) {
		const auto& bars = definition->gaugeBars;
		const auto& lo = pieces[bars.front()]->original->offset;
		const auto travel = pieces[bars.back()]->original->offset - lo;
		constexpr int X = 0, Z = 2;
		for (int i = 0; i < count; ++i) {
			const int piece = bars[i];
			const auto* p = pieces[piece];
			const bool wanted = i >= count - gauge.visible;
			SetVisibility(piece, wanted && p->GetPosition().y >= lo.y - GAUGE_EPS);
			float dy = gauge.offset;
			if (!wanted && i < count - 1)
				dy = std::min(dy, lo.y - p->original->offset.y - GAUGE_HIDDEN);
			const float phase = dy / span;
			Move(piece, X, math::fabs(travel.x) / TRAVEL_S, phase * travel.x);
			Move(piece, Y, span / TRAVEL_S, dy);
			Move(piece, Z, math::fabs(travel.z) / TRAVEL_S, phase * travel.z);
		}
		return;
	}
	for (int i = 0; i < count; ++i) {
		const int piece = definition->gaugeBars[i];
		SetVisibility(piece, i >= count - gauge.visible);
		if (span > 0.0f) Move(piece, Y, span / TRAVEL_S, gauge.offset);
	}
}

// ANM-004: door, activation, deploy, lights, cargo door, landing gear; the shield between the two parts
void CKT1UnitScript::FuncTick(bool operating) {
	const int AIMED = KT1::Core::Rate::Steps(1.5);   // PARITY: work.lua FunctionDoor, seconds an aim keeps the door open
	const Definition& d = *definition;
	State& s = *state;
	const UA::FuncSpec& spec = s.func.d;
	UA::FuncIn in;
	in.dt = s.unit.dt;
	in.built = !unit->beingBuilt;
	in.operating = operating;
	in.agl = s.unit.agl;
	if (spec.lights) Blink(in);
	if (spec.open == UA::FN_OPEN_FUNCTION) {
		in.workActive = s.workState == UA::WK_ACTIVE;
		in.fnParam = ParamIs1(unit, "anm_function") || (d.launchDoor && KT1::SiloApi::Launching(unit->id, d.holdS));
		in.aimed = std::any_of(s.unit.W.begin(), s.unit.W.end(), [&](const UA::Weapon& w) { return s.unit.lastFrame - w.aimFrame < AIMED; });
	}
	if (spec.depl) in.deployed = ParamIs1(unit, "anm_deployed");
	if (spec.carrier) {
		const Command* c = FirstCommand(unit);
		const int id = c != nullptr ? c->GetID() : 0;
		// the pickup order stands for a load order of one unit until that unit is in reach (Rules/Pickup)
		in.cargoOp = id == CMD_LOAD_UNITS || id == KT1::Core::Orders::CUSTOM_PICKUP || id == CMD_UNLOAD_UNITS || id == CMD_UNLOAD_UNIT || ParamIs1(unit, "anm_cargo_op");
		// Air pickups call BeginTransport at attachment, without a closing TransportPickup.
		// Follow the operation for both halves, including a cancelled order.
		BayDoors(in.cargoOp);
	}
	if (spec.cpose) in.carried = unit->GetTransporter() != nullptr;
	std::vector<UA::FuncCall> calls;
	UA::Function::BeforeShield(s.func.s, spec, in, calls);
	ApplyFunc(calls);
	if (d.shield >= 0) SetVisibility(d.shield, ParamIs1(unit, "shield_up"));
	calls.clear();
	UA::Function::AfterShield(s.func.s, spec, in, calls);
	ApplyFunc(calls);
	if (d.gearParts.empty()) return;
	const bool down = s.func.s.gearDown != 0;
	for (const auto& part : d.gearParts)
		if (!ClipOwns(part.piece)) Turn(part.piece, part.axis, UA::Function::TURN_SPEED, down ? part.down : part.up);
	// the model rises on its legs; the unit itself stays where the flight put it
	if (d.gearLift > 0 && d.base >= 0) Move(d.base, 1, d.gearLift * UA::Function::TURN_SPEED / UA::Function::GEAR_TURN, down ? d.gearLift : 0.0f);
}

void CKT1UnitScript::ApplyFunc(const std::vector<UA::FuncCall>& calls) {
	for (const UA::FuncCall& c : calls) {
		const int p = state->func.pieces[c.piece];
		if (p < 0 || ClipOwns(p)) continue;   // a piece the model does not have, or its own clip moves
		if (definition->vtol.Active() && (c.piece == UA::FP_GEAR1 || c.piece == UA::FP_GEAR2)) {
			// DESIGN: nested landing shoes. Lift only the model so the extended
			// pads rest on the original plane. Leave the flight controller alone.
			const auto pose = US::RocketVtol::Gear(state->func.s.gearDown != 0);
			Move(p, 1, US::RocketVtol::GEAR_RATE * definition->scale, pose.shoe * definition->scale);
			if (c.piece == UA::FP_GEAR1) Move(definition->base, 1, US::RocketVtol::GEAR_RATE * definition->scale, pose.body * definition->scale);
			continue;
		}
		switch (c.op) {
			case UA::FUNC_MOVE: Move(p, c.axis, c.speed, c.dest); break;
			case UA::FUNC_TURN: Turn(p, c.axis, c.speed, c.dest); break;
			case UA::FUNC_SHOW: SetVisibility(p, true); break;
			case UA::FUNC_HIDE: SetVisibility(p, false); break;
		}
	}
}

// ---- pm/link.lua: a plug to each finished neighbour of the same kind
void CKT1UnitScript::LinkTick() {
	State& s = *state;
	const float hd = s.unit.hd;
	constexpr float HALF = 0.5f;   // DESIGN: rounds to the nearest; structures turn in quarter steps
	const int c = static_cast<int>(math::floor(math::cos(hd) + HALF)), sn = static_cast<int>(math::floor(math::sin(hd) + HALF));
	bool want[UA::N_LINK_SIDE];
	for (int k = 0; k < UA::N_LINK_SIDE; ++k) {
		float wx = 0, wz = 0;
		UA::Link::Offset(k, c, sn, s.link.cell, wx, wz);
		want[k] = !unit->beingBuilt && LinkNeighbour(unit, unit->pos.x + wx, unit->pos.z + wz, UA::Link::Radius(s.link.cell));
	}
	std::vector<UA::LinkCall> calls;
	UA::Link::Tick(s.link.s, want, calls);
	const float scale = definition->scale;
	for (const UA::LinkCall& lc : calls) {
		const int p = s.link.pieces[lc.piece];
		if (p < 0) continue;
		switch (lc.op) {
			case UA::LK_MOVE_NOW: MoveNow(p, lc.axis, lc.dest * scale); break;
			case UA::LK_MOVE: Move(p, lc.axis, lc.speed * scale, lc.dest * scale); break;
			case UA::LK_SHOW: SetVisibility(p, true); break;
			case UA::LK_HIDE: SetVisibility(p, false); break;
		}
	}
}

// ---- pm/ram.lua: the extractor's ram
void CKT1UnitScript::RamStart(int f) {
	std::vector<UA::RamCall> calls;
	UA::Ram::Start(state->ram.s, f, unit->beingBuilt, FRAME_MS, calls);
	RamIssue(calls, f);
}
void CKT1UnitScript::RamFrame(int f) {
	if (unit->isDead || f < state->ram.s.wakeAt) return;
	std::vector<UA::RamCall> calls;
	UA::Ram::Step(state->ram.s, f, !PartsRun(), FRAME_MS, calls);   // PARITY: UEB1103_script.lua OnProductionPaused, it stops while off
	RamIssue(calls, f);
}
void CKT1UnitScript::RamIssue(const std::vector<UA::RamCall>& calls, int f) {
	const float scale = definition->scale;
	for (const UA::RamCall& c : calls) {
		if (c.op == UA::RO_IMPACT) {
			LuaRulesParams::Param& rp = unit->modParams["ram_impact_frame"];
			rp.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;
			rp.value.emplace<float>(float(f));
			KT1::SimHookCalls::RamImpact({unit->id, f, unit->pos.x, unit->pos.y, unit->pos.z}, KT1::Fakes::Is(unit));
			continue;
		}
		const int p = state->ram.pieces[c.piece];
		if (p < 0) continue;
		switch (c.op) {
			case UA::RO_SHOW: SetVisibility(p, true); break;
			case UA::RO_HIDE: SetVisibility(p, false); break;
			case UA::RO_MOVE_NOW: MoveNow(p, Y, c.dest * scale); break;
			case UA::RO_MOVE: Move(p, Y, c.speed * scale, c.dest * scale); break;
			default: break;
		}
	}
}

// ---- pm/radar.lua: deploy, sweep, stow
void CKT1UnitScript::RadarStart(int f) {
	std::vector<UA::RadarCall> calls;
	UA::Radar::Start(state->radar.s, f, PartsRun(), FRAME_MS, calls);
	RadarIssue(calls);
	RadarAdvance(f, true);
}
void CKT1UnitScript::RadarFrame(int f) {
	UA::RadarState& r = state->radar.s;
	if (unit->isDead || r.wait != UA::DW_SLEEP || f < r.wakeAt) return;
	std::vector<UA::RadarCall> calls;
	UA::Radar::StepSleep(r, f, PartsRun(), FRAME_MS, calls);
	RadarIssue(calls);
	RadarAdvance(f, true);
}
// WaitForMove and WaitForTurn: a piece that is already there goes on at once. issued: the last step's calls were just made
void CKT1UnitScript::RadarAdvance(int f, bool issued) {
	constexpr int MOST = 64;   // DESIGN: more steps than one cycle has, against a wait that never blocks
	UA::RadarState& r = state->radar.s;
	for (int i = 0; i < MOST && r.wait != UA::DW_SLEEP; ++i) {
		if (issued && NeedsWait(r.wait == UA::DW_MOVE ? AMove : ATurn, state->radar.pieces[r.waitSlot], Y)) return;
		std::vector<UA::RadarCall> calls;
		UA::Radar::StepAnim(r, f, PartsRun(), true, FRAME_MS, calls);
		RadarIssue(calls);
		issued = true;
	}
}
void CKT1UnitScript::RadarIssue(const std::vector<UA::RadarCall>& calls) {
	for (const UA::RadarCall& c : calls) {
		const int p = state->radar.pieces[c.slot];
		switch (c.op) {
			case UA::DO_MOVE: Move(p, c.axis, c.speed * definition->scale, c.a * definition->scale); break;
			case UA::DO_TURN_NOW: TurnNow(p, c.axis, c.a); break;
			case UA::DO_TURN: Turn(p, c.axis, c.speed, c.a); break;
			case UA::DO_SPIN: Spin(p, c.axis, c.a, 0); break;
			case UA::DO_STOP_SPIN: StopSpin(p, c.axis, 0); break;
		}
	}
}

// ---- pm/death.lua and m3_unit.lua Killed
bool CKT1UnitScript::SilentCargo() const {   // ORD-014 v3 R2: its death sequence starts at the crash
	const KT1::CargoDeath* rule = KT1::CargoDeath::Find();
	if (rule == nullptr) return false;
	const auto it = rule->state.fate.find(unit->id);
	return it != rule->state.fate.end() && (it->second.kind == KT1::Core::CargoDeath::HOLD || it->second.kind == KT1::Core::CargoDeath::REMOVE);
}

// CMB-008 R5: the unit is removed this long after the killing hit; a fixture's own delay comes first
float CKT1UnitScript::DeathDelay() const {
	constexpr float DEFAULT_S = 0.2f;   // PARITY: death.lua, with no combat values
	if (definition->ownDeathDelay >= 0) return definition->ownDeathDelay;
	if (!KT1::Damage::Active()) return DEFAULT_S;
	const float all = KT1::Damage::DeathDelaySeconds();
	return all >= 0 ? all : KT1::Damage::LandDeathToWreckSeconds();
}

void CKT1UnitScript::Killed() {
	State& s = *state;
	const Definition& d = *definition;
	const int f = gs->GetLuaSimFrame();
	s.aims.clear();
	s.dead = true;
	ClearDeathPose(unit->id);
	if (d.shield >= 0) SetVisibility(d.shield, false);   // PARITY: XSB4202_script.lua and XSB4301_script.lua OnKilled, the shield's light goes at the kill
	if (d.animated && SilentCargo()) { unit->KilledScriptFinished(0); return; }
	const bool overWater = KT1::Wrecks::DiesOverWater(*unit);
	// (02-077 #2) PARITY: Unit.lua StartSinking, a mobile unit over water with no death animation still sinks, 4 s * clamp(scale, 2, 7)
	const bool sinks = !d.animated && overWater && !unit->unitDef->IsImmobileUnit();
	namespace WT = KT1::Core::Wrecks::Timing;
	const auto played = PlayedDeath(f);   // the wreck book has drawn the same
	UA::DeathClip::Facts facts{.naval = d.naval, .clip = played.clip};
	facts.overWater = overWater;
	facts.airborne = unit->IsCrashing() || (unit->unitDef->canfly && unit->IsInAir() && !unit->IsInWater());   // as the wreck book asks (WrecksWorld.cpp)
	facts.built = unit->beingBuilt ? unit->buildProgress : 1.0f;
	facts.minBuilt = d.deathMinBuilt;
	const bool whole = UA::DeathClip::Whole(facts);   // a site plays no animation, so nothing waits for one
	const float animS = whole ? played.seconds : 0.0f, landS = whole ? d.deathLandS : 0.0f;
	// death-motion: a scriptless structure with a death animation length stays until its wreck (built-in collapse or sink)
	const bool holdsStructure = WT::HoldsStructure(d.animated, unit->unitDef->IsImmobileUnit(), animS);
	if (!d.animated && d.kind != Base::Combat && !sinks && !holdsStructure) { unit->KilledScriptFinished(0); return; }
	const int32_t cls = UA::Death::ClassNow(d.deathClass, overWater, !unit->unitDef->IsImmobileUnit());
	// PARITY: Unit.lua ShallSink leaves structures out: one over water keeps its class's own play
	const bool sinksOverWater = !unit->unitDef->IsImmobileUnit() && (sinks || (d.animated && overWater && cls == UA::DC_SINK));
	const float delay = (d.animated && !sinksOverWater) ? UA::Death::Duration(cls, overWater, DeathDelay(), state->unit.h) : DeathDelay();
	float wait = delay;
	// death-wreck-timing: the hull is held until its wreck is due: on land after the death animation, over water when the sinking
	// hull reaches the sea floor. The wreck book has just drawn that time (UnitDestroyed comes before Killed); a unit that leaves
	// no wreck sinks by the same rule with draws of its own.
	int wreckDue = -1;
	float seaS = 0, depth = 0;   // depth: map units
	if (sinksOverWater) {
		wreckDue = KT1::Wrecks::DueOf(unit->id);
		depth = WT::SinkDepth(unit->pos.y, CGround::GetHeightReal(unit->pos.x, unit->pos.z));
		if (wreckDue > f) seaS = static_cast<float>(wreckDue - f) / GAME_SPEED;
		else if ((d.ship || d.naval) && animS > 0) seaS = WT::ClipSeconds(animS, KT1::Core::Wrecks::DeathVariants::Touch(d.floorTouch, played), depth);
		else {
			const float blast = gsRNG.NextFloat();
			const float accel = gsRNG.NextFloat();
			seaS = WT::SinkSeconds(WT::SinkScale(unit->unitDef->xsize, unit->unitDef->zsize), depth, blast, accel);
		}
	}
	const float3& size = unit->unitDef->collisionVolume.GetScales();   // the def's, as the wreck book reads it (WrecksDefs.cpp)
	const bool blastsAfter = WT::BlastsAfterAnim(unit->unitDef->IsImmobileUnit(), size.x, size.z);
	const float hold = WT::HullSeconds(sinksOverWater, wait, seaS,
		WT::BuildingSeconds(WT::LandAnimSeconds(animS, d.naval, landS, facts.airborne), blastsAfter));
	facts.sinks = sinksOverWater;
	const bool clip = PlayDeathClip(facts, depth * WT::ELMOS_PER_MU);   // the model's own; else the built-in motion
	probe.deathT0 = f;
	probe.deathDelay = delay;
	if (clip && !d.deathDraws.empty()) probe.deathVariant = played.clip - 1;   // 0, as the built-in motion counts its own
	if (d.animated) {
		constexpr float LEAST_S = 0.05f;   // DESIGN: death.lua, R1 (all channels stop)
		// death-motion: the built-in motion is stretched over the hold, not played in the delay and then frozen
		const float played = std::max(WT::MotionSeconds(delay, hold), LEAST_S);
		probe.deathDelay = played;
		if (!clip) DeathPlay(played);
		wait = std::max(hold, d.kind != Base::Combat ? played : hold);   // R4: the sequence fills the delay
	} else if (sinks) {
		// Created registers only animated and combat scripts. A plain builder
		// otherwise never wakes up to finish the pending underwater death.
		if (d.kind != Base::Combat) unitScriptEngine->AddNativeInstance(this);
		wait = hold;
		if (d.floats || unit->unitDef->canfly) {
			probe.deathDelay = wait;
			if (!clip) DeathPlay(wait);
		}
	} else if (holdsStructure) {
		if (d.kind != Base::Combat) unitScriptEngine->AddNativeInstance(this);
		wait = WT::MotionSeconds(delay, WT::BuildingSeconds(animS, blastsAfter));
		probe.deathDelay = wait;
		if (!clip) DeathPlay(wait, overWater ? UA::DC_SINK : UA::DC_COLLAPSE);
	} else {
		wait = hold;
	}
	s.deathFrame = wreckDue > f ? wreckDue : f + WT::Steps(wait, GAME_SPEED);   // the hull goes as its wreck comes
	s.fall.seconds = static_cast<float>(s.deathFrame - f) / GAME_SPEED;
}

void CKT1UnitScript::DeathPlay(float delay, int32_t clsOverride) {
	const Definition& d = *definition;
	UA::DeathIn in;
	const float ground = CGround::GetHeightReal(unit->pos.x, unit->pos.z);
	const bool overWater = KT1::Wrecks::DiesOverWater(*unit);
	in.cls = clsOverride >= 0 ? clsOverride : UA::Death::ClassNow(d.deathClass, overWater, !unit->unitDef->IsImmobileUnit());   // (recheck 02-082 #2)
	const bool plane = unit->unitDef->canfly && in.cls == UA::DC_SINK;
	if (plane) in.down = UA::Death::ModelDown(unit->rightdir.y, unit->updir.y, unit->frontdir.y);   // it lies as it fell
	if (in.cls == UA::DC_SINK && overWater) in.depth = std::max(0.0f, unit->pos.y - ground);   // (recheck 02-082 #1) to the sea floor
	in.variant = d.deathVariants > 0 ? std::min(static_cast<int>(gsRNG.NextFloat() * d.deathVariants), d.deathVariants - 1) : 0;   // math.random's draw
	in.delay = delay;
	in.base = plane ? RootIndex() : d.base;   // no parent piece may turn its way down
	if ((in.cls == UA::DC_SINK || clsOverride >= 0) && in.base < 0 && rootPiece != nullptr) {   // death-motion: a scriptless structure moves its root
		const auto root = std::find(pieces.begin(), pieces.end(), rootPiece);
		if (root != pieces.end()) in.base = static_cast<int>(root - pieces.begin());
	}
	probe.deathVariant = d.deathVariants > 0 ? in.variant : -1;
	probe.deathPlayed = true;
	in.h = state->unit.h;
	in.attachedFlag = PF_AttachedPose;
	for (int p = 0; p < static_cast<int>(pieces.size()); ++p) in.pieces.push_back(p);
	// The unit falls whole. What flies off it is loose wreckage (Draw/FxBuild/Chunks.h), as the original throws only its
	// debris projectiles (lua/defaultexplosions.lua, lines 328-381).
	in.crit = CriteriaOn();
	in.shatterFlags = UA::Death::SHATTER_FLAGS;
	in.throwFlags = UA::Death::THROW_FLAGS;
	// the pose the death ends in, for the wreck
	const float sign = in.variant % 2 == 0 ? 1.0f : -1.0f;   // even variants turn +, odd -; DESIGN: even and odd
	const bool aboutZ = in.variant >= UA::Death::Z_VARIANT;
	if (in.cls == UA::DC_TOPPLE) SetDeathPose(unit->id, aboutZ ? 0.0f : sign * UA::Death::TOPPLE, aboutZ ? sign * UA::Death::TOPPLE : 0.0f);
	else if (in.cls == UA::DC_COLLAPSE) SetDeathPose(unit->id, 0, sign * UA::Death::COLLAPSE_TILT);
	else if (in.cls == UA::DC_SINK && !plane) SetDeathPose(unit->id, 0, sign * UA::Death::SINK_TILT);
	std::vector<UA::DeathCall> calls;
	UA::Death::Play(in, calls);
	for (const UA::DeathCall& c : calls) {
		switch (c.op) {
			case UA::DTH_STOP_SPIN: StopSpin(c.piece, c.axis, c.speed); break;
			case UA::DTH_EXPLODE: Explode(c.piece, c.flags); break;
			case UA::DTH_HIDE: SetVisibility(c.piece, false); break;
			case UA::DTH_TURN: if (c.speed == 0.0f) TurnNow(c.piece, c.axis, c.dest); else Turn(c.piece, c.axis, c.speed, c.dest); break;
			case UA::DTH_MOVE: if (c.speed == 0.0f) MoveNow(c.piece, c.axis, c.dest); else Move(c.piece, c.axis, c.speed, c.dest); break;
		}
	}
}

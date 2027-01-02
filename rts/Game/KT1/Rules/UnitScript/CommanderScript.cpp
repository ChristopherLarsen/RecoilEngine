/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Sim/Units/Scripts/NullUnitScript.h"
#include "Game/KT1/Rules/UnitScript/CommanderScript.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Rules/UnitScript/CommanderAim.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptApi.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptSim.h"
#include "Lua/LuaParser.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Scripts/CobDefines.h"
#include "Sim/Units/Scripts/UnitScriptEngine.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Exceptions.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"
#include "System/creg/ISerializer.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace Ara = KT1::Core::UnitAnim::AraCommander;
namespace US = KT1::UnitScripts;

namespace {
constexpr char HUMAN[] = "scripts/hum_cmd_01.lua", GREY[] = "scripts/cantor_cmd_y.lua";
constexpr int X = 0, Y = 1, Z = 2;   // DESIGN: the engine's axes
constexpr float REARM_GAP_S = 1.0f;                                   // DESIGN: both scripts, seconds (30 frames in the Lua)
constexpr float LIMIT_SLACK = 1e-6f;                            // DESIGN: both scripts, the aim limits' slack
// DESIGN: hum_cmd_01.lua art tuning
constexpr float HUMAN_PITCH = 45 * Ara::RADIANS, CYCLE_DIST = 12.7f, BLEND = 8, HUMAN_RECOIL = 1.5f, HUMAN_RETURN = 4;
// DESIGN: cantor_cmd_y.lua art tuning (elmos, seconds)
constexpr float GREY_PITCH = 30 * Ara::RADIANS, PANEL = 2.4f, GUN = 4.2f, T_PANEL = 0.30f, T_GUN = 0.45f, TOTAL = T_PANEL + T_GUN;   // KT1 lint: allow frame-literal 30 is degrees
constexpr float GREY_RECOIL = 0.5f, GREY_RECOIL_T = 0.2f;   // DESIGN: art tuning
constexpr int CLOSE_AFTER = 90, CLOSER_MS = 500;                // DESIGN: frames without an aim (3000 * 30 / 1000); how often the closer looks
constexpr int SPECIAL = 2;                                      // DESIGN: the special shot's recoil is twice the gun's

float FiniteField(const LuaTable& table, const char* key) {
	const float v = table.GetFloat(key, std::numeric_limits<float>::quiet_NaN());
	if (!std::isfinite(v)) throw content_error(std::string("commander config: invalid ") + key);
	return v;
}
} // namespace

CR_BIND_DERIVED(CKT1CommanderScript, CNullUnitScript, (nullptr))
CR_REG_METADATA(CKT1CommanderScript, (
	CR_IGNORED(definition), CR_IGNORED(charge),
	CR_MEMBER(aimWait), CR_MEMBER(aimYaw), CR_MEMBER(aimPitch), CR_MEMBER(moving), CR_MEMBER(building), CR_MEMBER(started), CR_MEMBER(openState), CR_MEMBER(gun),
	CR_MEMBER(phase), CR_MEMBER(weight), CR_MEMBER(open), CR_IGNORED(clipGait),
	CR_MEMBER(poseFrame), CR_MEMBER(deathFrame), CR_MEMBER(lastAim), CR_MEMBER(stepFrame), CR_MEMBER(closeFrame),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(RestoreModel),
	CR_PREALLOC(GetUnit)
))

CKT1CommanderScript::CKT1CommanderScript(CUnit* unit) : CNullUnitScript(unit) {
	if (unit == nullptr) return;
	definition = &DefinitionFor(*unit->unitDef);
	Bind();   // the weapon loader calls AimFromWeapon before Create
}

CKT1CommanderScript::~CKT1CommanderScript() {
	if (unitScriptEngine != nullptr) unitScriptEngine->RemoveNativeInstance(this);
}

void CKT1CommanderScript::Serialize(creg::ISerializer* s) {
	s->SerializeInt(&charge.armedAt, sizeof(charge.armedAt));
	s->SerializeInt(&charge.lastAim, sizeof(charge.lastAim));
	for (float* f : {&clipGait.walkPhase, &clipGait.turnPhase, &clipGait.walkWeight, &clipGait.turnWeight}) s->Serialize(f, sizeof(*f));
	s->SerializeInt(&clipGait.lastHeading, sizeof(clipGait.lastHeading));
	s->Serialize(&clipGait.haveHeading, sizeof(clipGait.haveHeading));
}

std::map<int, CKT1CommanderScript::Definition>& CKT1CommanderScript::Definitions() {
	// Leaked: units may be destroyed after static destructors began.
	static auto* definitions = new std::map<int, Definition>();
	return *definitions;
}

void CKT1CommanderScript::ResetDefinitions() { Definitions().clear(); }

bool CKT1CommanderScript::Selected(const UnitDef& def) {
	return (def.scriptName == HUMAN || def.scriptName == GREY) && US::On();
}

bool CKT1CommanderScript::Prepare(const UnitDef& def) {
	if (!Selected(def)) return true;
	try {
		DefinitionFor(def);
		return true;
	} catch (const content_error& e) {
		LOG_L(L_ERROR, "[KT1] UnitScript: %s: %s", def.name.c_str(), e.what());
		return false;
	}
}

const CKT1CommanderScript::Definition& CKT1CommanderScript::DefinitionFor(const UnitDef& def) {
	auto& all = Definitions();
	const auto it = all.find(def.id);
	if (it != all.end()) return it->second;
	return all.emplace(def.id, ReadDefinition(def)).first->second;
}

void CKT1CommanderScript::RestoreModel() {
	if (unit == nullptr) return;
	definition = &DefinitionFor(*unit->unitDef);
	Bind();
}

void CKT1CommanderScript::Bind() {
	pieces.clear();
	pieces.reserve(unit->localModel.pieces.size());
	rootPiece = nullptr;
	for (auto& p : unit->localModel.pieces) {
		pieces.push_back(&p);
		if (!p.parent) rootPiece = &p;
	}
	hasStartBuilding = true;
}

// KT1 lint: allow function-size the two units' piece lists, one line each
CKT1CommanderScript::Definition CKT1CommanderScript::ReadDefinition(const UnitDef& def) {
	Definition d;
	const S3DModel* model = def.LoadModel();
	if (model == nullptr) throw content_error("the model could not load");
	const auto at = [&](const char* name) {
		const size_t index = model->FindPieceOffset(name);
		if (index == size_t(-1)) throw content_error(std::string("missing piece ") + name);
		return static_cast<int>(index);
	};
	d.panels = def.scriptName == GREY;
	if (d.panels) {
		d.yaw = at("base");
		d.nano = at("nano");
		d.pitch = {at("gun_l"), at("gun_r")};
		d.pitchMax = GREY_PITCH;
		d.guns = {{d.pitch[0], at("muzzle_l1")}, {d.pitch[1], at("muzzle_r1")}, {d.pitch[0], at("muzzle_l2")}, {d.pitch[1], at("muzzle_r2")}};
		d.slides = {at("panel_l"), at("panel_r"), at("rail_l1"), at("rail_r1"), at("rail_l2"), at("rail_r2")};
	} else {
		d.yaw = at("torso_aim");
		d.nano = at("build_emitter");
		d.pitch = {at("weapon_pitch"), at("gun_left")};
		d.pitchMax = HUMAN_PITCH;
		d.guns = {{at("barrel_recoil"), at("muzzle_primary")}, {at("barrel_left"), at("muzzle_left")}};
	}

	LuaParser values("gamedata/kt1/ara_commander.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	KT1::Data::AddModOptions(values);
	if (!values.Execute()) throw content_error(values.GetErrorLog());
	const LuaTable v = values.GetRoot();
	Config& cfg = d.cfg;
	cfg.yaw = FiniteField(v, "yaw");
	cfg.gunPitch = FiniteField(v, "gun_pitch");
	cfg.shotPitch = FiniteField(v, "shot_pitch");
	cfg.rangeMin = FiniteField(v, "range_min");
	cfg.yawLimit = FiniteField(v, "yaw_limit");
	cfg.pitchLimit = FiniteField(v, "pitch_limit");
	cfg.shotPitchLimit = FiniteField(v, "shot_pitch_limit");
	cfg.minEnergy = FiniteField(v, "min_energy");
	cfg.deathWait = FiniteField(v, "death_wait");
	cfg.deathVariation = FiniteField(v, "death_variation");
	constexpr int TICKS = 10, HALF = 5;   // DESIGN: units_helpers.lua ticks_to_frames, 10 ticks a second, rounded
	cfg.launchDelay = static_cast<int>(std::ceil(FiniteField(v, "launch_ticks") * std::max(1, (GAME_SPEED + HALF) / TICKS)));
	for (int w = 0; w < std::min(static_cast<int>(cfg.tolerance.size()), static_cast<int>(def.NumWeapons())); ++w)
		cfg.tolerance[w] = US::ToleranceDegrees(def.GetWeapon(w).def) * Ara::RADIANS;
	if (d.panels) return d;
	d.clips = US::ReadClipWalk(def, *model);
	if (d.clips.Active()) return d;

	LuaParser file("scripts/clips/hum_cmd_01_walk.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	file.SetLowerKeys(false);
	file.SetLowerCppKeys(false);
	if (!file.Execute()) throw content_error(file.GetErrorLog());
	const LuaTable clip = file.GetRoot();
	d.walkFrames = static_cast<int>(FiniteField(clip, "frames"));
	if (d.walkFrames < 1) throw content_error("invalid walk clip: no frames");
	const LuaTable tracks = clip.SubTable("tracks");
	for (int i = 1; i <= tracks.GetLength(); ++i) {
		const LuaTable t = tracks.SubTable(i);
		const std::string turn = t.GetString("turn", ""), move = t.GetString("move", "");
		const std::string& axis = turn.empty() ? move : turn;
		const LuaTable list = t.SubTable("values");
		if (axis.size() != 1 || axis[0] < 'x' || axis[0] > 'z' || list.GetLength() != d.walkFrames)
			throw content_error("invalid walk track " + std::to_string(i));
		Track track{at(t.GetString("piece", "").c_str()), axis[0] - 'x', !turn.empty(), {}};
		for (int k = 1; k <= d.walkFrames; ++k) track.values.push_back(list.GetFloat(k, 0));
		d.walk.push_back(std::move(track));
	}
	return d;
}

void CKT1CommanderScript::Create() {
	if (auto* builder = dynamic_cast<CBuilder*>(unit)) {
		auto& cache = builder->GetNanoPieceCache();
		cache.GetNanoPieces() = {definition->nano};
		cache.StopPolling();
	}
	const int f = gs->GetLuaSimFrame();
	if (!definition->panels) Walk();   // its first sample inside Create
	US::HoldToTolerance(*unit);
	poseFrame = f + 1;
	unitScriptEngine->AddNativeInstance(this);
}

void CKT1CommanderScript::NativeFrame(int f) {
	if (deathFrame >= 0) {
		if (f < deathFrame - KT1::Core::Wrecks::Timing::HullLead(GAME_SPEED)) return;
		deathFrame = -1;
		unit->KilledScriptFinished(0);
		return;
	}
	if (f < poseFrame) return;
	if (definition->panels) Panels(f);
	else Walk();
	PollAims();
	RestTorso(f);
	poseFrame = f + 1;
}

// PARITY (torso-rest, AimRest.h TorsoRestDue): once no gun has aimed for the main gun's reset time and the unit is not building,
// the torso and the guns go back to straight ahead at their aim rates. Each frame until they are there, so a turn begun by an
// aim or a build that ended in between is replaced, and nothing is asked once they rest
void CKT1CommanderScript::RestTorso(int f) {
	const Definition& d = *definition;
	if (!KT1::Core::UnitScript::TorsoRestDue(f, lastAim, US::TorsoRestSteps(*unit), US::AtWork(*unit, building), unit->IsStunned())) return;
	if (TurnedAngle(d.yaw, Y) != 0.0f) Turn(d.yaw, Y, d.cfg.yaw, 0.0f);
	if (TurnedAngle(d.pitch[0], X) != 0.0f || TurnedAngle(d.pitch[1], X) != 0.0f) TurnGuns(0.0f, d.cfg.gunPitch);
}

// the phase follows the distance walked; start and stop blend
void CKT1CommanderScript::Walk() {
	const Definition& d = *definition;
	if (d.clips.Active()) {
		US::StepClipWalk(*this, *unit, d.clips, clipGait);
		return;
	}
	const float n = float(d.walkFrames);
	phase += unit->speed.w / CYCLE_DIST * n;
	phase -= std::floor(phase / n) * n;
	weight = std::clamp(weight + (moving ? 1 : -1) / BLEND, 0.0f, 1.0f);
	const int k0 = static_cast<int>(phase) % d.walkFrames, k1 = (k0 + 1) % d.walkFrames;
	const float t = phase - std::floor(phase);
	for (const Track& track : d.walk) {
		const float v = (track.values[k0] * (1 - t) + track.values[k1] * t) * weight;
		if (track.rotation) TurnNow(track.piece, track.axis, v);
		else MoveNow(track.piece, track.axis, v);
		US::ShowBetweenSteps(*this, track.piece);
	}
}

// ---- the Grey unit's panels and guns
void CKT1CommanderScript::PanelPose(float p, float g) {
	constexpr float THIRD = 3, TWO = 2;   // DESIGN: the rails slide a third and two thirds of the panels' way
	const auto& s = definition->slides;
	const float x[] = {PANEL * p, -PANEL * p, PANEL * p / THIRD, -PANEL * p / THIRD, PANEL * p * TWO / THIRD, -PANEL * p * TWO / THIRD};
	for (size_t i = 0; i < s.size(); ++i) MoveNow(s[i], X, x[i]);
	for (const int gunPiece : definition->pitch) MoveNow(gunPiece, Z, GUN * g);
}

void CKT1CommanderScript::PanelStep() {
	const float step = 1 / (TOTAL * GAME_SPEED);
	open = openState == RunsOpen ? std::min(1.0f, open + step) : std::max(0.0f, open - step);
	const float t = open * TOTAL, p = std::min(1.0f, t / T_PANEL);
	constexpr float A = 3, B = 2;   // DESIGN: the smoothstep
	PanelPose(p * p * (A - B * p), std::clamp((t - T_PANEL) / T_GUN, 0.0f, 1.0f));
}

void CKT1CommanderScript::PanelRun(bool wantOpen, int f) {
	if (wantOpen ? (openState == Open || openState == RunsOpen) : (openState == Closed || openState == RunsClosed)) return;
	openState = wantOpen ? RunsOpen : RunsClosed;
	if (open != (wantOpen ? 1.0f : 0.0f)) PanelStep();
	stepFrame = f + 1;
}

void CKT1CommanderScript::Panels(int f) {
	if (!started) {   // the rest pose on the first frame, not at creation
		started = true;
		open = 0;
		openState = Closed;
		PanelPose(0, 0);
		closeFrame = f;
	}
	if ((openState == RunsOpen || openState == RunsClosed) && f >= stepFrame) {
		stepFrame = f + 1;
		if (open != (openState == RunsOpen ? 1.0f : 0.0f)) PanelStep();
		else openState = openState == RunsOpen ? Open : Closed;
	}
	if (f >= closeFrame) {   // the guns go back in once nothing asked to aim for a while, or the unit works
		if ((building || f - lastAim > CLOSE_AFTER) && openState != Closed) PanelRun(false, f);
		closeFrame = f + Ara::SleepFrames(CLOSER_MS, GAME_SPEED);
	}
}

// ---- aim and fire
bool CKT1CommanderScript::Param(const char* name) const { return US::ParamIs1(unit, name); }

// REQ CMD-006 v4 R8: a work order at the front of the queue with the unit standing counts as work
bool CKT1CommanderScript::Working() const {
	const Command* c = US::FirstCommand(unit);
	const int id = c != nullptr ? c->GetID() : CMD_STOP;
	return Ara::Working(building, moving, id < 0 || id == CMD_REPAIR || id == CMD_RECLAIM || id == CMD_CAPTURE || id == CMD_RESURRECT);
}

// Water is no lock: the gun turns to its target and CWeapon::CanFire holds the shot while the muzzle is under water
// (PARITY:faf-re UnitWeapon.cpp:3099-3110; replaces REQ CMD-004 v3 R6, silent in any water)
bool CKT1CommanderScript::Locked() const {
	const Command* c = US::FirstCommand(unit);
	return (c != nullptr && c->GetID() == CMD_MANUALFIRE) || Param("cmd_arriving");   // CMD-005 v3 R2
}

CKT1CommanderScript::ShotInput CKT1CommanderScript::ReadShot() const {
	return {teamHandler.Team(unit->team)->res.energy, building, Param("cmd_upgrading"), unit->weapons[1]->Kt1GunUnderWater(), Param("cmd_arriving")};
}

int CKT1CommanderScript::QueryWeapon(int weapon) {
	if (!HasBlockShot(weapon)) return -1;
	return definition->guns[weapon == 0 ? gun : 0].muzzle;
}

void CKT1CommanderScript::TurnGuns(float pitch, float rate) {
	for (const int p : definition->pitch) Turn(p, X, rate, -std::clamp(pitch, -definition->pitchMax, definition->pitchMax));
}

void CKT1CommanderScript::AimWeapon(int weapon, float heading, float pitch) {
	if (!HasBlockShot(weapon)) return;
	const Definition& d = *definition;
	const int f = gs->GetLuaSimFrame();
	lastAim = f;
	aimWait[weapon] = 0;
	if (weapon == 0) {
		const bool working = Working(), locked = Locked();
		if (working || locked) {   // the Human torso follows the target until the work begins (CMD-004 v3 R7), then it is the work's:
			// PARITY: lua/sim/units/CommandUnit.lua OnPrepareArmToBuild switches the gun off and gives the arm the torso
			if (working && !locked && !d.panels && !US::AtWork(*unit, building)) Turn(d.yaw, Y, d.cfg.yaw, heading);
			unit->weapons[weapon]->AimScriptFinished(false);
			return;
		}
		// REQ CMD-004 v3 R4
		if (std::abs(heading) > d.cfg.yawLimit + LIMIT_SLACK || std::abs(pitch) > d.cfg.pitchLimit + LIMIT_SLACK) {
			unit->weapons[weapon]->AimScriptFinished(false);
			return;
		}
	} else if (!Ara::AimShot(charge, ReadShot(), d.cfg.minEnergy, f, KT1::Core::Rate::Steps(REARM_GAP_S))) {   // REQ CMD-005 v4 R4
		unit->weapons[weapon]->AimScriptFinished(false);
		return;
	}
	Turn(d.yaw, Y, d.cfg.yaw, heading);
	if (weapon != 0) pitch = std::min(pitch, d.cfg.shotPitchLimit);
	TurnGuns(pitch, weapon == 0 ? d.cfg.gunPitch : d.cfg.shotPitch);
	if (d.panels) PanelRun(true, f);
	aimYaw[weapon] = heading;
	aimPitch[weapon] = -std::clamp(pitch, -d.pitchMax, d.pitchMax);
	aimWait[weapon] = AimReady(weapon) ? 0 : 1;
	if (aimWait[weapon] == 0) unit->weapons[weapon]->AimScriptFinished(true);
}

// The gun may fire as soon as the panels are open and the pieces are within the firing tolerance. Waiting for the turn to end
// instead leaves it unready for as long as the target crosses, since the drift asks for a new turn every frame
bool CKT1CommanderScript::AimReady(int weapon) {
	const Definition& d = *definition;
	if (d.panels && openState != Open) return false;
	const bool ready = KT1::Core::UnitScript::OnAim(TurnedAngle(d.yaw, Y), aimYaw[weapon], TurnedAngle(d.pitch[0], X), aimPitch[weapon], d.cfg.tolerance[weapon]);
	if (ready) {   // it fires from where it was found on its target
		TakeTurn(d.yaw, Y);
		for (const int barrel : d.pitch) TakeTurn(barrel, X);
	}
	return ready;
}

void CKT1CommanderScript::PollAims() {
	for (int w = 0; w < static_cast<int>(aimWait.size()); ++w) {
		if (aimWait[w] == 0 || !AimReady(w)) continue;
		aimWait[w] = 0;
		unit->weapons[w]->AimScriptFinished(true);
	}
}

bool CKT1CommanderScript::BlockShot(int weapon, const CUnit* target, bool) {
	const Definition& d = *definition;
	if (!HasBlockShot(weapon)) return false;
	if (weapon == 1) {
		if (Ara::BlockShot(charge, ReadShot(), d.cfg.minEnergy, gs->GetLuaSimFrame(), d.cfg.launchDelay)) return true;
		return d.panels && openState != Open;
	}
	if (d.panels && openState != Open) return true;
	// REQ ORD-010 v5 R1, ORD-002 R4: hold fire blocks the gun, also on an attack order; CMD-004 v3 R3: the horizontal range
	Ara::GunInput in;
	in.holdFire = unit->fireState == FIRESTATE_HOLDFIRE;
	in.working = Working();
	in.arriving = Locked();
	return Ara::BlockGun(in, target != nullptr, target != nullptr ? target->pos.x - unit->pos.x : 0.0f,
		target != nullptr ? target->pos.z - unit->pos.z : 0.0f, d.cfg.rangeMin, unit->weapons[0]->range);
}

bool CKT1CommanderScript::PooledFlash(int weapon) const {
	if (!KT1::Fx::Active() || !HasBlockShot(weapon)) return false;
	const auto& params = unit->unitDef->GetWeapon(weapon).def->customParams;
	const auto it = params.find("fx_pooled");
	return it != params.end() && it->second == "1";
}

void CKT1CommanderScript::FireWeapon(int weapon) {
	if (!HasBlockShot(weapon)) return;
	if (!PooledFlash(weapon)) {
		float3 pos, dir;
		if (GetEmitDirPos(QueryWeapon(weapon), pos, dir)) {
			pos *= unit->unitDef->kt1MuzzleScale;
			US::SpawnEffect(weapon == 0 ? "sp_muzzle_small" : "sp_muzzle_large", unit->GetObjectSpacePos(pos), unit->GetObjectSpaceVec(dir));
		}
		Recoil(weapon);
	}
	// CWeapon queries the launch piece AFTER FireWeapon. Keep its existing rotation.
	if (weapon == 0) gun = (gun + 1) % static_cast<int>(definition->guns.size());
	else charge.armedAt = -1;
}

void CKT1CommanderScript::EndBurst(int weapon) {
	// The follower flashes at the recorded launch point. Recoil that same barrel
	// once the projectile has left, without a second, generic script flash.
	if (PooledFlash(weapon)) Recoil(weapon);
}

void CKT1CommanderScript::Recoil(int weapon) {
	const Definition& d = *definition;
	const Gun g = d.guns[weapon == 0 ? gun : 0];
	const float mult = weapon == 0 ? 1.0f : float(SPECIAL);
	if (d.panels) {
		const float back = GREY_RECOIL * mult;
		MoveNow(g.piece, Z, GUN - back);
		Move(g.piece, Z, back / GREY_RECOIL_T, GUN);
	} else {
		MoveNow(g.piece, Z, -HUMAN_RECOIL * mult);
		Move(g.piece, Z, HUMAN_RECOIL * (weapon == 0 ? HUMAN_RETURN : float(SPECIAL)), 0);
	}
}

void CKT1CommanderScript::StartBuilding(float heading, float pitch) {
	building = true;
	aimWait[0] = 0;
	Turn(definition->yaw, Y, definition->cfg.yaw, heading);
	TurnGuns(pitch, definition->cfg.gunPitch);   // the arms point at what is being built
	SetUnitVal(INBUILDSTANCE, 1);
}

void CKT1CommanderScript::StopBuilding() {
	building = false;
	TurnGuns(0.0f, definition->cfg.gunPitch);
	SetUnitVal(INBUILDSTANCE, 0);
}

// REQ CMD-012 v3 R6: no collision, no sensors until it is removed; the blast is the death rule's, on the kill tick
void CKT1CommanderScript::Killed() {
	aimWait = {0, 0};
	unit->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	unit->UnBlock();
	unit->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES);
	unit->realLosRadius = unit->realAirLosRadius = 0;
	unit->ChangeLos(0, 0);
	unit->radarRadius = unit->sonarRadius = 0;
	losHandler->KT1MarkSensors(unit);
	const int ms = Ara::DeathMillis(definition->cfg.deathWait, definition->cfg.deathVariation, gsRNG.NextFloat());
	deathFrame = gs->GetLuaSimFrame() + Ara::SleepFrames(ms, GAME_SPEED);
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Sim/Units/Scripts/NullUnitScript.h"
#include "Game/KT1/Rules/UnitAnim/KT1AraCommanderScript.h"

#include <cstdlib>
#include <limits>
#include <optional>
#include <set>
#include <tuple>
#include <string_view>

#include "Game/GameSetup.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/UnitScript/ClipWalk.h"
#include "Game/KT1/Rules/UnitScript/CommanderAim.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRules.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Exceptions.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"
#include "System/creg/ISerializer.h"

#include "CobDefines.h"
#include "UnitScriptEngine.h"

namespace Ara = KT1::Core::UnitAnim::AraCommander;

namespace {
constexpr std::string_view SCRIPT = "scripts/ara_cmd_x.lua";
constexpr char PACKAGE_DEFAULT[] = "gamedata/kt1/ara_commander_default.txt";
constexpr int X = 0, Y = 1, Z = 2;

bool HasCanonicalLegacyBody(const std::string& scriptName)
{
	if (CLuaHandle::GetDevMode()) {
		// The Lua framework is RAW-only in developer mode. Its relative lookup
		// must resolve to the live script alongside the owning folder's marker.
		const auto markerPath = CFileHandler::GetFileAbsolutePath(PACKAGE_DEFAULT, SPRING_VFS_MOD);
		constexpr auto memberLength = std::string_view(PACKAGE_DEFAULT).size();
		if (markerPath.size() < memberLength) return false;
		const auto rootPath = markerPath.substr(0, markerPath.size() - memberLength);
		const auto rawScriptPath = CFileHandler::GetFileAbsolutePath(scriptName, SPRING_VFS_RAW);
		return !rawScriptPath.empty() && FileSystem::ComparePaths(rawScriptPath, rootPath + scriptName);
	}
	return vfsHandler->FileExistsInArchiveOf(scriptName, PACKAGE_DEFAULT, CVFSHandler::Mod);
}

float FiniteField(const LuaTable& table, const char* key)
{
	const float v = table.GetFloat(key, std::numeric_limits<float>::quiet_NaN());
	if (!std::isfinite(v))
		throw content_error(std::string("Arachnid commander config: invalid ") + key);
	return v;
}
} // namespace

CR_BIND_DERIVED(CKT1AraCommanderScript, CNullUnitScript, (nullptr))
CR_REG_METADATA(CKT1AraCommanderScript, (
	CR_IGNORED(definition),
	CR_IGNORED(gait), CR_IGNORED(charge), CR_IGNORED(laser),
	CR_MEMBER(laserHeading), CR_MEMBER(laserPitch), CR_MEMBER(laserAsked),
	CR_MEMBER(aimWait), CR_MEMBER(aimYaw), CR_MEMBER(aimPitch), CR_MEMBER(moving), CR_MEMBER(secondNano),
	CR_MEMBER(poseFrame), CR_MEMBER(deathFrame), CR_MEMBER(lastAim), CR_MEMBER(flashFrames),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(RestoreModel),
	CR_PREALLOC(GetUnit)
))

std::map<int, CKT1AraCommanderScript::Definition> CKT1AraCommanderScript::definitions;

CKT1AraCommanderScript::CKT1AraCommanderScript(CUnit* unit)
	: CNullUnitScript(unit)
{
	if (unit != nullptr) {
		// LoadUnit prepares the definition before allocating or publishing this unit.
		definition = &definitions.at(unit->unitDef->id);
		Bind(); // the weapon loader calls AimFromWeapon before Create
	}
}

CKT1AraCommanderScript::~CKT1AraCommanderScript()
{
	if (unitScriptEngine != nullptr)
		unitScriptEngine->RemoveNativeInstance(this);
}

bool CKT1AraCommanderScript::Selected(const UnitDef& def)
{
	if (def.scriptName != SCRIPT) return false;
	const auto& opts = CGameSetup::GetModOptions();
	const auto it = opts.find("kt1_ara_commander");
	const auto option = (it == opts.end()) ? std::nullopt : std::optional<std::string_view>{it->second};
	const bool marked = CFileHandler::FileExists(PACKAGE_DEFAULT, SPRING_VFS_MOD);
	const bool legacyBody = marked && HasCanonicalLegacyBody(def.scriptName);
	return Ara::SelectNative(option, marked, legacyBody);
}

void CKT1AraCommanderScript::Serialize(creg::ISerializer* s)
{
	// Record the coroutine-equivalent state, keeping the model and clip pointers out of the save.
	s->Serialize(&gait.walkPhase, sizeof(gait.walkPhase));
	s->Serialize(&gait.turnPhase, sizeof(gait.turnPhase));
	s->Serialize(&gait.walkWeight, sizeof(gait.walkWeight));
	s->Serialize(&gait.turnWeight, sizeof(gait.turnWeight));
	s->SerializeInt(&gait.lastHeading, sizeof(gait.lastHeading));
	s->SerializeInt(&gait.haveHeading, sizeof(gait.haveHeading));
	s->SerializeInt(&charge.armedAt, sizeof(charge.armedAt));
	s->SerializeInt(&charge.lastAim, sizeof(charge.lastAim));
	s->Serialize(&laser.yaw, sizeof(laser.yaw));
	s->Serialize(&laser.pitch, sizeof(laser.pitch));
}

void CKT1AraCommanderScript::ResetDefinitions()
{
	definitions.clear();
}

bool CKT1AraCommanderScript::Prepare(const UnitDef& def)
{
	if (!Selected(def)) return true;

	try {
		DefinitionFor(def);
		return true;
	} catch (const content_error& e) {
		LOG_L(L_ERROR, "[S37 Arachnid] cannot load %s: %s", def.name.c_str(), e.what());
		return false;
	}
}

const CKT1AraCommanderScript::Definition& CKT1AraCommanderScript::DefinitionFor(const UnitDef& def)
{
	const auto it = definitions.find(def.id);
	if (it != definitions.end()) return it->second;
	return definitions.emplace(def.id, ReadDefinition(def)).first->second;
}

void CKT1AraCommanderScript::RestoreModel()
{
	if (unit == nullptr) return;
	definition = &DefinitionFor(*unit->unitDef);
	Bind();
}

void CKT1AraCommanderScript::Bind()
{
	// A saved script rebuilds its references from its restored model.
	pieces.clear();
	pieces.reserve(unit->localModel.pieces.size());
	rootPiece = nullptr;
	for (auto& p : unit->localModel.pieces) {
		pieces.push_back(&p);
		if (!p.parent) rootPiece = &p;
	}
	hasStartBuilding = true;
}

CKT1AraCommanderScript::Definition CKT1AraCommanderScript::ReadDefinition(const UnitDef& def)
{
	Definition plan;
	const S3DModel* model = def.LoadModel();
	if (model == nullptr) throw content_error("Arachnid commander model could not load");
	const auto pieceIndex = [&](const std::string& name) {
		const size_t index = model->FindPieceOffset(name);
		if (index == size_t(-1)) throw content_error("Arachnid commander model: missing piece " + name);
		return static_cast<int>(index);
	};

	plan.turret = pieceIndex("turret1");
	plan.barrel = pieceIndex("barrel1");
	plan.muzzle = pieceIndex("muzzle1");
	plan.flash = pieceIndex("flash1");
	plan.nano = pieceIndex("nano");
	plan.nano2 = pieceIndex("nano2");
	Config& cfg = plan.cfg;

	LuaParser values("gamedata/kt1/ara_commander.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	KT1::Data::AddModOptions(values);
	if (!values.Execute()) throw content_error(values.GetErrorLog());
	const LuaTable v = values.GetRoot();
	cfg.yaw = FiniteField(v, "yaw");
	cfg.gunPitch = FiniteField(v, "gun_pitch");
	const std::optional<float> ownShotPitch = v.KeyExists("ara_shot_pitch") ? std::optional(FiniteField(v, "ara_shot_pitch")) : std::nullopt;
	cfg.shotPitch = Ara::ShotPitchRate(ownShotPitch, FiniteField(v, "shot_pitch"));
	cfg.rangeMin = FiniteField(v, "range_min");
	cfg.minEnergy = FiniteField(v, "min_energy");
	cfg.deathWait = FiniteField(v, "death_wait");
	cfg.deathVariation = FiniteField(v, "death_variation");
	for (int w = 0; w < std::min(static_cast<int>(cfg.tolerance.size()), static_cast<int>(def.NumWeapons())); ++w)
		cfg.tolerance[w] = KT1::UnitScripts::ToleranceDegrees(def.GetWeapon(w).def) * Ara::RADIANS;
	for (int w = static_cast<int>(cfg.tolerance.size()); w < static_cast<int>(def.NumWeapons()); ++w) {
		if (def.GetWeapon(w).def->type == "BeamLaser") cfg.laser = w;
	}
	const float launchTicks = FiniteField(v, "launch_ticks");
	if (launchTicks < 0 || launchTicks > std::numeric_limits<int>::max() / GAME_SPEED)
		throw content_error("Arachnid commander config: invalid launch delay");
	cfg.launchDelay = static_cast<int>(std::ceil(launchTicks * std::max(1, (GAME_SPEED + 5) / 10)));

	LuaParser clips("scripts/clips/t0_land_cmd_x_clips.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	clips.SetLowerKeys(false);
	clips.SetLowerCppKeys(false);
	if (!clips.Execute()) throw content_error(clips.GetErrorLog());
	auto loadClip = [&](const char* name, Clip& out) {
		const LuaTable clip = clips.GetRoot().SubTable(name);
		out.seconds = FiniteField(clip, "seconds");
		if (clip.KeyExists("travel")) {
			out.travel = FiniteField(clip, "travel");
			if (out.travel <= 0)
				throw content_error("Arachnid commander: invalid clip travel");
		}
		std::set<std::tuple<int, int, bool>> channels;
		const LuaTable tracks = clip.SubTable("pieces");
		std::vector<std::string> names;
		tracks.GetKeys(names);
		if (out.seconds <= 0 || names.empty())
			throw content_error(std::string("Arachnid commander: empty or invalid clip ") + name);
		std::sort(names.begin(), names.end());
		out.tracks.clear();
		for (const auto& piece : names) {
			const LuaTable track = tracks.SubTable(piece);
			const std::string kind = track.GetString("kind", "");
			const std::string axis = track.GetString("axis", "");
			const LuaTable keys = track.SubTable("keys");
			if ((kind != "turn" && kind != "move") || axis.size() != 1 || axis[0] < 'x' || axis[0] > 'z' || keys.GetLength() < 1)
				throw content_error("Arachnid commander: invalid clip track " + piece);
			Track t{pieceIndex(track.GetString("piece", piece)), axis[0] - 'x', kind == "turn", {}};
			if (!channels.emplace(t.piece, t.axis, t.rotation).second)
				throw content_error("Arachnid commander: duplicate clip channel " + piece);
			for (int i = 1; i <= keys.GetLength(); ++i) {
				const LuaTable key = keys.SubTable(i);
				const float miss = std::numeric_limits<float>::quiet_NaN();
				const Key k{key.GetFloat(1, miss), key.GetFloat(2, miss)};
				if (!std::isfinite(k.time) || !std::isfinite(k.value) || k.time < 0 || k.time > out.seconds ||
					(!t.keys.empty() && k.time < t.keys.back().time))
					throw content_error("Arachnid commander: invalid clip key " + piece);
				t.keys.push_back(k);
			}
			out.tracks.push_back(std::move(t));
		}
	};
	loadClip("Walk", plan.walk);
	loadClip("Turn", plan.turn);
	if (const auto it = def.customParams.find("kt1_walk_stride"); it != def.customParams.end()) {
		plan.stride = std::strtof(it->second.c_str(), nullptr) * model->kt1Scale;
		if (!(plan.stride > 0)) throw content_error("Arachnid commander: kt1_walk_stride is not a positive number");
	}
	return plan;
}

void CKT1AraCommanderScript::Create()
{
	SetVisibility(definition->flash, false);
	if (auto* builder = dynamic_cast<CBuilder*>(unit)) {
		auto& cache = builder->GetNanoPieceCache();
		cache.GetNanoPieces() = {definition->nano, definition->nano2};
		cache.StopPolling();
	}
	StepPose(); // Lua's StartThread runs to its first Sleep during Create.
	poseFrame = gs->GetLuaSimFrame() + 1;
	KT1::UnitScripts::HoldToTolerance(*unit);
	if (const int w = definition->cfg.laser; w >= 0 && w < static_cast<int>(unit->weapons.size()))
		unit->weapons[w]->kt1ReaimStepSq = KT1::Core::Projectiles::ReaimStepSq(Ara::LASER_TOLERANCE_DEG, true);
	unitScriptEngine->AddNativeInstance(this);
}

void CKT1AraCommanderScript::StepPose()
{
	// Playtest 1291, item 22: the clip's feet go 2.4 elmos a cycle, so its own travel plays 5.6 cycles a second at full speed. With a
	// stride in the unit's data the pace is the original's: a cycle in clip length / AnimationWalkRate seconds at full speed
	const bool own = definition->stride > 0;
	const auto pose = Ara::StepGait(gait, moving, unit->speed.w, unit->heading, GAME_SPEED, definition->walk.seconds, definition->turn.seconds,
		own ? definition->stride : definition->walk.travel,
		own ? Ara::TurnCycle(unit->unitDef->turnRate, GAME_SPEED, definition->turn.seconds) : definition->turn.travel * Ara::RADIANS);
	for (const Track& tr : (pose.turn ? definition->turn : definition->walk).tracks) {
		const float offset = Ara::Sample(tr.keys, pose.phase) * pose.weight;
		if (tr.rotation) TurnNow(tr.piece, tr.axis, offset * Ara::RADIANS);
		else MoveNow(tr.piece, tr.axis, offset);
		KT1::UnitScripts::ShowBetweenSteps(*this, tr.piece);
	}
}

void CKT1AraCommanderScript::NativeFrame(int frame)
{
	if (frame >= poseFrame) {
		StepPose();
		poseFrame = frame + 1;
	}
	PollAims();
	PollLaser();
	RestTorso(frame);
	if (std::erase_if(flashFrames, [frame](int due) { return due <= frame; }) > 0)
		SetVisibility(definition->flash, false);
	if (deathFrame >= 0 && frame >= deathFrame - KT1::Core::Wrecks::Timing::HullLead(GAME_SPEED)) {
		deathFrame = -1;
		unit->KilledScriptFinished(0);
	}
}

bool CKT1AraCommanderScript::Param(const char* name) const
{
	const auto it = unit->modParams.find(name);
	if (it == unit->modParams.end()) return false;
	const auto* unwrapped = std::get_if<float>(&it->second.value);
	return unwrapped != nullptr && *unwrapped == 1.0f;
}

bool CKT1AraCommanderScript::Submerged() const
{
	return CGround::GetHeightReal(unit->pos) < 0.0f;
}

CKT1AraCommanderScript::GunInput CKT1AraCommanderScript::ReadGun() const
{
	const auto& queue = unit->commandAI->commandQue;
	const int cmd = queue.empty() ? CMD_STOP : queue.front().GetID();
	const bool workCommand = cmd < 0 || cmd == CMD_REPAIR || cmd == CMD_RECLAIM ||
		cmd == CMD_CAPTURE || cmd == CMD_RESURRECT;
	return {Ara::Working(unit->inBuildStance, moving, workCommand), cmd == CMD_MANUALFIRE,
		Param("cmd_arriving"), unit->fireState == FIRESTATE_HOLDFIRE};
}

CKT1AraCommanderScript::ShotInput CKT1AraCommanderScript::ReadShot() const
{
	return {teamHandler.Team(unit->team)->res.energy, unit->inBuildStance, Param("cmd_upgrading"),
		unit->weapons[1]->Kt1GunUnderWater(), Param("cmd_arriving")};
}

void CKT1AraCommanderScript::AimWeapon(int weapon, float heading, float pitch)
{
	if (!HasBlockShot(weapon)) { AimUpgrade(weapon, heading, pitch); return; }
	lastAim = gs->GetLuaSimFrame();
	aimWait[weapon] = 0;
	if (weapon == 0) {
		const auto aim = Ara::AimGun(ReadGun());
		if (aim != Ara::GunAim::Aim) {
			// once the work has begun the torso is the work's (PARITY: lua/sim/units/CommandUnit.lua OnPrepareArmToBuild)
			if (aim == Ara::GunAim::TrackWork && !KT1::UnitScripts::AtWork(*unit, unit->inBuildStance)) Turn(definition->turret, Y, definition->cfg.yaw, heading);
			unit->weapons[weapon]->AimScriptFinished(false);
			return;
		}
	} else if (!Ara::AimShot(charge, ReadShot(), definition->cfg.minEnergy,
			gs->GetLuaSimFrame(), Ara::RearmSteps())) {
		unit->weapons[weapon]->AimScriptFinished(false);
		return;
	}
	ApplyAim(weapon, heading, pitch);
}

void CKT1AraCommanderScript::ApplyAim(int weapon, float heading, float pitch)
{
	// Each successful call replaces only the previous wait for the same weapon,
	// as Signal(SIG_AIM1/2) did. The physical axes are still shared.
	Turn(definition->turret, Y, definition->cfg.yaw, heading);
	Turn(definition->barrel, X, weapon == 0 ? definition->cfg.gunPitch : definition->cfg.shotPitch, Ara::BarrelPitch(pitch));
	if (weapon == 0 && !Ara::GunPitchReady(pitch)) { // the model's limit: turned as far as it goes, never ready
		unit->weapons[weapon]->AimScriptFinished(false);
		return;
	}
	aimYaw[weapon] = heading;
	aimPitch[weapon] = Ara::BarrelPitch(pitch);
	aimWait[weapon] = AimReady(weapon) ? 0 : 1;
	if (aimWait[weapon] == 0) unit->weapons[weapon]->AimScriptFinished(true);
}

// PARITY (torso-rest, AimRest.h TorsoRestDue): once neither gun has aimed for the main gun's reset time and the unit is not
// building, the torso and the barrel go back to straight ahead at their aim rates; nothing is asked once they rest
void CKT1AraCommanderScript::RestTorso(int frame)
{
	const Definition& d = *definition;
	if (!KT1::Core::UnitScript::TorsoRestDue(frame, lastAim, KT1::UnitScripts::TorsoRestSteps(*unit),
			KT1::UnitScripts::AtWork(*unit, unit->inBuildStance), unit->IsStunned()))
		return;
	if (TurnedAngle(d.turret, Y) != 0.0f) Turn(d.turret, Y, d.cfg.yaw, 0.0f);
	if (TurnedAngle(d.barrel, X) != 0.0f) Turn(d.barrel, X, d.cfg.gunPitch, 0.0f);
}

// Ready within the firing tolerance. Waiting for the turn to end instead leaves the gun
// unready for as long as the target crosses, since the drift asks for a new turn every frame.
bool CKT1AraCommanderScript::AimReady(int weapon)
{
	const bool ready = KT1::Core::UnitScript::OnAim(TurnedAngle(definition->turret, Y), aimYaw[weapon],
		TurnedAngle(definition->barrel, X), aimPitch[weapon], definition->cfg.tolerance[weapon]);
	if (ready) {   // it fires from where it was found on its target
		TakeTurn(definition->turret, Y);
		TakeTurn(definition->barrel, X);
	}
	return ready;
}

// The upgrades' weapons. The torpedo tube has no turret: it is ready at any bearing, under water only (PARITY: Seabed).
void CKT1AraCommanderScript::AimUpgrade(int weapon, float heading, float pitch)
{
	if (weapon != definition->cfg.laser) {
		unit->weapons[weapon]->AimScriptFinished(Submerged());
		return;
	}
	laserHeading = heading;
	laserPitch = pitch;
	laserAsked = true;
	// asked before the mount turns this frame, so the answer takes the angle it ends the frame with
	const float torso = TurnedAngle(definition->turret, Y);
	unit->weapons[weapon]->AimScriptFinished(
		Ara::LaserReady(Ara::StepLaser(laser, heading, pitch, torso, GAME_SPEED), heading, pitch, torso));
}

// The torso turns for the gun and for work, so the beam's answer is renewed every frame while it has a target.
void CKT1AraCommanderScript::PollLaser()
{
	const int w = definition->cfg.laser;
	if (!laserAsked || w < 0 || w >= static_cast<int>(unit->weapons.size())) return;
	if (!unit->weapons[w]->HaveTarget()) {
		laserAsked = false;
		return;
	}
	const float torso = TurnedAngle(definition->turret, Y);
	laser = Ara::StepLaser(laser, laserHeading, laserPitch, torso, GAME_SPEED);
	unit->weapons[w]->AimScriptFinished(Ara::LaserReady(laser, laserHeading, laserPitch, torso));
}

void CKT1AraCommanderScript::PollAims()
{
	for (int weapon = 0; weapon < static_cast<int>(aimWait.size()); ++weapon) {
		if (aimWait[weapon] == 0 || !AimReady(weapon)) continue;
		aimWait[weapon] = 0;
		unit->weapons[weapon]->AimScriptFinished(true);
	}
}

bool CKT1AraCommanderScript::BlockShot(int weapon, const CUnit* target, bool)
{
	if (weapon == 1)
		return Ara::BlockShot(charge, ReadShot(), definition->cfg.minEnergy, gs->GetLuaSimFrame(), definition->cfg.launchDelay);
	if (weapon != 0) return false;
	return Ara::BlockGun(ReadGun(), target != nullptr, target ? target->pos.x - unit->pos.x : 0.0f,
		target ? target->pos.z - unit->pos.z : 0.0f, definition->cfg.rangeMin, unit->weapons[0]->range);
}

void CKT1AraCommanderScript::FireWeapon(int weapon)
{
	if (!HasBlockShot(weapon)) return;
	if (weapon == 1) charge.armedAt = -1;

	// a pooled shot's own muzzle effect is played at its launch point: no second, generic flash
	const auto& params = unit->weapons[weapon]->weaponDef->customParams;
	const auto pooled = params.find("fx_pooled");
	const bool ownFlash = KT1::Fx::Active() && pooled != params.end() && pooled->second == "1";

	float3 pos, dir;
	if (!ownFlash && GetEmitDirPos(definition->muzzle, pos, dir)) {
		pos *= unit->unitDef->kt1MuzzleScale; // the body is drawn scaled, as the shot in Weapon.cpp
		pos = unit->GetObjectSpacePos(pos);
		dir = KT1::Core::UnitScript::FlashDir(unit->GetObjectSpaceVec(dir));
		if (KT1::Fx::Active()) {
			KT1::Fx::Spawn("sp_muzzle_small", pos, dir, KT1::Core::Fx::Priority::Trail);
		} else {
			// Off/check FxEvents retains the Lua budget. Give its existing owner
			// the source unit and muzzle piece, without quantising the world pose.
			static const LuaHashString call("KT1AraCommanderMuzzle");
			int count = 1;
			int args[MAX_LUA_COB_ARGS] = {definition->muzzle + 1};
			if (luaRules != nullptr) luaRules->syncedLuaHandle.Cob2Lua(call, unit, count, args);
			else args[0] = 0;
			if (args[0] == 0) {
				const auto id = explGenHandler.LoadCustomGeneratorID("sp_muzzle_small");
				explGenHandler.GenExplosion(id, pos, dir, 0, 0, 1, nullptr, ExplosionHitObject());
			}
		}
	}

	SetVisibility(definition->flash, true);
	const int due = gs->GetLuaSimFrame() + Ara::SleepFrames(Ara::FLASH_MS, GAME_SPEED);
	if (flashFrames.empty() || flashFrames.back() != due) flashFrames.push_back(due);
	const float distance = Ara::RecoilDistance(weapon);
	MoveNow(definition->barrel, Z, -distance);
	Move(definition->barrel, Z, distance / Ara::RECOIL_TIME, 0);
}

void CKT1AraCommanderScript::StartBuilding(float heading, float)
{
	aimWait[0] = 0;
	Turn(definition->turret, Y, definition->cfg.yaw, heading);
	SetUnitVal(INBUILDSTANCE, 1);
}

void CKT1AraCommanderScript::StopBuilding()
{
	SetUnitVal(INBUILDSTANCE, 0);
}

int CKT1AraCommanderScript::QueryNanoPiece()
{
	secondNano = !secondNano;
	return secondNano ? definition->nano2 : definition->nano;
}

void CKT1AraCommanderScript::Killed()
{
	unit->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	unit->UnBlock();
	unit->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES);
	unit->realLosRadius = unit->realAirLosRadius = 0;
	unit->ChangeLos(0, 0);
	unit->radarRadius = unit->sonarRadius = 0;
	losHandler->KT1MarkSensors(unit);
	// cmb_shields.lua removes the record in UnitDestroyed, dispatched before Killed.
	const int ms = Ara::DeathMillis(definition->cfg.deathWait, definition->cfg.deathVariation, gsRNG.NextFloat());
	deathFrame = gs->GetLuaSimFrame() + Ara::SleepFrames(ms, GAME_SPEED);
}

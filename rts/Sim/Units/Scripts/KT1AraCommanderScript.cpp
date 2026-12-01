/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "KT1AraCommanderScript.h"

#include <limits>
#include <string_view>

#include "Game/GameSetup.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaRules.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"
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
#include "System/Exceptions.h"
#include "System/FileSystem/VFSModes.h"
#include "System/creg/ISerializer.h"

#include "CobDefines.h"
#include "UnitScriptEngine.h"

namespace Ara = KT1::Core::UnitAnim::AraCommander;

namespace {
constexpr std::string_view SCRIPT = "scripts/ara_cmd_x.lua";
constexpr int X = 0, Y = 1, Z = 2;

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
	CR_IGNORED(cfg), CR_IGNORED(walk), CR_IGNORED(turn),
	CR_IGNORED(turret), CR_IGNORED(barrel), CR_IGNORED(muzzle),
	CR_IGNORED(flash), CR_IGNORED(nano), CR_IGNORED(nano2),
	CR_IGNORED(gait), CR_IGNORED(charge),
	CR_MEMBER(aimWait), CR_MEMBER(gunPitchReady), CR_MEMBER(moving), CR_MEMBER(secondNano),
	CR_MEMBER(poseFrame), CR_MEMBER(deathFrame), CR_MEMBER(flashFrames),
	CR_SERIALIZER(Serialize),
	CR_POSTLOAD(RestoreModel),
	CR_PREALLOC(GetUnit)
))

CKT1AraCommanderScript::CKT1AraCommanderScript(CUnit* unit)
	: CNullUnitScript(unit)
{
	if (unit != nullptr) Bind(); // the weapon loader calls AimFromWeapon before Create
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
	return it != opts.end() && it->second == "1";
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
}

void CKT1AraCommanderScript::RestoreModel()
{
	if (unit != nullptr) Bind();
}

int CKT1AraCommanderScript::Piece(const std::string& name) const
{
	for (int p = 0; p < static_cast<int>(pieces.size()); ++p) {
		if (pieces[p]->original->name == name) return p;
	}
	throw content_error("Arachnid commander model: missing piece " + name);
}

void CKT1AraCommanderScript::Bind()
{
	// CNullUnitScript's creg post-load also rebuilds its vanilla piece map. Populate
	// the same map here and rebuild rootPiece even when loading a freshly made script.
	pieces.clear();
	rootPiece = nullptr;
	for (auto& p : unit->localModel.pieces) {
		pieces.push_back(&p);
		if (!p.parent) rootPiece = &p;
	}
	turret = Piece("turret1");
	barrel = Piece("barrel1");
	muzzle = Piece("muzzle1");
	flash = Piece("flash1");
	nano = Piece("nano");
	nano2 = Piece("nano2");
	hasStartBuilding = true;

	LuaParser values("gamedata/kt1/ara_commander.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	KT1::Data::AddModOptions(values);
	if (!values.Execute()) throw content_error(values.GetErrorLog());
	const LuaTable v = values.GetRoot();
	cfg.yaw = FiniteField(v, "yaw");
	cfg.gunPitch = FiniteField(v, "gun_pitch");
	cfg.shotPitch = FiniteField(v, "shot_pitch");
	cfg.rangeMin = FiniteField(v, "range_min");
	cfg.minEnergy = FiniteField(v, "min_energy");
	cfg.deathWait = FiniteField(v, "death_wait");
	cfg.deathVariation = FiniteField(v, "death_variation");
	const float launchTicks = FiniteField(v, "launch_ticks");
	if (launchTicks < 0 || launchTicks > std::numeric_limits<int>::max() / GAME_SPEED)
		throw content_error("Arachnid commander config: invalid launch delay");
	cfg.launchDelay = static_cast<int>(std::ceil(launchTicks * std::max(1, (GAME_SPEED + 5) / 10)));

	LuaParser clips("scripts/clips/t0_land_cmd_x_clips.lua", SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	clips.SetLowerKeys(false);
	if (!clips.Execute()) throw content_error(clips.GetErrorLog());
	auto loadClip = [&](const char* name, Clip& out) {
		const LuaTable clip = clips.GetRoot().SubTable(name);
		out.seconds = FiniteField(clip, "seconds");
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
			Track t{Piece(piece), axis[0] - 'x', kind == "turn", {}};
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
	loadClip("Walk", walk);
	loadClip("Turn", turn);
}

void CKT1AraCommanderScript::Create()
{
	SetVisibility(flash, false);
	if (auto* builder = dynamic_cast<CBuilder*>(unit)) {
		auto& cache = builder->GetNanoPieceCache();
		cache.GetNanoPieces() = {nano, nano2};
		cache.StopPolling();
	}
	StepPose(); // Lua's StartThread runs to its first Sleep during Create.
	poseFrame = gs->GetLuaSimFrame() + 1;
	unitScriptEngine->AddNativeInstance(this);
}

void CKT1AraCommanderScript::StepPose()
{
	const auto pose = Ara::StepGait(gait, moving, unit->speed.w, unit->heading, GAME_SPEED, walk.seconds, turn.seconds);
	for (const Track& tr : (pose.turn ? turn : walk).tracks) {
		const float offset = Ara::Sample(tr.keys, pose.phase) * pose.weight;
		if (tr.rotation) TurnNow(tr.piece, tr.axis, offset * Ara::RADIANS);
		else MoveNow(tr.piece, tr.axis, offset);
	}
}

void CKT1AraCommanderScript::NativeFrame(int frame)
{
	if (frame >= poseFrame) {
		StepPose();
		poseFrame = frame + 1;
	}
	if (std::erase_if(flashFrames, [frame](int due) { return due <= frame; }) > 0)
		SetVisibility(flash, false);
	if (deathFrame >= 0 && frame >= deathFrame) {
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
	return {Ara::Working(unit->inBuildStance, moving, workCommand), Submerged(), cmd == CMD_MANUALFIRE,
		Param("cmd_arriving"), unit->fireState == FIRESTATE_HOLDFIRE};
}

CKT1AraCommanderScript::ShotInput CKT1AraCommanderScript::ReadShot() const
{
	return {teamHandler.Team(unit->team)->res.energy, unit->inBuildStance, Param("cmd_upgrading"),
		Submerged(), Param("cmd_arriving")};
}

void CKT1AraCommanderScript::AimWeapon(int weapon, float heading, float pitch)
{
	if (!HasBlockShot(weapon)) return;
	if (weapon == 0) {
		const auto aim = Ara::AimGun(ReadGun());
		if (aim != Ara::GunAim::Aim) {
			if (aim == Ara::GunAim::TrackWork) Turn(turret, Y, cfg.yaw, heading);
			unit->weapons[weapon]->AimScriptFinished(false);
			return;
		}
		gunPitchReady = Ara::GunPitchReady(pitch);
	} else if (!Ara::AimShot(charge, ReadShot(), cfg.minEnergy, gs->GetLuaSimFrame())) {
		unit->weapons[weapon]->AimScriptFinished(false);
		return;
	}
	ApplyAim(weapon, heading, pitch);
}

void CKT1AraCommanderScript::ApplyAim(int weapon, float heading, float pitch)
{
	// Each successful call replaces only the previous wait for the same weapon,
	// as Signal(SIG_AIM1/2) did. The physical axes are still shared.
	Turn(turret, Y, cfg.yaw, heading);
	Turn(barrel, X, weapon == 0 ? cfg.gunPitch : cfg.shotPitch, Ara::BarrelPitch(pitch));
	ContinueAim(weapon, Turret);
}

void CKT1AraCommanderScript::ContinueAim(int weapon, AimWait waitFor)
{
	if (waitFor == Turret && NeedsWait(ATurn, turret, Y)) {
		aimWait[weapon] = Turret;
		return;
	}
	if (waitFor != Idle && NeedsWait(ATurn, barrel, X)) {
		aimWait[weapon] = Barrel;
		return;
	}
	aimWait[weapon] = Idle;
	unit->weapons[weapon]->AimScriptFinished(weapon != 0 || gunPitchReady);
}

void CKT1AraCommanderScript::AnimFinished(AnimType type, int piece, int axis)
{
	if (type != ATurn) return;
	for (int weapon = 0; weapon < static_cast<int>(aimWait.size()); ++weapon) {
		if (aimWait[weapon] == Turret && piece == turret && axis == Y) ContinueAim(weapon, Barrel);
		else if (aimWait[weapon] == Barrel && piece == barrel && axis == X) ContinueAim(weapon, Idle);
	}
}

bool CKT1AraCommanderScript::BlockShot(int weapon, const CUnit* target, bool)
{
	if (weapon == 1)
		return Ara::BlockShot(charge, ReadShot(), cfg.minEnergy, gs->GetLuaSimFrame(), cfg.launchDelay);
	if (weapon != 0) return false;
	return Ara::BlockGun(ReadGun(), target != nullptr, target ? target->pos.x - unit->pos.x : 0.0f,
		target ? target->pos.z - unit->pos.z : 0.0f, cfg.rangeMin, unit->weapons[0]->range);
}

void CKT1AraCommanderScript::FireWeapon(int weapon)
{
	if (!HasBlockShot(weapon)) return;
	if (weapon == 1) charge.armedAt = -1;

	float3 pos, dir;
	if (GetEmitDirPos(muzzle, pos, dir)) {
		pos = unit->GetObjectSpacePos(pos);
		dir = unit->GetObjectSpaceVec(dir);
		if (KT1::Fx::Active()) {
			KT1::Fx::Spawn("sp_muzzle_small", pos, dir, KT1::Core::Fx::Priority::Trail);
		} else {
			// Off/check FxEvents retains the Lua budget. Give its existing owner
			// the source unit and muzzle piece, without quantising the world pose.
			static const LuaHashString call("KT1AraCommanderMuzzle");
			int count = 1;
			int args[MAX_LUA_COB_ARGS] = {muzzle + 1};
			if (luaRules != nullptr) luaRules->syncedLuaHandle.Cob2Lua(call, unit, count, args);
			else args[0] = 0;
			if (args[0] == 0) {
				const auto id = explGenHandler.LoadCustomGeneratorID("sp_muzzle_small");
				explGenHandler.GenExplosion(id, pos, dir, 0, 0, 1, nullptr, ExplosionHitObject());
			}
		}
	}

	SetVisibility(flash, true);
	const int due = gs->GetLuaSimFrame() + Ara::SleepFrames(Ara::FLASH_MS, GAME_SPEED);
	if (flashFrames.empty() || flashFrames.back() != due) flashFrames.push_back(due);
	const float distance = Ara::RecoilDistance(weapon);
	MoveNow(barrel, Z, -distance);
	Move(barrel, Z, distance / Ara::RECOIL_TIME, 0);
}

void CKT1AraCommanderScript::StartBuilding(float heading, float)
{
	aimWait[0] = Idle;
	Turn(turret, Y, cfg.yaw, heading);
	SetUnitVal(INBUILDSTANCE, 1);
}

void CKT1AraCommanderScript::StopBuilding()
{
	SetUnitVal(INBUILDSTANCE, 0);
}

int CKT1AraCommanderScript::QueryNanoPiece()
{
	secondNano = !secondNano;
	return secondNano ? nano2 : nano;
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
	const int ms = Ara::DeathMillis(cfg.deathWait, cfg.deathVariation, gsRNG.NextFloat());
	deathFrame = gs->GetLuaSimFrame() + Ara::SleepFrames(ms, GAME_SPEED);
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "SoundReads.h"
#include <string_view>

#include "DrawSight.h"
#include "HudMatchReads.h"
#include "HudUnitReads.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"

#include "Game/GlobalUnsynced.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/Sound/ISound.h"
#include "System/Sound/ISoundChannels.h"

namespace KT1::SoundReads {
namespace {

template<class Map> std::string Param(const Map& params, const char* key) {
	const auto found = params.find(key);
	return found == params.end() ? std::string() : found->second;
}

IAudioChannel* ChannelOf(const std::string& name) {
	if (name == "battle" || name == "sfx") return Channels::Battle;
	if (name == "unitreply" || name == "voice") return Channels::UnitReply;
	if (name == "userinterface" || name == "ui") return Channels::UserInterface;
	return Channels::General;
}

} // namespace

Kind KindOf(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return {};
	const bool alive = !unit->isDead;
	const int ally = gu->myAllyTeam;
	if (gu->spectatingFullView || unit->allyteam == ally) return {alive, unit->unitDef->id};
	const auto los = unit->losStatus[ally];
	if ((los & (LOS_INLOS | LOS_INRADAR)) == 0) return {alive, -1};
	constexpr auto KNOWN = LOS_PREVLOS | LOS_CONTRADAR;
	if ((los & LOS_INLOS) == 0 && (los & KNOWN) != KNOWN) return {alive, 0};
	return {alive, (unit->unitDef->decoyDef == nullptr ? unit->unitDef : unit->unitDef->decoyDef)->id};
}

std::optional<UnitAt> Unit(int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr) return std::nullopt;
	const bool full = gu->spectatingFullView;
	const int ally = gu->myAllyTeam;
	const bool own = full || unit->allyteam == ally;
	const auto los = own ? 0 : unit->losStatus[ally];
	if (!own && (los & (LOS_INLOS | LOS_INRADAR)) == 0) return std::nullopt;
	constexpr auto KNOWN = LOS_PREVLOS | LOS_CONTRADAR;
	const bool typed = own || (los & LOS_INLOS) != 0 || (los & KNOWN) == KNOWN;
	const float3 at = unit->pos + (own ? float3() : unit->GetLuaErrorVector(ally, full));
	const auto* def = !typed ? nullptr : own || unit->unitDef->decoyDef == nullptr ? unit->unitDef : unit->unitDef->decoyDef;
	// Radar can supply a position inside visible terrain without revealing the unit.
	const bool inSight = !unit->IsInVoid() && (own || (los & LOS_INLOS) != 0);
	// the movement layer picks the move and death sounds
	const auto* gm = dynamic_cast<const CSupComGroundMoveType*>(unit->moveType);
	const char* layer = gm == nullptr ? nullptr : gm->GetLayerName();
	return UnitAt{def == nullptr ? 0 : def->id, unit->team, {at.x, at.y, at.z}, unit->buildProgress, inSight && !unit->isDead, inSight, layer == nullptr ? "" : layer, unit->goesQuietly};
}

bool InLos(const At& at) { return DrawSight::PosSeenBy(gu->myAllyTeam, float3(at.x, at.y, at.z)); }

std::optional<Audio::Rules::UnitFacts> Facts(int id) {
	const auto* d = unitDefHandler->GetUnitDefByID(id);
	if (d == nullptr) return std::nullopt;
	Audio::Rules::UnitFacts f;
	f.ecoCode = Param(d->customParams, "eco_code");
	f.soundFamily = Param(d->customParams, "sound_family");
	f.soundKind = Param(d->customParams, "sound_kind");
	f.soundSize = Param(d->customParams, "sound_size");
	f.soundRace = Param(d->customParams, "sound_race");
	if (f.soundRace.empty() && d->ident.race != Core::Ident::Race::None) f.soundRace = Core::Ident::RACES[static_cast<size_t>(d->ident.race)];
	f.command = Param(d->customParams, "command_unit") == "1";
	f.plant = Param(d->customParams, "plant") == "1";
	f.defence = Param(d->customParams, "defence") == "1";
	f.canFly = d->canfly;
	f.factory = d->IsFactoryUnit();
	f.building = d->IsBuildingUnit();
	f.builder = d->IsBuilderUnit();
	const auto* move = d->pathType == -1u ? nullptr : moveDefHandler.GetMoveDefByPathType(d->pathType);
	f.naval = d->floatOnWater || (move != nullptr && move->speedModClass == MoveDef::Ship);
	f.hover = move != nullptr && move->speedModClass == MoveDef::Hover;
	f.armed = d->HasWeapons();
	f.speed = d->speed;
	f.health = d->health;
	return f;
}

std::optional<Audio::Rules::WeaponFacts> Weapon(int id) {
	const auto* w = weaponDefHandler->GetWeaponDefByID(id);
	if (w == nullptr) return std::nullopt;
	return Audio::Rules::WeaponFacts{w->type, Param(w->customParams, "fx_class"), Param(w->customParams, "fx_variant"), w->damages.Get(0)};
}

bool Play(const std::string& item, float volume, const std::optional<At>& at, const std::string& channel) {
	const auto id = sound->GetSoundId(item);
	if (id == 0) return false;
	auto* out = ChannelOf(channel);
	if (at) out->PlaySample(id, float3(at->x, at->y, at->z), float3(), volume);
	else out->PlaySample(id, volume);
	return true;
}

void PlaySelect(int unit) {
	if (const CUnit* u = unitHandler.GetUnit(unit); u != nullptr) Channels::UnitReply->PlayRandomSample(u->unitDef->sounds.select, u);
}
void PauseMatch(bool paused) {
	for (IAudioChannel* channel : {Channels::Battle, Channels::General, Channels::UnitReply, Channels::BGMusic})
		if (channel != nullptr) channel->SetPaused(paused);
}

int Random(int n) { return n <= 1 ? 0 : static_cast<int>(guRNG.NextInt(n)); }
int ConfigInt(const std::string& key, int def) { return configHandler->IsSet(key) ? configHandler->GetIntSafe(key, def) : def; }
void SetConfigInt(const std::string& key, int value) {
	HudMatch::SetConfig(key.c_str(), std::to_string(value));
}
ShotUnit SelectedShotUnit(int team, const std::vector<int>& selected) {
	if (!teamHandler.IsValidTeam(team) || team != gu->myTeam) return {};
	for (const int id: selected) {
		const auto* unit = unitHandler.GetUnit(id);
		if (unit == nullptr || unit->team != team || unit->isDead || unit->beingBuilt || !unit->commandAI || !unit->unitDef->canManualFire ||
			Param(unit->unitDef->customParams, "command_unit") != "1") continue;
		const bool held = unit->IsStunned() || unit->GetTransporter() || HudUnits::Rule(unit->id, "cmd_arriving").value_or(0) != 0;
		// Commander::ShotFrame keeps the player's button disabled during
		// cooldown, including when energy never fell below the threshold.
		for (const auto* cmd: unit->commandAI->GetPossibleCommands())
			if (cmd->id == CMD_MANUALFIRE) return {id, !held && !cmd->disabled};
	}
	return {};
}
std::string MapName() { return mapInfo->map.name; }

} // namespace KT1::SoundReads

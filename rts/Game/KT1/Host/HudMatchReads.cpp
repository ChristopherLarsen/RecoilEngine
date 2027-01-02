/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudMatchReads.h"
#include "HostLeaves.h"

#include "ExternalAI/SkirmishAIHandler.h"
#include "Game/Camera/CameraController.h"
#include "Game/CameraHandler.h"
#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Common/Utf8File.h"
#include "Game/KT1/Core/Front/ReplayLost.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Rules/MatchEnd/MatchEndApi.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Game/SelectedUnitsHandler.h"
#include "Game/SupComLocalView.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaHandleSynced.h"
#include "Lua/LuaRulesParams.h"
#include "Lua/LuaUtils.h"
#include "Map/MapInfo.h"
#include "Net/GameServer.h"
#include "Net/Protocol/NetProtocol.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/LoadSave/DemoRecorder.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/Team.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/Config/ConfigHandler.h"
#include "System/GlobalConfig.h"

#include <algorithm>
#include <cmath>

namespace KT1::HudMatch {
namespace {

HudKit::Value Param(const LuaRulesParams::Params& params, const std::string& key, int mask) {
	const auto found = params.find(key);
	if (found == params.end() || !(found->second.los & mask)) return std::monostate{};
	return std::visit([](const auto& value) -> HudKit::Value {
		using T = std::decay_t<decltype(value)>;
		if constexpr (std::is_same_v<T, float> || std::is_same_v<T, bool> || std::is_same_v<T, std::string>) return value;
		else return std::monostate{};
	}, found->second.value);
}

HudPlayer Of(int id, const CPlayer& player) {
	HudPlayer out;
	out.id = id;
	out.team = player.team;
	out.name = player.name;
	out.active = player.active;
	out.spectator = player.spectator;
	out.missing = !player.active && gs->PreSimFrame();
	const bool loading = out.missing && player.ping == static_cast<int>(PATHING_FLAG);
	out.ping = loading ? 0.0f : player.ping * 0.001f;   // DESIGN: the engine's milliseconds in seconds, as GetPlayerInfo
	out.ping = std::max(out.ping, HostLeaves::Client::Silence(id));   // the host cannot report its own silence
	out.load = player.cpuUsage;
	return out;
}

} // namespace

std::optional<HudArmy> Army(int id) {
	if (!teamHandler.IsValidTeam(id)) return std::nullopt;
	const auto* team = teamHandler.Team(id);
	if (team == nullptr) return std::nullopt;
	HudArmy out;
	out.team = id;
	out.leader = team->GetLeader();
	out.allyTeam = teamHandler.AllyTeam(id);
	out.dead = team->isDead;
	out.gaia = gs->useLuaGaia && id == teamHandler.GaiaTeamID();
	out.mutual = teamHandler.AlliedTeams(OwnTeam(), id) && teamHandler.AlliedTeams(id, OwnTeam());
	if (const auto* side = team->GetSideName()) out.side = side;
	for (int c = 0; c < 3; ++c)   // DESIGN: the Lua floors the byte's share of 255, times 255
		out.rgb[c] = static_cast<unsigned>(std::floor(team->color[c] / 255.0f * 255.0f));   // DESIGN: byte range
	out.ai = KT1::MatchEndApi::Computer(id);   // DS-000059: an army the computer took over shows as AI too
	if (skirmishAIHandler.HasSkirmishAIsInTeam(id)) {
		const auto& ais = skirmishAIHandler.GetSkirmishAIsInTeam(id);
		if (const auto* ai = ais.empty() ? nullptr : skirmishAIHandler.GetSkirmishAI(ais.front())) out.name = ai->name;
		if (!out.name.empty()) return out;
	}
	if (playerHandler.IsValidPlayer(out.leader)) {
		if (const auto* player = playerHandler.Player(out.leader)) out.name = player->name;
	}
	if (out.name.empty()) out.name = "Army " + std::to_string(id);
	return out;
}

std::vector<HudArmy> Armies() {
	std::vector<HudArmy> out;
	for (int id = 0; id < teamHandler.ActiveTeams(); ++id) {
		if (auto army = Army(id)) out.push_back(std::move(*army));
	}
	return out;
}

std::vector<HudPlayer> Players() {
	std::vector<HudPlayer> out;
	for (int id = 0; id < static_cast<int>(playerHandler.ActivePlayers()); ++id) {
		if (const auto* player = playerHandler.Player(id)) out.push_back(Of(id, *player));
	}
	return out;
}

std::optional<HudPlayer> Player(int id) {
	if (!playerHandler.IsValidPlayer(id)) return std::nullopt;
	const auto* player = playerHandler.Player(id);
	if (player == nullptr) return std::nullopt;
	return Of(id, *player);
}

bool HostSilent(int seconds) { return clientNet != nullptr && clientNet->CheckTimeout(seconds); }

int MyTeam() { return gu->myTeam; }
int OwnTeam() { return gu->spectating || gu->myPlayingTeam < 0 ? gu->myTeam : gu->myPlayingTeam; }
int OwnAllyTeam() { return teamHandler.AllyTeam(OwnTeam()); }
bool MayFocus(int team) { return SupComLocalView::MayFocus(team); }
bool Focus(int team) { return SupComLocalView::Focus(team); }
int MyAllyTeam() { return gu->myAllyTeam; }
int MyPlayer() { return gu->myPlayerNum; }
bool Watches() { return gu->spectating && gu->myPlayingTeam < 0; }
bool Spectating() { return gu->spectating; }
bool Plays(int player) { return SupComLocalView::StillPlays(player); }
bool FullView() { return gu->spectatingFullView; }
bool Replay() { return gameSetup->hostDemo; }
std::string LocalSave() {
	return game == nullptr || Replay() ? std::string() : game->LoadedSavePath();
}
std::string LocalReplay() {
	// A remote viewer receives the host's path in the script. Only the
	// server that opened the demo can resolve that filename locally.
	if (!Replay() || gameServer == nullptr || gameSetup->demoName.empty()) return {};
	return CFileHandler::GetFileAbsolutePath(gameSetup->demoName, SPRING_VFS_PWD_ALL);
}
bool Cheating() { return gs->cheatEnabled; }
bool Paused() { return gs->paused; }
// The server toggles a replay's pause on each request and tells the clients only in words; the pause command flips
// game->paused at once with the request it sends.
bool ReplayPaused() { return Replay() && game != nullptr && game->paused; }
float WantedSpeed() { return gs->wantedSpeedFactor; }
float ActualSpeed() { return gs->speedFactor; }
int Frame() { return gs->GetLuaSimFrame(); }
float FramesPerSecond() { return GAME_SPEED; }
float Seconds() { return gs->GetLuaSimFrame() * INV_GAME_SPEED; }
bool Allied(int a, int b) { return teamHandler.AlliedTeams(a, b); }
std::string MapName() { return mapInfo->map.name; }
std::string SetupText() { return gameSetup != nullptr ? gameSetup->setupText : std::string(); }
bool ReplayLost() {
	auto* recorder = clientNet == nullptr ? nullptr : clientNet->GetDemoRecorder();
	if (recorder == nullptr || !recorder->Started()) return false;   // nothing is recorded: a replay, or the recording is switched off
	std::error_code failed;
	const auto file = Core::Utf8File::Path(dataDirsAccess.LocateFile(recorder->GetName(), FileQueryFlags::WRITE));
	const auto disk = std::filesystem::space(file.parent_path(), failed);
	return Core::Front::ReplayLost(recorder->IsValid(), recorder->GetSize(), failed ? UINT64_MAX : disk.available);
}
std::string DemoName() {
	auto* recorder = clientNet == nullptr ? nullptr : clientNet->GetDemoRecorder();
	if (recorder == nullptr || !recorder->IsValid()) return {};   // no file: there is nothing to name
	const auto& path = recorder->GetName();
	return path.substr(path.find_last_of("/\\") + 1);
}

HudKit::Value GameParam(const char* key) {
	return Param(CSplitLuaHandle::GetGameParams(), key, LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK);
}

HudKit::Value TeamParam(lua_State* L, int id, const std::string& key) {
	if (game == nullptr || !teamHandler.IsValidTeam(id)) return std::monostate{};
	const auto* team = teamHandler.Team(id);
	if (team == nullptr) return std::monostate{};
	int mask = LuaRulesParams::RULESPARAMLOS_PUBLIC;
	if (LuaUtils::IsAlliedTeam(L, id) || id == OwnTeam() || game->IsGameOver()) mask |= LuaRulesParams::RULESPARAMLOS_PRIVATE_MASK;
	else if (teamHandler.AlliedTeams(id, CLuaHandle::GetHandleReadTeam(L))) mask |= LuaRulesParams::RULESPARAMLOS_ALLIED_MASK;
	return Param(team->modParams, key, mask);
}

float Float(const HudKit::Value& value, float def) {
	const auto* f = std::get_if<float>(&value);
	return f == nullptr ? def : *f;
}
bool IsOne(const HudKit::Value& value) {
	const auto* f = std::get_if<float>(&value);
	return f != nullptr && *f == 1.0f;
}
std::string String(const HudKit::Value& value) {
	const auto* s = std::get_if<std::string>(&value);
	return s == nullptr ? std::string() : *s;
}

std::string ModOption(const std::string& key) {
	const auto& options = gameSetup->GetModOptionsCont();
	const auto found = options.find(key);
	return found == options.end() ? std::string() : found->second;
}

std::vector<std::pair<std::string, std::string>> ModOptions() {
	std::vector<std::pair<std::string, std::string>> out;
	for (const auto& [key, value]: gameSetup->GetModOptionsCont()) out.emplace_back(key, value);
	return out;
}

std::optional<Stored> Resources(lua_State* L, int id, bool metal) {
	if (!teamHandler.IsValidTeam(id) || !LuaUtils::IsAlliedTeam(L, id)) return std::nullopt;
	const auto* team = teamHandler.Team(id);
	if (team == nullptr) return std::nullopt;
	return metal ? Stored{team->res.metal, team->resStorage.metal} : Stored{team->res.energy, team->resStorage.energy};
}

std::vector<int> Selection() {
	const auto& units = selectedUnitsHandler.selectedUnits;
	return std::vector<int>(units.begin(), units.end());
}

void ClearSelection() { selectedUnitsHandler.ClearSelected(); }

UnitFacts Unit(lua_State* L, int id) {
	const auto* unit = unitHandler.GetUnit(id);
	if (unit == nullptr || !LuaUtils::IsAllyUnit(L, unit)) return {};
	UnitFacts out;
	out.valid = true;
	out.x = unit->pos.x;
	out.y = unit->pos.y;
	out.z = unit->pos.z;
	out.health = unit->health;
	out.maxHealth = unit->maxHealth;
	out.build = unit->buildProgress;
	return out;
}

DefFacts Def(int id) {
	const auto* def = unitDefHandler->GetUnitDefByID(id);
	if (def == nullptr) return {};
	DefFacts out;
	out.valid = true;
	const auto found = def->customParams.find("command_unit");
	out.commandUnit = found != def->customParams.end() && found->second == "1";
	const auto effect = def->customParams.find("presentation");
	// a marker that does not move and has no yard map is no structure: "Construction complete: vision point" came at each split shell
	out.presentation = (effect != def->customParams.end() && effect->second == "1") || (def->IsImmobileUnit() && !def->IsBuildingUnit());
	out.fixed = def->IsImmobileUnit() || def->IsBuildingUnit() || def->speed == 0.0f;
	out.title = HudData::UnitName(def->name, def->humanName);
	return out;
}

std::string Config(const char* key) { return configHandler->GetStringSafe(key, ""); }
void SetConfig(const char* key, const std::string& value) {
	configHandler->EnableWriting(globalConfig.luaWritableConfigFile);
	configHandler->SetString(key, value);
	configHandler->EnableWriting(true);
}

Camera CameraState() {
	Camera out;
	CCameraController::StateMap state;
	camHandler->GetState(state);
	out.name = camHandler->GetCurrentController().GetName();
	for (const auto& [key, value]: state) out.state[key] = value;
	return out;
}

} // namespace KT1::HudMatch

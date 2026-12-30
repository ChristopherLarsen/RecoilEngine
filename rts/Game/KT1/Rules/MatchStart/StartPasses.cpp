/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: its two passes among the Lua gadgets (H07), at the places of mch_start.lua ("Match start", layer -20) and
// game_spawn.lua ("M0 spawn", layer 0).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cctype>
#include <utility>

#include "Game/GameSetup.h"
#include "Game/KT1/Host/OrderAsk.h"
#include "Game/KT1/Core/MatchStart/Seats.h"
#include "Game/KT1/Core/MatchStart/Showcase.h"
#include "Game/KT1/Core/Placement/TerrainHeights.h"
#include "Map/MapDamage.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Game/KT1/Rules/Commander/CommanderApi.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Rules/MatchStart/MatchStartRule.h"
#include "Game/KT1/Rules/Orders/OrdersInternal.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Map/MapInfo.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/SideParser.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"
#include "System/StringUtil.h"

namespace KT1 {

namespace MS = Core::MatchStart;

namespace {

constexpr const char* START = "Match start";
constexpr const char* SPAWN = "M0 spawn";
constexpr double START_LAYER = -20, SPAWN_LAYER = 0;   // KT1 lint: allow double,number-label the gadgets' layers
constexpr float ELMOS = 8, MINUTE = 60;                // DESIGN: a map unit; seconds
constexpr const char* PREBUILT_FILE = "mapconfig/mch_prebuilt.lua";   // a map's, as map makers write it

int32_t DefOf(const std::string& name) {
	const UnitDef* d = name.empty() ? nullptr : unitDefHandler->GetUnitDefByName(name);
	return d != nullptr ? d->id : -1;                  // DESIGN: none
}
// every run of letters, digits and "_" (Lua's "[%w_]+")
std::vector<std::string> Names(const std::string& text) {
	std::vector<std::string> out;
	std::string now;
	for (const char c : text + " ") {
		if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_') now += c;
		else if (!now.empty()) out.push_back(std::exchange(now, {}));
	}
	return out;
}
bool Digits(const std::string& s) { return !s.empty() && s.size() < 7 && s.find_first_not_of("0123456789") == std::string::npos; }   // DESIGN: fits an int
std::string Trim(const std::string& s) {
	const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
// the option start_spots, "team:spot, ...": pairs
std::vector<int32_t> Chosen(const std::string& text) {
	std::vector<int32_t> out;
	for (size_t from = 0; from <= text.size();) {
		const size_t to = std::min(text.find(',', from), text.size());
		const std::string pair = text.substr(from, to - from);
		const size_t colon = pair.find(':');
		if (colon != std::string::npos) {
			const std::string t = Trim(pair.substr(0, colon)), i = Trim(pair.substr(colon + 1));
			if (Digits(t) && Digits(i)) {
				out.push_back(std::stoi(t));
				out.push_back(std::stoi(i));
			}
		}
		from = to + 1;
	}
	return out;
}
// the map list's start spots (data/map_list.json, a list), where it has enough for the armies
std::vector<MS::Place> ListedSpots(size_t armies) {
	std::vector<MS::Place> out;
	std::string text, error;
	CFileHandler file("data/map_list.json", SPRING_VFS_ZIP);   // the archives alone, a game folder included: every client reads the same
	Data::Node root;
	if (!file.FileExists() || !file.LoadStringData(text) || !Data::ReadObject("{\"list\":" + text + "}", root, error)) return out;
	const Data::Node* list = root.Find("list");
	if (list == nullptr) return out;
	for (const Data::Node& m : list->items) {
		const Data::Node* spots = MatchFacts::At(&m, "startSpots");
		if (MatchFacts::Text(&m, "name") != mapInfo->map.name || spots == nullptr) continue;
		out.clear();
		for (const Data::Node& p : spots->items) {
			const bool pair = p.items.size() > 1 && p.kind == Data::Node::Kind::List;
			const float x = MatchFacts::Number(pair ? &p.items[0] : MatchFacts::At(&p, "x"), 0);
			const float z = MatchFacts::Number(pair ? &p.items[1] : MatchFacts::At(&p, "z"), 0);
			out.push_back({x, CGround::GetHeightReal(x, z), z});
		}
		if (out.size() >= armies) return out;
	}
	return {};
}
// PARITY:15-060 the map list's no-rush circle in map units (data/map_list.json "noRushRadius"; "noRushOffsets": one [dx, dz]
// per start spot, the circle's centre off the start point), as the original map's NoRushRadius and NoRushOffsetX/Z_ARMY_n
MS::NoRushMap ListedNoRush() {
	MS::NoRushMap out;
	std::string text, error;
	CFileHandler file("data/map_list.json", SPRING_VFS_ZIP);
	Data::Node root;
	if (!file.FileExists() || !file.LoadStringData(text) || !Data::ReadObject("{\"list\":" + text + "}", root, error)) return out;
	const Data::Node* list = root.Find("list");
	if (list == nullptr) return out;
	for (const Data::Node& m : list->items) {
		if (MatchFacts::Text(&m, "name") != mapInfo->map.name) continue;
		if (const Data::Node* radius = MatchFacts::At(&m, "noRushRadius")) out.radius = MatchFacts::Number(radius, 0);
		const Data::Node* offsets = MatchFacts::At(&m, "noRushOffsets");
		if (offsets == nullptr) return out;
		for (const Data::Node& p : offsets->items) {
			const bool pair = p.items.size() > 1 && p.kind == Data::Node::Kind::List;
			out.offsets.push_back({MatchFacts::Number(pair ? &p.items[0] : nullptr, 0), MatchFacts::Number(pair ? &p.items[1] : nullptr, 0)});
		}
		return out;
	}
	return out;
}
// an exhibit of the water strip: a ship or submarine, or a structure that needs water
bool OfTheSea(const UnitDef& d) {
	const auto* move = d.IsGroundUnit() ? moveDefHandler.GetMoveDefByPathType(d.pathType) : nullptr;
	return d.minWaterDepth > 0 || (move && move->speedModClass == MoveDef::Ship);
}
// the ground the land exhibits stand on, made flat before the first is placed
void LevelField() {
	const Core::Placement::Foundation field{0, 0, mapDims.mapx, mapDims.mapy - MS::FIELD_END / SQUARE_SIZE};
	const float* heights = readMap->GetCornerHeightMapSynced();
	if (field.Level(true, [heights](int x, int z) { return heights[z * mapDims.mapxp1 + x]; },
			[](int x, int z, float h) { readMap->SetHeight(z * mapDims.mapxp1 + x, h); }))
		IMapDamage::RefreshTerrain(field.x0, field.x1, field.z0, field.z1);
}

void Showcase(int team) {
	std::vector<MS::Exhibit> units;
	for (const auto& d : unitDefHandler->GetUnitDefsVec()) {
		if (d.id <= 0) continue;
		// Use the live roster, including replacement models and commanders.
		// Test fixtures can share a model and even an economy code.
		const bool commander = d.name.ends_with("_cmd_01");
		const auto code = d.customParams.find(commander ? "parity_code" : "eco_code");
		if (code == d.customParams.end() || code->second.empty()) continue;
		if (!commander) {
			if (d.name.size() < 4 || d.name[0] != 't' || d.name[1] < '1' || d.name[1] > '4' || d.name[2] != '_') continue;
			auto key = StringToLower(code->second);
			std::replace(key.begin(), key.end(), '-', '_');
			if (key != d.name) continue;
		}
		MS::Exhibit e{code->second, d.id, int(d.xsize * SQUARE_SIZE), int(d.zsize * SQUARE_SIZE), OfTheSea(d)};
		// on land the model counts too: a large aircraft reaches far past its footprint
		if (const S3DModel* m = e.naval ? nullptr : d.LoadModel(); m != nullptr) {
			e.width = std::max(e.width, int(2 * std::max(m->maxs.x, -m->mins.x)));
			e.depth = std::max(e.depth, int(2 * std::max(m->maxs.z, -m->mins.z)));
		}
		units.push_back(std::move(e));
	}
	LevelField();
	MS::Arrange(units, mapDims.mapx * SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE);
	int placed = 0;
	for (const auto& e : units) {
		const auto* def = unitDefHandler->GetUnitDefByID(e.def);
		const CUnit* u = e.x < 0 ? nullptr : Doors::Create(def, e.x, CGround::GetHeightReal(e.x, e.z), e.z, FACING_SOUTH, team);
		if (u == nullptr) {
			LOG_L(L_ERROR, "[SHOWCASE] could not place %s", e.code.c_str());
			continue;
		}
		const auto* hull = dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
		if (hull != nullptr && MS::GalleryRaises(hull->IsSubmarine(), hull->IsSubmergedOrdered())) Orders::Internal::SetDive(u->id, false);
		++placed;
	}
	LOG("[SHOWCASE] check SPAWN-ALL %s placed=%d roster=%d", placed > 0 && placed == int(units.size()) ? "PASS" : "FAIL", placed, int(units.size()));
}

// once every hull has had time to rise: each exhibit of the water strip that is not where it belongs, then the verdict
void ShowcaseAfloat(int team) {
	int afloat = 0, seaBed = 0, sunk = 0;
	for (const int32_t id : Doors::TeamUnits(team)) {
		const CUnit* u = Doors::Unit(id);
		if (u == nullptr || u->isDead || !OfTheSea(*u->unitDef)) continue;
		const float floor = CGround::GetHeightReal(u->pos.x, u->pos.z);
		const MS::Berth berth = MS::BerthOf(u->pos.y, floor, !u->FloatOnWater());
		(berth == MS::Berth::Afloat ? afloat : berth == MS::Berth::SeaBed ? seaBed : sunk) += 1;
		LOG("[SHOWCASE] berth %s %s y=%.2f floor=%.2f", berth == MS::Berth::Sunk ? "SUNK" : berth == MS::Berth::SeaBed ? "seabed" : "afloat",
			u->unitDef->name.c_str(), u->pos.y, floor);
	}
	LOG("[SHOWCASE] check NAVAL-AFLOAT %s afloat=%d seabed=%d sunk=%d", sunk == 0 && afloat > 0 ? "PASS" : "FAIL", afloat, seaBed, sunk);
}

// the side's start unit, else the first side's
std::string StartUnit(int32_t team) {
	const std::string side = teamHandler.Team(team)->GetSideName();
	const std::string unit = side.empty() ? std::string() : sideParser.GetStartUnit(side);
	if (!unit.empty()) return unit;
	return sideParser.GetCount() > 0 ? sideParser.GetStartUnit(0u) : std::string();
}
// the race's letter (eco_values.lua FactionOf): the last of its start unit's code, lower case
std::string RaceLetter(const std::string& unit) {
	const UnitDef* d = unitDefHandler->GetUnitDefByName(unit);
	if (d == nullptr) return "a";
	// the command units of the other factions carry their code as parity_code (units/m3_commanders.lua), not eco_code
	for (const char* key : {"eco_code", "parity_code"}) {
		const auto code = d->customParams.find(key);
		if (code != d->customParams.end() && !code->second.empty()) return StringToLower(code->second.substr(code->second.size() - 1));
	}
	return "a";
}
} // namespace

// the further players of each common army, as the script gives them
std::vector<MS::Seat> MatchStart::Further() {
	if (MatchOptionsApi::Text("army_control", "") != "common") return {};
	std::map<int32_t, int32_t> players;
	for (const auto& p : CGameSetup::GetPlayerStartingData()) if (!p.spectator && teamHandler.IsValidTeam(p.team)) ++players[p.team];
	for (const auto& bot : gameSetup->GetAIStartingDataCont()) players.erase(bot.team);   // 15-042: computers share with nobody
	return MS::FurtherSeats(MatchFacts::Given("common_players").value_or(""), players);
}

int32_t MatchStartApi::Seats(int32_t team) {
	const std::vector<MS::Seat> further = MatchStart::Further();
	return 1 + static_cast<int32_t>(std::count_if(further.begin(), further.end(), [team](const MS::Seat& s) { return s.team == team; }));
}

bool MatchStartApi::PrebuiltBase() {
	const auto v = MatchFacts::Given("start_base");
	return v == "1" || v == "true";
}

void MatchStart::LuaPasses(std::vector<LuaPass>& out) const {
	if (MatchFacts::SetupMenu()) return;                // the skirmish setup screen: no armies
	out.push_back({START, START_LAYER, {"Initialize", "GameStart", "GameFrame", "AllowCommand"}});
	out.push_back({SPAWN, SPAWN_LAYER, {"GameStart"}});
}

void MatchStart::RunPass(const std::string& pass, int f) {
	if (f >= 1) Begin();
	if (pass == START && f == static_cast<int>(MS::RISE_SECONDS * GAME_SPEED) && MatchFacts::Option("kt1_showcase") == "1")
		if (const auto teams = Teams(); !teams.empty()) ShowcaseAfloat(teams.front());
	// Scenario units can be placed by other GameStart callbacks. Remove
	// only the initial civilian groups, without wrecks or touching Gaia.
	if (f != 1 || MatchOptionsApi::Get("civilians") != Core::MatchOptions::Value::Bool(false)) return;
	for (int32_t t = 0; t < teamHandler.ActiveTeams(); ++t) {
		if (t == teamHandler.GaiaTeamID() || !Civilian(t)) continue;
		for (const int32_t id : Doors::TeamUnits(t))
			if (CUnit* u = Doors::Unit(id); u != nullptr && u->team == t && !u->isDead) Doors::Kill(*u, false, true);
	}
}

int MatchStart::PassCallIn(const std::string& pass, const std::string& callin, lua_State* L, int first) {
	if (pass == SPAWN) SpawnAll();
	else if (callin == "Initialize") OptionLayout();
	else if (callin == "GameStart") Begin();
	else {                                              // AllowCommand: unit, def, team, command, parameters (R9)
		constexpr int TEAM = 2, COMMAND = 3, PARAMS = 4;   // DESIGN: the call-in's arguments
		const int cmd = luaL_checkint(L, first + COMMAND);
		std::vector<float> params;
		// Commands inserted into the queue carry three header fields before their target.
		constexpr int MAX_TARGET = 7;   // DESIGN: insert header plus an area order
		const bool active = state.protectSteps > static_cast<float>(gs->GetLuaSimFrame());
		const int n = active && lua_istable(L, first + PARAMS)
			? std::min(MAX_TARGET, static_cast<int>(lua_objlen(L, first + PARAMS))) : 0;
		for (int i = 1; i <= n; ++i) {
			lua_rawgeti(L, first + PARAMS, i);
			params.push_back(lua_tofloat(L, -1));
			lua_pop(L, 1);
		}
		lua_pushboolean(L, Allow(luaL_checkint(L, first + TEAM), cmd, params));
		return 1;
	}
	return 0;
}

OrderAnswer MatchStart::PassAllow(const std::string&, const OrderAsk&) {   // R9: only while the start is protected
	return state.protectSteps > static_cast<float>(gs->GetLuaSimFrame()) ? OrderAnswer::Ask : OrderAnswer::Nothing;
}

void MatchStart::OptionLayout() {   // mch_start.lua Layout: the options' layout
	const auto times = MatchFacts::Table("gamedata/match_times");
	const Data::Node* v = MatchFacts::At(times ? &*times : nullptr, "start");
	state.revealed = MatchOptionsApi::Yes("start_revealed");
	state.protectSteps = MatchOptionsApi::Number("protect_time", 0) * MINUTE * static_cast<float>(GAME_SPEED);
	noRushMap = ListedNoRush();
	// DS-000263: the map's own first, then the development roster's default (not on the design data set), then the shipped table's
	const auto roster = MatchFacts::Design() ? std::nullopt : MatchFacts::Table("gamedata/mch_recall_roster");
	const float listed = MatchFacts::Number(roster ? &*roster : nullptr, "protect_radius", MatchFacts::Number(v, "protect_radius", 0));
	state.protectRadius = MS::NoRushRadius(noRushMap, listed);
	MS::Spec spec;
	spec.mode = MatchOptionsApi::Text("start_assignment", "fixed");
	spec.autoTeam = MatchOptionsApi::Text("auto_team", "none");
	const auto raw = MatchFacts::Given("start_mode").value_or("");
	if (MatchFacts::Given("spawn") == "balanced_reveal_mirrored" || raw == "balanced_mirrored") {
		spec.mode = "balanced_mirrored";
		state.revealed = true;
	}
	const std::optional<float> seed = MatchFacts::ToNumber(MatchFacts::Option("mch_seed"));
	// DESIGN: the lobby's; else drawn from the match's synced random numbers when the layout is a random one
	spec.seed = layoutSeed.For(spec.mode, seed, [] { return static_cast<float>(1 + gsRNG.NextInt(1000000)); });
	spec.flexTolerance = MatchFacts::Number(v, "flex_tolerance", 0);
	const std::vector<int32_t> teams = Teams();
	const auto choices = Chosen(MatchFacts::Given(spec.mode == "fixed" ? "start_spots" : "start_group_points").value_or(""));
	const size_t further = Further().size();   // a common army's further players have spots too
	if (!choices.empty() || spec.mode == "balanced_mirrored" || further > 0) {
		for (const auto& spot : ListedSpots(teams.size() + further)) spec.points.push_back({spot.x, spot.z});
		spec.preferred.resize(teams.size());
		for (size_t i = 0; i + 1 < choices.size(); i += 2) {
			const auto team = std::find(teams.begin(), teams.end(), choices[i]);
			if (team != teams.end()) spec.preferred[team - teams.begin()] = choices[i + 1] + 1;
		}
	}
	for (const int32_t t : teams) {
		// Unlocked lobby teammates have separate allyTeam ids, but start
		// mutually allied. Keep that initial grouping for the shuffle.
		const auto ally = std::find_if(teams.begin(), teams.end(), [t](int32_t u) {
			return t == u || (teamHandler.AlliedTeams(t, u) && teamHandler.AlliedTeams(u, t));
		});
		spec.alliances.push_back(*ally);
		const auto& keys = teamHandler.Team(t)->GetAllValues();
		const auto it = keys.find("rating");
		const std::optional<float> rating = it != keys.end() ? MatchFacts::ToNumber(it->second) : std::nullopt;
		spec.armies.push_back({rating.has_value(), rating.value_or(0.0f)});
	}
	const MS::Layout l = MakeLayout(spec);
	if (!state.hasLayout || (spec.mode == "fixed" && !MatchOptionsApi::Given("start_assignment"))) return;
	std::string text;
	for (size_t i = 0; i < teams.size(); ++i)
		text += (text.empty() ? "" : ", ") + ("army " + std::to_string(teams[i])) + " -> point " + std::to_string(i < l.pointOf.size() ? l.pointOf[i] : 0);
	LOG("[MCH] start layout (%s): %s", spec.mode.c_str(), text.c_str());
}

// R7: the map's list at each army's point; the development option mch_prebuilt_fixture: one list for every point
std::vector<std::vector<std::string>> MatchStart::PrebuiltLists(size_t points) const {
	std::vector<std::vector<std::string>> out(points);
	if (CFileHandler::FileExists(PREBUILT_FILE, SPRING_VFS_ZIP)) {
		LuaParser parser(PREBUILT_FILE, SPRING_VFS_ZIP, SPRING_VFS_ZIP);
		if (!parser.Execute()) return out;
		const LuaTable root = parser.GetRoot();
		for (size_t i = 0; i < points; ++i) {
			const LuaTable list = root.SubTable(static_cast<int>(i) + 1);
			for (int k = 1; k <= list.GetLength(); ++k) out[i].push_back(list.GetString(k, ""));
		}
	} else if (const std::string fixture = MatchFacts::Option("mch_prebuilt_fixture"); !fixture.empty()) {
		for (auto& list : out) list = Names(fixture);
	}
	return out;
}

void MatchStart::Begin() {
	if (state.begun) return;
	state.begun = true;
	if (!state.fixture) OptionLayout();                 // the start positions are final at the start
	if (!MatchOptionsApi::Yes("prebuilt")) return;
	const std::vector<int32_t> teams = Teams();
	size_t count = teams.size();
	for (const auto& [team, p] : state.pointOf) if (p > 0) count = std::max(count, static_cast<size_t>(p));
	for (const MS::Seated& s : seated) if (s.point > 0) count = std::max(count, static_cast<size_t>(s.point));
	const auto lists = PrebuiltLists(count);
	int32_t made = 0;
	for (const int32_t t : teams) {
		const auto p = state.pointOf.find(t);
		if (p == state.pointOf.end() || p->second < 1 || static_cast<size_t>(p->second) > lists.size()) continue;
		std::vector<int32_t> defs;
		for (const std::string& name : lists[static_cast<size_t>(p->second) - 1]) defs.push_back(DefOf(name));
		if (!defs.empty()) made += Prebuilt(t, defs);
	}
	for (const MS::Seated& s : seated) {                    // each further player's own list, at their own spot
		if (s.point < 1 || static_cast<size_t>(s.point) > lists.size()) continue;
		std::vector<int32_t> defs;
		for (const std::string& name : lists[static_cast<size_t>(s.point) - 1]) defs.push_back(DefOf(name));
		if (!defs.empty()) made += Prebuilt(s.team, defs, &s.at);
	}
	if (made > 0) LOG("[MCH] prebuilt start: %d units created", made);
}

void MatchStart::SpawnAll() {   // game_spawn.lua GameStart
	const std::vector<int32_t> teams = Teams();
	// The labels, prebuilt lists, protection offsets and commanders must
	// all use the same selected point, including on partially filled maps.
	Begin();
	if (!teams.empty() && MatchFacts::Option("kt1_showcase") == "1") {
		Showcase(teams.front());
		return;
	}
	state.spawned = state.positions;
	const bool base = MatchStartApi::PrebuiltBase();
	std::vector<MS::Point> points;
	if (base) for (const auto& p : MatchFacts::MapPoints()) points.push_back({p.x, p.z});
	for (const int32_t t : teams) {
		std::string name = StartUnit(t);
		const auto at = state.spawned.find(t);
		if (name.empty() || at == state.spawned.end() || !(at->second.x >= 0)) continue;
		const MS::Place place = at->second;
		CommanderApi::BaseStores(t);
		const auto SpawnOne = [&](const MS::Place& where) {   // one player's commander, with its base where prebuilt
			const std::string race = base ? RaceLetter(name) : "";
			const auto Own = [&race](const char* kind) {    // the faction's own where profiled, else the Human one
				const int32_t id = DefOf(std::string("t1_") + kind + "_" + race);
				return id >= 0 ? id : DefOf(std::string("t1_") + kind + "_a");
			};
			StartArmy army = {t, DefOf(name)};
			if (base) army = {t, DefOf(name), Own("fac_land"), Own("pgen"), Own("mex")};
			const int32_t id = MatchStart::Spawn(army, base, points, &where);
			const CUnit* u = Doors::Unit(id);
			const std::string shown = u != nullptr ? std::to_string(id) : "nil";
			LOG("[M0] spawned %s (unit %s) for team %d at %.0f, %.0f heading %d", name.c_str(), shown.c_str(), t, where.x, where.z, u != nullptr ? static_cast<int>(u->heading) : 0);
		};
		SpawnOne(place);
		for (const MS::Seated& s : seated) {
			if (s.team != t) continue;
			const std::string own = s.side.empty() ? std::string() : sideParser.GetStartUnit(s.side);
			name = own.empty() ? StartUnit(t) : own;
			SpawnOne(s.at);
		}
	}
}

// PARITY:lua.nx2 lua/simInit.lua:49-75, 329-331: the start positions are by army, one for each player, before and after the merge
std::vector<MatchStartApi::FurtherStart> MatchStartApi::FurtherStarts(int32_t team) {
	std::vector<FurtherStart> out;
	const MatchStart* r = MatchStart::Find();
	if (r == nullptr) return out;
	std::vector<std::string> names;   // the team's players in script order: the first is the army's, the rest the seats'
	for (const auto& p : CGameSetup::GetPlayerStartingData()) if (!p.spectator && p.team == team) names.push_back(p.name);
	for (const MS::Seated& s : r->seated) {
		if (s.team != team) continue;
		const size_t i = out.size() + 1;
		out.push_back({s.at.x, s.at.y, s.at.z, i < names.size() ? names[i] : std::string(), s.side});
	}
	return out;
}

bool MatchStartApi::Spawned(int32_t team, float& x, float& y, float& z) {
	const MatchStart* r = MatchStart::Find();
	if (r == nullptr) return false;
	const auto it = r->state.spawned.find(team);
	if (it == r->state.spawned.end()) return false;
	x = it->second.x;
	y = it->second.y;
	z = it->second.z;
	return true;
}

bool MatchStartApi::Protection(int32_t team, float& x, float& z, float& radius) {
	const MatchStart* r = MatchStart::Find();
	if (r == nullptr || r->state.protectSteps <= 0 || r->state.protectRadius <= 0) return false;
	if (static_cast<float>(gs->GetLuaSimFrame()) >= r->state.protectSteps) return false;
	Core::MatchStart::NoRush c;
	if (!r->Circle(team, c)) return false;
	x = c.x;
	z = c.z;
	radius = c.radius;
	return true;
}

Core::MatchStart::NoRush MatchStartApi::NoRushOf(int32_t team) {
	Core::MatchStart::NoRush c;
	if (!Protection(team, c.x, c.z, c.radius)) return {};
	return c;
}

bool MatchStartApi::Revealed() {
	const MatchStart* r = MatchStart::Find();
	return r != nullptr && r->state.revealed;
}

} // namespace KT1

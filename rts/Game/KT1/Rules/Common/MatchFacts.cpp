/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "MatchFacts.h"
#include "DepositRows.h"

#include "MapOverlay.h"

#include <algorithm>
#include <cmath>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Data/Number.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Lua/LuaParser.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/UnitDef.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

namespace KT1::MatchFacts {

namespace {
constexpr float REF_TICK = 0.1f;   // DESIGN: units_helpers.lua, REQ CMD-002 R1
constexpr float HALF = 0.5f;       // DESIGN: rounds to whole frames
bool Exists(const std::string& path) { return CFileHandler::FileExists(path, SPRING_VFS_ZIP); }
} // namespace

std::string Option(const std::string& key) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(key);
	return it != options.end() ? it->second : std::string();
}
std::optional<std::string> Given(const std::string& key) {
	std::string v = Option(key);
	if (v.empty()) v = Option("opt_" + key);
	return v.empty() ? std::nullopt : std::optional<std::string>(std::move(v));
}
bool SetupMenu() { return Option("setup_menu") == "1"; }
bool Design() {
	const std::string set = Option("data");
	if (set == "design") return true;
	return set.empty() && !Exists("data/tables/gamedata/eco_roster.json");
}

std::optional<Data::Node> Table(const std::string& name) {
	std::string path = std::string("data/tables/sets/") + (Design() ? "design" : "parity") + "/" + name + ".json";
	if (!Exists(path)) path = "data/tables/" + name + ".json";
	std::string text, error;
	CFileHandler file(path, SPRING_VFS_ZIP);
	if (!file.FileExists() || !file.LoadStringData(text)) return std::nullopt;
	Data::Node root;
	if (Data::ReadObject(text, root, error)) return root;
	LOG_L(L_ERROR, "[KT1] %s: %s", path.c_str(), error.c_str());
	return std::nullopt;
}

const Data::Node* At(const Data::Node* n, const char* key) { return n != nullptr ? n->Find(key) : nullptr; }
float Number(const Data::Node* n, float none) {
	float v = none;
	if (n != nullptr && n->kind == Data::Node::Kind::Number) Data::ReadNumber(n->text, v);
	return v;
}
float Number(const Data::Node* n, const char* key, float none) { return Number(At(n, key), none); }
std::string Text(const Data::Node* n, const char* key) {
	const Data::Node* t = At(n, key);
	return t != nullptr && t->kind == Data::Node::Kind::String ? t->text : std::string();
}
std::optional<float> ToNumber(const std::string& text) {
	Core::DetMath::LuaNumber v = 0;
	return Core::MatchOptions::LuaToNumber(text, v) ? std::optional<float>(v) : std::nullopt;
}

int32_t Frames(float seconds) { return static_cast<int32_t>(std::floor(seconds * static_cast<float>(GAME_SPEED) + HALF)); }
int32_t Every(float seconds) { return std::max(1, Frames(seconds)); }
int32_t FramesPerTick() { return Every(REF_TICK); }

Sender Player(int32_t id) {
	if (!playerHandler.IsValidPlayer(id)) return {};
	const CPlayer* p = playerHandler.Player(id);
	if (p != nullptr && gameSetup->hostDemo && !p->isFromDemo) return {};   // as synced Lua sees a replay
	return p != nullptr ? Sender{true, p->spectator != 0, p->team, p->name} : Sender{};
}

// what the map gives, on the centres of squares
static std::vector<Core::Placement::Deposit> Centred(std::vector<Core::Placement::Deposit> points, int squares) {
	const float cell = DepositCell();
	for (auto& p : points) p = Core::Placement::OnSquareCentre(p, cell, squares);
	return points;
}

std::vector<Core::Placement::Deposit> MapPoints() {
	constexpr const char* DATA = "mapconfig/m2_resource_points.json";
	constexpr const char* OLDER = "mapconfig/m2_resource_points.lua";   // as older maps write it
	std::vector<Core::Placement::Deposit> out;
	if (CFileHandler file(DATA, SPRING_VFS_MAP); file.FileExists()) {
		std::string text, error;
		Data::Node root;
		if (!file.LoadStringData(text) || !Data::ReadObject(text, root, error)) return out;
		AppendDeposits(out, root.Find("points"));
		return Centred(std::move(out), Core::Placement::MASS_SQUARES);
	}
	if (!CFileHandler::FileExists(OLDER, SPRING_VFS_MAP)) return out;
	LuaParser parser(OLDER, SPRING_VFS_MAP, SPRING_VFS_MAP);
	if (!parser.Execute()) return out;
	const LuaTable list = parser.GetRoot().SubTable("points");
	for (int i = 1; i <= list.GetLength(); ++i) {
		const LuaTable p = list.SubTable(i);
		out.push_back({p.GetFloat(1, p.GetFloat("x", 0.0f)), p.GetFloat(2, p.GetFloat("z", 0.0f)), p.GetInt(3, 0), p.GetInt(4, 0)});   // DESIGN: x, z, cells
	}
	return Centred(std::move(out), Core::Placement::MASS_SQUARES);
}
std::vector<Core::Placement::Deposit> MapHydroPoints() {
	std::vector<Core::Placement::Deposit> out;
	for (const MapOverlay::Point& p : MapOverlay::Current().hydrocarbon) out.push_back({p.x, p.z});
	CFileHandler file("mapconfig/m2_resource_points.json", SPRING_VFS_MAP);
	std::string text, error;
	Data::Node root;
	if (!file.FileExists() || !file.LoadStringData(text) || !Data::ReadObject(text, root, error)) return Centred(std::move(out), Core::Placement::HYDRO_SQUARES);
	AppendDeposits(out, root.Find("hydrocarbon"));
	return Centred(std::move(out), Core::Placement::HYDRO_SQUARES);
}
float DepositCell() {
	constexpr float CELL = 16;   // DESIGN: the build grid where the table is missing
	const auto table = Table("gamedata/place_values");
	return Number(table ? &*table : nullptr, "cell_elmos", CELL);
}

bool Wall(const UnitDef& def) { return def.ident.Is(Core::Ident::Role::Wall) || def.name == "m1_wall"; }   // m1_wall: the test wall

} // namespace KT1::MatchFacts

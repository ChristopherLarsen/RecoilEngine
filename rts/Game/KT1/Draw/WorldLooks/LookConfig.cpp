/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 WorldLooks: LookConfig.h.

#include "LookConfig.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string_view>
#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Data/Json.h"
#include "Game/UI/GuiHandler.h"
#include "Lua/LuaParser.h"
#include "System/Config/ConfigHandler.h"
#include "System/GlobalConfig.h"
#include "System/FileSystem/VFSHandler.h"
#include "System/FileSystem/VFSModes.h"

namespace KT1::Looks {
namespace {

std::string Text(const std::string& key) {
	if (!configHandler->IsSet(key)) return {};
	std::string v = configHandler->GetString(key);
	std::erase_if(v, [](unsigned char c) { return std::isspace(c) != 0; });
	std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return v;
}

std::string Field(const Data::Node& root, const char* key) {
	const Data::Node* node = root.Find(key);
	return node != nullptr && node->kind == Data::Node::Kind::String ? node->text : std::string();
}

} // namespace

bool FrontEnd() {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find("frontend");
	return it != options.end() && it->second == "1";
}

bool SettingOn(const std::string& key, bool fallback) {
	const std::string v = Text(key);
	if (v == "1" || v == "true") return true;
	if (v == "0" || v == "false") return false;
	return fallback;
}

float SettingNumber(const std::string& key, float fallback) {
	return configHandler->IsSet(key) ? configHandler->GetFloatSafe(key, fallback) : fallback;
}

bool GuardLimits() { return Text("KardashevFxGuardLimiting") == "1" && SettingOn("KardashevFxGuard", true); }

void Command(const std::string& command) {
	if (guihandler == nullptr) return;
	configHandler->EnableWriting(globalConfig.luaWritableConfigFile);
	guihandler->RunCustomCommands({"@@" + command}, false);
	configHandler->EnableWriting(true);
}

MapLook ReadMapLook() {
	MapLook look;
	std::vector<std::uint8_t> bytes;
	const int loaded = vfsHandler != nullptr && gameSetup != nullptr
		? vfsHandler->LoadFileInArchiveOf("mapconfig/map_meta.json", gameSetup->MapFileName(), bytes, CVFSHandler::Section::Map)
		: -1;
	std::string biome;
	if (loaded >= 0) {
		Data::Node root;
		std::string error;
		if (!Data::ReadObject(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), root, error)) return look;
		biome = Field(root, "biome");
		look.weather = Field(root, "weather");
	} else {
		LuaParser parser("mapconfig/map_meta.lua", SPRING_VFS_ZIP, SPRING_VFS_ZIP);
		if (!parser.Execute()) return look;
		biome = parser.GetRoot().GetString("biome", "");
		look.weather = parser.GetRoot().GetString("weather", "");
	}
	look.ownBiome = biome;
	if (!biome.empty()) look.biome = biome;
	return look;
}

} // namespace KT1::Looks

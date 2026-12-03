/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#include "GameData.h"

#include <string>

#include "FileHandler.h"
#include "Game/KT1/Data/Json.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/LuaParser.h"
#include "MapInfoData.h"
#include "VFSModes.h"

namespace KT1::GameData {
namespace {

using Data::Node;
using Kind = Node::Kind;

struct Input {
	std::string_view text;
	const char* section;
};

bool PushSection(lua_State* L, const void* payload, std::string& error)
{
	const auto& input = *static_cast<const Input*>(payload);
	Node root;
	if (input.text.empty()) {
		error = "missing or empty game data";
		return false;
	}
	if (!Data::ReadObject(input.text, root, error))
		return false;

	const Node* section = root.Find(input.section);
	if (section == nullptr || (section->kind != Kind::Object && section->kind != Kind::List)) {
		error = std::string("game data without a \"") + input.section + "\" table";
		return false;
	}
	return MapInfoData::PushData(L, *section, error);
}

bool PushInfo(lua_State* L, const void* payload, std::string& error)
{
	const auto& input = *static_cast<const Input*>(payload);
	Node root;
	if (!Data::ReadObject(input.text, root, error))
		return false;

	const Node* format = root.Find("format");
	const Node* game = root.Find("game");
	if (format == nullptr || format->kind != Kind::Number || format->text != "1" || game == nullptr || game->kind != Kind::Object) {
		error = "invalid game info header";
		return false;
	}
	for (const char* key: {"name", "version", "modtype"}) {
		const Node* field = game->Find(key);
		const Kind kind = (key[0] == 'm') ? Kind::Number : Kind::String;
		if (field == nullptr || field->kind != kind || (kind == Kind::String && key[0] == 'n' && field->text.empty())) {
			error = std::string("game info requires ") + key;
			return false;
		}
	}
	return MapInfoData::PushData(L, *game, error);
}

}

bool LoadInfo(LuaParser& parser, std::string_view text)
{
	const Input input{text, "game"};
	return parser.LoadTable(ArchiveMember, &input, PushInfo);
}

bool Ours() { return CFileHandler::FileExists(ArchiveMember, SPRING_VFS_MOD); }

bool Execute(LuaParser& parser, const char* file, const char* section)
{
	if (!Ours())
		return parser.Execute();

	std::string text;
	CFileHandler handler(file, SPRING_VFS_MOD);
	if (handler.FileExists() && !handler.LoadStringData(text))
		text.clear();
	const Input input{text, section};
	return parser.LoadTable(file, &input, PushSection);
}

}

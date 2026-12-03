/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#include "MapInfoData.h"

#include <cstddef>
#include <string>
#include <unordered_set>

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "lib/lua/include/LuaInclude.h"
#include "Lua/LuaParser.h"
#include "System/FileSystem/FileSystem.h"
#include "System/StringUtil.h"

namespace KT1::MapInfoData {
namespace {

using Data::Node;
using Kind = Node::Kind;

constexpr std::string_view IntegerKeys = "$int";
constexpr std::size_t MaxBytes = 1 << 20;
constexpr int MaxDepth = 48;

bool Fail(std::string& error, const char* message)
{
	error = message;
	return false;
}

bool LowerAscii(std::string& text)
{
	for (char& letter: text) {
		if (letter <= 0 || static_cast<unsigned char>(letter) >= 128)
			return false;
		if (letter >= 'A' && letter <= 'Z')
			letter += 'a' - 'A';
	}
	return true;
}

bool PushValue(lua_State* L, const Node& node, int depth, std::string& error);

bool PushIntegerKeys(lua_State* L, const Node& node, int depth, std::string& error)
{
	if (node.kind != Kind::Object)
		return Fail(error, "map table integer keys must be an object");

	std::unordered_set<int> keys;
	for (std::size_t i = 0; i < node.items.size(); ++i) {
		const std::string& key = node.keys[i];
		int index = 0;
		if (Data::ReadNumber(key, index) != Data::NumberError::Ok || key != std::to_string(index)
				|| !keys.insert(index).second)
			return Fail(error, "invalid or duplicate map table integer key");
		if (!PushValue(L, node.items[i], depth + 1, error))
			return false;
		lua_rawseti(L, -2, index);
	}
	return true;
}

bool PushObject(lua_State* L, const Node& node, int depth, std::string& error)
{
	lua_createtable(L, 0, static_cast<int>(node.items.size()));
	std::unordered_set<std::string> keys;
	for (std::size_t i = 0; i < node.items.size(); ++i) {
		const std::string& field = node.keys[i];
		std::string lower = field;
		if (!LowerAscii(lower) || !keys.insert(lower).second)
			return Fail(error, "invalid or duplicate map table field");
		if (lower == IntegerKeys) {
			if (field != IntegerKeys)
				return Fail(error, "invalid map table integer-key field");
			if (!PushIntegerKeys(L, node.items[i], depth, error))
				return false;
			continue;
		}
		lua_pushlstring(L, field.data(), field.size());
		if (!PushValue(L, node.items[i], depth + 1, error))
			return false;
		lua_rawset(L, -3);
	}
	return true;
}

bool PushValue(lua_State* L, const Node& node, int depth, std::string& error)
{
	if (depth >= MaxDepth || !lua_checkstack(L, 4))
		return Fail(error, "map info table is too deeply nested");

	switch (node.kind) {
		case Kind::Bool:
			lua_pushboolean(L, node.boolean);
			return true;
		case Kind::Number: {
			lua_Number value = 0;
			if (Data::ReadNumber(node.text, value) != Data::NumberError::Ok)
				return Fail(error, "invalid map info number");
			lua_pushnumber(L, value);
			return true;
		}
		case Kind::String:
			lua_pushlstring(L, node.text.data(), node.text.size());
			return true;
		case Kind::List:
			lua_createtable(L, static_cast<int>(node.items.size()), 0);
			for (std::size_t i = 0; i < node.items.size(); ++i) {
				if (!PushValue(L, node.items[i], depth + 1, error))
					return false;
				lua_rawseti(L, -2, static_cast<int>(i + 1));
			}
			return true;
		case Kind::Object:
			return PushObject(L, node, depth, error);
		case Kind::Null:
			return Fail(error, "map info tables cannot contain null");
	}
	return false;
}

struct Input {
	std::string_view data;
	bool terrainFixture;
	const std::string& expectedMapFile;
};

bool PushMapInfo(lua_State* L, const void* payload, std::string& error)
{
	const auto& input = *static_cast<const Input*>(payload);
	if (input.data.empty() || input.data.size() > MaxBytes)
		return Fail(error, "missing or oversized map info data");

	Node root;
	if (!Data::ReadObject(input.data, root, error))
		return false;

	const Node* format = root.Find("format");
	const Node* map = root.Find("map");
	const Node* checksum = root.Find("source_sha256");
	const Node* fixture = root.Find("fixture_terrain");
	if (root.keys.size() != (fixture == nullptr ? 3 : 4)
			|| format == nullptr || format->kind != Kind::Number || format->text != "1"
			|| map == nullptr || map->kind != Kind::Object
			|| checksum == nullptr || checksum->kind != Kind::String || checksum->text.size() != 64
			|| checksum->text.find_first_not_of("0123456789abcdef") != std::string::npos)
		return Fail(error, "invalid map info data header");

	for (const char* key: {"name", "version", "mapfile"}) {
		const Node* field = map->Find(key);
		if (field == nullptr || field->kind != Kind::String || field->text.empty())
			return Fail(error, "map info requires a name, version and mapfile");
	}
	if (!input.expectedMapFile.empty()) {
		const std::string& declared = map->Find("mapfile")->text;
		if (FileSystem::GetNormalizedPath(StringToLower(declared))
				!= FileSystem::GetNormalizedPath(StringToLower(input.expectedMapFile)))
			return Fail(error, "map info does not describe the loaded map file");
	}
	if (fixture != nullptr) {
		const Node* deformable = map->Find("notDeformable");
		if (fixture->kind != Kind::Bool || !fixture->boolean
				|| deformable == nullptr || deformable->kind != Kind::Bool || !deformable->boolean)
			return Fail(error, "invalid terrain fixture map info");
	}

	if (!PushValue(L, *map, 0, error))
		return false;
	if (fixture != nullptr && input.terrainFixture) {
		lua_pushboolean(L, false);
		lua_setfield(L, -2, "notDeformable");
	}
	return true;
}

}

bool PushData(lua_State* L, const Data::Node& node, std::string& error) { return PushValue(L, node, 0, error); }

bool Load(LuaParser& parser, std::string_view data, bool terrainFixture, const std::string& expectedMapFile)
{
	const Input input{data, terrainFixture, expectedMapFile};
	return parser.LoadTable(ArchiveMember, &input, PushMapInfo);
}

}

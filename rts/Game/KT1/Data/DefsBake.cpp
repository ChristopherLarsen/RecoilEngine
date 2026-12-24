/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data, T07: baked def files (see DefsBake.h for the form).
// KT1 lint: allow-file number-label format limits of the bake form (float-exact key range, JSON control range, nesting cap, strtol base), not game values

#include "DefsBake.h"
#include "BakeRate.h"
#include "Json.h"

#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace KT1::Data {

namespace {

// The largest integer a float key holds exactly.
constexpr float MAX_EXACT_KEY = 16777216.0f;

void Escape(const char* s, size_t n, std::string& out)
{
	out += '"';
	for (size_t i = 0; i < n; ++i) {
		const unsigned char c = static_cast<unsigned char>(s[i]);
		switch (c) {
			case '"':  out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if (c < 0x20) {
					char buf[8];
					std::snprintf(buf, sizeof(buf), "\\u%04x", c);
					out += buf;
				} else {
					out += static_cast<char>(c);
				}
		}
	}
	out += '"';
}

bool NumberText(lua_Number v, const std::string& path, std::string& out, std::string& error)
{
	if (!std::isfinite(v)) {
		error = "not a finite number at " + path;
		return false;
	}
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%.9g", v);
	out += buf;
	return true;
}

struct Key {
	bool isInt = false;
	int n = 0;
	std::string s;
};

bool Dump(lua_State* L, int index, const std::string& path, int depth, std::string& out, std::string& error, int rate = 0);

bool DumpValue(lua_State* L, int index, const std::string& path, int depth, std::string& out, std::string& error)
{
	switch (lua_type(L, index)) {
		case LUA_TBOOLEAN: out += lua_toboolean(L, index) ? "true" : "false"; return true;
		case LUA_TNUMBER:  return NumberText(lua_tonumber(L, index), path, out, error);
		case LUA_TSTRING: {
			size_t n = 0;
			const char* s = lua_tolstring(L, index, &n);
			Escape(s, n, out);
			return true;
		}
		case LUA_TTABLE: return Dump(L, index, path, depth + 1, out, error);
		default:
			error = std::string("cannot bake a ") + lua_typename(L, lua_type(L, index)) + " at " + path;
			return false;
	}
}

bool Dump(lua_State* L, int index, const std::string& path, int depth, std::string& out, std::string& error, int rate)
{
	if (depth > 64) {
		error = "tables nested deeper than 64 (a cycle?) at " + path;
		return false;
	}
	if (index < 0)
		index = lua_gettop(L) + index + 1;

	std::vector<Key> keys;
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		Key k;
		if (lua_type(L, -2) == LUA_TNUMBER) {
			const lua_Number v = lua_tonumber(L, -2);
			if (v != std::floor(v) || std::fabs(v) > MAX_EXACT_KEY) {
				lua_pop(L, 2);
				error = "a non-integer number key at " + path;
				return false;
			}
			k.isInt = true;
			k.n = static_cast<int>(v);
		} else if (lua_type(L, -2) == LUA_TSTRING) {
			size_t n = 0;
			const char* s = lua_tolstring(L, -2, &n);
			k.s.assign(s, n);
			if (!k.s.empty() && k.s[0] == '#') {
				lua_pop(L, 2);
				error = "a string key starting with '#' (" + k.s + ") at " + path;
				return false;
			}
		} else {
			lua_pop(L, 2);
			error = std::string("a ") + lua_typename(L, lua_type(L, -2)) + " key at " + path;
			return false;
		}
		keys.push_back(std::move(k));
		lua_pop(L, 1);
	}

	std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
		if (a.isInt != b.isInt)
			return a.isInt;   // integer keys first
		return a.isInt ? (a.n < b.n) : (a.s < b.s);
	});

	bool isList = !keys.empty() && rate == 0;
	for (size_t i = 0; i < keys.size() && isList; ++i)
		isList = keys[i].isInt && keys[i].n == static_cast<int>(i + 1);

	out += isList ? '[' : '{';
	if (rate > 0)
		out += '"' + std::string(BakeRate::KEY) + "\":" + std::to_string(rate);
	for (size_t i = 0; i < keys.size(); ++i) {
		if (i > 0 || rate > 0)
			out += ',';
		const Key& k = keys[i];
		const std::string sub = path + "." + (k.isInt ? std::to_string(k.n) : k.s);
		if (k.isInt)
			lua_pushnumber(L, static_cast<lua_Number>(k.n));
		else
			lua_pushlstring(L, k.s.data(), k.s.size());
		lua_rawget(L, index);
		if (!isList) {
			if (k.isInt)
				Escape(("#" + std::to_string(k.n)).c_str(), std::to_string(k.n).size() + 1, out);
			else
				Escape(k.s.data(), k.s.size(), out);
			out += ':';
		}
		const bool ok = DumpValue(L, -1, sub, depth, out, error);
		lua_pop(L, 1);
		if (!ok)
			return false;
	}
	out += isList ? ']' : '}';
	return true;
}

bool PushNode(lua_State* L, const Node& n, const std::string& path, int depth, std::string& error);

constexpr const char* SHARED_KEY = "#shared";   // the root's list of tables written once
constexpr const char* REF_KEY = "#@";           // {"#@": n}: a copy of the n-th of them
thread_local const Node* sharedTables = nullptr;

// the table a reference stands for, the node itself when it is none, or nullptr for a bad reference
const Node* Resolve(const Node& n) {
	if (n.kind != Node::Kind::Object || n.keys.size() != 1 || n.keys[0] != REF_KEY)
		return &n;
	const long at = std::strtol(n.items[0].text.c_str(), nullptr, 10);
	if (sharedTables == nullptr || at < 1 || static_cast<size_t>(at) > sharedTables->items.size())
		return nullptr;
	return &sharedTables->items[at - 1];
}

bool PushTableNode(lua_State* L, const Node& n, const std::string& path, int depth, std::string& error)
{
	if (depth > 64) {
		error = "baked tables nested deeper than 64 at " + path;
		return false;
	}
	lua_newtable(L);
	for (size_t i = 0; i < n.items.size(); ++i) {
		std::string sub;
		if (n.kind == Node::Kind::List) {
			lua_pushnumber(L, static_cast<lua_Number>(i + 1));
			sub = path + "." + std::to_string(i + 1);
		} else {
			const std::string& k = n.keys[i];
			if (depth == 0 && (k == SHARED_KEY || k == BakeRate::KEY))
				continue;
			if (!k.empty() && k[0] == '#') {
				char* end = nullptr;
				const long v = std::strtol(k.c_str() + 1, &end, 10);
				if (k.size() < 2 || *end != '\0' || std::labs(v) > static_cast<long>(MAX_EXACT_KEY)) {
					lua_pop(L, 1);
					error = "a bad integer key (" + k + ") at " + path;
					return false;
				}
				lua_pushnumber(L, static_cast<lua_Number>(v));
			} else {
				lua_pushlstring(L, k.data(), k.size());
			}
			sub = path + "." + k;
		}
		if (!PushNode(L, n.items[i], sub, depth, error)) {
			lua_pop(L, 2);
			return false;
		}
		lua_rawset(L, -3);
	}
	return true;
}

bool PushNode(lua_State* L, const Node& n, const std::string& path, int depth, std::string& error)
{
	switch (n.kind) {
		case Node::Kind::Bool:   lua_pushboolean(L, n.boolean); return true;
		case Node::Kind::String: lua_pushlstring(L, n.text.data(), n.text.size()); return true;
		case Node::Kind::Number: {
			char* end = nullptr;
			const float v = std::strtof(n.text.c_str(), &end);
			if (end == n.text.c_str() || *end != '\0' || !std::isfinite(v)) {
				error = "a bad number (" + n.text + ") at " + path;
				return false;
			}
			lua_pushnumber(L, static_cast<lua_Number>(v));
			return true;
		}
		case Node::Kind::List:
		case Node::Kind::Object: {
			const Node* table = Resolve(n);
			if (table == nullptr) {
				error = "a bad table reference at " + path;
				return false;
			}
			return PushTableNode(L, *table, path, depth + 1, error);
		}
		default:
			error = "a null at " + path;
			return false;
	}
}

} // namespace

bool ReadBakedIndex(const std::string& text, const std::string& parserFile, std::vector<BakedEntry>& entries, std::string& error)
{
	entries.clear();
	Node root;
	if (!ReadObject(text, root, error))
		return false;
	const Node* list = root.Find(parserFile);
	if (list == nullptr)
		return true;
	if (list->kind != Node::Kind::List) {
		error = "index entry for " + parserFile + " is not a list";
		return false;
	}
	for (const Node& e: list->items) {
		const Node* file = (e.kind == Node::Kind::Object) ? e.Find("file") : nullptr;
		const Node* opts = (e.kind == Node::Kind::Object) ? e.Find("options") : nullptr;
		const Node* luaIf = (e.kind == Node::Kind::Object) ? e.Find("lua_if_set") : nullptr;
		if (luaIf != nullptr && luaIf->kind != Node::Kind::List) {
			error = "index entry for " + parserFile + ": \"lua_if_set\" is not a list";
			return false;
		}
		if (file == nullptr || file->kind != Node::Kind::String || (opts != nullptr && opts->kind != Node::Kind::Object)) {
			error = "index entry for " + parserFile + " needs a string \"file\" and an object \"options\"";
			return false;
		}
		BakedEntry be;
		be.file = file->text;
		if (opts != nullptr) {
			for (size_t i = 0; i < opts->items.size(); ++i) {
				if (opts->items[i].kind != Node::Kind::String) {
					error = "option " + opts->keys[i] + " for " + be.file + " is not a string";
					return false;
				}
				be.options.emplace_back(opts->keys[i], opts->items[i].text);
			}
		}
		if (luaIf != nullptr) {
			for (const Node& k: luaIf->items) {
				if (k.kind != Node::Kind::String) {
					error = "lua_if_set for " + be.file + " holds a non-string";
					return false;
				}
				be.luaIfSet.push_back(k.text);
			}
		}
		entries.push_back(std::move(be));
	}
	return true;
}

bool PushBakedTable(lua_State* L, const Node& root, std::string& error)
{
	if (root.kind != Node::Kind::Object && root.kind != Node::Kind::List) {
		error = "the baked root is not a table";
		return false;
	}
	sharedTables = root.Find(SHARED_KEY);
	const bool ok = PushTableNode(L, root, "ROOT", 0, error);
	sharedTables = nullptr;
	return ok;
}

bool DumpBakedTable(lua_State* L, int index, int rate, std::string& out, std::string& error)
{
	if (!lua_istable(L, index)) {
		error = "not a table";
		return false;
	}
	out.clear();
	return Dump(L, index, "ROOT", 0, out, error, rate);
}

} // namespace KT1::Data

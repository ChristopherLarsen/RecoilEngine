/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "LuaGate.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/LuaGate/LuaGateRule.h"
#include "Game/KT1/Data/Json.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

#include <map>

namespace KT1::LuaGate {
namespace {

using Data::Node;
namespace R = Core::LuaGate;

constexpr const char* LISTS = "kt1_dev_run.json";        // the game's lists and switch (game/kt1_dev_run.json)
constexpr const char* CATALOG = "kt1_mod_options.json";   // the catalog: a list of rows {key, def, ...}
constexpr const char* SHELL = "gamedata/shell.lua";       // the menu shell's marker; absent in a game

bool Read(const char* file, const std::string& wrapPrefix, Node& root) {
	CFileHandler f(file, SPRING_VFS_ZIP);
	std::string text, error;
	if (!f.FileExists() || !f.LoadStringData(text)) return false;
	if (!Data::ReadObject(wrapPrefix.empty() ? text : wrapPrefix + text + "}", root, error)) {
		LOG_L(L_ERROR, "[KT1] lua gate: %s: %s", file, error.c_str());
		return false;
	}
	return true;
}

std::string Value(const Node& n) {
	switch (n.kind) {
		case Node::Kind::Bool: return n.boolean ? "1" : "0";
		case Node::Kind::Number:
		case Node::Kind::String: return R::Norm(n.text);
		case Node::Kind::Null: return "";
		default: return "<table>";    // as dev_run.lua: a list default never equals a value
	}
}

} // namespace

Answer Decide() {
	Answer a;
	Node lists, catalog;
	if (!Read(LISTS, "", lists)) { a.why = "no kt1_dev_run.json"; return a; }
	if (!Read(CATALOG, "{\"rows\":", catalog)) { a.why = "no catalog"; return a; }
	R::Lists l;
	if (const Node* p = lists.Find("player"); p != nullptr && p->kind == Node::Kind::List)
		for (const auto& k: p->items) l.player.insert(k.text);
	if (const Node* p = lists.Find("knobs"); p != nullptr && p->kind == Node::Kind::List)
		for (const auto& k: p->items) l.knobs.push_back(k.text);
	std::map<std::string, std::string> defaults;
	if (const Node* rows = catalog.Find("rows"); rows != nullptr && rows->kind == Node::Kind::List) {
		for (const auto& row: rows->items) {
			const Node* key = row.kind == Node::Kind::Object ? row.Find("key") : nullptr;
			if (key == nullptr || key->kind != Node::Kind::String) continue;
			const Node* def = row.Find("def");
			defaults.emplace(key->text, def != nullptr ? Value(*def) : "");
		}
	}
	const auto& mo = CGameSetup::GetModOptions();
	const std::map<std::string, std::string> options(mo.begin(), mo.end());
	const auto get = [&](const char* k) { const auto it = options.find(k); return it != options.end() && it->second == "1"; };
	const bool shell = CFileHandler::FileExists(SHELL, SPRING_VFS_ZIP) || (get("frontend") && get("setup_menu"));
	const auto v = R::Classify(options, defaults, l, shell);
	const Node* sw = lists.Find("kt1_hud_native");
	a.dev = v.dev;
	a.why = v.why;
	a.hudNative = !v.dev && sw != nullptr && sw->kind == Node::Kind::Bool && sw->boolean;
	return a;
}

void Log() {
	const auto a = Decide();
	LOG("[KT1] lua gate: %s (%s), kt1_hud_native %s", a.dev ? "dev" : "player", a.why.c_str(), a.hudNative ? "on" : "off");
}

} // namespace KT1::LuaGate

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The ZL-2 mirror table (game-build tools/test/core_cases/luarun/*.json): each case's lists, catalog defaults, mod options,
// shell flag and test flag give one LuaRun answer (off|dev|test). The game's tools/release/tests/test_dev_run.py runs the
// same table through LuaRules/kt1/dev_run.lua, so the engine rule and the Lua rule cannot drift apart.
//   {"id", "text", "player": [keys], "knobs": [patterns], "defaults": [{"key","value"}], "options": [{"key","value"}],
//    "shell": bool, "lua_test": bool, "expect": "off"|"dev"|"test"}

#include "../KT1CaseLoader.h"
#include "../../Core/LuaGate/LuaGateRule.h"
#include "../../Core/LuaRun/LuaRunRule.h"

#include <map>
#include <string>
#include <string_view>

namespace {
std::string Str(simdjson::dom::element e) { return std::string(std::string_view(e)); }
}

KT1_JSON_CASES("luarun") {
	namespace G = KT1::Core::LuaGate;
	namespace R = KT1::Core::LuaRun;
	G::Lists lists;
	for (simdjson::dom::element k : simdjson::dom::array(data["player"])) lists.player.insert(Str(k));
	for (simdjson::dom::element k : simdjson::dom::array(data["knobs"])) lists.knobs.push_back(Str(k));
	std::map<std::string, std::string> defaults, options;
	for (simdjson::dom::element kv : simdjson::dom::array(data["defaults"])) defaults[Str(kv["key"])] = G::Norm(Str(kv["value"]));
	for (simdjson::dom::element kv : simdjson::dom::array(data["options"])) options[Str(kv["key"])] = Str(kv["value"]);
	const G::Verdict v = G::Classify(options, defaults, lists, bool(data["shell"]));
	const R::Mode m = R::Decide(v.dev, bool(data["lua_test"]));
	KT1_CHECK_MSG(std::string(R::Name(m)) == Str(data["expect"]), std::string("got ") + R::Name(m) + " (" + v.why + ")");
}

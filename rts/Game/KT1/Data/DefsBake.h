/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data, T07 (route b): baked def files behind LuaParser. A def parser (gamedata/defs.lua, gamedata/sounds.lua) can
// take its root table from a baked JSON file instead of running Lua; the def handlers read the same LuaTable as before.
//
// Bake form, written by the dump (env KT1_DEFS_DUMP=<dir>) and read back by the loader:
//   - a Lua table whose keys are exactly 1..n is a JSON list; any other table is a JSON object
//   - an object key is the Lua string key, or "#<n>" for an integer key n (a string key starting with '#' is refused)
//   - numbers are written "%.9g" (LUA_NUMBER is float: the text reads back to the same float); bools and strings as JSON
//   - a root key "#shared" holds tables written once; an object {"#@": n} anywhere stands for a copy of the n-th (the
//     loader reads this, the dump does not write it: tools/data/bake_effects.py does)
//   - a root key "#rate" is the step rate the values are for (BakeRate.h); a root with one is always an object
//   - keys are sorted (strings by byte order, integer keys by value), so the same table always writes the same bytes
//   - anything else (functions, userdata, non-integer number keys, NaN, inf) is an error naming its path
//
// Which baked file: gamedata/baked/index.json, {"<parser file>": [{"file": "<vfs path>", "options": {"<mod option>":
// "<value>", ...}}, ...]}. The first entry whose every option equals the game's mod option (absent = "") is used; with no
// index, no entry for the parser or no match, the parser runs its Lua as before. The baked files are in the game
// archive, so the archive checksum covers them.

#ifndef KT1_DATA_DEFS_BAKE_H
#define KT1_DATA_DEFS_BAKE_H

#include <string>
#include <utility>
#include <vector>

struct lua_State;

namespace KT1::Data {

struct Node;

struct BakedEntry {
	std::string file;
	std::vector<std::pair<std::string, std::string>> options;
	// "lua_if_set": mod options whose presence (any value, "" included) rules this entry out, so the Lua runs; a key
	// ending in * is a prefix (T07 docs/engine/rules/t07-defs-options.md: the dev and fixture options)
	std::vector<std::string> luaIfSet;
};

// Reads the index text; false with `error` on bad JSON or a bad shape. `entries` gets the list for `parserFile`.
bool ReadBakedIndex(const std::string& text, const std::string& parserFile, std::vector<BakedEntry>& entries, std::string& error);

// The first entry whose options all match; `option(key)` answers the game's value ("" when absent). -1 when none.
// With `present(key)`: also false for an entry when the game sets any of its lua_if_set keys (a key ending in * is a
// prefix: present("perf_*") answers whether any option starts with "perf_").
template<typename F, typename P> int PickBaked(const std::vector<BakedEntry>& entries, F option, P present) {
	for (size_t i = 0; i < entries.size(); ++i) {
		bool all = true;
		for (const std::string& k: entries[i].luaIfSet) {
			if (present(k)) { all = false; break; }
		}
		if (!all)
			continue;
		for (const auto& kv: entries[i].options) {
			if (option(kv.first) != kv.second) { all = false; break; }
		}
		if (all)
			return static_cast<int>(i);
	}
	return -1;
}
template<typename F> int PickBaked(const std::vector<BakedEntry>& entries, F option) {
	return PickBaked(entries, option, [](const std::string&) { return false; });
}

// Pushes the table that `root` (an object or list) describes. False with `error` (and nothing pushed) on a bad value.
bool PushBakedTable(lua_State* L, const Node& root, std::string& error);

// Writes the table at `index` in the bake form, for `rate` steps a second (0: no "#rate"). False with `error` naming the first value that cannot be baked.
bool DumpBakedTable(lua_State* L, int index, int rate, std::string& out, std::string& error);

} // namespace KT1::Data

#endif

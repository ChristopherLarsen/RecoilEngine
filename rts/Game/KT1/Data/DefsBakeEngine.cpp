/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data, T07: the engine side of baked def files: the index and the baked file from the VFS, the mod options from the
// game setup, and the dev-only dump (mod option kt1_defs_dump=1, or env KT1_DEFS_DUMP=<dir>).

#include "DefsBakeEngine.h"
#include "BakeRate.h"
#include "DefsBake.h"
#include "Json.h"

#include "Game/GameSetup.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/VFSModes.h"
#include "Game/KT1/Core/Common/Utf8File.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <cstdio>
#include <cstdlib>

namespace KT1::Data {

int LoadBakedRoot(lua_State* L, const std::string& indexFile, const std::string& parserFile, const std::string& modes,
                  std::string& usedFile, std::string& error)
{
	usedFile.clear();

	std::string indexText;
	{
		CFileHandler fh(indexFile, modes);
		if (!fh.FileExists())
			return 0;
		if (!fh.LoadStringData(indexText)) {
			error = "could not read " + indexFile;
			return -1;
		}
	}

	std::vector<BakedEntry> entries;
	if (!ReadBakedIndex(indexText, parserFile, entries, error)) {
		error = indexFile + ": " + error;
		return -1;
	}

	const auto& modOptions = CGameSetup::GetModOptions();
	const int pick = PickBaked(entries, [&](const std::string& key) -> std::string {
		const auto it = modOptions.find(key);
		return (it == modOptions.end()) ? std::string() : it->second;
	}, [&](const std::string& key) -> bool {
		if (!key.empty() && key.back() == '*') {
			const std::string prefix = key.substr(0, key.size() - 1);
			for (const auto& kv: modOptions) {
				if (kv.first.compare(0, prefix.size(), prefix) == 0)
					return true;
			}
			return false;
		}
		return modOptions.find(key) != modOptions.end();
	});
	if (pick < 0) {
		// The game archive has the definitions' authoring Lua only for a run whose options need it. Without it the base
		// content's empty post files would run and the game would start with no definitions.
		if (!entries.empty() && parserFile == "gamedata/defs.lua" && !CFileHandler("gamedata/unitdefs_post.lua", SPRING_VFS_MOD).FileExists()) {
			error = indexFile + ": no baked file matches the mod options and the game archive has no definitions' Lua "
				"(tools/launch/warm_cache.py --options adds it)";
			return -1;
		}
		if (!entries.empty())
			LOG_L(L_WARNING, "[KT1 defs] no baked file in %s matches the mod options for %s; running the Lua", indexFile.c_str(), parserFile.c_str());
		return 0;
	}

	const std::string& file = entries[pick].file;
	std::string text;
	{
		CFileHandler fh(file, modes);
		if (!fh.LoadStringData(text)) {
			error = "could not read baked file " + file + " (named in " + indexFile + ")";
			return -1;
		}
	}

	Node root;
	if (!ReadObject(text, root, error)) {
		error = file + ": " + error;
		return -1;
	}
	if (!BakeRate::Fits(root, BakeRate::Of(parserFile, GAME_SPEED), error) || !PushBakedTable(L, root, error)) {
		error = file + ": " + error;
		return -1;
	}

	usedFile = file;
	LOG("[KT1 defs] %s from baked %s", parserFile.c_str(), file.c_str());
	return 1;
}

void DumpIfAsked(lua_State* L, int index, const std::string& parserFile)
{
	// mod option kt1_defs_dump=1 (broker runs: options), or env KT1_DEFS_DUMP=<dir> (by hand). The option writes only
	// under the engine's write dir, kt1-defs-dump/, so a game setup cannot name a path.
	const auto& modOptions = CGameSetup::GetModOptions();
	const auto opt = modOptions.find("kt1_defs_dump");
	const bool byOption = (opt != modOptions.end() && opt->second == "1");
	const char* dir = std::getenv("KT1_DEFS_DUMP");
	const bool byEnv = (dir != nullptr && dir[0] != '\0');
	if (!byOption && !byEnv)
		return;

	std::string name = parserFile;
	for (char& c: name) {
		if (c == '/' || c == '\\')
			c = '_';
	}
	const std::string path = byEnv
		? std::string(dir) + "/" + name + ".json"
		: dataDirsAccess.LocateFile("kt1-defs-dump/" + name + ".json", FileQueryFlags::WRITE | FileQueryFlags::CREATE_DIRS);

	std::string out;
	std::string error;
	if (!DumpBakedTable(L, index, BakeRate::Of(parserFile, GAME_SPEED), out, error)) {
		LOG_L(L_ERROR, "[KT1 defs] dump of %s failed: %s", parserFile.c_str(), error.c_str());
		return;
	}
	out += '\n';

	if (!::KT1::Core::Utf8File::WriteAll(path, out)) {
		LOG_L(L_ERROR, "[KT1 defs] could not write %s", path.c_str());
		return;
	}
	LOG("[KT1 defs] dumped %s to %s (%u bytes)", parserFile.c_str(), path.c_str(), static_cast<unsigned>(out.size()));
}

} // namespace KT1::Data

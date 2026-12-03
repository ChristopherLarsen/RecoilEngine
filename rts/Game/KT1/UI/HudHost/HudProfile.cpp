/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudProfile.h"

#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"

#include <fstream>

namespace KT1::HudProfile {
namespace {

namespace F = Core::Front;
constexpr const char* PATH = "LuaUI/Config/kardashev_hud.lua";
constexpr const char* OLD_PATH = "LuaUI/Config/splinter_hud.lua";   // legacy-alias: read once when the new file does not exist yet
constexpr const char* NEWER = "Your settings were saved by a newer version of the game. They were left as they are, and defaults are used for this session.";
constexpr const char* INVALID = "Your settings file could not be read. It was left as it is, and defaults are used for this session.";
constexpr const char* MIGRATED = "Your settings from an earlier version were brought up to date.";

} // namespace

Stored Load() {
	Stored out;
	for (const char* path: {PATH, OLD_PATH}) {
		CFileHandler in(path, SPRING_VFS_RAW);
		std::string text;
		if (!in.FileExists() || !in.LoadStringData(text)) continue;
		out.profile = F::Profile::Read(text);
		const auto read = F::LuaReader::Read(text);
		const F::Value stamp = read ? read->At("_v") : F::Value();
		const float version = stamp.kind == F::Value::Kind::Number ? stamp.n : 0.0f;
		if (version > static_cast<float>(F::PROFILE_VERSION)) out.message = NEWER;
		else if (out.profile.keep) out.message = INVALID;
		else if (version < static_cast<float>(F::PROFILE_VERSION)) out.message = MIGRATED;
		break;
	}
	return out;
}

void Save(const F::Value& data) {
	F::Profile profile;
	profile.data = data;
	FileSystem::CreateDirectory("LuaUI/Config");
	std::ofstream out(dataDirsAccess.LocateFile(PATH, FileQueryFlags::WRITE), std::ios::binary);
	out << profile.Write();
}

} // namespace KT1::HudProfile

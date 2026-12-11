/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudProfile.h"

#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>

namespace KT1::HudProfile {
namespace {

namespace F = Core::Front;
constexpr const char* PATH = "LuaUI/Config/kardashev_hud.lua";
constexpr const char* OLD_PATH = "LuaUI/Config/splinter_hud.lua";   // legacy-alias: read once when the new file does not exist yet
constexpr const char* NEWER = "Your settings were saved by a newer version of the game. They were left as they are, and defaults are used for this session.";
constexpr const char* INVALID = "Your settings file could not be read. It was left as it is, and defaults are used for this session.";
constexpr const char* MIGRATED = "Your settings from an earlier version were brought up to date.";

constexpr const char* ACTIVE = "LuaUI/Config/active_profile.txt";
constexpr const char* PROFILES = "LuaUI/Config/profiles/";
constexpr const char* NAMED = "/kardashev_hud.lua";
constexpr size_t NAME_MOST = 24;               // DESIGN (2026-12-11): letters of a profile's name

std::optional<std::string> loaded;             // the file of the last load: a save after a switch still goes there

std::string Folder(const std::string& name) { return PROFILES + name; }
bool Exists(const std::string& name) { return Usable(name) && FileSystem::DirExists(dataDirsAccess.LocateFile(Folder(name))); }
void Write(const std::string& path, const std::string& text) {
	std::ofstream out(dataDirsAccess.LocateFile(path, FileQueryFlags::WRITE), std::ios::binary);
	out << text;
}

} // namespace

bool Usable(const std::string& name) {
	if (name.empty() || name.size() > NAME_MOST || name.front() == ' ' || name.back() == ' ') return false;
	return std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == ' ' || c == '-' || c == '_'; });
}
std::string Active() {
	CFileHandler in(ACTIVE, SPRING_VFS_RAW);
	std::string name;
	if (!in.FileExists() || !in.LoadStringData(name)) return {};
	return Exists(name) ? name : std::string();
}
std::vector<std::string> Names() {
	std::vector<std::string> out;
	for (std::string dir: CFileHandler::SubDirs(PROFILES, "*", SPRING_VFS_RAW, false)) {
		while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
		const std::string name = dir.substr(dir.find_last_of("/\\") + 1);
		if (Usable(name)) out.push_back(name);
	}
	std::sort(out.begin(), out.end());
	return out;
}
void Use(const std::string& name) {
	FileSystem::CreateDirectory("LuaUI/Config");
	Write(ACTIVE, name);
}
bool Create(const std::string& name) {
	return Usable(name) && !Exists(name) && FileSystem::CreateDirectory(Folder(name));
}
bool Remove(const std::string& name) {
	if (!Exists(name) || name == Active()) return false;
	const std::string file = Folder(name) + NAMED;
	if (FileSystem::FileExists(dataDirsAccess.LocateFile(file))) FileSystem::DeleteFile(dataDirsAccess.LocateFile(file, FileQueryFlags::WRITE));
	return FileSystem::DeleteFile(dataDirsAccess.LocateFile(Folder(name), FileQueryFlags::WRITE));
}
std::string File() {
	if (loaded) return *loaded;
	const auto name = Active();
	return name.empty() ? std::string(PATH) : Folder(name) + NAMED;
}
bool Flag(const char* key) {
	CFileHandler in(File(), SPRING_VFS_RAW);
	std::string text;
	if (!in.FileExists() || !in.LoadStringData(text)) return false;
	return F::Profile::Read(text).data.At(key).Truthy();
}

Stored Load() {
	Stored out;
	loaded.reset();
	const std::string own = File();
	loaded = own;
	std::vector<std::string> paths{own};
	if (own == PATH) paths.emplace_back(OLD_PATH);
	for (const auto& path: paths) {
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
	const std::string path = File();
	FileSystem::CreateDirectory(path.substr(0, path.find_last_of('/')));
	Write(path, profile.Write());
}

} // namespace KT1::HudProfile

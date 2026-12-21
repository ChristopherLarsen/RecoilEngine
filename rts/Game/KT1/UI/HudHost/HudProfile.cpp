/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudProfile.h"

#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"

#include <algorithm>
#include <filesystem>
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

std::optional<std::string> loaded;             // the file of the last load: a save after a switch still goes there

std::string Folder(const std::string& name) { return PROFILES + name; }
std::string Directory(const std::string& name) { return dataDirsAccess.LocateDir(Folder(name), FileQueryFlags::WRITE); }
bool Exists(const std::string& name) { return Usable(name) && FileSystem::DirExists(Directory(name)); }
std::filesystem::path Native(const std::string& path) { return std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str())); }
bool Write(const std::string& path, const std::string& text) {
	const auto file = dataDirsAccess.LocateFile(path, FileQueryFlags::WRITE | FileQueryFlags::CREATE_DIRS);
	if (file.empty()) return false;
	const auto target = Native(file);
	auto pending = target;
	pending += ".pending";
	std::ofstream out(pending, std::ios::binary);
	if (!out) return false;
	out << text;
	out.close();
	std::error_code error;
	if (out) {
		std::filesystem::rename(pending, target, error);
		if (!error) return true;
	}
	std::filesystem::remove(pending, error);
	return false;
}

} // namespace

bool Usable(const std::string& name) {
	return F::Profile::UsableName(name);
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
		if (Exists(name)) out.push_back(name);
	}
	std::sort(out.begin(), out.end());
	return out;
}
bool Use(const std::string& name) {
	return (name.empty() || Exists(name)) && Write(ACTIVE, name);
}
bool Create(const std::string& name) {
	return Usable(name) && !Exists(name) && FileSystem::CreateDirectory(Directory(name));
}
bool Remove(const std::string& name) {
	if (!Exists(name)) return false;
	const std::string directory = Directory(name);
	const std::string file = directory + NAMED;
	const auto dir = Native(directory);
	const auto active = Active();
	std::error_code ec;
	if (!active.empty() && (std::filesystem::equivalent(dir, Native(Directory(active)), ec) || ec)) return false;
	if (std::filesystem::is_symlink(dir, ec) || ec) return false;
	// Don't delete the settings and then discover the directory cannot be removed.
	for (std::filesystem::directory_iterator i(dir, ec), end; !ec && i != end; i.increment(ec)) {
		if (i->path().filename() != Native(file).filename() || !i->is_regular_file(ec)) return false;
	}
	if (ec) return false;
	if (FileSystem::FileExists(file) && !FileSystem::DeleteFile(file)) return false;
	return FileSystem::DeleteFile(directory);
}
std::string File() {
	const auto name = Active();
	return name.empty() ? std::string(PATH) : Folder(name) + NAMED;
}
bool Flag(const char* key) {
	CFileHandler in(File(), SPRING_VFS_RAW);
	std::string text;
	if (!in.FileExists() || !in.LoadStringData(text)) return false;
	return F::Profile::Read(text).data.At(key).Truthy();
}

bool LoadingTips() {
	CFileHandler in(File(), SPRING_VFS_RAW);
	std::string text;
	return !in.FileExists() || !in.LoadStringData(text) || F::Profile::Read(text).LoadingTips();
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
		if (!in.FileExists() && !FileSystem::FileExists(dataDirsAccess.LocateFile(path, FileQueryFlags::WRITE))) continue;
		if (!in.FileExists() || !in.LoadStringData(text)) {
			out.profile.keep = true;
			out.message = INVALID;
			break;
		}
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
	const std::string path = loaded ? *loaded : File();
	Write(path, profile.Write());
}

} // namespace KT1::HudProfile

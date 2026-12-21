/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudActions.h"

#include "Sim/Units/UnitDefHandler.h"
#include "System/FileSystem/DataDirsAccess.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/FileQueryFlags.h"
#include "System/FileSystem/FileSystem.h"

#include "Game/KT1/Core/Common/Utf8File.h"
#include "System/Log/ILog.h"

#include <fstream>

namespace KT1::HudActions {
namespace {

namespace A = Core::HudActions;
constexpr const char* KEYFILE = "LuaUI/Config/kardashev_keys.lua";
constexpr const char* OLDFILE = "LuaUI/Config/splinter_keys.lua";   // legacy-alias

struct Handler { const void* owner; std::function<void()> fn; };
struct State {
	const void* match = nullptr;
	A::KeyMap map;
	bool live = false, keep = false;
};
State& Now() {
	static State state;
	return state;
}
std::map<std::string, Handler>& Handlers() {
	static std::map<std::string, Handler> handlers;
	return handlers;
}

} // namespace

A::KeyMap& Map() {
	auto& s = Now();
	const void* match = unitDefHandler->GetUnitDefsVec().data();
	if (s.match == match) return s.map;
	s = {};
	s.match = match;                      // another match
	return s.map;
}
bool Live() { return Now().live; }
void SetLive(bool on) { Now().live = on; }

A::FileState Load() {
	auto& s = Now();
	A::KeyFile file;
	for (const char* path: {KEYFILE, OLDFILE}) {
		CFileHandler in(path, SPRING_VFS_RAW);
		std::string text;
		if (!in.FileExists() || !in.LoadStringData(text)) continue;
		file = A::ReadKeys(text);
		break;
	}
	s.map.overrides = file.keys;
	s.keep = file.state == A::FileState::NEWER || file.state == A::FileState::INVALID;
	return file.state;
}
void Save() {
	if (Now().keep) return;
	FileSystem::CreateDirectory("LuaUI/Config");
	const std::string path = dataDirsAccess.LocateFile(KEYFILE, FileQueryFlags::WRITE);
	if (!::KT1::Core::Utf8File::WriteAll(path, A::WriteKeys(Now().map.overrides)))
		LOG_L(L_ERROR, "[HUD-KEYS] cannot write %s", path.c_str());
}
std::string KeyName(const std::string& id) {
	const auto keys = Map().Keys(id);
	return keys.empty() ? std::string() : keys.front();
}

void Register(const std::string& id, const void* owner, std::function<void()> fn) { Handlers()[id] = {owner, std::move(fn)}; }
void Forget(const void* owner) {
	std::erase_if(Handlers(), [&](const auto& h) { return h.second.owner == owner; });
}
bool Has(const std::string& id) { return Handlers().contains(id); }
bool Run(const std::string& id) {
	const auto at = Handlers().find(id);
	if (at == Handlers().end()) return false;
	at->second.fn();
	return true;
}

} // namespace KT1::HudActions

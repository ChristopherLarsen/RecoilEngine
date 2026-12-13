/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 audio: CueAudio.h. The same three LuaUI calls snd_events made, with the same arguments.

#include "CueAudio.h"

#include <algorithm>
#include <map>

#include "Game/Camera.h"
#include "Game/KT1/Core/Cues/CueEvents.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Lua/LuaUI.h"
#include "Map/Ground.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1::CueAudio {
namespace {

namespace Cue = Core::Cues;

struct Gate {
	float cut = 0.0f;
	unsigned kept = 0;
};

std::map<std::string, Gate, std::less<>> gates;
Manager* native = nullptr;

float CameraHeight() {
	const float3 pos = CCamera::GetActive()->GetPos();
	return pos.y - CGround::GetHeightReal(pos.x, pos.z, false);
}

bool Held(std::string_view cue) {
	const auto it = gates.find(cue);
	if (it == gates.end() || !Cue::ZoomHeld(CameraHeight(), it->second.cut)) return false;
	++it->second.kept;
	return true;
}

} // namespace

void Deliver(const Cue::CueEvent& e) {
	if ((native == nullptr && luaUI == nullptr) || Held(e.cue)) return;
	if (native != nullptr) return native->Cue(e);
	luaUI->KT1CallGlobal("SoundCue", [&e](lua_State* L) {
		lua_pushstring(L, e.cue);
		lua_pushinteger(L, e.unit);
		lua_pushinteger(L, e.def);
		lua_pushinteger(L, e.team);
		for (const float p : e.pos) lua_pushnumber(L, p);
		lua_pushstring(L, e.variant);
		lua_pushinteger(L, e.weapon);
		return 9;   // DESIGN: SoundCue's arguments
	});
}

void Deliver(const Cue::CueLoopEvent& e) {
	if (native != nullptr) return native->Loop(e);
	if (luaUI == nullptr) return;
	// DESIGN (port 23-001): the Lua fallback knows only the build loop, so a lane event says whether the build lane
	// is the one sounding; the beam's own lane never touches it
	if (e.kind == static_cast<uint8_t>(Cue::Lane::Beam)) return;
	const bool build = e.on != 0 && e.kind == static_cast<uint8_t>(Cue::Lane::Build);
	luaUI->KT1CallGlobal("SoundBuildLoop", [&build, &e](lua_State* L) {
		lua_pushinteger(L, e.unit);
		lua_pushboolean(L, build);
		return 2;   // DESIGN: SoundBuildLoop's arguments
	});
}

void Deliver(const Cue::CueAlertEvent& e) {
	if (native != nullptr) return native->Alert(e);
	if (luaUI == nullptr) return;
	luaUI->KT1CallGlobal("SoundAlert", [&e](lua_State* L) {
		lua_pushstring(L, e.kind);
		lua_pushstring(L, e.severity);
		lua_pushnumber(L, e.x);
		lua_pushnumber(L, e.z);
		lua_pushinteger(L, e.allyTeam);
		return 5;   // DESIGN: SoundAlert's arguments
	});
}

void SetManager(Manager* manager) { native = manager; }
void ClearManager(const Manager* manager) { if (native == manager) native = nullptr; }

void Install() { gates.clear(); }

void SetZoomCut(std::string_view cue, float height) {
	if (!cue.empty()) gates[std::string(cue)].cut = std::max(0.0f, height);
}

void TakeKept(const std::function<void(const std::string&, unsigned)>& fn) {
	for (auto& [cue, gate] : gates) {
		if (gate.kept > 0) fn(cue, gate.kept);
		gate.kept = 0;
	}
}

} // namespace KT1::CueAudio

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Spring.KT1.Cues (Audio/Cues/CueBridge.h; LUA-FREE D10). The raising and fact calls act for synced Lua only;
// the zoom gate belongs to the viewer and acts for unsynced Lua only.

#include "Game/KT1/Audio/Cues/CueBridge.h"   // KT1 lint: allow sim-draw-include cue API

#include <string_view>
#include <vector>

#include "CueSim.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Audio/Cues/CueApi.h"      // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Cues/CueAudio.h"    // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/ZoomGate.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/MappedCueLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/VoicePolicyLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/AlertQueueLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/BuildLoopLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/PlaybackRatesLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/SoundClassificationLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/SoundDeviceLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/SoundViewLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/SoundSubtitleLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Audio/Manager/SoundMixLua.h" // KT1 lint: allow sim-draw-include cue API
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

bool Synced(lua_State* L) { return CLuaHandle::GetHandleSynced(L); }

std::string_view Text(lua_State* L, int arg) {
	size_t n = 0;
	const char* s = lua_isstring(L, arg) ? lua_tolstring(L, arg, &n) : nullptr;
	return s == nullptr ? std::string_view() : std::string_view(s, n);
}

float3 Point(lua_State* L, int first) {
	return float3(luaL_optfloat(L, first, 0.0f), luaL_optfloat(L, first + 1, 0.0f), luaL_optfloat(L, first + 2, 0.0f));
}

int LRaise(lua_State* L) {
	lua_pushboolean(L, Synced(L) && Cues::Raise(Text(L, 2), luaL_optint(L, 1, -1), Text(L, 3)));   // DESIGN: Lua argument places
	return 1;
}

int LRaiseAt(lua_State* L) {
	const bool sent = Synced(L) && Cues::RaiseAt(Text(L, 1), Point(L, 2), luaL_optint(L, 5, -1), Text(L, 6));   // DESIGN: Lua argument places
	lua_pushboolean(L, sent);
	return 1;
}

int LAlert(lua_State* L) {
	const Check::Running run(Cues::NAME, Check::InCheck(Cues::NAME));   // in check the Lua plays the alerts
	if (Synced(L))
		Cues::AlertAt(Text(L, 1), Text(L, 2), luaL_optfloat(L, 3, 0.0f), luaL_optfloat(L, 4, 0.0f), luaL_optint(L, 5, 0));   // DESIGN: Lua argument places
	return 0;
}

// Moves([order]) -> nothing, synced: the step's movement cues take their place under the limit now (CueSim::FlushMoves).
// order: the unit ids as the gadget walked them, given without the unit pass's move step
int LMoves(lua_State* L) {
	Cues::CueSim* sim = Cues::ActiveSim();
	if (!Synced(L) || sim == nullptr) return 0;
	if (!lua_istable(L, 1)) {
		sim->FlushMoves();
		return 0;
	}
	static std::vector<int> order;   // scratch, reused each step
	order.clear();
	for (int i = 1; ; ++i) {
		lua_rawgeti(L, 1, i);
		const bool end = !lua_isnumber(L, -1);
		if (!end) order.push_back(lua_toint(L, -1));
		lua_pop(L, 1);
		if (end) break;
	}
	sim->FlushMoves(&order);
	return 0;
}

// Refill() -> nothing, synced: a new count under the limit starts here (CueSim::Refill)
int LRefill(lua_State* L) {
	Cues::CueSim* sim = Cues::ActiveSim();
	if (Synced(L) && sim != nullptr) sim->Refill();
	return 0;
}

// Spend() -> nothing, synced, check mode only: a cue the engine does not hear of takes its place under the limit
int LSpend(lua_State* L) {
	Cues::CueSim* sim = Cues::ActiveSim();
	if (Synced(L) && sim != nullptr) sim->Spend();
	return 0;
}

int LLoop(lua_State* L) {
	Cues::CueSim* sim = Cues::ActiveSim();
	if (Synced(L) && sim != nullptr) sim->Loop(luaL_checkint(L, 1), lua_toboolean(L, 2) != 0);
	return 0;
}

int LShieldHit(lua_State* L) {
	if (Synced(L)) Cues::ShieldHit(luaL_checkint(L, 1), Point(L, 2));   // DESIGN: Lua argument places
	return 0;
}

int LShieldState(lua_State* L) {
	if (Synced(L)) Cues::ShieldState(luaL_checkint(L, 1), luaL_checkint(L, 2), Text(L, 3), luaL_optfloat(L, 4, 0.0f));   // DESIGN: Lua argument places
	return 0;
}

int LCaptureProgress(lua_State* L) {
	if (Synced(L)) Cues::CaptureProgress(luaL_checkint(L, 1), luaL_optint(L, 2, -1), luaL_optfloat(L, 3, 0.0f));
	return 0;
}

int LCaptureDone(lua_State* L) {
	if (Synced(L)) Cues::CaptureDone(luaL_checkint(L, 1), luaL_checkint(L, 2));
	return 0;
}

int LCounts(lua_State* L) {
	Cues::CueSim* sim = Cues::ActiveSim();
	lua_pushnumber(L, sim == nullptr ? 0 : sim->State().sent);
	lua_pushnumber(L, sim == nullptr ? 0 : sim->State().cut);
	return 2;
}

int LNewAlertQueue(lua_State* L) {
	return Synced(L) ? 0 : Audio::NewAlertQueue(L);
}

int LClassifySoundUnit(lua_State* L) {
	return Synced(L) ? 0 : Audio::ClassifySoundUnit(L);
}

int LClassifySoundWeapon(lua_State* L) {
	return Synced(L) ? 0 : Audio::ClassifySoundWeapon(L);
}

int LBuildSoundSubtitle(lua_State* L) {
	return Synced(L) ? 0 : Audio::BuildSoundSubtitle(L);
}

int LSoundVisible(lua_State* L) {
	return Synced(L) ? 0 : Audio::SoundVisible(L);
}

int LSoundCameraHeight(lua_State* L) {
	return Synced(L) ? 0 : Audio::SoundCameraHeight(L);
}

int LSoundTeamFaction(lua_State* L) {
	return Synced(L) ? 0 : Audio::SoundTeamFaction(L);
}

int LSoundDeviceBlocked(lua_State* L) {
	return Synced(L) ? 0 : Audio::SoundDeviceBlocked(L);
}

int LPlaySoundDevice(lua_State* L) {
	return Synced(L) ? 0 : Audio::PlaySoundDevice(L);
}

int LDuckMultiplier(lua_State* L) {
	return Synced(L) ? 0 : Audio::DuckMultiplier(L);
}

int LStepSoundDuck(lua_State* L) {
	return Synced(L) ? 0 : Audio::StepDuck(L);
}

int LHoldSoundDuck(lua_State* L) {
	return Synced(L) ? 0 : Audio::HoldDuck(L);
}

int LAmbienceBiome(lua_State* L) {
	return Synced(L) ? 0 : Audio::AmbienceBiome(L);
}

int LAmbienceWaterNear(lua_State* L) {
	return Synced(L) ? 0 : Audio::AmbienceWaterNear(L);
}

int LStepSoundAmbience(lua_State* L) {
	return Synced(L) ? 0 : Audio::StepAmbience(L);
}

int LStepMoveLoops(lua_State* L) {
	return Synced(L) ? 0 : Audio::StepMoveLoops(L);
}

int LBuildLoopsDue(lua_State* L) {
	return Synced(L) ? 0 : Audio::BuildLoopsDue(L);
}

int LBuildLoopNext(lua_State* L) {
	return Synced(L) ? 0 : Audio::BuildLoopNext(L);
}

int LNewVoiceLedger(lua_State* L) {
	return Synced(L) ? 0 : Audio::NewVoiceLedger(L);
}

int LNewPlaybackRates(lua_State* L) {
	return Synced(L) ? 0 : Audio::NewPlaybackRates(L);
}

int LNewVoiceThrottle(lua_State* L) {
	return Synced(L) ? 0 : Audio::NewVoiceThrottle(L, lua_toboolean(L, 1));
}

int LEffectiveSoundVolume(lua_State* L) {
	return Synced(L) ? 0 : Audio::ReadEffectiveVolume(L);
}

int LNewCompleteCuePicker(lua_State* L) {
	return Synced(L) ? 0 : Audio::NewCompleteCuePicker(L, lua_toboolean(L, 1));
}

int LNewMappedCuePicker(lua_State* L) {
	return Synced(L) ? 0 : Audio::NewMappedCuePicker(L, lua_toboolean(L, 1));
}

int LZoomCuts(lua_State* L) {
	if (Synced(L)) return 0;
	const auto cuts = Audio::LoadSoundZoomCuts(lua_toboolean(L, 1));
	if (!cuts) return 0;
	lua_newtable(L);
	if (cuts->fire) {
		lua_pushnumber(L, *cuts->fire);
		lua_setfield(L, -2, "fire");
	}
	if (cuts->impact) {
		lua_pushnumber(L, *cuts->impact);
		lua_setfield(L, -2, "impact");
	}
	return 1;
}

int LSetZoomCut(lua_State* L) {
	if (!Synced(L)) CueAudio::SetZoomCut(Text(L, 1), luaL_optfloat(L, 2, 0.0f));
	return 0;
}

int LKept(lua_State* L) {
	if (Synced(L)) return 0;
	lua_newtable(L);
	CueAudio::TakeKept([L](const std::string& cue, unsigned n) {
		lua_pushnumber(L, n);
		lua_setfield(L, -2, cue.c_str());
	});
	return 1;
}

} // namespace

void PushCuesBridge(lua_State* L) {
	const luaL_Reg functions[] = {
		{"Raise", LRaise}, {"RaiseAt", LRaiseAt}, {"Alert", LAlert}, {"Loop", LLoop}, {"ShieldHit", LShieldHit},
		{"ShieldState", LShieldState}, {"CaptureProgress", LCaptureProgress}, {"CaptureDone", LCaptureDone},
		{"Counts", LCounts}, {"NewPlaybackRates", LNewPlaybackRates}, {"NewVoiceLedger", LNewVoiceLedger}, {"NewAlertQueue", LNewAlertQueue}, {"StepMoveLoops", LStepMoveLoops}, {"DuckMultiplier", LDuckMultiplier}, {"ClassifySoundUnit", LClassifySoundUnit}, {"ClassifySoundWeapon", LClassifySoundWeapon}, {"BuildSoundSubtitle", LBuildSoundSubtitle}, {"SoundVisible", LSoundVisible}, {"SoundCameraHeight", LSoundCameraHeight}, {"SoundTeamFaction", LSoundTeamFaction}, {"SoundDeviceBlocked", LSoundDeviceBlocked}, {"PlaySoundDevice", LPlaySoundDevice}, {"StepSoundDuck", LStepSoundDuck}, {"HoldSoundDuck", LHoldSoundDuck}, {"StepSoundAmbience", LStepSoundAmbience}, {"AmbienceBiome", LAmbienceBiome}, {"AmbienceWaterNear", LAmbienceWaterNear}, {"BuildLoopsDue", LBuildLoopsDue}, {"BuildLoopNext", LBuildLoopNext}, {"NewVoiceThrottle", LNewVoiceThrottle}, {"EffectiveSoundVolume", LEffectiveSoundVolume}, {"NewMappedCuePicker", LNewMappedCuePicker}, {"NewCompleteCuePicker", LNewCompleteCuePicker}, {"ZoomCuts", LZoomCuts}, {"SetZoomCut", LSetZoomCut}, {"Kept", LKept}, {"Moves", LMoves}, {"Spend", LSpend}, {"Refill", LRefill},
	};
	for (const luaL_Reg& f : functions) {
		lua_pushcfunction(L, f.func);
		lua_setfield(L, -2, f.name);
	}
	lua_pushnumber(L, Cues::CHECK_GRID);
	lua_setfield(L, -2, "CheckGrid");
}

} // namespace KT1

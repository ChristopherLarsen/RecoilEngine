/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 audio: CueAudio.h. Cues go to the native sound manager only (ZL-3); the LuaUI fallback is gone.

#include "CueAudio.h"

#include <algorithm>
#include <map>
#include <utility>

#include "Game/Camera.h"
#include "Game/KT1/Core/Cues/CueEvents.h"
#include "Game/KT1/Core/Cues/CueState.h"
#include "Map/Ground.h"

namespace KT1::CueAudio {
namespace {

namespace Cue = Core::Cues;

struct Gate {
	float cut = 0.0f;
	unsigned kept = 0;
};

std::map<std::string, Gate, std::less<>> gates;
Manager* native = nullptr;
std::function<void(Manager&)> loopsOn;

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

// ZL-3: native only. With no sound manager installed (headless, or before the panel starts) the cue is dropped:
// no LuaUI fallback, so a running match never calls into Lua for sound.
void Deliver(const Cue::CueEvent& e) {
	if (native == nullptr || Held(e.cue)) return;
	native->Cue(e);
}

void Deliver(const Cue::CueLoopEvent& e) {
	if (native != nullptr) native->Loop(e);
}

void Deliver(const Cue::CueAlertEvent& e) {
	if (native != nullptr) native->Alert(e);
}

void SetManager(Manager* manager) {
	native = manager;
	if (native != nullptr && loopsOn) loopsOn(*native);
}
void SetLoops(std::function<void(Manager&)> loops) { loopsOn = std::move(loops); }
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

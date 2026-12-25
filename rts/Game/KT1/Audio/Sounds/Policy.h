/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the sound manager's small rules (snd_manager.lua): the audio device, the repeated passes of loops, the ambience gains,
// the voice line of an alert's text, the caption of a cue without one, the modal stack. No engine include.

#ifndef KT1_AUDIO_SOUND_POLICY_H
#define KT1_AUDIO_SOUND_POLICY_H

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "SoundData.h"

namespace KT1::Audio::Rules {

// a volume slider's value: the player's own choice, else the engine setting (a muted test run sets 0), else the slider's default
inline float SliderVolume(std::optional<float> chosen, int setting, float def) {
	constexpr int MOST = 100;                              // DESIGN: per cent
	if (chosen) return *chosen;
	return setting >= 0 && setting <= MOST ? static_cast<float>(setting) : def;
}

// a run of refused plays of different sounds: the device is lost until it takes one again, with one try now and then (Q52)
class Device {
public:
	bool Blocked(float now) const { return lost && now < probe; }
	bool Lost() const { return lost; }
	bool Ok() {                                            // true: it is back
		fails = 0;
		names.clear();
		return std::exchange(lost, false);
	}
	bool Failed(const std::string& name, float now) {      // true: it is lost now
		++fails;
		names.insert(name);
		const bool fresh = !lost && fails >= RUN && names.size() >= DISTINCT;
		lost = lost || fresh;
		if (lost) probe = now + PROBE;
		return fresh;
	}

private:
	static constexpr int RUN = 4;                          // DESIGN: refusals in a row
	static constexpr size_t DISTINCT = 2;                  // DESIGN: of different sounds
	static constexpr float PROBE = 5.0f;                   // DESIGN: seconds between tries
	bool lost = false;
	int fails = 0;
	std::set<std::string> names;
	float probe = 0.0f;
};

constexpr float LOOP_MIN = 0.5f, LOOP_OVERLAP = 0.95f;     // DESIGN: fx_build_logic.lua
constexpr float LOOP_DELAY = 0.8f;                         // DESIGN: a moving unit's first pass
constexpr size_t HEAR_MAX = 4;                             // DESIGN (2026-10-30): builders heard at once
inline float NextPass(float now, float length) { return now + std::max(LOOP_MIN, length * LOOP_OVERLAP); }

// A refused pass still needs a retry delay, but must not occupy the shared pool.
struct LoopPass {
	float next;
	bool played;
	bool Sounding(float now) const { return played && now < next; }
};
inline LoopPass SchedulePass(float now, std::optional<float> length) {
	return {NextPass(now, length.value_or(1.0f)), length.has_value()};
}

inline bool UserOrder(int options) {
	constexpr int INTERNAL = 8;                           // engine CMD.OPT_INTERNAL
	return (options & INTERNAL) == 0;
}

// A loop's on/off edges are sent only once. Losing sight mutes playback, but
// the request must survive until its stop event or actual unit destruction.
template<class Alive>
inline std::array<std::vector<int>, 8> LoopGroups(std::map<int, uint8_t>& lanes, std::map<int, int>& beams, Alive alive) {
	std::array<std::vector<int>, 8> groups;
	std::erase_if(lanes, [&](const auto& entry) {
		const auto [id, kind] = entry;
		if (!alive(id) || kind == 0 || kind >= groups.size() - 1) return true;
		groups[kind].push_back(id);
		return false;
	});
	std::erase_if(beams, [&](const auto& entry) {
		if (!alive(entry.first) || entry.second <= 0) return true;
		groups.back().push_back(entry.first);
		return false;
	});
	return groups;
}

struct Worker { int unit = 0; float distance = 0.0f; };
// the builders whose pass is due among the nearest; the others leave the state (unit -> time of its next pass)
inline std::vector<int> LoopDue(std::map<int, float>& state, std::vector<Worker> working, float now, size_t most = HEAR_MAX) {
	std::sort(working.begin(), working.end(), [](const Worker& a, const Worker& b) {
		return a.distance != b.distance ? a.distance < b.distance : a.unit < b.unit;
	});
	if (working.size() > most) working.resize(most);
	std::map<int, float> keep;
	std::vector<int> due;
	for (const auto& w: working) {
		const auto found = state.find(w.unit);
		const float at = found == state.end() ? now : found->second;
		keep[w.unit] = at;
		if (now >= at) due.push_back(w.unit);
	}
	state = std::move(keep);
	return due;
}

inline float Curve(const std::vector<std::pair<float, float>>& points, float h) {
	if (points.empty()) return 0.0f;
	if (h <= points.front().first) return points.front().second;
	for (size_t i = 1; i < points.size(); ++i) {
		if (h > points[i].first) continue;
		const auto& [x0, y0] = points[i - 1];
		const auto& [x1, y1] = points[i];
		return y0 + (y1 - y0) * (h - x0) / (x1 - x0);
	}
	return points.back().second;
}

inline float LayerGain(const Ambience& a, const Layer& layer, float height, bool waterNear, float cueRate) {
	if (layer.water && !waterNear) return 0.0f;
	const float gain = layer.gain * Curve(layer.height, height);
	return layer.battle ? gain * std::min(1.0f, cueRate / a.fullRate) : gain;
}

// the alert a console line stands for; empty: none. PARITY (UI9): "Unit cap reached" is text only, lua/aibrain.lua:186
inline std::string AlertOfText(const std::string& text) {
	constexpr std::pair<const char*, const char*> LINES[] = {{"Commander destroyed", "commander_lost"}, {"Transport full", "transport_full"}, {"No air pad", "staging_none"}, {"Air pads busy", "staging_busy"}, {"Commander under attack", "commander_attack"},
		{"Commander health", "commander_health"}, {"Transfer refused", "transfer_failed"}, {"Material depleted", "mass_critical"},
		{"Material low", "mass_low"}, {"Power depleted", "energy_critical"}, {"Power low", "energy_low"},
		{"Base under attack", "base_attack"}, {"under attack", "attack"}, {"Construction complete", "built"},
		{"Resource", "resource"}, {"Unit lost", "unit_lost"}, {"storage full", "storage_full"},
		// DESIGN (row 23-023): extras. The original has upgrade and enhancement lines (lua.nx2:lua/ui/game/vo_computer.lua
		// Basic_Orders) but nothing plays them, so they sound only with the extravoices option (ui-scan UI25, PNG-040); our own
		// transfer row gets its placeholder line too (the no-rush end is voiced by HudScore's Warn)
		{"Upgrade complete", "upgraded"}, {"Enhancement complete", "enhanced"}, {"Unit transferred", "transferred"}};
	for (const auto& [part, kind]: LINES) if (text.find(part) != std::string::npos) return kind;
	return {};
}
// ui-scan UI25 (PNG-040): the voices heard whatever the extravoices option says. The original plays its six VOSounds keys
// (lua.nx2:lua/aibrain.lua:249-256: nuke launch, transport full, refused transfer, no air pad, air pads busy, commander under
// attack), the no-rush end, overcharge ready and the match result; commander health is REQ (Core/HudAlerts/Alerts.h
// COMMANDER_STEPS). Every other alert voice is an extra, heard only with the option on.
inline bool OriginalVoice(std::string_view kind) {
	constexpr std::string_view KINDS[] = {"nuclear_launch", "strategic_launch", "nuke", "transport_full", "transfer_failed",
		"staging_none", "staging_busy", "commander_attack", "commander_health", "norush_end", "shot_ready", "overcharge", "victory",
		"defeat"};
	for (const auto k: KINDS) if (k == kind) return true;
	return false;
}
inline std::string SeverityOfLevel(const std::string& level) { return level == "critical" ? "critical" : level == "caution" ? "high" : ""; }

// a plain sentence of the event's name, never the internal cue name
inline std::string Caption(const std::string& event) {
	std::string w = event;
	if (w.rfind("alert_", 0) == 0) w = "Alert: " + w.substr(6);   // DESIGN: past the prefix
	if (w.rfind("ack_", 0) == 0) w = w.substr(4);          // DESIGN: past the prefix
	if (w.rfind("voice_", 0) == 0) w = w.substr(6);        // DESIGN: past the prefix
	std::replace_if(w.begin(), w.end(), [](char c) { return c == '_' || c == '.'; }, ' ');
	if (!w.empty()) w[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(w[0])));
	return w + ".";
}

// the HUD's open dialogs, seen by the top one's name ("": none)
class Modals {
public:
	enum class Change { None, Open, Close };
	Change Top(const std::string& top) {
		if (top == (stack.empty() ? std::string() : stack.back())) return Change::None;
		const auto found = std::find(stack.begin(), stack.end(), top);
		if (top.empty() || found != stack.end()) {
			stack.erase(top.empty() ? stack.begin() : found + 1, stack.end());
			return Change::Close;
		}
		stack.push_back(top);
		return Change::Open;
	}

private:
	std::vector<std::string> stack;
};

// a clickable element of the HUD by its class list
inline bool ButtonClass(const std::string& classes) {
	if (classes.empty() || classes.find("hidden") != std::string::npos) return false;
	for (const char* name: {"btn", "tab", "hit", "mitem", "cell", "slot", "sbtn", "dbtn", "item"})
		if (classes.find(name) != std::string::npos) return true;
	return false;
}

// the biome of the map whose catalog name starts with this one or the other way round
inline std::string MapBiome(const std::vector<std::pair<std::string, std::string>>& maps, const std::string& name) {
	for (const auto& [full, biome]: maps)
		if (full.compare(0, name.size(), name) == 0 || name.compare(0, full.size(), full) == 0) return biome;
	return "neutral";
}

} // namespace KT1::Audio::Rules

#endif

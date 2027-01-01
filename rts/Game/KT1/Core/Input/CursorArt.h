/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// UI23 (ui-scan CUR-010, CUR-014 to CUR-016, CUR-022, CUR-023): the cursors' frames and rate, the sacrifice and ferry slots, and the
// teleport and capture readouts beside the pointer. Our own art draws every frame; until it does, frame 0 stands in for the rest.
#ifndef KT1_CORE_INPUT_CURSOR_ART_H
#define KT1_CORE_INPUT_CURSOR_ART_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/EcoScale.h"
#include "Game/KT1/Core/HudKit/Amount.h"

namespace KT1::Core::Input {

// PARITY: lua.nx2:lua/skins/skins.lua:184-218: the original's cursor sheets run at 12 frames a second, each with its own count.
// Ours go by the first word of the file's kind, so the queued, far and ally forms (move_add, attack_ground_red, guard_ally) take
// their order's count.
constexpr float CURSOR_FPS = 12.0f;
struct CursorFrames { std::string_view kind; int frames; };
constexpr CursorFrames CURSOR_FRAMES[] = {
	{"move", 12}, {"attack", 11}, {"fight", 12},      // fight: the original's ATTACK_MOVE
	{"reclaim", 23}, {"repair", 7}, {"patrol", 5}, {"guard", 10}, {"capture", 9},
	{"load", 14}, {"unload", 14},                      // RULEUCC_CallTransport, RULEUCC_Transport
	{"sacrifice", 13}, {"ping", 11},                   // ping: the original's MESSAGE
	{"shot", 8},                                       // the overcharge forecast: OVERCHARGE_ORANGE and OVERCHARGE_GREY
	{"ferry", 1}, {"teleport", 1}};                    // RULEUCC_Ferry, RULEUCC_Teleport: one still image each
constexpr std::string_view CURSOR_STILL[] = {"reclaim_unavailable"};   // RULEUCC_ReclaimDisabled: one still image

// "sp_move_add_32" -> "move_add"; empty for a file that is not one of ours
inline std::string_view CursorKind(std::string_view file) {
	if (file.substr(0, 3) != "sp_") return {};
	file.remove_prefix(3);
	const auto cut = file.find_last_of('_');
	if (cut == std::string_view::npos || cut == 0 || cut + 1 == file.size() || file.find_first_not_of("0123456789", cut + 1) != std::string_view::npos)
		return {};
	return file.substr(0, cut);
}

// frames 0: none of ours; the engine takes the frames it finds at its own rate
struct CursorAnim { int frames = 0; float length = 0.0f; };   // length: seconds a frame
inline CursorAnim CursorAnimOf(std::string_view file) {
	const auto kind = CursorKind(file);
	if (kind.empty()) return {};
	for (const auto still: CURSOR_STILL) if (kind == still) return {1, 1.0f / CURSOR_FPS};
	const auto word = kind.substr(0, kind.find('_'));
	for (const auto& f: CURSOR_FRAMES) if (word == f.kind) return {f.frames, 1.0f / CURSOR_FPS};
	return {};
}

// DESIGN (until the art): a slot whose own image has not come takes a stand-in's, at the same size: the sacrifice the ally repair's,
// the ferry the ally guard's, as they had before they had slots of their own; the teleport the white reticle's (the launches have the red)
constexpr std::pair<std::string_view, std::string_view> CURSOR_STAND_INS[] = {{"sacrifice", "repair_ally"}, {"ferry", "guard_ally"}, {"teleport", "reticle"}};
// the file to read the frames from: the cursor's own when its first frame is there, else its stand-in's
template <class Exists> std::string CursorFiles(const std::string& file, const Exists& exists) {
	if (exists("anims/" + file + "_0.png")) return file;
	const auto kind = CursorKind(file);
	for (const auto& [own, stand]: CURSOR_STAND_INS)
		if (!kind.empty() && kind == own) return "sp_" + std::string(stand) + file.substr(3 + kind.size());
	return file;
}

// DESIGN (until the art): frame n of a sheet with only frame 0 drawn is frame 0 shaded, full at frame 0 and darkest half way round
inline float StandInShade(int frame, int frames) {
	return frames > 1 ? 0.75f + 0.25f * std::cos(6.2831853f * static_cast<float>(frame) / static_cast<float>(frames)) : 1.0f;
}
inline void StandInFrame(uint8_t* rgba, int width, int height, int frame, int frames) {
	const float k = StandInShade(frame, frames);
	for (int i = 0; i < width * height; ++i)
		for (int c = 0; c < 3; ++c) rgba[i * 4 + c] = static_cast<uint8_t>(std::lround(rgba[i * 4 + c] * k));
}

// the lines after the readout's energy icon (the original's energy yellow) and its clock icon
struct Readout { std::string energy, time; };
inline std::string Formatted(const char* format, double a, double b = 0.0) {
	char out[64];
	std::snprintf(out, sizeof(out), format, a, b);
	return out;
}
// an amount and what it costs a second; plain text, so never the interface's "&lt;0.1"
inline std::string AmountAndRate(float amount, float second) {
	const auto text = [](float v) { return HudKit::AmountText(v > 0.0f ? std::max(v, 0.1f) : 0.0f); };   // DESIGN: the least shown
	return text(amount) + " (-" + text(second) + ")";
}

// PARITY: lua.nx2:lua/ui/controls/reticles/teleport.lua:60-85: the energy summed over the units that jump, the longest time, and the
// energy a second over that time; "--" with the pointer off the map. DESIGN: only the units that take the order count (the original
// adds every selected unit, which is charged nothing). Nothing without a unit.
struct Jump { float energy = 0.0f, time = 0.0f; };
inline std::optional<Readout> TeleportReadout(const std::vector<Jump>& jumps, bool onMap) {
	if (jumps.empty()) return std::nullopt;
	if (!onMap) return Readout{"--", "--"};
	float energy = 0.0f, time = 0.0f;
	for (const auto& j: jumps) {
		energy += j.energy;
		time = std::max(time, j.time);
	}
	return Readout{AmountAndRate(energy, time > 0.0f ? energy / time : 0.0f), Formatted("%.1f", time)};
}

// PARITY: lua.nx2:lua/ui/controls/reticles/capture.lua:95-145, lua/shared/captureCost.lua: time = (build time, or 10) over the
// capturers' summed rate, halved; energy = build energy, or 100; the drain is energy over time (ten times the energy at time 0); the
// time as mm:ss. DESIGN: the seconds round before they split, so 59.6 s reads 01:00, not 00:60. Nothing without a capturer.
inline std::optional<Readout> CaptureReadout(float buildTime, float buildEnergy, float rate) {
	if (!(rate > 0.0f)) return std::nullopt;
	const float time = (buildTime > 0.0f ? buildTime : 10.0f) / rate / 2.0f;
	const float energy = buildEnergy > 0.0f ? buildEnergy : Eco().Energy(100.0f);
	const float drain = time > 0.0f ? energy / time : energy * 10.0f;
	const long secs = std::lround(time);
	return Readout{AmountAndRate(energy, drain), Formatted("%02.0f:%02.0f", static_cast<double>(secs / 60), static_cast<double>(secs % 60))};
}

} // namespace KT1::Core::Input

#endif

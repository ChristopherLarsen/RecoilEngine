/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxGuard Core: Guard.h.

#include "Guard.h"
#include "Game/KT1/Core/Common/SettingKeys.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <string_view>

namespace KT1::Core::FxGuard {
namespace {

constexpr float VSYNC_THRESHOLD = 0.90f;   // DESIGN (2026-10-30): 54 on a 60 Hz display
constexpr float VSYNC_RESUME = 0.94f;      // DESIGN (2026-10-30): 56.4 on a 60 Hz display
constexpr const char* RESTORE_KEY = "KardashevGfxLadderRestore";

struct Row { const char* key; float value; bool decal; const char* def; };
constexpr Row ROWS[] = {   // DESIGN 2026-10-28: decals off, particle extras at the low step
	{"KardashevDecalScale", 0.0f, true, "1"},
	{"KardashevTrackScale", 0.0f, true, "1"},
	{"KardashevFxScale", 0.5f, false, "1"},   // DESIGN
};

std::optional<float> Number(const std::string& text) {
	char* end = nullptr;
	const float v = std::strtof(text.c_str(), &end);
	if (end == text.c_str() || *end != '\0') return {};
	return v;
}
int Int(const std::string& text, int def) { return static_cast<int>(Number(text).value_or(static_cast<float>(def))); }

std::string Text(float v) {
	if (v == static_cast<float>(static_cast<int>(v))) return std::to_string(static_cast<int>(v));
	std::string s = std::to_string(v);
	s.erase(s.find_last_not_of('0') + 1);
	return s;
}

std::string Back(const std::string& now, const char* def) { return Number(now) ? now : std::string(def); }

// the water is kept only for Recover: an earlier version that did not end well may have stepped it down
struct Saved { std::string water, shadows, size; };
std::string Encode(const Saved& s) { return "Water:" + s.water + ",Shadows:" + s.shadows + ",ShadowMapSize:" + s.size; }
std::optional<Saved> Decode(const std::string& text) {
	const auto field = [&](const std::string& name) -> std::string {
		size_t at = 0;
		for (;;) {
			at = text.find(name + ":", at);
			if (at == std::string::npos) return {};
			if (at == 0 || text[at - 1] == ',') break;
			at += name.size();
		}
		at += name.size() + 1;
		return text.substr(at, text.find(',', at) - at);
	};
	const Saved s{field("Water"), field("Shadows"), field("ShadowMapSize")};
	if (!Number(s.water) || !Number(s.shadows) || !Number(s.size)) return {};
	return s;
}

void PutBack(const Saved& s, bool shadows, bool water, const SettingsIo& io) {
	if (shadows) io.command(Number(s.shadows).value_or(0.0f) > 0.0f ? "shadows " + s.shadows + " " + s.size : std::string("shadows 0"));
	if (water) io.command("water " + s.water);
}

constexpr int SMALL_MAP = 2048;   // DESIGN: the stepped shadow map

struct StepRow { const char* id; const char* command; bool (*applies)(const Engine&); void (*after)(Engine&); };
const std::array<StepRow, 2> STEPS = {{   // DESIGN 2026-10-28: by expected saving; never the water (owner 2026-12-30)
	{"shadow_size", "shadows 1 2048", [](const Engine& e) { return e.shadows && e.size > SMALL_MAP; }, [](Engine& e) { e.size = SMALL_MAP; }},
	{"shadows_off", "shadows 0", [](const Engine& e) { return e.shadows; }, [](Engine& e) { e.shadows = false; }},
}};

} // namespace

GuardConfig ForDisplay(GuardConfig base, bool vsync, float hz) {
	if (vsync && hz > 0.0f) {
		base.threshold = std::min(base.threshold, hz * VSYNC_THRESHOLD);
		base.resume = std::min(base.resume, hz * VSYNC_RESUME);
	}
	return base;
}

void Guard::Frame(float dt) {
	if (!(dt > 0.0f)) return;
	dt = std::min(dt, cfg.maxFrame);
	if (slices.empty() || slices.back().time >= cfg.bucket) slices.push_back({});
	slices.back().frames += 1;
	slices.back().time += dt;
	clock += dt;
	since += dt;
	frames += 1;
	time += dt;
	while (slices.size() > 1 && time - slices.front().time >= cfg.window) {
		frames -= slices.front().frames;
		time -= slices.front().time;
		slices.pop_front();
	}
	Decide();
}

std::optional<float> Guard::Average() const {
	if (forced) return forced;
	if (time < cfg.warmup) return {};
	return static_cast<float>(frames) / time;
}

void Guard::Decide() {
	const auto average = Average();
	if (!average || (since < cfg.hold && !forced)) return;
	if (limiting ? *average <= cfg.resume : *average >= cfg.threshold) {
		metFrom.reset();
		return;
	}
	if (!metFrom) metFrom = clock;
	if (!forced && clock - *metFrom < (limiting ? calm : cfg.slow)) return;
	metFrom.reset();
	limiting = !limiting;
	if (!limiting) backAt = clock;
	else if (backAt) calm = clock - *backAt < cfg.kept ? std::min(calm * cfg.more, cfg.calmMost) : std::max(calm / cfg.more, cfg.calm);
	changes += 1;
	since = 0.0f;
}

void Guard::Force(std::optional<float> average) {
	forced = average;
	since = std::numeric_limits<float>::infinity();   // a forced figure, or the measured one again, decides at once
	Decide();
}

void Overlay::Apply(bool decalsOn, bool limited, const SettingsIo& io, bool marks) {
	for (const Row& r: ROWS) {
		const bool limiting = limited && (marks || !r.decal);
		const std::string now = SettingKeys::Read(io.get, r.key);
		const auto at = held.find(r.key);
		if (!limiting && (!r.decal || decalsOn)) {
			if (at == held.end()) continue;
			if (now == at->second.value) io.set(r.key, at->second.player);
			io.set(std::string(r.key) + PLAYER_SUFFIX, "");
			held.erase(at);
			continue;
		}
		// never raised above the player's own; a value saved under the overlay is the player's
		const std::string player = at == held.end() || now != at->second.value ? Back(now, r.def) : at->second.player;
		const std::string value = Text(std::min(r.value, Number(player).value_or(r.value)));
		if (at == held.end() || now != at->second.value || at->second.value != value) io.set(r.key, value);
		// the player's switch off (KardashevFxDecals) is the player's own 0
		io.set(std::string(r.key) + PLAYER_SUFFIX, r.decal && !decalsOn ? std::string("0") : player);
		held[r.key] = {player, value};
	}
}

void Overlay::Release(const SettingsIo& io) { Apply(true, false, io); }

Engine ReadEngine(const SettingsIo& io) {
	Engine e;
	e.water = Int(io.get("Water"), e.water);
	e.shadows = Int(io.get("Shadows"), 1) > 0;
	e.size = Int(io.get("ShadowMapSize"), e.size);
	return e;
}

bool Ladder::Recover(const SettingsIo& io) {
	const std::string text = io.get(RESTORE_KEY);
	if (text.empty()) return false;
	const auto s = Decode(text);
	if (s) PutBack(*s, true, true, io);
	io.set(RESTORE_KEY, "");
	return s.has_value();
}

std::string Ladder::Update(float dt, std::optional<float> average, float matchSeconds, const SettingsIo& io) {
	if (settling > 0.0f) settling -= dt;
	if (!average || matchSeconds > cfg.window || *average >= cfg.threshold) {
		below = 0.0f;
		return {};
	}
	below += dt;
	if (below < cfg.seconds || settling > 0.0f) return {};
	return Step(io);
}

std::string Ladder::Step(const SettingsIo& io) {
	const Engine now = expect ? *expect : ReadEngine(io);
	for (const StepRow& step: STEPS) {
		if (std::find(taken.begin(), taken.end(), step.id) != taken.end() || !step.applies(now)) continue;
		// Ultra still steps down the shadow map, but retains the player's ground shadows.
		if (std::string_view(step.id) == "shadows_off" && io.get("KardashevGfxPreset") == "ultra") continue;
		if (saved.empty()) {
			saved = Encode({std::to_string(Int(io.get("Water"), 1)), std::to_string(Int(io.get("Shadows"), 1)),
				std::to_string(Int(io.get("ShadowMapSize"), SMALL_MAP))});
			io.set(RESTORE_KEY, saved);
		}
		io.command(step.command);
		taken.push_back(step.id);
		if (!expect) expect = now;
		step.after(*expect);
		below = 0.0f;
		settling = cfg.settle;
		return step.id;
	}
	return {};
}

size_t Ladder::Restore(const SettingsIo& io) {
	if (!saved.empty()) {
		const Engine now = ReadEngine(io);
		if (const auto s = Decode(saved)) {
			PutBack(*s, !expect || (now.shadows == expect->shadows && now.size == expect->size), false, io);
		}
		io.set(RESTORE_KEY, "");
	}
	const size_t n = taken.size();
	saved.clear();
	taken.clear();
	expect.reset();
	below = settling = 0.0f;
	return n;
}

std::string LowerPreset(std::string preset) {
	std::transform(preset.begin(), preset.end(), preset.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	constexpr const char* NAMES[] = {"low", "medium", "high", "ultra"};
	for (size_t i = 1; i < std::size(NAMES); ++i) {
		if (preset == NAMES[i]) return NAMES[i - 1];
	}
	return {};
}

} // namespace KT1::Core::FxGuard

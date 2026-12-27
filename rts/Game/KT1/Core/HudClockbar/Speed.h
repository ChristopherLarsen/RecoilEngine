/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The top bar's speed control (LuaUI/lib/speed_rules.lua, hud_score.lua): who may change the speed, the steps, the commands,
// the retry, and the vertical centring of the bar's parts. No engine include.

#ifndef KT1_CORE_HUD_CLOCKBAR_SPEED_H
#define KT1_CORE_HUD_CLOCKBAR_SPEED_H

#include "Game/KT1/Core/HudKit/Format.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>

namespace KT1::Core::HudClockbar {

struct Match {
	int humans = 0;
	bool cheats = false, adjustable = false, hostOnly = false, isHost = false;
};
inline bool MayChange(const Match& m) {   // UI-520, MCH-007
	if (m.humans <= 1 || m.cheats) return true;
	return m.adjustable && (!m.hostOnly || m.isHost);
}

// audit-game-speed-pause: the original's sim rate ladder. A rate r is the speed 10^(r/10): each step about x1.26,
// -10 is x0.1, +10 is x10 (the original's SetGameSpeed limit); the keys and the bar step it by one.
constexpr int RATE_MIN = -10, RATE_MAX = 10;
constexpr float TOLERANCE = 0.01f;        // DESIGN: a speed this near counts as the same
inline float SpeedOfRate(int rate) { return std::pow(10.0f, static_cast<float>(rate) / 10.0f); }
inline int RateOf(float speed) { return static_cast<int>(std::lround(10.0f * std::log10(std::max(speed, 1e-3f)))); }
// "1.3×", and two places below 1: "0.79×"
inline std::string Times(float speed) { return HudKit::Fmt(speed < 1.0f ? "%.2f\u00d7" : "%.1f\u00d7", speed); }
inline std::optional<float> NextStep(float now, int dir) {
	const int rate = RateOf(now) + (dir > 0 ? 1 : -1);
	if (rate < RATE_MIN || rate > RATE_MAX) return std::nullopt;
	return SpeedOfRate(rate);
}
// Adjustable matches use a single attributed request. The server moves the
// host-only pin or applies the open limits. Keep the host fallback for local
// matches where the setup originally fixed the speed.
inline std::vector<std::string> Commands(const std::string& target, bool hostOnly, bool isHost = true, bool adjustable = false) {
	if (adjustable || !isHost) return {"setspeed " + target};
	std::vector<std::string> out{"setmaxspeed 20", "setminspeed " + target, "setmaxspeed " + target};
	if (!hostOnly) {
		out.push_back("setminspeed 0.1");
		out.push_back("setmaxspeed 20");
	}
	return out;
}

constexpr float RETRY = 0.5f;             // DESIGN: seconds
class Pending {                           // a click whose speed has not moved yet
public:
	enum class Act { None, Retry, GiveUp };
	void Start(float requested, float from) {
		target = requested;
		initial = from;
		age = 0.0f;
		on = true;
		retried = false;
	}
	Act Tick(float dt, float now) {
		if (!on) return Act::None;
		age += dt;
		if (std::abs(now - initial) > TOLERANCE || std::abs(now - target) < 1e-5f) on = false;
		else if (age >= RETRY && !retried) {
			retried = true;
			return Act::Retry;
		} else if (age >= 2.0f * RETRY) {
			on = false;
			return Act::GiveUp;
		}
		return Act::None;
	}
	float target = 1.0f;
private:
	float initial = 0.0f, age = 0.0f;
	bool on = false, retried = false;
};

// "18dp" -> pixels; nothing for another text
inline std::optional<float> FontPixels(const std::string& text, float ratio) {
	const auto t = HudKit::Trim(text);
	char* end = nullptr;
	const float n = std::strtof(t.c_str(), &end);
	if (end == t.c_str()) return std::nullopt;
	return HudKit::StartsWith(end, "dp") && (end[2] == '\0' || !std::isalpha(static_cast<unsigned char>(end[2]))) ? n * ratio : n;   // DESIGN: after "dp"
}

// the shift a part needs, with the shift it has; nothing while it stays within half a pixel or the layout is not settled
inline std::optional<float> Shift(std::optional<float> have, float middle, float seen) {
	const float raw = have.value_or(0.0f) + (middle - seen);
	if (!std::isfinite(raw) || std::abs(raw) > 1000.0f) return std::nullopt;   // DESIGN: an unsettled layout
	const float s = std::floor(raw * 2.0f + 0.5f) / 2.0f;   // DESIGN: to the half pixel
	if (have && std::abs(s - *have) < 0.5f) return std::nullopt;
	return s;
}

} // namespace KT1::Core::HudClockbar

#endif

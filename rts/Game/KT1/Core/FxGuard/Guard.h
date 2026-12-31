/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxGuard Core, engine-free: the frame rate guard (a rolling average and its decision), the effect settings it
// lowers, and the step-down of shadows at the start of a match. Values DESIGN unless a line says otherwise.

#ifndef KT1_CORE_FX_GUARD_H
#define KT1_CORE_FX_GUARD_H

#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace KT1::Core::FxGuard {

inline constexpr bool AUTO_MARKS_DEFAULT = false;   // KardashevAutoMarks: off until its picture has been seen on a screen (release 1288)

struct GuardConfig {
	float threshold = 60.0f;   // DESIGN (owner 2026-10-28): below this average, new optional effects are skipped
	float resume = 63.0f;      // DESIGN (owner 2026-10-28): back on only above this
	float window = 5.0f;       // DESIGN (owner 2026-10-28): seconds the average covers
	float bucket = 0.25f;      // DESIGN: seconds of a slice
	float warmup = 1.0f;       // DESIGN: seconds before the first decision
	float maxFrame = 1.0f;     // DESIGN: a longer frame counts as this long
	float hold = 4.0f;         // DESIGN (flicker bug 2026-11-05): seconds a state is kept
	// What the limit saves lifts the average over resume at once (display at 60: 40 full, 58 limited), so with hold alone the effects
	// came and went every 10 s, 146 changes in 20 minutes (Christopher's match of 2026-12-26). So:
	float slow = 6.0f;         // DESIGN: seconds the average stays below threshold first; more than the window, so one hitch is no reason
	float calm = 60.0f;        // DESIGN: seconds it stays above resume, unbroken, before the effects come back
	float kept = 120.0f;       // DESIGN: limited again within these seconds of coming back: that was too early,
	float more = 4.0f;         // DESIGN: and the next calm is this many times as long
	float calmMost = 960.0f;   // DESIGN: up to this; a return that lasted makes it as many times shorter again
	void Unsteady() { slow = calm = 0.0f; more = 1.0f; }   // as before 2026-12-31
};

// the figures for a display: with vsync at most these shares of its refresh rate (owner 2026-10-30); hz 0: unknown
GuardConfig ForDisplay(GuardConfig base, bool vsync, float hz);

class Guard {
public:
	explicit Guard(const GuardConfig& config = {}): cfg(config), calm(config.calm) {}
	void Frame(float dt);
	std::optional<float> Average() const;
	void Force(std::optional<float> average);   // test hook: an average instead of the measured one
	void SetEnabled(bool on) { enabled = on; }  // the player's switch
	bool Limiting() const { return enabled && limiting; }
	int Changes() const { return changes; }
	float Clock() const { return clock; }
	float Calm() const { return calm; }   // seconds the next return waits
	const GuardConfig& Config() const { return cfg; }

private:
	void Decide();
	struct Slice { int frames = 0; float time = 0.0f; };
	GuardConfig cfg;
	bool enabled = true, limiting = false;
	std::deque<Slice> slices;
	int frames = 0, changes = 0;
	float time = 0.0f, clock = 0.0f, since = std::numeric_limits<float>::infinity();
	float calm;
	std::optional<float> metFrom, backAt;   // the average asks for a change since; the last return
	std::optional<float> forced;
};

struct SettingsIo {
	std::function<std::string(const std::string&)> get;                        // "" when unset
	std::function<void(const std::string&, const std::string&)> set;
	std::function<void(const std::string&)> command;
};

// While a setting is held, its player's own value is published under the key plus this suffix (cleared on
// release), for what is set up once per match and must not take the guard's temporary value (FxDecals terrain).
constexpr const char* PLAYER_SUFFIX = "Player";

// the older effect settings lowered in the session overlay, and given back
class Overlay {
public:
	// marks: the limit also stops new ground marks; false where they fade by themselves (Core/AutoCut MarksConfig)
	void Apply(bool decalsOn, bool limiting, const SettingsIo& io, bool marks = true);
	void Release(const SettingsIo& io);
private:
	struct Mine { std::string player, value; };
	std::map<std::string, Mine> held;
};

struct Engine { int water = 1, size = 2048; bool shadows = true; };   // DESIGN: the values when unset
Engine ReadEngine(const SettingsIo& io);

struct LadderConfig {
	float threshold = 60.0f;   // DESIGN: the guard's
	float seconds = 8.0f;      // DESIGN: under the threshold before a step
	float settle = 7.0f;       // DESIGN: after a step before the next
	float window = 180.0f;     // DESIGN: the first seconds of a match only
};

class Ladder {
public:
	explicit Ladder(const LadderConfig& config = {}): cfg(config) {}
	static bool Recover(const SettingsIo& io);   // a run that ended without Restore: the player's values again
	std::string Update(float dt, std::optional<float> average, float matchSeconds, const SettingsIo& io);   // the step taken, ""
	size_t Restore(const SettingsIo& io);        // steps that had been taken; a setting changed since stays
	const std::vector<std::string>& Taken() const { return taken; }
private:
	std::string Step(const SettingsIo& io);
	LadderConfig cfg;
	float below = 0.0f, settling = 0.0f;
	std::vector<std::string> taken;
	std::optional<Engine> expect;
	std::string saved;
};

std::string LowerPreset(std::string preset);   // the preset one below; "": none

} // namespace KT1::Core::FxGuard

#endif

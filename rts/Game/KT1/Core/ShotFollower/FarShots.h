/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// Far-out shots (owner 2027-01-01): past the zoom at which units turn into icons a shot is one small flat yellow sign: a
// dash (shells, bolts, torpedoes), a wedge with its point in front (rockets, missiles) or a dart (bombs). Signs shrink as the
// view widens; where their pixels would start to flicker every shot becomes the same dot. A beam is a thin line.
// Widths are the visible ground width in map units (8 elmos). Pure: no engine types. Drawing only.
#pragma once

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace KT1::Core::FarShots {

enum class Sign : uint8_t { Dash, Wedge, Dart, Dot };

struct Look {
	Sign sign = Sign::Dash;
	float length = 3.5f, width = 2.0f;   // pixels at the smallest size a sign is drawn at
};

inline constexpr float GATE = 130.0f;             // DESIGN: with the default unit icon switch (IconConfig switch_zoom)
inline constexpr float GATE_SHARE = 0.89f;        // DESIGN: of the widest view, as the unit icons (switch_clamp)
// Measured over 400 places and angles (QA 2027-01-01 far-shots, stability.py): at scale 1 the lit pixels of a sign vary by
// 12 to 17 %, at 0.85 by up to 22 %, at 0.7 by up to 28 %. So signs stop at scale 1.
inline constexpr float DOT_FROM = 200.0f;         // DESIGN: from here on all shots are dots
inline constexpr float DOT_PIXELS = 3.0f;         // DESIGN: the smallest dot with a fully lit pixel wherever it lies
inline constexpr float BEAM_PIXELS = 1.5f;        // DESIGN
inline constexpr float BEAM_SECONDS = 0.15f;      // DESIGN (owner): game time a beam's line stays
inline constexpr float YELLOW[3] = {1.0f, 0.882f, 0.0f};        // DESIGN
inline constexpr float SNOW_YELLOW[3] = {0.745f, 0.541f, 0.0f};  // DESIGN (owner): dark yellow on snow
inline constexpr float SNOW_SIZE = 1.3f;          // DESIGN: on snow's bright, uneven ground a 3-pixel dot is lost, a 4-pixel one is not
inline constexpr float TRAIL[4] = {1.0f, 1.0f, 1.0f, 0.7f};         // DESIGN
inline constexpr float SNOW_TRAIL[4] = {0.28f, 0.29f, 0.32f, 0.9f};   // DESIGN (owner): grey on snow
inline constexpr float TRAIL_ELMOS = 56.0f;       // DESIGN: the near view's white trail
inline constexpr float TRAIL_PIXELS = 1.5f;       // DESIGN: one straight line behind the shot; SNOW_SIZE applies

inline bool Snow(std::string_view biome) { return biome == "tundra"; }

inline bool On(float width, float widest) {
	return width >= (widest > 0.0f ? std::min(GATE, GATE_SHARE * widest) : GATE);
}
inline bool Dots(float width) { return width >= DOT_FROM; }
// a sign's size against its smallest: it shrinks with the ground until it meets the dots
inline float Scale(float width) { return std::clamp(DOT_FROM / std::max(width, 1.0f), 1.0f, DOT_FROM / GATE); }

// icon: the weapon's strategic picture ("missile", "intercept"; empty: none); steers: the shot homes in
inline Look LookOf(std::string_view type, std::string_view fxClass, bool steers, std::string_view icon) {
	if (icon == "missile") return {Sign::Wedge, 8.5f, 4.0f};
	if (icon == "intercept") return {Sign::Wedge, 6.0f, 2.6f};
	if (type == "AircraftBomb") return {Sign::Dart, 4.0f, 3.0f};
	const auto starts = [fxClass](std::string_view head) { return fxClass.substr(0, head.size()) == head; };
	if (type == "TorpedoLauncher" || starts("trp_") || fxClass == "torpedo" || fxClass == "depth") return {Sign::Dash, 5.0f, 2.0f};
	const bool rocket = fxClass == "missile" || starts("tms_") || starts("rkt_") || starts("stm_");
	// homing bolts of the plasma classes are no rockets
	const bool homing = steers && (type == "LaserCannon" || type == "MissileLauncher") && !starts("pls_") && !starts("amd_") && fxClass != "charged";
	if (rocket || homing || type == "StarburstLauncher") return {Sign::Wedge, 5.0f, 2.4f};
	if (type == "LaserCannon" || starts("las_") || starts("pls_") || starts("amd_") || fxClass == "bolt") return {Sign::Dash, 4.5f, 1.5f};
	return {Sign::Dash, 3.5f, 2.0f};
}

// The shots whose white trail the original keeps at any zoom, by the weapon's look class, faction ("hum", "arachnid", ...) and
// scale. PARITY: its default_polytrail_01 and _07 never end (QA 2027-01-01 far-shots, NOTES.md).
inline bool KeepsTrail(std::string_view fxClass, std::string_view faction, std::string_view scale) {
	const auto among = [fxClass](std::initializer_list<std::string_view> list) { return std::find(list.begin(), list.end(), fxClass) != list.end(); };
	if (faction == "hum") return among({"aa_f1", "bmb_a", "bomb"}) || (fxClass == "shell" && scale == "xl");
	if (faction == "arachnid") return among({"art_g", "las_c", "las_d", "las_e", "pls_d", "t2d_g"}) || (fxClass == "shell" && scale == "xl");
	return false;
}
// the smoke that stays: a strategic interceptor's (the silo missiles draw their own, StrategicDraw.cpp)
inline bool KeepsSmoke(std::string_view recipe) { return recipe.substr(0, 4) == "stm_"; }

// the lines of the beams seen lately
struct Beam {
	uint64_t gun = 0;   // owner and mount
	int shot = -1;      // projectile id
	int step = 0;       // last step it was seen at
	float from[3] = {}, to[3] = {};
};
struct Beams {
	std::vector<Beam> lines;
	int lastStep = -1;

	void Clear() { lines.clear(); lastStep = -1; }
	// A gun's new beam takes the place of its last one, so that a moving beam leaves no fan. Beams of one step stay together.
	void See(const Beam& b) {
		std::erase_if(lines, [&b](const Beam& l) { return l.gun == b.gun && (l.step < b.step || l.shot == b.shot); });
		lines.push_back(b);
	}
	// drops what has stood its time; `now` in steps, `stepSeconds` game seconds a step
	void Age(float now, float stepSeconds) {
		if (static_cast<int>(now) < lastStep) lines.clear();   // another match time: a loaded game
		lastStep = static_cast<int>(now);
		std::erase_if(lines, [=](const Beam& l) { return (now - static_cast<float>(l.step)) * stepSeconds >= BEAM_SECONDS; });
	}
};

} // namespace KT1::Core::FarShots

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PNL-OP: the drawn glows of the order tiles. The HUD's sheets have no animation and no opacity, so a glow is a few round
// pieces inside the tile whose size and colour the panel sets each frame. No engine include.

#ifndef KT1_CORE_HUD_ORDERS_GLOW_H
#define KT1_CORE_HUD_ORDERS_GLOW_H

#include <array>
#include <cmath>
#include <string>

namespace KT1::Core::HudOrders {

// PARITY:lua.nx2 lua/ui/game/orders.lua (CreateOrderGlow, AddOrder's enable effect, CreateAutoBuildEffect): peaks and rates a second
constexpr float HOVER_PEAK = 0.4f, HOVER_RATE = 1.2f;
constexpr float READY_PEAK = 0.45f, READY_RATE = 2.0f, READY_GROW = 0.5f;
constexpr float AUTO_PEAK = 0.4f, AUTO_RATE = 0.35f;

// 0 at the start, 1 half way, 0 again after a period, and so on
inline float Wave(float t, float period) {
	if (!(t > 0.0f) || !(period > 0.0f)) return 0.0f;
	const float x = std::fmod(t, period) / period;
	return x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x;
}

// seconds since each began; below 0: not on
struct Clocks { float hover = -1.0f, ready = -1.0f, automatic = -1.0f; };
struct Glow {
	float alpha = 0.0f, scale = 1.0f;
	bool automatic = false;   // the auto mode's colour
};
inline Glow GlowOf(const Clocks& c) {
	Glow out;
	if (c.ready >= 0.0f) {   // starts at its brightest and widest, as the tile lights
		const float phase = 1.0f - Wave(c.ready, 2.0f / READY_RATE);
		out.alpha = phase * READY_PEAK;
		out.scale = 1.0f + phase * READY_GROW;
	}
	if (c.automatic >= 0.0f) {
		const float a = Wave(c.automatic, 2.0f * AUTO_PEAK / AUTO_RATE) * AUTO_PEAK;
		if (a > out.alpha) { out.alpha = a; out.automatic = true; }
	}
	if (c.hover >= 0.0f) {
		const float a = Wave(c.hover, 2.0f * HOVER_PEAK / HOVER_RATE) * HOVER_PEAK;
		if (a > out.alpha) { out.alpha = a; out.automatic = false; }
	}
	return out;
}

constexpr std::array<int, 3> GLOW_RINGS{36, 28, 18};   // DESIGN: dp, outer to inner; they lie over each other, so the middle is brightest
inline int RingSize(int ring, const Glow& g) { return static_cast<int>(static_cast<float>(GLOW_RINGS[ring]) * g.scale + 0.5f); }
inline std::string RingColour(const Glow& g) {   // DESIGN: the colours
	static constexpr char HEX[] = "0123456789abcdef";
	const float share = g.alpha * 0.5f;          // DESIGN: each ring's part of the glow
	const int a = share > 0.0f ? (share < 1.0f ? static_cast<int>(share * 255.0f + 0.5f) : 255) : 0;
	std::string out = g.automatic ? "#7dff9c" : "#a8dcff";
	out += HEX[a >> 4];
	out += HEX[a & 15];
	return out;
}

// the pieces of one tile's glow, unlit; ids og-<tile>-<ring>
inline std::string GlowMarkup(const std::string& tile) {
	std::string out = "<div class=\"oglow\" style=\"position: absolute; left: 50%; top: 50%; width: 0dp; height: 0dp; pointer-events: none;\">";
	for (int i = 0; i < static_cast<int>(GLOW_RINGS.size()); ++i) {
		const int size = GLOW_RINGS[i];
		out += "<div id=\"og-" + tile + "-" + std::to_string(i) + "\" style=\"display: block; position: absolute; pointer-events: none; left: " + std::to_string(-size / 2)
			+ "dp; top: " + std::to_string(-size / 2) + "dp; width: " + std::to_string(size) + "dp; height: " + std::to_string(size)
			+ "dp; border-radius: " + std::to_string(size / 2) + "dp; background-color: #00000000;\"></div>";
	}
	return out + "</div>";
}

} // namespace KT1::Core::HudOrders

#endif

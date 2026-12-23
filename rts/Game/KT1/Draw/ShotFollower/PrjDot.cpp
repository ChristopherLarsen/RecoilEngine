/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 ShotFollower: the projectile dot rules (LUA-FREE D05; LuaUI/fx/prjdot.lua).

#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Draw/ShotFollower/PrjDot.h"

#include <cmath>

namespace KT1::ShotFollower {
namespace {
constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn

const PrjDotWeapon* RowOf(const PrjDotConfig& c, std::string_view weapon) {
	for (const PrjDotWeapon& row : c.weapons)
		if (row.weapon == weapon) return &row;
	return nullptr;
}
float ScaleOr(const PrjDotConfig& c, float scale) { return scale < 0.0f ? c.icon_scale : scale; }   // negative: unset
} // namespace

bool PrjDotOn(const PrjDotConfig& c, float zoomUnits) { return zoomUnits >= c.gate; }

float PrjDotZoom(const PrjDotConfig& c, const float (&camera)[3], const float (&focus)[3]) {
	const float dx = camera[0] - focus[0], dy = camera[1] - focus[1], dz = camera[2] - focus[2];
	return std::sqrt(dx * dx + dy * dy + dz * dz) / c.map_unit;
}

float PrjDotGateZoom(const PrjDotConfig& c, float zoomElmos, const float (&camera)[3], const float (&focus)[3]) {
	return zoomElmos >= 0.0f ? zoomElmos / c.map_unit : PrjDotZoom(c, camera, focus);
}

float PrjDotOverviewZoom(const PrjDotConfig& c, float playWidth, float playDepth, float shape, float zoom) {
	constexpr float BORDER = 5.0f;   // PARITY: ren_BorderSize, map units (faf-re misc/RuntimeTuningGlobals.cpp:138)
	constexpr float FACTOR = 1.0f;   // PARITY: the overview's own (lua/ui/game/minimap.lua:129)
	return Core::Input::MaxZoomWidth(playWidth / c.map_unit, playDepth / c.map_unit, shape, FACTOR, BORDER) / zoom;
}

void PrjDotColour(const PrjDotConfig& c, const float* teamRgb, float (&out)[4]) {
	const bool plain = c.force_yellow || teamRgb == nullptr;
	for (int i = 0; i < 3; ++i) out[i] = plain ? c.colour[i] : teamRgb[i];     // DESIGN: x, y, z
	out[3] = plain ? c.colour[3] : 1.0f;
}

float PrjDotPixels(const PrjDotConfig& c, float scale, std::string_view weapon) {
	const PrjDotWeapon* row = RowOf(c, weapon);
	const float field = row != nullptr && row->size > 0.0f ? row->size : c.size_field;
	return field * ScaleOr(c, scale);
}

float PrjIconPixels(const PrjDotConfig& c, float scale) { return c.icon_px * ScaleOr(c, scale); }

float PrjDotGlow(const PrjDotConfig& c, float seconds) {
	if (!c.glow_on) return 0.0f;
	return c.glow_min + (c.glow_max - c.glow_min) * (0.5f + 0.5f * std::sin(TAU * seconds / c.glow_period_s));     // DESIGN: a sine between min and max
}

const PrjDotIcon* PrjDotIconOf(const PrjDotConfig& c, std::string_view weapon) {
	if (!c.icons_on) return nullptr;
	const PrjDotWeapon* row = RowOf(c, weapon);
	if (row == nullptr || row->icon.empty()) return nullptr;
	for (const PrjDotIcon& icon : c.icons)
		if (icon.name == row->icon) return &icon;
	return nullptr;
}

} // namespace KT1::ShotFollower

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Frozen Lua oracle: hud_core.lua in game 03e528c1 (game-build tools/test/cases/hudhost_panel_geometry.lua).

#include "../KT1Test.h"

#include <cstdio>
#include <limits>
#include <string_view>

#include "Game/KT1/Core/HudHost/PanelGeometry.h"

using namespace KT1::Core::HudHost;

KT1_CASE("HUDHOST-PANEL-RECT", "visible HUD boxes preserve fractions and use the GL bottom-left origin") {
	const auto rect = VisiblePanelRect(-0.25f, 32.5f, 128.5f, 29.25f, 720.0f);
	KT1_CHECK(rect.has_value());
	KT1_CHECK_EQ(rect->x, -0.25f);
	KT1_CHECK_EQ(rect->y, 658.25f);
	KT1_CHECK_EQ(rect->width, 128.5f);
	KT1_CHECK_EQ(rect->height, 29.25f);
	KT1_CHECK(!VisiblePanelRect(14.0f, 20.0f, 0.0f, 31.0f, 720.0f));
	KT1_CHECK(!VisiblePanelRect(14.0f, 20.0f, 42.0f, -1.0f, 720.0f));
}

KT1_CASE("HUDHOST-PANEL-CLEAR", "the camera retains panel order, excludes missing or folded boxes and rounds only the signature") {
	std::string observed;
	const auto marker = [](float value, char* buffer) { std::snprintf(buffer, 128, "[%g]", value); };
	const PanelClearance out = CollectPanelClearance([&](std::string_view id) -> std::optional<PanelRect> {
		if (!observed.empty()) observed += ' ';
		observed += id;
		if (id == "eco") return PanelRect{-0.25f, 658.25f, 128.5f, 29.25f};
		if (id == "minimap") return PanelRect{0.0f, 0.0f, std::numeric_limits<float>::quiet_NaN(), 10.0f};
		if (id == "orders") return PanelRect{320.0f, 180.0f, 320.0f, 180.0f};
		return std::nullopt;
	}, marker, 1280.0f, 720.0f);
	KT1_CHECK_EQ(observed, std::string("eco minimap rcol clockbar orders"));
	observed.clear();
	const PanelClearance bulkhead = CollectPanelClearance([&](std::string_view id) -> std::optional<PanelRect> {
		observed += std::string(id) + ' ';
		return PanelRect{1, 2, 3, 4};
	}, marker, 1280.0f, 720.0f, true);
	KT1_CHECK_EQ(observed, std::string("eco bars minimap score clockbar ucard orders build "));
	KT1_CHECK_EQ(bulkhead.count, std::size_t(8));
	const PanelClearance empty = CollectPanelClearance([](const char*) -> std::optional<PanelRect> {
		return std::nullopt;
	}, marker, 1280.0f, 720.0f);
	KT1_CHECK(empty.count == 0 && empty.signature.empty());
	KT1_CHECK_EQ(out.count, std::size_t(2));
	KT1_CHECK_EQ(out.signature, std::string("eco:[-0.25],[658.25],[128.5],[29.25] orders:[320],[180],[320],[180]"));
	KT1_CHECK_EQ(out.bounds[0][0], -0.25f / 1280.0f * 2.0f - 1.0f);
	KT1_CHECK_EQ(out.bounds[0][2], 128.25f / 1280.0f * 2.0f - 1.0f);
	KT1_CHECK_EQ(out.bounds[1][0], -0.5f);
	KT1_CHECK_EQ(out.bounds[1][1], -0.5f);
	KT1_CHECK_EQ(out.bounds[1][2], 0.0f);
	KT1_CHECK_EQ(out.bounds[1][3], 0.0f);
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: StartMarks, the start position plaques of the world view (lua/ui/game/worldview.lua
// MarkStartPositions/CreatePositionMarker): when the start positions are revealed, each enemy army's nickname sits
// at its start on a black plaque with an army-coloured frame, a click on a plaque dismisses it, and a plaque partly
// out of view is hidden. An observer sees every army's plaque. There is no expiry.
// The gate is MatchStartApi::Revealed beside Spawned (the synced Lua door stays closed to unsynced callers).
//
// Replaces:   lua/ui/game/worldview.lua (the start markers only)
// Switch:     mod option kt1_startmarks. Unsynced
// Reads:      MatchStartApi::Revealed/Spawned, HudMatch::Armies
// Lua:        none; the DrawScreen and MousePress call-ins only

#include "Game/KT1/Core/HudMarks/Marks.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <vector>

namespace KT1 {
namespace {

namespace C = Core::HudMarks;
namespace M = HudMatch;
namespace S = HudScene;
namespace U = HudUnits;

constexpr char NAME[] = "StartMarks";
constexpr float FONT = 12.5f;                       // DESIGN: the original 12
constexpr float FRAME_INSET = 2.5f, ICON_GAP = 2.5f;   // DESIGN: the original 2, 2
constexpr float PARK = -1024.5f;                    // DESIGN: the original -1000, parked off screen
constexpr float BEHIND = 1.0f;                      // DESIGN: OnScreen's z from 1: behind the camera
constexpr float FULL = 255.0f;                      // DESIGN: 8-bit colour

std::string IconFor(const std::string& side) {      // the faction icon for a side, where one ships
	std::string name;
	for (const char c : side) name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	if (name.empty()) return {};
	for (const std::string path : {"icons/" + name + ".png", "bitmaps/icons/" + name + ".png",
			"textures/ui/factions/" + name + ".png", "textures/ui/factions/" + name + ".dds"})
		if (U::FileExists(path)) return path;
	return {};
}

class StartMarks final: public HudKit::Panel {
public:
	StartMarks(): Panel(PanelInfo(NAME, "lua/ui/game/worldview.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-28, {   // DESIGN: just above HudPings' layer
			{"callin", "DrawScreen", "screen"}, {"callin", "MousePress", "press"}, {"callin", "DrawWorldPreUnit", "world"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "screen") Screen();
		else if (name == "world") Rings();
		else if (name == "press") {
			lua_pushboolean(L, Press(ArgNumber(0), ArgNumber(1), static_cast<int>(ArgNumber(2))));
			return 1;
		}
		return 0;
	}

private:
	struct Shown {
		C::StartMark mark;
		std::string icon;
		HudDraw::Box box{PARK, PARK, PARK, PARK};   // where it was last drawn whole; parked until then
	};

	void Build() {   // once, when the starts are revealed and any army has one
		if (built || !MatchStartApi::Revealed()) return;
		const auto all = M::Armies();
		std::map<int, C::Spawn> spawned;
		for (const auto& army : all) {
			float x = 0, y = 0, z = 0;
			if (MatchStartApi::Spawned(army.team, x, y, z)) spawned[army.team] = {x, y, z};
		}
		if (spawned.empty()) return;
		std::vector<C::Army> armies;
		std::map<int, std::string> icons;
		for (const auto& army : all) {
			const std::string icon = IconFor(army.side);
			icons[army.team] = icon;
			const float r = static_cast<float>(army.rgb[0]) / FULL, g = static_cast<float>(army.rgb[1]) / FULL,
				b = static_cast<float>(army.rgb[2]) / FULL;   // DESIGN: red, green, blue
			armies.push_back({army.team, army.gaia, army.name, {r, g, b}, !icon.empty()});
		}
		const bool observer = M::Spectating() || M::Replay();
		const auto selected = C::SelectStartMarks(armies, spawned, observer, M::MyTeam(),
			[](int a, int b) { return M::Allied(a, b) && M::Allied(b, a); });
		shown.clear();
		for (const auto& mark : selected) {
			Shown one;
			one.mark = mark;
			one.icon = icons[mark.team];
			shown.push_back(one);
			std::vector<C::FurtherStart> further;   // a common army's other players
			std::vector<std::string> theirs;
			for (const auto& s : MatchStartApi::FurtherStarts(mark.team)) {
				theirs.push_back(s.side.empty() ? one.icon : IconFor(s.side));
				further.push_back({{s.x, s.y, s.z}, s.name, !theirs.back().empty()});
			}
			const auto marks = C::FurtherMarks(mark, further);
			for (size_t i = 0; i < marks.size(); ++i) shown.push_back({marks[i], theirs[i]});
		}
		built = true;
	}
	// PARITY:15-060 while the no-rush time runs, the circle an army may not leave is drawn on the ground around its start:
	// mine and my allies' (an observer sees every army's), in the army's colour
	void Rings() {
		constexpr float ALPHA = 0.8f, WIDTH = 3.0f;   // DESIGN: the ring
		constexpr int PARTS = 96;                     // DESIGN
		const bool observer = M::Spectating() || M::Replay();
		bool drawn = false;
		for (const auto& army : M::Armies()) {
			if (army.gaia || (!observer && !M::Allied(M::MyTeam(), army.team))) continue;
			float x = 0, z = 0, radius = 0;
			if (!MatchStartApi::Protection(army.team, x, z, radius)) continue;
			if (!drawn) S::DepthTest(false);
			drawn = true;
			S::GroundCircle({static_cast<float>(army.rgb[0]) / FULL, static_cast<float>(army.rgb[1]) / FULL, static_cast<float>(army.rgb[2]) / FULL, ALPHA}, WIDTH, {x, 0.0f, z}, radius, PARTS);
		}
		if (!drawn) return;
		S::End();
		S::DepthTest(true);
	}
	void Screen() {
		Build();
		for (auto& one : shown) one.box = {PARK, PARK, PARK, PARK};
		if (hidden || shown.empty()) return;
		const auto view = HudKit::ViewSize();
		// with the screen and the larger text, never smaller than on a small one
		const float grow = std::max(1.0f, HudKit::DpRatio()), font = FONT * grow, inset = FRAME_INSET * grow;
		for (auto& one : shown) {
			const auto& mark = one.mark;
			const auto at = S::OnScreen({mark.x, mark.y, mark.z});
			const float nameW = HudDraw::TextWidth(mark.name) * font;
			auto plaque = C::PlaqueBox(nameW / grow, FONT, mark.hasIcon);
			plaque.w *= grow;
			plaque.h *= grow;
			const C::Box box{at.x - plaque.w * C::HALF, at.y - plaque.h * C::HALF, plaque.w, plaque.h};
			if (!C::FullyInside(box, view.width, view.height, at.z >= BEHIND)) continue;   // behind, or an edge out of view
			one.box = {box.x, box.y, box.x + box.w, box.y + box.h};
			HudDraw::Rect({0.0f, 0.0f, 0.0f, 1.0f}, one.box);   // DESIGN: the black box, under the frame
			HudDraw::Rect({mark.rgb[0], mark.rgb[1], mark.rgb[2], 1.0f},
				{one.box.x0 + inset, one.box.y0 + inset, one.box.x1 - inset, one.box.y1 - inset});
			const float centre = at.x + (mark.hasIcon ? font * C::HALF : 0.0f);   // the name shifted right by half the icon
			HudDraw::Text(mark.name, centre, at.y, font, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Middle);
			if (mark.hasIcon && !one.icon.empty()) {
				const float right = centre - nameW * C::HALF - ICON_GAP * grow;   // the icon's right edge, left of the name
				HudDraw::Image(one.icon, {right - font, at.y - font * C::HALF, right, at.y + font * C::HALF});
			}
		}
		HudDraw::End();
	}
	bool Press(float x, float y, int button) {   // a left click on a drawn plaque dismisses it; the rest pass through
		if (button != 1) return false;
		Build();
		for (auto it = shown.begin(); it != shown.end(); ++it) {
			const auto& box = it->box;
			if (x < box.x0 || x > box.x1 || y < box.y0 || y > box.y1) continue;
			shown.erase(it);
			return true;
		}
		return false;
	}

	std::vector<Shown> shown;
	bool built = false;
};

} // namespace

KT1_REGISTER_SYSTEM(StartMarks, 8104, StartMarks)

} // namespace KT1

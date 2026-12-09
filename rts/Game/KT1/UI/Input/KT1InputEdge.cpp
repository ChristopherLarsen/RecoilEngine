/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// No edge scrolling over the interface (code/LuaUI/Widgets/hud_edgeguard.lua). The engine scrolls at the screen edge from its
// settings alone; they are off, for this session only, while the pointer is over the HUD or the minimap, and the band is set
// to a few pixels with this game's camera (the stock camera keeps the player's own).

#include "Game/KT1/Core/Input/Edge.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <array>
#include <cstdlib>
#include <set>

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;

constexpr char NAME[] = "InputEdge";
constexpr std::array KEYS{"WindowedEdgeMove", "FullscreenEdgeMove"};
constexpr const char* WIDTH = "EdgeMoveWidth";
constexpr float READ_EVERY = 0.25f;       // PLACEHOLDER: seconds between rectangle reads
constexpr int DEPTH = 3;                  // DESIGN: levels under the HUD body searched for panels
constexpr int PARENTS = 32;               // DESIGN: a document is never this deep

// the element counts as interface; not the layout columns, which span the screen and take no pointer
bool Part(const Rml::Element& e) {
	const auto& id = e.GetId();
	return e.IsClassSet("panel") || id == "hub" || id == "vispanel" || id == "clockbar" || id == "selstrip";
}

class InputEdge final: public HudKit::Panel {
public:
	InputEdge(): Panel(PanelInfo(NAME, "LuaUI/input/input_edge.lua (hud_edgeguard)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {-35, {                    // DESIGN: the widget's layer
			{"step", "", ""},
			{"start", "", "start"},
			{"callin", "ViewResize", "fit"},
			{"shutdown", "", "stop"},
			{"api", "hudEdge.Blocked", "blocked"},
			{"api", "hudEdge.Over", "over"},
			{"api", "hudEdge.Band", "band"},
			{"api", "hudEdge.OwnWidth", "width"},
			{"api", "hudEdge.Rects", "rects"},
		}};
	}
	void Update(float dt) override {
		age += dt;
		if (age >= READ_EVERY) {
			age = 0.0f;
			Read();
		}
		const auto at = Input::Mouse();
		Block(Over(at.x, at.y) || HudKit::OverHud());
	}
	int Event(const std::string& name) override {
		if (name == "start") {
			for (size_t i = 0; i < KEYS.size(); ++i) own[i] = Input::ConfigInt(KEYS[i], 1);
			ownWidth = M::Config(WIDTH);
			if (ownWidth.empty()) ownWidth = "0.02";   // DESIGN: the engine's default
			Fit();
		} else if (name == "fit") Fit();
		else if (name == "stop") {
			Block(false);
			if (band) Input::SetText(WIDTH, ownWidth);
		} else return Answer(name);
		return 0;
	}

private:
	int Answer(const std::string& name) {
		if (name == "blocked") lua_pushboolean(L, blocked);
		else if (name == "over") {
			Read();
			lua_pushboolean(L, Over(ArgNumber(0), ArgNumber(1)));
		} else if (name == "rects") lua_pushnumber(L, static_cast<float>(rects.size()));
		else if (name == "width") lua_pushstring(L, ownWidth.c_str());
		else if (name == "band" && band) lua_pushnumber(L, *band);
		else return 0;
		return 1;
	}
	void Fit() {
		band.reset();
		if (Input::ConfigInt("KardashevStrategicZoom", 1) == 0) return;   // the stock camera
		const auto px = M::Config("KardashevCamEdgeBand");   // CAM-004 R6: the band width is a setting
		band = I::BandShare(Input::WindowWidth(), HudKit::ViewSize().height, px.empty()? I::BAND_PX: std::max(1.0f, std::strtof(px.c_str(), nullptr)));
		Input::SetText(WIDTH, HudKit::Number(*band, "%.6f"));
	}
	void Block(bool on) {
		if (on == blocked) return;
		blocked = on;
		for (size_t i = 0; i < KEYS.size(); ++i) Input::SetInt(KEYS[i], on ? 0 : own[i]);
	}
	// x, y from the top left
	struct Box {
		float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
		bool Holds(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
	};
	static Box BoxOf(Rml::Element& e) {
		const float x = e.GetAbsoluteLeft(), y = e.GetAbsoluteTop();
		return {x, y, x + e.GetOffsetWidth(), y + e.GetOffsetHeight()};
	}
	void Read() {
		rects.clear();
		auto* body = HudKit::El("hud");
		if (body != nullptr && !hidden) Walk(*body, 1);
	}
	void Walk(Rml::Element& e, int depth) {
		for (int i = 0; i < e.GetNumChildren(); ++i) {
			auto* c = e.GetChild(i);
			if (c == nullptr || c->GetOffsetWidth() <= 0.0f || c->GetOffsetHeight() <= 0.0f || c->IsClassSet("hidden") || c->IsClassSet("collapsed")) continue;
			if (Part(*c)) rects.push_back(BoxOf(*c));
			else if (depth < DEPTH) Walk(*c, depth + 1);
		}
	}
	// the element under the pointer, or a parent, is a shown panel, part or button whose box holds it (the hover lags a moved pointer)
	static bool Hovered(float x, float y) {
		auto* e = HudKit::Hover();
		for (int i = 0; i < PARENTS && e != nullptr && e->GetId() != "hud"; ++i, e = e->GetParentNode())
			if ((Part(*e) || e->HasAttribute("tip")) && !e->IsClassSet("hidden") && e->GetOffsetWidth() > 0.0f) return BoxOf(*e).Holds(x, y);
		return false;
	}
	bool Over(float x, float fromBottom) const {
		if (hidden) return false;
		if (Input::AboveMinimap(x, fromBottom)) return true;
		const float y = HudKit::ViewSize().height - fromBottom;
		return std::any_of(rects.begin(), rects.end(), [&](const Box& b) { return b.Holds(x, y); }) || Hovered(x, y);
	}

	std::array<int, KEYS.size()> own{1, 1};
	std::string ownWidth = "0.02";        // DESIGN: the engine's default
	std::optional<float> band;            // the width set here; none with the stock camera
	std::vector<Box> rects;
	float age = READ_EVERY;
	bool blocked = false;
};

} // namespace

KT1_REGISTER_SYSTEM(InputEdge, 8302, InputEdge)

} // namespace KT1

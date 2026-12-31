/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudDevMode. While the match has God Mode on (game rules parameter dev_mode, LuaRules/Gadgets/dev_mode.lua) and
// the player's army is a God Mode army: a red "GOD MODE" mark under the time group. Dev-only text, not translated.
//
// Replaces:   code/LuaUI/Widgets/dev_mode_hud.lua
// Switch:     mod option kt1_huddevmode. Unsynced
// Reads:      game and team rules parameters, the laid-out time group
// Lua:        WG.devMode { On, Badge }, for the checks

#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>

namespace KT1 {
namespace {

namespace M = HudMatch;

constexpr const char* TEXT = "GOD MODE";
constexpr float SIZE = 15.0f;             // DESIGN (2026-10-29): dp, the text height, small, readable
constexpr float TOP = 100.0f;             // DESIGN (2026-10-29): dp from the top when the HUD gives no rects
constexpr float PAD = 6.0f;               // DESIGN: dp
constexpr float GAP = 6.0f;               // DESIGN (owner 2026-11-04): dp under the time group
constexpr float LIFT = 2.0f;              // DESIGN: dp, the text over its padding
constexpr float EVERY = 0.2f;             // DESIGN: seconds
constexpr HudDraw::Rgba RED{0.75f, 0.05f, 0.05f, 0.9f}, WHITE{1.0f, 1.0f, 1.0f, 1.0f};   // DESIGN

class HudDevMode final: public HudKit::Panel {
public:
	HudDevMode(): Panel(PanelInfo("HudDevMode", "LuaUI/Widgets/dev_mode_hud.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-200, {   // DESIGN: the widget's layer
			{"api", "devMode.On", "on"},
			{"api", "devMode.Badge", "badge"},
			{"callin", "DrawScreen", "screen"},
		}};
	}
	void Taken() override {
		at = 0.0f;
		marked.reset();
	}
	void Update(float dt) override {
		at -= dt;
		if (at > 0.0f) return;
		at = EVERY;
		const int team = M::MyTeam();
		on = M::IsOne(M::GameParam("dev_mode")) && M::IsOne(M::TeamParam(L, team, "dev_mode"));
		if (on != marked) {               // the alerts make room for the mark
			marked = on;
			HudKit::Class("hud", "dev-mode", on);
		}
	}
	int Event(const std::string& name) override {
		if (name == "screen") {
			if (on) Draw();
			return 0;
		}
		if (name == "on") lua_pushboolean(L, on);
		else if (name == "badge" && badge) {
			lua_newtable(L);
			int i = 0;
			for (const float v: {badge->x0, badge->y0, badge->x1, badge->y1}) {
				lua_pushnumber(L, v);
				lua_rawseti(L, -2, ++i);
			}
		} else return 0;
		return 1;
	}

private:
	// a fixed slot under the time group (and the PAUSED badge), never under the alert line, which would move it (owner 2026-11-13)
	static float Top(float k) {
		std::optional<float> low;
		for (const char* id: {"clockbar", "paused"}) {
			auto* e = HudKit::El(id);
			if (e == nullptr || e->GetOffsetHeight() <= 0.0f || e->GetOffsetWidth() <= 0.0f) continue;
			low = std::max(low.value_or(0.0f), e->GetAbsoluteTop() + e->GetOffsetHeight());
		}
		return low ? *low + GAP * k : TOP * k;
	}
	void Draw() {
		const auto view = HudKit::ViewSize();
		const float k = HudKit::DpRatio(), size = SIZE * k, pad = PAD * k;
		const float half = HudDraw::TextWidth(TEXT) * size / 2.0f + pad, middle = view.width / 2.0f;   // DESIGN: halves
		const float y = Top(k), height = size + pad + pad, top = view.height - y;
		badge = HudDraw::Box{middle - half, y, middle + half, y + height};   // from the top
		HudDraw::Rect(RED, {middle - half, top - height, middle + half, top});
		HudDraw::Text(TEXT, middle, top - size - pad + LIFT * k, size, WHITE, HudDraw::Align::Centre);
		HudDraw::End();
	}

	bool on = false;
	float at = 0.0f;
	std::optional<bool> marked;
	std::optional<HudDraw::Box> badge;
};

} // namespace

KT1_REGISTER_SYSTEM(HudDevMode, 8084, HudDevMode)

} // namespace KT1

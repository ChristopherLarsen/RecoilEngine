/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudDevMode. While the match has Dev Mode on (game rules parameter dev_mode, LuaRules/Gadgets/dev_mode.lua) and
// the player's army is a Dev Mode army: a red "DEV MODE" mark under the time group; the build tray lists the army's own faction only
// (owner 2026-11-04) and its cards carry the faction's tag and "2s · free" (HudBuild draws them). Dev-only text, not translated.
//
// Replaces:   code/LuaUI/Widgets/dev_mode_hud.lua
// Switch:     mod option kt1_huddevmode. Unsynced
// Reads:      game, team and unit rules parameters, the selection, the laid-out time group
// Lua:        WG.devMode { On, Shown, Own, Badge }, for the checks

#include "Game/KT1/Core/HudBuild/DevMode.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>

namespace KT1 {
namespace {

namespace D = Core::DevMode;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr const char* TEXT = "DEV MODE";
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
			{"api", "devMode.Shown", "shown"},
			{"api", "devMode.Own", "own"},
			{"api", "devMode.Badge", "badge"},
			{"callin", "DrawScreen", "screen"},
		}};
	}
	void Taken() override {
		at = 0.0f;
		tray.reset();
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
		const auto letter = M::String(M::TeamParam(L, team, "dev_mode_faction"));
		own = letter.empty() ? 0 : letter[0];
		const auto selected = M::Selection();
		shown = on && !M::Spectating() && std::any_of(selected.begin(), selected.end(), [this](int u) {
			return !std::holds_alternative<std::monostate>(U::Param(L, u, "dev_mode_added"));
		});
		Tray();
	}
	int Event(const std::string& name) override {
		if (name == "screen") {
			if (on) Draw();
			return 0;
		}
		if (name == "on" || name == "shown") lua_pushboolean(L, name == "on" ? on : shown);
		else if (name == "own" && own != 0) lua_pushlstring(L, &own, 1);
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
	void Tray() {                         // the tray's filter and decoration, when they change
		const std::string now = on ? std::string("on") + own : std::string();
		if (tray == now || (!tray && now.empty())) return;
		tray = now;
		std::vector<HudKit::Value> args{std::string("HudBuild"), std::string("filter")};
		if (on) {
			std::string ids;
			for (int id = 1; id <= U::Count(); ++id) {
				const auto* def = U::Find(id);
				if (def != nullptr && D::Allowed(*def, own)) ids += (ids.empty() ? "" : ",") + std::to_string(id);
			}
			args.emplace_back(ids);
		}
		Call("WG.hudNative.Send", args);
		Call("WG.hudNative.Send", {std::string("HudBuild"), std::string("decorated"), on});
	}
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

	bool on = false, shown = false;
	char own = 0;                         // the army's faction, 0: not known
	float at = 0.0f;
	std::optional<bool> marked;
	std::optional<std::string> tray;
	std::optional<HudDraw::Box> badge;
};

} // namespace

KT1_REGISTER_SYSTEM(HudDevMode, 8084, HudDevMode)

} // namespace KT1

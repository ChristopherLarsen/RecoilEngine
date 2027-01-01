/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudQuiet (concept D). While the cursor is over the battlefield (no HUD element under it), every panel farther
// than 5 rem from it fades (class "quiet", the skin's transition); a panel near the cursor, or attended (hud.Attend, tutorial), stays.
// Option "fold", default off: the orders panel folds to a rim (class "folded") while the cursor is as far from it.
// Option "quiet", default on. Works on mouse moves only; the rectangles are read again twice a second.
//
// Replaces:   code/LuaUI/Widgets/hud_quiet.lua
// Switch:     mod option kt1_hudquiet. Unsynced
// Reads:      the mouse, the laid-out panels, WG.hud.attended
// Lua:        WG.hudQuiet { IsQuiet, Refresh }

#include "Game/KT1/Core/HudPanels/Fps.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <set>

namespace KT1 {
namespace {

namespace P = Core::HudPanels;

constexpr float RECTS_EVERY = 0.5f;       // DESIGN: seconds
struct Part { const char* id; std::initializer_list<const char*> attend; };   // the tutorial's panel ids (TUT-SCRIPT-HUD-IDS)
const Part PARTS[] = {
	{"lcol", {"eco", "status"}}, {"minimap", {"minimap"}}, {"rcol", {"session"}}, {"clockbar", {"clockbar"}}, {"groups", {"groups"}},
	{"selstrip", {"selstrip"}}, {"build-grid", {"build"}}, {"build-foot", {"build"}}, {"build-tabs", {"build"}},
	{"build-tierbar", {"build"}}, {"build-pager", {"build"}},
	{"pan-eco", {"eco"}}, {"pan-map", {"minimap"}}, {"pan-clk", {"clockbar"}}, {"pan-groups", {"groups"}},   // the Bulkhead look's boxes
};

class HudQuiet final: public HudKit::Panel {
public:
	HudQuiet(): Panel(PanelInfo("HudQuiet", "LuaUI/Widgets/hud_quiet.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-35, {   // DESIGN: the widget's layer
			{"api", "hudQuiet.IsQuiet", "isquiet"},
			{"api", "hudQuiet.Refresh", "refresh"},
			{"on", "attend", "attend"},
			{"on", "layout", "refresh"},
			{"on", "options", "moved"},
			{"callin", "ViewResize", "refresh"},
		}};
	}
	void Attach() override {
		quiet.clear();
		fold.Forget();
		folded = false;
	}
	void Update(float dt) override {
		age += dt;
		const bool fresh = age >= RECTS_EVERY;
		if (fresh) {
			age = 0.0f;
			ReadRects();
		}
		const auto mouse = HudUnits::Mouse();
		const bool field = !HudKit::OverHud();
		if (!fresh && !dirty && mouse.x == x && mouse.y == y && field == over) return;
		dirty = false;
		x = mouse.x;
		y = mouse.y;
		over = field;
		Apply();
	}
	int Event(const std::string& name) override {
		if (name == "isquiet") {
			lua_pushboolean(L, quiet.contains(ArgString(0)));
			return 1;
		}
		dirty = true;
		if (name == "refresh") {
			age = RECTS_EVERY;
			fold.Forget();
		}
		return 0;
	}

private:
	void ReadRects() {
		rects.clear();
		if (auto* e = HudKit::El("orders"); e != nullptr && e->IsVisible(true)) {   // hidden, it keeps the box of its last layout
			const float left = e->GetAbsoluteLeft(), top = e->GetAbsoluteTop();
			fold.Measure({left, top, left + e->GetOffsetWidth(), top + e->GetOffsetHeight()});
		}
		for (const auto& part: PARTS) {
			auto* e = HudKit::El(part.id);
			if (e == nullptr || e->GetOffsetWidth() <= 0.0f || e->GetOffsetHeight() <= 0.0f) continue;
			const float left = e->GetAbsoluteLeft(), top = e->GetAbsoluteTop();
			rects[part.id] = {left, top, left + e->GetOffsetWidth(), top + e->GetOffsetHeight()};
		}
	}
	bool Attended(const Part& part) const {          // hud.attended, a set of ids
		lua_getfield(L, 1, "attended");              // DESIGN: hud is the call's first argument
		bool yes = false;
		for (const char* id: part.attend) {
			if (!lua_istable(L, -1)) break;
			lua_getfield(L, -1, id);
			yes = yes || lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		return yes;
	}
	static bool OrdersInUse() {
		const auto* hud = HudKit::El("hud");
		const auto* menu = HudKit::El("firepop");
		return (hud != nullptr && (hud->IsClassSet("orders-expanded") || hud->IsClassSet("edit"))) || (menu != nullptr && !menu->IsClassSet("hidden"));
	}
	void Apply() {
		const float near = P::QUIET_NEAR_DP * HudKit::DpRatio();
		const bool rim = fold.Step(ProfileIs("fold", true), Attended({"orders", {"orders"}}) || OrdersInUse(), x, y, near);
		if (rim != folded) {
			folded = rim;
			HudKit::Class("orders", "folded", rim);
		}
		const bool active = over && !ProfileIs("quiet", false) && !hidden;
		for (const auto& part: PARTS) {
			const auto r = rects.find(part.id);
			const bool on = active && r != rects.end() && !Attended(part) && P::Distance(x, y, r->second) >= near;
			if (on == quiet.contains(part.id)) continue;
			if (on) quiet.insert(part.id);
			else quiet.erase(part.id);
			HudKit::Class(part.id, "quiet", on);
		}
	}

	std::map<std::string, P::Bounds> rects;
	P::CursorFold fold;
	bool folded = false;                             // the class on the orders panel
	std::set<std::string> quiet;                     // the panels with the class
	float age = RECTS_EVERY, x = -1.0f, y = -1.0f;
	bool over = false, dirty = true;
};

} // namespace

KT1_REGISTER_SYSTEM(HudQuiet, 8086, HudQuiet)

} // namespace KT1

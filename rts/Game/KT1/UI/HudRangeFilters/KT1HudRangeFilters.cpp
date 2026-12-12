/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: the range filters panel (code/LuaUI/Widgets/hud_range_filters.lua). Step argument: the tools panel is open. Event
// "looks", (role, width, dash, period, red, green, blue)...: the ring styles of config/ring_palette.lua (period 0: solid), once.
// Every change goes back as WG.hudRangeFilters.Set("on.<filter>" | "combine.<section>" | "cond.<condition>", value): the
// table the ring drawing reads stays the widget's.

#include "Game/KT1/Core/HudRangeFilters/Panel.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace P = Core::HudRangeFilters;
constexpr char NAME[] = "HudRangeFilters";
const auto CONTROLS = P::Controls();

class HudRangeFilters final: public HudKit::Panel {
public:
	HudRangeFilters(): HudKit::Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_range_filters.lua")) {
		for (auto& look: palette) look.solid = true;
	}

protected:
	HudKit::Entry Doors() const override {
		return {-35, {   // DESIGN: the widget's layer
			{"lua", "rangefilters", ""},
			{"take", "rangelooks", ""},
			{"step", "", "", {"hudTools.Open"}},
			{"action", "rangesmil", "toggle", {"=rfs-mil"}},
			{"action", "rangesintel", "toggle", {"=rfs-intel"}},
			{"action", "rangesdef", "toggle", {"=rff-defence"}},   // port 18-039: the countermeasure rings on their own key
			{"api", "hudRangeFilters.Render", "paint"},
		}};
	}
	void Taken() override {
		state = P::Defaults();
		lua_getfield(L, 1, "profile");
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "rangefilters");
			if (lua_istable(L, -1)) {
				Read("on", P::FILTERS, state.on, [](const P::Row& r) { return r.key; });
				Read("combine", P::SECTIONS, state.combine, [](const P::Section& s) { return s.row.key; });
				Read("cond", P::CONDITIONS, state.cond, [](const P::Row& r) { return r.key; });
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (looks) Paint();
	}
	void Update(float dt) override {
		const auto [elapsed, due] = P::Tick(since, dt);
		since = elapsed;
		if (due) HudKit::Class("rfpanel", "hidden", !ArgBool(0));
	}
	int Event(const std::string& name) override {
		if (name == "toggle") Toggle(ArgString(0));
		else if (name == "paint") Paint();
		else if (name == "looks") Looks();
		return 0;
	}

private:
	// a saved value of another kind than a boolean counts as off (range_filters.lua Restore)
	template<class Rows, class Values, class Key>
	void Read(const char* part, const Rows& rows, Values& values, Key key) {
		lua_getfield(L, -1, part);
		if (lua_istable(L, -1)) {
			for (size_t i = 0; i < values.size(); ++i) {
				lua_getfield(L, -1, key(rows[i]));
				if (!lua_isnil(L, -1)) values[i] = lua_isboolean(L, -1) && lua_toboolean(L, -1);
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}

	void Looks() {
		looks = true;
		constexpr int FIELDS = 7;         // DESIGN: the values of one role
		for (int at = 0; !ArgNil(at); at += FIELDS) {
			const auto role = ArgString(at);
			for (size_t f = 0; f < std::size(P::FILTERS); ++f) {
				if (role != P::Role(f)) continue;
				auto& look = palette[f];
				look.width = std::clamp(ArgNumber(at + 1), 0.0f, 36.0f);   // DESIGN: the sample's length
				look.on = static_cast<int>(ArgNumber(at + 2));             // DESIGN: argument place
				look.period = static_cast<int>(ArgNumber(at + 3));         // DESIGN: argument place
				look.solid = look.on <= 0 || look.period < look.on;
				for (int c = 0; c < 3; ++c) look.colour[c] = std::clamp(ArgNumber(at + 4 + c), 0.0f, 1.0f);   // DESIGN: argument place
			}
		}
		Paint();
	}

	void Toggle(const std::string& id) {
		const auto control = std::find_if(CONTROLS.begin(), CONTROLS.end(), [&](const auto& c) { return c.id == id; });
		if (control == CONTROLS.end()) return;
		const auto set = [this](const std::string& path, bool& field, bool value) {
			field = value;
			Call("WG.hudRangeFilters.Set", {path, value});
		};
		P::Toggle(P::State(state), *control, [&](P::Part part, size_t i, bool value) {
			switch (part) {
				case P::Part::On: set(std::string("on.") + P::FILTERS[i].key, state.on[i], value); break;
				case P::Part::Combine: set(std::string("combine.") + P::SECTIONS[i].row.key, state.combine[i], value); break;
				case P::Part::Condition: set(std::string("cond.") + P::CONDITIONS[i].key, state.cond[i], value); break;
				case P::Part::Section: break;   // the Core names the section's filters
			}
		});
		Call("WG.hud.SaveProfile");
		Paint();
	}

	void Paint() {
		auto* panel = HudKit::El("rfpanel");
		if (panel == nullptr) return;
		panel->SetInnerRML(P::Paint(state, palette));
		panel->SetAttribute("data-kt1-hud-range-owner", "native");
		for (const auto& c: CONTROLS) OnClick(c.id, [this, id = c.id] { Toggle(id); });
	}

	P::State state = P::Defaults();
	P::Palette palette{};
	bool looks = false;                   // the widget's ring styles are in
	float since = 0.0f;
};

} // namespace

KT1_REGISTER_SYSTEM(HudRangeFilters, 8021, HudRangeFilters)
} // namespace KT1

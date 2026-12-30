/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05: HUD tooltips (code/LuaUI/Widgets/hud_tooltips.lua).
// Step(hud, dt, key): key is the first bound key of the action that Event "action" named for the hovered control; without it
// the panel asks for the key ("key").

#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/HudTooltips/Place.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace T = Core::HudTooltips;
using HudKit::Class;
constexpr char NAME[] = "HudTooltips";

std::string Attribute(Rml::Element& e, const char* name) { return e.GetAttribute<Rml::String>(name, {}); }

// the element or its nearest ancestor with a tip
Rml::Element* WithTip(Rml::Element* e) {
	for (int depth = 0; e != nullptr && depth < T::DEPTH; e = e->GetParentNode(), ++depth) {
		if (!Attribute(*e, "tip").empty()) return e;
	}
	return nullptr;
}

Rml::Element* Hovered() {
	auto* context = RmlGui::GetContext("hud");
	return context == nullptr ? nullptr : WithTip(context->GetHoverElement());
}

// Bulkhead's builder tabs sit below the open grid. Other decks use ordinary tips.
Rml::Element* OpenBuilder(Rml::Element& el) {
	if (!el.IsClassSet("gtab")) return nullptr;
	auto* deck = HudKit::El("build");
	return deck && deck->IsClassSet("deck-build") && deck->IsClassSet("sub-open") && !deck->IsClassSet("show-selection") ? deck : nullptr;
}

class HudTooltips final: public HudKit::Panel {
public:
	HudTooltips(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_tooltips.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-20, {   // DESIGN: the widget's layer
			{"api", "hudTooltips.Shown", "shown"},
			{"api", "hudTooltips.Hide", "hide"},
			{"api", "hudTooltips.ShowFor", "showfor"},
			{"api", "hudTooltips.Place", "place"},
		}};
	}
	void Taken() override { Hide(); }

	void Update(float dt) override {
		const bool shown = !shownTitle.empty() || current;
		if (!T::Allowed(hidden, !ProfileIs("tooltips", false), forced)) {
			if (shown) Hide();
			return;
		}
		if (forced) {                                // a forced tip (tests) stays until hidden
			if (!current) Hide();
			return;
		}
		auto* el = Hovered();
		if (el == nullptr) {
			if (shown) Hide();
			return;
		}
		if (current.get() != el) {
			shownTitle.clear();
			current = el->GetObserverPtr();
			since = HudKit::Now();
			placed = 0;
			Fade(0.0f);
			Class("tooltip", "hidden", true);
		}
		if (!T::Ready(HudKit::Now() - since, ProfileNumber("tipdelay", 0.0f))) {
			if (!shownTitle.empty()) {
				shownTitle.clear();
				Class("tooltip", "hidden", true);
				Fade(0.0f);
			}
			return;
		}
		Write(*el, ArgNil(0) ? Key(*el) : ArgString(0));
		// Let the Bulkhead flyout and tooltip lay out before showing the first frame.
		if (placed != 0 || (OpenBuilder(*el) == nullptr && (el->GetId() != "cb-clock" || HudKit::El("clk-more") == nullptr)))
			Fade(T::FadeIn(alpha, dt));
		// the size is known a frame after the text changes: place on the next frames
		if (++placed >= 2) Place(*el);   // DESIGN: argument place or text format
	}

	int Event(const std::string& name) override {
		if (name == "action") {
			auto* el = Hovered();
			const auto action = el == nullptr ? std::string() : Attribute(*el, "tipaction");
			if (action.empty()) return 0;
			lua_pushlstring(L, action.data(), action.size());
			return 1;
		}
		if (name == "hide") Hide();
		else if (name == "showfor") {               // tests: the tip of an element by id, now; its key as the second argument
			auto* el = WithTip(HudKit::El(ArgString(0)));
			if (hidden || el == nullptr) { Hide(); return 0; }
			current = el->GetObserverPtr();
			placed = 0;
			forced = true;
			Fade(1.0f);
			Write(*el, ArgNil(1) ? Key(*el) : ArgString(1));
		} else if (name == "answer") {              // the action's key, when it changed
			if (known && known->first == ArgString(0) && known->second == ArgString(1)) return 0;
			known.emplace(ArgString(0), ArgString(1));
			if (auto* el = current.get(); el != nullptr && !shownTitle.empty() && Attribute(*el, "tipaction") == known->first) Write(*el, known->second);
		} else if (name == "place") {
			if (auto* el = current.get()) Place(*el);
		} else if (name == "shown" && !shownTitle.empty()) {
			lua_pushlstring(L, shownTitle.data(), shownTitle.size());
			return 1;
		}
		return 0;
	}

private:
	void Hide() {
		current.reset();
		forced = false;
		shownTitle.clear();
		Class("tooltip", "hidden", true);
		Fade(0.0f);
	}
	void Fade(float a) {
		if (a == alpha) return;
		alpha = a;
		if (auto* tip = HudKit::El("tooltip")) tip->SetProperty("opacity", Core::HudKit::Fmt("%.3f", alpha));
	}
	// asked every time: a rebind shows at once
	std::string Key(Rml::Element& el) {
		const auto action = Attribute(el, "tipaction");
		if (action.empty()) return {};
		Call("WG.hudNative.Ask", {std::string(NAME), action, std::string("key"), action});
		return known && known->first == action ? known->second : std::string();
	}
	void Write(Rml::Element& el, const std::string& key) {
		const auto action = Attribute(el, "tipaction");
		const auto title = T::Title(Attribute(el, "tip"), action.empty() ? std::string() : key);
		const auto desc = el.HasAttribute("tipdesc") ? Attribute(el, "tipdesc") : T::Description(action, HudData::Plain);
		HudKit::Text("tip-title", Core::HudKit::Esc(title));
		HudKit::Text("tip-desc", Core::HudKit::Esc(desc));
		Class("tip-desc", "hidden", desc.empty());
		shownTitle = title;
		Class("tooltip", "hidden", false);
	}
	void Place(Rml::Element& el) {
		auto* tip = HudKit::El("tooltip");
		if (tip == nullptr) return;
		const float vsx = globalRendering->viewSizeX;
		const float vsy = globalRendering->viewSizeY;
		// hud.Scale(): the player's UI scale, else 125 % below 900 px of height (ChosenScale)
		Core::HudHost::ScaleInputs in;
		in.vsx = vsx;
		in.vsy = vsy;
		in.uiscale = ProfileNumber("uiscale", 0.0f);
		const auto bounds = [](Rml::Element& e) {
			return T::Box{e.GetAbsoluteLeft(), e.GetAbsoluteTop(), e.GetOffsetWidth(), e.GetOffsetHeight()};
		};
		const auto scale = Core::HudHost::ChosenScale(in);
		const auto w = tip->GetOffsetWidth(), h = tip->GetOffsetHeight();
		auto* deck = OpenBuilder(el);
		auto* menu = deck ? HudKit::El("build-grid") : el.GetId() == "cb-clock" ? HudKit::El("clk-more") : nullptr;
		auto anchor = bounds(el);
		if (deck) {
			anchor.top = deck->GetAbsoluteTop();
			anchor.height = deck->GetOffsetHeight();
		} else if (menu) {
			if (auto* time = HudKit::El("clk-time")) anchor = bounds(*time);
			else menu = nullptr;
		}
		const auto [left, top] = menu && menu->IsVisible(true) && menu->GetOffsetHeight() > 0.0f
			? T::PlaceFlyout(anchor, bounds(*menu), w, h, scale, vsx, vsy)
			: T::Place(bounds(el), w, h, scale, vsx, vsy);
		HudKit::Style(*tip, "left", Core::HudKit::Fmt("%dpx", left));
		HudKit::Style(*tip, "top", Core::HudKit::Fmt("%dpx", top));
	}

	Rml::ObserverPtr<Rml::Element> current;
	std::string shownTitle;
	std::optional<std::pair<std::string, std::string>> known;   // an action and its first key
	float since = 0.0f;
	float alpha = -1.0f;   // forces the first Fade to write
	int placed = 0;
	bool forced = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudTooltips, 8041, HudTooltips)

} // namespace KT1

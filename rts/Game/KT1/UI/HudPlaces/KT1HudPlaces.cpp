/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudPlaces, where the Bulkhead look's panels stand (owner 2026-12-24: every panel is the player's to place).
// It puts each `pan-<name>` box of LuaUI/hud/bulkhead.rml in its place, tells the sheet which corners stand free and which half of
// the screen the panel is in, and runs edit mode: a grip on every panel, an outline where it will land, Reset, Undo and Done.
// Saved in the HUD profile as places[<play or replay>-<width>x<height>], only the panels the player moved. Off in the glass look.
//
// Switch:     mod option kt1_hudplaces. Unsynced
// Reads:      which panels show, the view size and scale, the mouse on the grips
// Lua:        WG.hudPlaces { Edit }; the action hud_edit

#include "Game/KT1/Core/HudHost/HudLook.h"
#include "Game/KT1/Core/HudPlaces/Places.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudCoreState.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "lib/lua/include/LuaInclude.h"

#include <cmath>

namespace KT1 {
namespace {

namespace P = Core::HudPlaces;
using P::Id;

constexpr const char* TABLE = "places";  // of the profile
// each panel's plate: the panel shows while this element does. None yet: a part that has no element of its own shows nothing
constexpr std::array<const char*, P::COUNT> PLATES{"replayhead", "clockbar", "eco", "bars", "sc-line", "minimap", "chat-chip", "ucard", "tape", "orders",
	"pingbar", "build", "groups"};
constexpr std::array CUTS{"cut-tl", "cut-tr", "cut-br", "cut-bl"};
constexpr float LIFT = 4.0f;             // DESIGN (the mock-up): dp the mouse moves before a panel follows, so that a click moves nothing

std::string Named(const char* before, Id id) { return before + std::string(P::NAMES[P::At(id)]); }

class HudPlaces final: public HudKit::Panel {
public:
	HudPlaces(): Panel(PanelInfo("HudPlaces", "LuaUI/Widgets/hud_places.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-96, {   // DESIGN: after the HUD core, before every panel: Escape ends edit mode first
			{"step", "", ""},
			{"start", "", "start"},
			{"on", "hidden", "hidden"},
			{"action", "hud_edit", "edit"},
			{"api", "hudPlaces.Edit", "edit"},
			{"callin", "KeyPress", "key"},
		}};
	}
	void Attach() override {
		dp = 0;
		map.reset();
		editing = false;
		drag.reset();
		if (Bulkhead()) Overlay();
	}
	void Released() override {
		editing = false;
		drag.reset();
	}
	void Update(float) override {
		if (!Bulkhead()) return;
		bool changed = Fit();
		const unsigned now = Shown();
		changed |= std::exchange(shown, now) != now;
		if (std::exchange(dirty, false) || changed) Apply();
	}
	int Event(const std::string& name) override {
		if (!Bulkhead()) return 0;
		if (name == "edit") Edit(!editing);
		else if (name == "hidden" && hidden) Edit(false);
		else if (name == "key") {
			constexpr int ESCAPE = 27;    // DESIGN: the key code
			if (!editing || static_cast<int>(ArgNumber(0)) != ESCAPE) return 0;
			if (drag) drag.reset();       // the panel goes back to where it was
			else Edit(false);
			dirty = true;
			lua_pushboolean(L, true);
			return 1;
		}
		return 0;
	}

private:
	struct Drag {
		Id id;
		bool size;                        // the map's corner, not a grip
		float fromX, fromY;               // pixels
		P::Place start, at;               // at: under the mouse
		std::optional<P::Place> to;       // where it lands
		bool moved = false;
	};

	// ---- the screen ----

	bool Fit() {
		const auto now = HudKit::ViewSize();
		const float ratio = HudKit::DpRatio();
		const bool replay = HudMatch::Replay(), classic = Core::HudHost::ClassicResources(ProfileString(Core::HudHost::RESOURCES_KEY));
		if (now.width <= 0 || ratio <= 0 || (now.width == view.width && now.height == view.height && ratio == dp && replay == layout.Replay() && classic == layout.Classic())) return false;
		view = now;
		dp = ratio;
		drag.reset();
		layout = P::Layout(view.width / dp, view.height / dp, replay, classic);
		const auto saved = ProfileField(TABLE, layout.Key().c_str());
		if (const auto* text = std::get_if<std::string>(&saved)) layout.Load(*text);
		return true;
	}
	void Store() {
		const std::string text = layout.Save();
		SetProfileField(TABLE, layout.Key().c_str(), text.empty() ? HudKit::Value() : HudKit::Value(text));
		Call("WG.hud.SaveProfile");
	}
	unsigned Shown() const {              // a bit a panel
		unsigned out = 0;
		layout.Each([&](Id id) {
			const auto* e = HudKit::El(PLATES[P::At(id)]);
			if (e != nullptr && e->IsVisible(true)) out |= 1u << P::At(id);
		});
		return out;
	}
	bool Shows(Id id) const { return (shown >> P::At(id) & 1) != 0; }

	// ---- drawing ----

	// whole pixels, the same on both sides of a line two panels share
	P::Box Put(Rml::Element& e, const P::Box& b) const {
		const auto p = layout.Pixels(b, dp, view.width, view.height);
		for (const auto& [property, v]: {std::pair{"left", p.x}, {"top", p.y}, {"width", p.w}, {"height", p.h}})
			HudKit::Style(e, property, HudKit::Number(v, "%.0f") + "px");
		return p;
	}
	P::Box BoxNow(Id id) const { return drag && drag->moved && drag->id == id ? layout.BoxAt(id, drag->at) : layout.BoxOf(id); }

	void Apply() {
		const float W = layout.Width(), H = layout.Height();
		for (std::size_t i = 0; i < P::COUNT; ++i) {
			const Id id = static_cast<Id>(i);
			const std::string name = Named("pan-", id);
			auto* pan = HudKit::El(name);
			if (pan == nullptr) continue;
			HudKit::Class(name, "off", !layout.Has(id));
			if (!layout.Has(id)) continue;
			const P::Box box = BoxNow(id);
			std::vector<P::Box> others;
			layout.Each([&](Id one) { if (one != id && (editing || Shows(one))) others.push_back(BoxNow(one)); });
			const auto frame = Put(*pan, box);
			const auto cut = P::CutCorners(box, others, W, H, id == Id::Bars);
			for (std::size_t c = 0; c < cut.size(); ++c) HudKit::Class(name, CUTS[c], cut[c]);
			if (id == Id::Map) {
				SetHudMapFace({cut, P::MAP_CUT * dp});
				const auto now = P::MapPixels(frame, dp);
				if (!map || *map != now) {
					// Rml lays out after the minimap uniforms are sampled. Move and resize
					// from this frame's pixels now, then measure once after motion stops.
					map = now;
					HudCore::UpdateMinimap(L, &now);
					Call("WG.hud.NeedMinimap");
				}
			}
			HudKit::Class(name, "join", P::SharesLeft(box, others));
			HudKit::Class(name, "low", box.y + box.h / 2 > H / 2);   // DESIGN: the middle
			HudKit::Class(name, "far", box.x + box.w / 2 > W / 2);   // DESIGN: the middle
			if (editing) Mark(id, box);
		}
		HudKit::Class("edit", "hidden", !editing);
		HudKit::Class("hud", "edit", editing);
		if (editing) Bar();
	}
	void Mark(Id id, const P::Box& box) {  // the panel's box in edit mode
		const std::string name = Named("ed-", id);
		if (auto* e = HudKit::El(name)) Put(*e, box);
		HudKit::Class(name, "ghost", !Shows(id));
		HudKit::Class(name, "low", box.y + box.h / 2 > layout.Height() / 2);   // DESIGN: the middle
		HudKit::Class(name, "held", drag && drag->moved && drag->id == id);
		if (id != Id::Map) return;
		const auto [right, top] = layout.HandleAt();
		HudKit::Class("map-size", "right", right);
		HudKit::Class("map-size", "top", top);
	}
	void Bar() {
		const bool dragging = drag && drag->moved;
		HudKit::Class("edit", "dragging", dragging);
		HudKit::Class("land", "hidden", !dragging);
		if (auto* land = HudKit::El("land"); land != nullptr && dragging) Put(*land, layout.BoxAt(drag->id, drag->to.value_or(drag->start)));
		if (auto* bar = HudKit::El("editbar"); bar != nullptr && !dragging) Put(*bar, P::EditBar(layout));
		HudKit::Text("edit-text", HudData::T(layout.CanUndo() ? "hud.places.was_reset" : "hud.places.how"));
		HudKit::Text("edit-reset", HudData::T(layout.CanUndo() ? "hud.places.undo" : "hud.places.reset"));
	}

	// ---- edit mode ----

	void Overlay() {                      // the boxes and grips, once a document
		std::string rml;
		for (std::size_t i = 0; i < P::COUNT; ++i) {
			const std::string name(P::NAMES[i]);
			rml += "<div id=\"ed-" + name + "\" class=\"edbox\"><span class=\"edname\">" + HudData::T("hud.places." + name) + "</span>"
				+ (static_cast<Id>(i) == Id::Map ? "<div id=\"map-size\"></div>" : "") + "<div id=\"hold-" + name + "\" class=\"hold\"></div></div>";
		}
		rml += "<div id=\"land\" class=\"hidden\"></div><div id=\"editbar\"><span id=\"edit-text\"></span><span id=\"edit-reset\" class=\"ebtn\"></span>"
			"<span id=\"edit-done\" class=\"ebtn fin\">" + HudData::T("hud.places.done") + "</span></div>";
		HudKit::Text("edit", rml);
		for (std::size_t i = 0; i < P::COUNT; ++i) {
			const Id id = static_cast<Id>(i);
			Grip(Named("hold-", id), id, false);
			On(Named("hold-", id), "dblclick", [this, id](const Rml::Dictionary&) {
				if (!editing) return;
				drag.reset();
				dirty = true;
				if (layout.Home(id)) Changed();
			});
		}
		Grip("map-size", Id::Map, true);
		OnClick("edit-done", [this] { Edit(false); });
		OnClick("edit-reset", [this] {
			if (layout.CanUndo()) layout.Undo();
			else layout.Reset();
			Changed();
		});
	}
	void Grip(const std::string& element, Id id, bool size) {
		On(element, "mousedown", [this, id, size](const Rml::Dictionary& e) {
			if (!editing || Rml::Get(e, "button", 0) != 0) return;
			const auto start = layout.PlaceOf(id);
			drag = Drag{id, size, Rml::Get(e, "mouse_x", 0.0f), Rml::Get(e, "mouse_y", 0.0f), start, start, start};
		});
		On(element, "drag", [this](const Rml::Dictionary& e) { Follow(Rml::Get(e, "mouse_x", 0.0f), Rml::Get(e, "mouse_y", 0.0f)); });
		On(element, "dragend", [this](const Rml::Dictionary&) { Release(); });
	}
	void Follow(float x, float y) {
		if (!drag || !editing) return;
		const float dx = (x - drag->fromX) / dp, dy = (y - drag->fromY) / dp;
		if (!drag->moved && std::hypot(dx, dy) < LIFT) return;
		drag->moved = true;
		if (drag->size) {
			drag->at = layout.Resize(drag->start, dx, dy);
			drag->to = drag->at;
		} else {
			const auto [w, h] = layout.SizeOf(drag->id, drag->start.side);
			drag->at = {std::clamp(drag->start.x + dx, 0.0f, layout.Width() - w), std::clamp(drag->start.y + dy, 0.0f, layout.Height() - h), drag->start.side};
			drag->to = layout.DragTo(drag->id, drag->at);
		}
		dirty = true;
	}
	void Release() {
		if (!drag) return;
		const Drag done = *drag;
		drag.reset();
		dirty = true;
		if (!done.moved || !done.to) return;
		if (layout.Drop(done.id, *done.to)) Changed();
	}
	void Changed() {
		dirty = true;
		Store();
	}
	void Edit(bool on) {
		if (on == editing || (on && hidden)) return;
		editing = on;
		HudKit::Class("hud", "edit", editing);   // another key can arrive before the next Update
		drag.reset();
		layout.ForgetUndo();
		dirty = true;
	}

	P::Layout layout;
	HudKit::Size view{};
	float dp = 0;                        // pixels a dp
	std::optional<std::array<int, 4>> map;
	unsigned shown = 0;
	bool dirty = false, editing = false;
	std::optional<Drag> drag;
};

} // namespace

KT1_REGISTER_SYSTEM(HudPlaces, 8004, HudPlaces)

} // namespace KT1

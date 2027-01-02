/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudMmWindow, the minimap window (brief MM-WINDOW). A strip above the overview map with a grip to move it and an
// expand toggle (owner 2026-12-09: pin, reset and close removed), and a corner handle to resize. It persists in the HUD profile
// (profile.mmwin). Closing is KEY-MINIMAP's hide.
//
// Replaces:   code/LuaUI/Widgets/hud_mmwindow.lua, lib/mm_window.lua
// Switch:     mod option kt1_hudmmwindow. Unsynced
// Reads:      the laid-out controls, the mouse call-ins
// Lua:        WG.hudMinimapWindow { State, Close, Open, Toggle, Move, Resize }

#include "Game/KT1/Core/HudPanels/MapWindow.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "lib/lua/include/LuaInclude.h"

#include <cmath>

namespace KT1 {
namespace {

using Core::HudPanels::MapWindow;
using Core::HudKit::Fmt;

constexpr const char* TABLE = "mmwin";    // of the profile
constexpr const char* AWAY = "away";      // of the same table: closed in the Bulkhead look, whose map starts open; HudPlaces has its place
constexpr const char* SHOWN = "shown";    // of the same table: the one-time opening of older profiles is done
constexpr const char* CUE = "open";       // UI-GAP-022 R1: one cue, the same for every show and hide; DESIGN which

class HudMmWindow final: public HudKit::Panel {
public:
	HudMmWindow(): Panel(PanelInfo("HudMmWindow", "LuaUI/Widgets/hud_mmwindow.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-60, {   // DESIGN: the grips claim a drag before a world icon or placement behind them
			{"start", "", "start"},
			{"callin", "ViewResize", "layout"},
			{"on", "layout", "layout"},
			{"on", "hidden", "hidden"},
			{"api", "hudMinimapWindow.State", "state"},
			{"api", "hudMinimapWindow.Close", "close"},
			{"api", "hudMinimapWindow.Open", "open"},
			{"api", "hudMinimapWindow.Toggle", "toggle"},
			{"api", "hudMinimapWindow.Move", "move"},
			{"api", "hudMinimapWindow.Resize", "resize"},
			{"callin", "MousePress", "press"},
			{"callin", "MouseMove", "drag"},
			{"callin", "MouseRelease", "release"},
		}};
	}
	void Attach() override {
		mode = Mode::None;
		// an RML click: RmlUi takes a real press on the button before the mouse call-ins see it
		OnClick("mm-expand", [this] {
			win.expanded = !win.expanded;
			Commit();
		});
		Load();
		// A default-sized window still needs to reconcile the panel with the engine after a menu restart.
		Apply();
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		enum { X, Y, BUTTON };            // DESIGN: argument places
		if (name == "state") return State();
		if (name == "press" || name == "drag" || name == "release") {
			const bool taken = name == "press" ? Press(ArgNumber(X), ArgNumber(Y), static_cast<int>(ArgNumber(BUTTON)))
				: name == "drag" ? Drag(ArgNumber(X), ArgNumber(Y)) : Release();
			lua_pushboolean(L, taken);
			return 1;
		}
		if (name == "layout") {
			Apply();
		} else if (name == "hidden") {
			if (hidden) Release();
		} else if (name == "close" || name == "open" || name == "toggle") {
			const bool closed = name == "toggle" ? !win.closed : name == "close";
			if (!win.SetClosed(closed, hidden)) return 0;
			mode = Mode::None;
			if (closed) Call("WG.hudMinimapInput.ResetClick");
			Commit();
			Call("WG.sound.UI", {std::string(CUE)});
		} else if ((name == "move" || name == "resize") && !Bulkhead()) {
			Base();
			Shift(name == "move", ArgNumber(X), ArgNumber(Y));
			Commit();
		}
		return 0;
	}

private:
	enum class Mode { None, Move, Size };

	void Load() {
		win = {};
		const auto number = [this](const char* field) {
			const auto v = ProfileField(TABLE, field);
			const auto* f = std::get_if<float>(&v);
			return f == nullptr ? std::optional<float>() : std::optional<float>(*f);
		};
		const auto flag = [this](const char* field) -> std::optional<bool> {
			const auto v = ProfileField(TABLE, field);
			if (const auto* b = std::get_if<bool>(&v)) return *b;
			return std::nullopt;
		};
		if (win.LoadClosed(Bulkhead(), flag("closed"), flag(AWAY).value_or(false), flag(SHOWN).value_or(false))) {
			SetProfileField(TABLE, "closed", false);
			SetProfileField(TABLE, SHOWN, true);   // written to disk with the player's first change; until then it opens anyway
		}
		if (Bulkhead()) return;
		const auto x = number("x"), y = number("y"), w = number("w"), h = number("h");
		if (x && y && w && h) win.place = MapWindow::Place{*x, *y, *w, *h};
		win.expanded = flag("expanded").value_or(false);
	}
	std::optional<MapWindow::Place> Shown() const {
		const auto view = HudKit::ViewSize();
		constexpr float STRIP_DP = 16.0f;   // DESIGN: #mm-bar in hud.rcss
		return win.Shown(view.width, view.height, std::ceil(STRIP_DP * HudKit::DpRatio()));
	}
	// the window to the panel's style (screen pixels, not dp); the core re-reads the engine's geometry
	void Geometry(Rml::Element* map) {
		if (Bulkhead()) return;
		const auto place = Shown();
		if (place && !win.expanded) {   // expanded: the skin's own place, at the skin's expanded size
			const auto px = [&](const char* property, float v) { map->SetProperty(property, HudKit::Number(v, "%.14g") + "px"); };
			px("left", place->x);
			px("top", place->y);
			map->SetProperty("right", "auto");
			map->SetProperty("bottom", "auto");
			px("width", place->w);
			px("height", place->h);
		} else for (const char* property: {"left", "top", "right", "bottom", "width", "height"}) map->RemoveProperty(property);   // back to the skin
	}
	void Apply() {
		auto* map = HudKit::El("minimap");
		if (map == nullptr) return;
		Geometry(map);
		// RmlUi otherwise consumes the press before the HUD can capture the drag. Expand stays a real RML click.
		for (const auto* id: {"mm-grip", "mm-size"})
			if (auto* grip = HudKit::El(id)) grip->SetProperty("pointer-events", win.expanded ? "auto" : "none");
		HudKit::Class("minimap", "expanded", win.expanded);
		HudKit::Class("mm-expand", "on", win.expanded);
		HudKit::Text("mm-expand", win.expanded ? "shrink" : "expand");
		HudKit::Class("minimap", "hidden", hidden || win.closed);
		SetProfile("minimapHidden", win.closed);
		Command(hidden || win.closed ? "minimap minimize 1" : "minimap minimize 0");
		Call("WG.hud.NeedMinimap");
	}
	void Commit() {
		Apply();   // save the clamped rectangle and the matching visibility flag together
		using HudKit::Value;
		const auto field = [this](const char* name, const Value& value) { SetProfileField(TABLE, name, value); };
		const auto place = [&](float MapWindow::Place::* of) { return win.place ? Value((*win.place).*of) : Value(); };
		if (Bulkhead()) {                 // the glass look's own fields stay as they are
			field(AWAY, win.closed);
			Call("WG.hud.SaveProfile");
			return;
		}
		field("expanded", win.expanded);
		field("closed", win.closed);
		field("x", place(&MapWindow::Place::x));
		field("y", place(&MapWindow::Place::y));
		field("w", place(&MapWindow::Place::w));
		field("h", place(&MapWindow::Place::h));
		Call("WG.hud.SaveProfile");
	}
	void Base() {                         // a first move or resize starts from where the skin put the panel
		auto* map = HudKit::El("minimap");
		if (map == nullptr || win.place || win.expanded) return;
		win.place = MapWindow::Place{std::floor(map->GetAbsoluteLeft()), std::floor(map->GetAbsoluteTop()), std::floor(map->GetOffsetWidth()),
			std::floor(map->GetOffsetHeight())};
	}
	void Shift(bool move, float dx, float dy) {
		const auto view = HudKit::ViewSize();
		if (move) win.Move(dx, dy, view.width, view.height);
		else win.Resize(dx, dy, view.width, view.height);
	}
	static bool Inside(const char* id, float x, float y) {   // GL pixels, origin bottom left
		const auto r = HudKit::PanelRect(id);
		return r && x >= r->x && x <= r->x + r->width && y >= r->y && y <= r->y + r->height;
	}
	bool Press(float x, float y, int button) {
		if (hidden || win.closed) return false;
		if (button != 1 || win.expanded || Bulkhead() || !(Inside("mm-grip", x, y) || Inside("mm-size", x, y))) {
			// The frame outside the engine map is inert, including blank margins on a rectangular map.
			return Inside("minimap", x, y) && !Input::AboveMinimap(x, y);
		}
		Call("WG.hudMinimapInput.ResetClick");
		Base();
		win.place = Shown();                  // moved from where it is seen
		mode = Inside("mm-grip", x, y) ? Mode::Move : Mode::Size;
		atX = x;
		atY = y;
		return true;
	}
	bool Drag(float x, float y) {
		if (mode == Mode::None) return false;
		if (x == atX && y == atY) return true;
		Shift(mode == Mode::Move, x - atX, atY - y);   // the window's y grows downwards
		atX = x;
		atY = y;
		if (auto* map = HudKit::El("minimap")) Geometry(map);
		Call("WG.hud.NeedMinimap", {true});
		return true;
	}
	bool Release() {
		if (mode == Mode::None) return false;
		mode = Mode::None;
		Commit();
		return true;
	}
	int State() {
		lua_newtable(L);
		if (const auto place = Shown())
			for (const auto& [field, v]: {std::pair{"x", place->x}, {"y", place->y}, {"w", place->w}, {"h", place->h}}) {
				lua_pushnumber(L, v);
				lua_setfield(L, -2, field);
			}
		for (const auto& [field, v]: {std::pair{"expanded", win.expanded}, {"closed", win.closed}}) {
			lua_pushboolean(L, v);
			lua_setfield(L, -2, field);
		}
		return 1;
	}

	MapWindow win;
	Mode mode = Mode::None;
	float atX = 0, atY = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(HudMmWindow, 8088, HudMmWindow)

} // namespace KT1

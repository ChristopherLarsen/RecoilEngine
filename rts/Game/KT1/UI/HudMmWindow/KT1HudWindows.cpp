/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudWindows, movable HUD windows (port leaf 18-037). The minimap window's move-and-save, generalised: the chat
// feed and the score board can be dragged with Ctrl + left button and keep their place in the HUD profile (profile.<window>win, fields
// x and y). Fixed panels stay the default (owner 2026-12-11): nothing saved, the skin's place; Ctrl + right click puts a window back.
//
// Switch:     mod option kt1_hudwindows. Unsynced
// Reads:      the laid-out controls, the mouse call-ins, the modifier keys
// Lua:        WG.hudWindows { Reset }

#include "Game/KT1/Core/HudPanels/MapWindow.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "System/Log/ILog.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "System/Input/KeyInput.h"
#include "lib/lua/include/LuaInclude.h"

#include <SDL_keycode.h>
#include <SDL_mouse.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>

namespace KT1 {
namespace {

struct Window {
	const char* id;                       // the panel's element
	const char* table;                    // of the profile
	std::optional<float> x, y;            // screen pixels, origin top left; none: the skin's place
	std::optional<Core::HudPanels::WindowOffset> applied = {};
};

class HudWindows final: public HudKit::Panel {
public:
	HudWindows(): Panel(PanelInfo("HudWindows", "LuaUI/Widgets/hud_windows.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-47, {   // DESIGN: the widget's layer, before the minimap window's
			{"start", "", "start"},
			{"api", "hudWindows.Reset", "reset"},
			{"callin", "MousePress", "press"},
			{"callin", "MouseMove", "drag"},
			{"callin", "MouseRelease", "release"},
		}};
	}
	void Attach() override {
		moving = nullptr;
		pendingPicker = false;
		if (Bulkhead()) return;           // HudPlaces moves its panels
		for (auto& w: windows) {
			w.applied.reset();
			Load(w);
			Apply(w);
		}
		// Keep Ctrl-click on the score figures available to request resources.
		Handle("sb-head", windows.back());
		// HudTools attaches its picker after the base HUD document loads.
		pendingPicker = HudKit::El("relpanel") == nullptr;
		if (!pendingPicker) Handle("relpanel", windows.front());
	}
	void Update(float) override {
		if (Bulkhead()) return;
		if (pendingPicker && HudKit::El("relpanel")) {
			Handle("relpanel", windows.front());
			pendingPicker = false;
		}
		// A Rml press is consumed before MouseHandler sets its button flags.
		// Follow the pointer even if a fast drag leaves the small header.
		if (moving && rmlDrag) {
			const auto pointer = HudUnits::Mouse();
			Drag(pointer.x, HudKit::ViewSize().height - pointer.y);
			if (!(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) && !pointer.left) Release();
		}
		// Layout and content can change after a resize, a new chat line or a team joining.
		for (auto& w: windows) if (w.x && w.y) Apply(w);
		// test only (mod option kt1_portleavestest): the chat window's place saves and loads
		if (testDone) return;
		testDone = true;
		{ const auto v = HudMatch::ModOption("kt1_portleavestest"); if (!(v == "1" || v == "18-037")) return; }
		auto& w = windows[1];
		const auto oldX = w.x, oldY = w.y;
		constexpr float TX = 40.0f, TY = 50.0f;   // DESIGN: test pixels
		w.x = TX;
		w.y = TY;
		Commit(w);
		Window back{w.id, w.table, {}, {}};
		Load(back);
		auto* e = HudKit::El(w.id);
		const auto* left = e == nullptr ? nullptr : e->GetLocalProperty("left");
		const bool ok = back.x == TX && back.y == TY && left != nullptr;
		w.x = oldX;
		w.y = oldY;
		Commit(w);
		LOG("[PL18] 18-037 hud windows %s", ok ? "ok" : "FAIL");
	}
	bool testDone = false;
	int Event(const std::string& name) override {
		enum { X, Y, BUTTON };            // DESIGN: argument places
		if (Bulkhead()) return 0;
		if (name == "reset") {
			for (auto& w: windows) Reset(w);
			return 0;
		}
		if (name == "press" || name == "drag" || name == "release") {
			const bool taken = name == "press" ? Press(ArgNumber(X), ArgNumber(Y), static_cast<int>(ArgNumber(BUTTON)))
				: name == "drag" ? Drag(ArgNumber(X), ArgNumber(Y)) : Release();
			lua_pushboolean(L, taken);
			return 1;
		}
		return 0;
	}

private:
	void Load(Window& w) {
		const auto number = [&](const char* field) {
			const auto v = ProfileField(w.table, field);
			const auto* f = std::get_if<float>(&v);
			return f == nullptr ? std::optional<float>() : std::optional<float>(*f);
		};
		w.x = number("x");
		w.y = number("y");
		if (!w.x || !w.y || !std::isfinite(*w.x) || !std::isfinite(*w.y)) w.x = w.y = std::nullopt;
	}
	static void Apply(Window& w) {
		auto* e = HudKit::El(w.id);
		if (e == nullptr) return;
		auto* parent = e->GetParentNode();
		const bool nested = parent && parent->GetId() == "rcol";
		if (w.x && w.y) {
			const auto view = HudKit::ViewSize();
			const auto p = Core::HudPanels::WindowPosition(*w.x, *w.y, e->GetOffsetWidth(), e->GetOffsetHeight(),
				view.width, view.height, nested ? parent->GetAbsoluteLeft() : 0.0f, nested ? parent->GetAbsoluteTop() : 0.0f);
			if (w.applied && w.applied->x == p.x && w.applied->y == p.y) return;
			w.applied = p;
			if (nested) e->SetProperty("position", "absolute");
			e->SetProperty("left", HudKit::Number(p.x, "%.14g") + "px");
			e->SetProperty("top", HudKit::Number(p.y, "%.14g") + "px");
			e->SetProperty("right", "auto");
			e->SetProperty("bottom", "auto");
		} else {
			w.applied.reset();
			if (nested) e->RemoveProperty("position");
			for (const char* property: {"left", "top", "right", "bottom"}) e->RemoveProperty(property);
			if (e->GetId() == "relpanel") {
				e->SetProperty("right", "12dp");
				e->SetProperty("top", "12dp");
			}
		}
	}
	void Commit(Window& w) {
		using HudKit::Value;
		SetProfileField(w.table, "x", w.x ? Value(*w.x) : Value());
		SetProfileField(w.table, "y", w.y ? Value(*w.y) : Value());
		Call("WG.hud.SaveProfile");
		Apply(w);
	}
	void Reset(Window& w) {
		if (moving == &w) moving = nullptr;
		w.x = w.y = std::nullopt;
		Commit(w);
	}
	void Handle(const char* id, Window& w) {
		On(id, "mousedown", [this, &w](const Rml::Dictionary& p) {
			if (hidden || !Rml::Get(p, "ctrl_key", 0)) return;
			const int button = Rml::Get(p, "button", 0);
			if (button == 1) Reset(w);
			if (button == 0) Start(w, Rml::Get(p, "mouse_x", 0), HudKit::ViewSize().height - Rml::Get(p, "mouse_y", 0), true);
		});
	}
	bool Start(Window& w, float x, float y, bool rml) {
		auto* e = HudKit::El(w.id);
		if (!e) return false;
		startX = std::floor(e->GetAbsoluteLeft());
		startY = std::floor(e->GetAbsoluteTop());
		moving = &w;
		rmlDrag = rml;
		moved = false;
		atX = x;
		atY = y;
		return true;
	}
	static bool Inside(const char* id, float x, float y) {   // GL pixels, origin bottom left
		const auto r = HudKit::PanelRect(id);
		return r && x >= r->x && x <= r->x + r->width && y >= r->y && y <= r->y + r->height;
	}
	bool Press(float x, float y, int button) {
		if (hidden || !KeyInput::GetKeyModState(KMOD_CTRL)) return false;
		for (auto& w: windows) {
			if (!Inside(w.id, x, y)) continue;
			if (button == 3) {            // Ctrl + right click: back to the skin's place
				Reset(w);
				return true;
			}
			return button == 1 && Start(w, x, y, false);
		}
		return false;
	}
	bool Drag(float x, float y) {
		if (moving == nullptr) return false;
		if (!moved && x == atX && y == atY) return true;
		moved = true;
		auto* e = HudKit::El(moving->id);
		const auto view = HudKit::ViewSize();
		const float w = e == nullptr ? 0.0f : e->GetOffsetWidth(), h = e == nullptr ? 0.0f : e->GetOffsetHeight();
		// kept whole on the screen; the window's y grows downwards
		const auto p = Core::HudPanels::WindowPosition(startX + x - atX, startY + atY - y, w, h, view.width, view.height);
		moving->x = p.x;
		moving->y = p.y;
		Apply(*moving);
		return true;
	}
	bool Release() {
		if (moving == nullptr) return false;
		if (moved) Commit(*moving);
		moving = nullptr;
		return true;
	}

	// Test the floating picker first when it sits over the score or chat.
	std::array<Window, 3> windows{{{"relpanel", "relwin", {}, {}}, {"chatfeed", "chatwin", {}, {}}, {"score", "scorewin", {}, {}}}};
	bool pendingPicker = false;
	Window* moving = nullptr;
	bool rmlDrag = false, moved = false;
	float atX = 0, atY = 0, startX = 0, startY = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(HudWindows, 8312, HudWindows)

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 input family: what the pointer panels share.

#ifndef KT1_UI_INPUT_PANEL_H
#define KT1_UI_INPUT_PANEL_H

#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Core/Input/Cursor.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/InputReads.h"
#include "Rendering/SupComZoomLevel.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {

class InputPanel: public HudKit::Panel {
protected:
	explicit InputPanel(const RuleInfo& info): Panel(info) {}

	// Queue editing needs actual indices. Copy only the player's orders,
	// including a move that the rules are still finishing as a waypoint.
	static Core::Input::Queue Copyable(lua_State* L, int unit) {
		Core::Input::Queue out;
		for (auto& o : HudUnits::Orders(L, unit)) {
			const bool waypoint = o.id == Core::Orders::CUSTOM_WAYPOINT;
			if (!o.internal || waypoint)
				out.push_back({waypoint ? Core::Input::QueueDetail::MOVE : o.id, o.tag, std::move(o.params), o.options});
		}
		return out;
	}

	static Core::Input::Point ToPoint(const HudUnits::Spot& s) { return {s.x, s.y, s.z}; }
	static HudUnits::Spot ToSpot(const Core::Input::Point& p) { return {p.x, p.y, p.z}; }
	static float SquareTo(float x, float z, float ox, float oz) { return (x - ox) * (x - ox) + (z - oz) * (z - oz); }
	bool Truthy(const char* key) const {  // of the profile, as Lua reads it
		const auto v = Profile(key);
		const auto* b = std::get_if<bool>(&v);
		return b != nullptr ? *b : !std::holds_alternative<std::monostate>(v);
	}
	float Glide(float seconds) const { return Truthy("reducemotion") ? 0.0f : seconds; }
	std::vector<int> Listed(int from) const {
		std::vector<int> out;
		for (int i = from; !ArgNil(i); ++i) out.push_back(static_cast<int>(ArgNumber(i)));
		return out;
	}
	int Args() const { return lua_gettop(L) - FIRST + 1; }
	int Answer(bool value) const {
		lua_pushboolean(L, value);
		return 1;
	}
	int PushList(const std::vector<int>& list) const {
		lua_createtable(L, static_cast<int>(list.size()), 0);
		int i = 0;
		for (const int u: list) {
			lua_pushnumber(L, u);
			lua_rawseti(L, -2, ++i);       // DESIGN: the table under the value
		}
		return 1;
	}
	int PushPoint(const Core::Input::Point& p) const {
		lua_createtable(L, 3, 0);          // DESIGN: x, y, z
		int i = 0;
		for (const float v: {p.x, p.y, p.z}) {
			lua_pushnumber(L, v);
			lua_rawseti(L, -2, ++i);       // DESIGN: the table under the value
		}
		return 1;
	}
	void Echo(const std::string& text) { Call("Spring.Echo", {text}); }
	bool Past(float x, float y, float ox, float oy, float px) const { return std::max(std::abs(x - ox), std::abs(y - oy)) > px * Scale(); }

	// the overview map while it shows
	std::optional<Input::Minimap> Map() const {
		constexpr float LEAST = 8.0f;      // DESIGN: pixels
		const auto box = Input::MinimapBox();
		if (!box || box->minimized || hidden || Truthy("minimapHidden") || box->width < LEAST || box->height < LEAST) return std::nullopt;
		return box;
	}
	bool OnMap(float x, float y) const {
		const auto box = Map();
		return box && box->Contains(x, y);
	}

	// ---- the camera ----
	static float Field(const Input::State& state, const char* key, float def = 0.0f) {
		const auto found = state.find(key);
		return found == state.end() ? def : found->second;
	}
	// the drawn camera is away from where the controller puts it: a transition runs
	static bool Gliding(const HudMatch::Camera& c) {
		constexpr float NEAR = 1.0f;       // DESIGN (2026-10-30): elmos, config/camera.lua TRANSITION_TOL
		if (c.name != "kardashev" || !c.state.contains("dx") || !c.state.contains("dist")) return false;
		const auto at = Input::CameraPosition();
		const float d = Field(c.state, "dist");
		const auto off = [&](float drawn, const char* focus, const char* dir) { return std::abs(drawn - (Field(c.state, focus) - Field(c.state, dir) * d)); };
		return off(at.x, "px", "dx") + off(at.y, "py", "dy") + off(at.z, "pz", "dz") > NEAR;
	}
	// a command with no time would end a running transition with a jump: it glides on from the drawn view
	void Steer(const Input::State& state) const {
		constexpr float KEEP = 0.5f;       // DESIGN (2026-10-30): seconds, config/camera.lua KEEP_GLIDE
		Input::SetCamera(state, Gliding(HudMatch::CameraState()) ? Glide(KEEP) : 0.0f);
	}
	// DS-000219: Alt forces attack-move now (the option, off by default)
	bool Forced() const {
		const auto keys = HudUnits::Keys();
		return Core::Input::ForcedFight(ProfileIs("altattack", true), keys.alt, keys.ctrl, !HudMatch::Spectating() && !HudMatch::Selection().empty());
	}
	// a right press here would be Alt's attack-move (REQ UI-141)
	static bool AltMove(float x, float y) {
		const int id = Input::DefaultCommand().value_or(0);
		return (id == Input::MOVE || id == Input::FIGHT || id == Input::PATROL) && !HudMatch::Selection().empty() && Input::GroundAt(x, y, true).has_value();
	}

	struct Zoom { float dist = 0, iconAlpha = 0, farShare = 0, elmosPerPixel = 0; };
	static Zoom ZoomNow() {
		constexpr float HALF_DEGREE = 0.5f * std::numbers::pi_v<float> / 180.0f;   // DESIGN: degrees to half radians
		const auto c = HudMatch::CameraState();
		const auto field = [&](const char* key, float def) {
			const auto found = c.state.find(key);
			return found == c.state.end() ? def : found->second;
		};
		Zoom z;
		z.dist = field("dist", 0.0f);
		// the measure and the switch the icon pass uses this frame, so lines and ghosts change with the icons (CAM-003)
		const float at = Icons::SwitchDistance();
		z.iconAlpha = Core::Input::IconAlpha(SupComZoomLevel::Dist(), at >= 0.0f ? at : Core::Input::ICON_SWITCH);
		if (c.name != "kardashev") return z;
		z.farShare = Core::Input::FarShare(z.dist, field("dMax", z.dist));
		z.elmosPerPixel = 2.0f * z.dist * std::tan(field("fov", 45.0f) * HALF_DEGREE) / std::max(1.0f, HudKit::ViewSize().height);   // DESIGN: the default fov
		return z;
	}
};

} // namespace KT1

#endif

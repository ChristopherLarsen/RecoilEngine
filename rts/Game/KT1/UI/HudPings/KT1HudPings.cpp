/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudPings, pings and named markers (UI-SPEC 6.11): the keys that send them and the marks of the player's side.
// The rules are Relations' (rate, cap, IDs, renewal); nothing is sent in a replay, as an observer or for another army (PING-GUARD).
//
// Replaces:   code/LuaUI/Widgets/hud_pings.lua
// Switch:     mod option kt1_hudpings. Unsynced
// Reads:      the globals LuaRules/Gadgets/mch_pings.lua calls, alliances, the cursor
// Lua:        WG.hudPings { Ping, Marker, Goto, Markers, Pings, Rename, Move, Delete, Renew }

#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/KT1Register.h"
#include "lib/lua/include/LuaInclude.h"

#include <cmath>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace S = HudScene;
namespace U = HudUnits;
using Core::HudKit::Fmt;

constexpr char NAME[] = "HudPings";
constexpr float LIFE = 6.0f;              // REQ: relations-chat-pings-setup.md part 3 (6 s)
constexpr float LAUNCH_LIFE = 10.0f;      // REQ: Reference follow-up 2026-11-11 (strategic launch ping, 10 s)
constexpr float PICK = 120.0f;            // PLACEHOLDER: elmos: the marker key over one of my markers edits it
constexpr float CHECK = 0.5f;             // DESIGN: seconds

S::Rgba Colour(const std::string& kind, float alpha) {   // DESIGN: the three kinds
	if (kind == "move") return {0.3f, 0.9f, 0.4f, alpha};      // DESIGN
	if (kind == "attack") return {1.0f, 0.75f, 0.2f, alpha};   // DESIGN
	return {1.0f, 0.3f, 0.2f, alpha};                          // DESIGN
}
bool Allied(int team) {                   // UI-GAP-027-L: an observer sees no army's pings or markers
	if (M::Spectating() && !M::Replay()) return false;
	const int me = M::MyTeam();
	return team == me || (M::Allied(me, team) && M::Allied(team, me));
}
bool CanSend() {
	if (M::Replay() || M::Spectating()) return false;
	const auto me = M::Player(M::MyPlayer());
	return me && !me->spectator && me->team == M::MyTeam();
}
std::string Whole(float v) { return std::to_string(static_cast<int>(v)); }

class HudPings final: public HudKit::Panel {
public:
	HudPings(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_pings.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-29, {   // DESIGN: the widget's layer
			{"flag", "minimapAlways"},
			{"global", "MchPing", "pinged"}, {"global", "MchMarker", "marked"}, {"global", "MchPingRefused", "refused"},
			{"action", "ping_alert", "ping", {"=alert"}}, {"action", "ping_move", "ping", {"=move"}}, {"action", "ping_attack", "ping", {"=attack"}},
			{"action", "marker", "marker"},
			{"api", "hudPings.Ping", "ping"}, {"api", "hudPings.Marker", "marker"}, {"api", "hudPings.Goto", "goto"},
			{"api", "hudPings.Markers", "markers"}, {"api", "hudPings.Pings", "pings"}, {"api", "hudPings.Rename", "rename"},
			{"api", "hudPings.Move", "move"}, {"api", "hudPings.Delete", "delete"}, {"api", "hudPings.Renew", "renew"},
			{"callin", "DrawWorld", "world"}, {"callin", "DrawScreen", "screen"}, {"callin", "DrawInMiniMap", "map"},
		}};
	}
	void Update(float dt) override {      // an alliance that ends hides the former ally's marks at once
		since += dt;
		if (since < CHECK) return;
		since = 0.0f;
		const float now = HudKit::Now();
		std::erase_if(pings, [&](const Ping& p) { return now - p.at > p.Life() || !Allied(p.team); });
		for (auto& [team, list]: markers) if (!Allied(team)) list.clear();
	}
	int Event(const std::string& name) override {
		if (name == "world") World();
		else if (name == "screen") Names();
		else if (name == "map") for (const auto& p: pings) S::MapRing(Colour(p.kind, 1.0f), p.place.x, p.place.z, 150.0f, 12);   // DESIGN: ring
		else if (name == "pinged") Pinged();
		else if (name == "marked") Marked();
		else if (name == "refused") Refused();
		else if (name == "ping" || name == "marker" || name == "goto") {
			lua_pushboolean(L, name == "ping" ? SendPing(ArgString(0)) : name == "marker" ? Marker() : Goto());
			return 1;
		} else if (name == "markers") return PushMarkers();
		else if (name == "pings") return PushPings();
		else Change(name);
		return 0;
	}

private:
	struct Ping {
		int team = 0;
		std::string kind;
		U::Spot place;
		float at = 0;
		float Life() const { return kind == "launch" ? LAUNCH_LIFE : LIFE; }
	};
	struct Mark { U::Spot place; std::string name; };

	static std::optional<U::Spot> Cursor() {       // the overview map counts too (DRAW-01)
		const auto m = U::Mouse();
		return S::Ground(m.x, m.y);
	}
	bool SendPing(const std::string& kind) {
		const auto at = CanSend() ? Cursor() : std::nullopt;
		if (at) RulesMsg("png:" + kind + ":" + Whole(at->x) + ":" + Whole(at->z));
		return at.has_value();
	}
	bool Marker() {                                // the name dialog, over one of my markers the rename dialog
		const auto at = CanSend() ? Cursor() : std::nullopt;
		if (!at) return false;
		std::optional<int> near;
		float best = PICK * PICK;
		for (const auto& [id, m]: markers[M::MyTeam()]) {
			const float dx = m.place.x - at->x, dz = m.place.z - at->z;
			if (dx * dx + dz * dz >= best) continue;
			best = dx * dx + dz * dz;
			near = id;
		}
		asked = near ? "mrk:rename:" + std::to_string(*near) + ":" : "mrk:add:" + Whole(at->x) + ":" + Whole(at->z) + ":";
		edited = near.value_or(0);
		Call("WG.hudNative.Prompt", {std::string(near ? "Rename:" : "Marker:"), std::string(NAME), std::string("named")});
		return true;
	}
	static void Rename(int id, const std::string& text) {   // an empty name deletes it
		RulesMsg(text.empty() ? "mrk:del:" + std::to_string(id) : "mrk:rename:" + std::to_string(id) + ":" + text);
	}
	void Change(const std::string& name) {
		const int id = static_cast<int>(ArgNumber(0));
		const auto key = std::to_string(id);
		if (name == "rename") Rename(id, ArgString(1));
		else if (name == "move") RulesMsg("mrk:move:" + key + ":" + Whole(ArgNumber(1)) + ":" + Whole(ArgNumber(2)));   // DESIGN: id, x, z
		else if (name == "delete") RulesMsg("mrk:del:" + key);
		else if (name == "renew") RulesMsg("mrk:renew:" + key);
		else if (name == "named" && !asked.empty()) {
			if (edited > 0) Rename(edited, ArgString(0));
			else RulesMsg(asked + ArgString(0));
			asked.clear();
		}
	}
	bool Goto() {
		const auto list = markers.find(static_cast<int>(ArgNumber(0)));
		if (list == markers.end()) return false;
		const auto mark = list->second.find(static_cast<int>(ArgNumber(1)));
		if (mark == list->second.end()) return false;
		const auto& p = mark->second.place;
		Call("Spring.SetCameraTarget", {p.x, p.y, p.z, 0.5f});   // DESIGN: seconds
		return true;
	}

	// ---- from the rules ----
	void Pinged() {
		enum { TEAM, KIND, X, Z };                 // DESIGN: argument places
		const int team = static_cast<int>(ArgNumber(TEAM));
		if (!Allied(team)) return;
		const U::Spot at{ArgNumber(X), U::Height(ArgNumber(X), ArgNumber(Z)), ArgNumber(Z)};
		pings.push_back({team, ArgString(KIND), at, HudKit::Now()});
		const auto place = std::make_shared<HudKit::Table>(HudKit::Table{{{"x", at.x}, {"y", at.y}, {"z", at.z}}});
		Call("WG.sound.Play", {std::string("ui_ping"), place, std::make_shared<HudKit::Table>(HudKit::Table{{{"seen", true}}})});
	}
	void Marked() {
		enum { OP, TEAM, ID, X, Z, TITLE };        // DESIGN: argument places
		const int team = static_cast<int>(ArgNumber(TEAM)), id = static_cast<int>(ArgNumber(ID));
		auto& list = markers[team];
		if (ArgString(OP) == "del" || !Allied(team)) {
			list.erase(id);
			return;
		}
		const U::Spot at{ArgNumber(X), U::Height(ArgNumber(X), ArgNumber(Z)), ArgNumber(Z)};
		const auto title = ArgNil(TITLE) ? std::string() : ArgString(TITLE);
		const bool fresh = !list.contains(id);
		list[id] = {at, title};
		if (fresh && !title.empty()) Call("WG.hudChat.Marker", {static_cast<float>(team), title, at.x, at.y, at.z});   // brief cr-match B
	}
	void Refused() {
		const auto why = ArgString(1);
		if (static_cast<int>(ArgNumber(0)) != M::MyTeam() || why.find("markers") == std::string::npos) return;
		Call("WG.hudNative.Confirm", {"Marker refused: " + why + ". Delete one first.", std::string(NAME), std::string("seen")});
	}

	// ---- drawing ----
	void World() const {
		if (pings.empty() && markers.empty()) return;
		const float now = HudKit::Now();
		S::DepthTest(false);
		for (const auto& p: pings) {
			const float age = now - p.at;
			const auto c = Colour(p.kind, std::max(0.0f, 1.0f - age / p.Life()));
			S::GroundCircle(c, 3.0f, p.place, 40.0f + std::fmod(age, 1.0f) * 80.0f, 32);   // PLACEHOLDER: ring size and pulse
			const auto [x, y, z] = p.place;
			const float top = y + 140.0f + std::sin(age * 6.0f) * 20.0f;                    // PLACEHOLDER: the arrow above the spot
			constexpr float TIP = 20.0f, BARB = 50.0f;                                      // PLACEHOLDER
			S::Lines(c, 3.0f, {{x, top, z}, {x, y + TIP, z}, {x - TIP, y + BARB, z}, {x, y + TIP, z}, {x + TIP, y + BARB, z}, {x, y + TIP, z}});   // PLACEHOLDER
		}
		for (const auto& [team, list]: markers) {
			const auto army = list.empty() ? std::nullopt : M::Army(team);
			if (!army) continue;
			constexpr float FULL = 255.0f, ALPHA = 0.9f, RADIUS = 24.0f, POLE = 90.0f, WIDTH = 2.0f;   // DESIGN
			constexpr int PARTS = 16;                                                        // DESIGN
			const auto part = [&](int i) { return static_cast<float>(army->rgb[i]) / FULL; };
			const S::Rgba c{part(0), part(1), part(2), ALPHA};   // DESIGN: red, green, blue
			for (const auto& [id, m]: list) {
				S::GroundCircle(c, WIDTH, m.place, RADIUS, PARTS);
				S::Lines(c, WIDTH, {m.place, {m.place.x, m.place.y + POLE, m.place.z}});
			}
		}
		S::End();
	}
	void Names() const {
		for (const auto& [team, list]: markers)
			for (const auto& [id, m]: list) {
				if (m.name.empty()) continue;
				const auto at = S::OnScreen({m.place.x, m.place.y + 100.0f, m.place.z});   // DESIGN: above the pole
				HudDraw::Text(m.name, at.x, at.y, 13.0f, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Centre);   // DESIGN: size
			}
	}

	// ---- for the Lua ----
	void Field(const char* key, float v) {
		lua_pushnumber(L, v);
		lua_setfield(L, -2, key);
	}
	void Place(const U::Spot& p) {
		Field("x", p.x);
		Field("y", p.y);
		Field("z", p.z);
	}
	void Field(const char* key, const std::string& v) {
		lua_pushstring(L, v.c_str());
		lua_setfield(L, -2, key);
	}
	int PushMarkers() {
		lua_newtable(L);
		for (const auto& [team, list]: markers) {
			lua_newtable(L);
			for (const auto& [id, m]: list) {
				lua_newtable(L);
				Place(m.place);
				Field("name", m.name);
				lua_rawseti(L, -2, id);
			}
			lua_rawseti(L, -2, team);
		}
		return 1;
	}
	int PushPings() {
		lua_newtable(L);
		int row = 0;
		for (const auto& p: pings) {
			lua_newtable(L);
			Place(p.place);
			Field("team", static_cast<float>(p.team));
			Field("kind", p.kind);
			lua_rawseti(L, -2, ++row);
		}
		return 1;
	}

	std::vector<Ping> pings;
	std::map<int, std::map<int, Mark>> markers;   // team, its id
	std::string asked;                            // the message a name dialog completes
	int edited = 0;                               // the marker it renames, 0: a new one
	float since = 0.0f;
};

} // namespace

KT1_REGISTER_SYSTEM(HudPings, 8092, HudPings)

} // namespace KT1

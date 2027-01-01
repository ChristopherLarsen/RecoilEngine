/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudPings, pings and named markers (UI-SPEC 6.11): the keys that send them and the marks of the player's side.
// The marker key over a selected unit of mine names that unit instead (port 02-089).
// Ctrl+click on a marker of mine deletes it, Ctrl+drag moves it (port 18-088).
// The on-screen buttons arm a ping or a marker for the next left click; a right click drops it (port 18-062).
// The rules are Relations' (rate, cap, IDs, renewal); nothing is sent in a replay, as an observer or for another army (PING-GUARD).
//
// Replaces:   code/LuaUI/Widgets/hud_pings.lua
// Switch:     mod option kt1_hudpings. Unsynced
// Reads:      the globals LuaRules/Gadgets/mch_pings.lua calls, alliances, the cursor
// Lua:        WG.hudPings { Ping, Marker, Goto, Markers, Pings, Rename, Move, Delete, Renew }

#include "Game/KT1/Core/HudMarks/MarkHeight.h"
#include "Game/KT1/Core/HudPanels/Fold.h"
#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/Host/PingInbox.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/ZoomFar.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "lib/lua/include/LuaInclude.h"

#include <cmath>

namespace KT1 {
namespace {

namespace M = HudMatch;
namespace S = HudScene;
namespace U = HudUnits;
namespace C = Core::HudPanels;
using Core::HudKit::Fmt;

constexpr char NAME[] = "HudPings";
constexpr float PICK = 120.0f;            // PLACEHOLDER: elmos: the marker key over one of my markers edits it
constexpr char RING[] = "LuaUI/skin/img/ping_ring.png";
constexpr float GRAB = 24.0f;             // DESIGN (2026-12-11): pixels around a marker's foot

S::Rgba Colour(const std::string& kind, float alpha) {   // PARITY: C::PingColour
	const auto [r, g, b] = C::PingColour(kind);
	return {r, g, b, alpha};
}
bool Watching() { return M::Spectating() && !M::Plays(M::MyPlayer()); }   // PARITY: a defeated player with a playing ally still has the army's feed
bool Allied(int team, bool launch = false) { // UI-GAP-027-L: an observer sees no army's pings or markers
	const int me = M::OwnTeam();
	return C::ReceivesPing(Watching(), M::Replay(), team == me, M::Allied(me, team), M::Allied(team, me), launch, M::FullView());
}
bool CanSend() {
	if (M::Replay() || M::Spectating()) return false;
	const auto me = M::Player(M::MyPlayer());
	return me && me->active && !me->spectator && me->team == M::OwnTeam();
}
std::string Whole(float v) { return std::to_string(static_cast<int>(v)); }

class HudPings final: public HudKit::Panel {
public:
	HudPings(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_pings.lua")) {}

protected:
	void Attach() override {
		armed.clear();
		Refresh();
		for (const char* kind: {"alert", "move", "attack", "marker", "need"})
			OnClick(std::string("png-") + kind, [this, kind] { pingButton.Toggle(kind, !hidden && CanSend()); });
		OnClick("png-fold", [this] {         // UI24: the ping and overlay bar's collapse arrow
			Call("WG.sound.UI", {std::string(fold.Toggle())});
			fold.Step(0.0f, Animate());
			FoldShown();
		});
		FoldShown();
	}
	Core::HudPanels::Fold fold;
	bool Animate() const { return !ProfileIs("uianim", false); }
	void FoldShown() {
		if (Bulkhead()) return;           // no arrow there: the pings always stay
		HudKit::Class("pingbar", "folded", fold.Gone());
		HudKit::Text("png-fold", fold.Arrow(false));
		HudKit::Slide("pingbar", "png-fold", fold.Px(false));
	}
	void Lit(bool on) {                   // the armed button
		auto* e = armed.empty() ? nullptr : HudKit::El("png-" + armed);
		if (e == nullptr) return;
		if (Bulkhead()) e->SetClass("armed", on);
		else if (on) e->SetProperty("background-color", "#364f61");
		else e->RemoveProperty("background-color");
	}
	void SlideBar(float dt) {             // UI24: the bar slides to the left edge and back
		if (Bulkhead()) return;
		if (auto* bar = HudKit::El("pingbar")) fold.Measure(bar->GetOffsetWidth());
		if (fold.Step(dt, Animate())) FoldShown();
	}
	bool markersShown = false;             // UI17: the queue key at the last draw
	HudKit::Entry Doors() const override {
		return {-59, {   // after the overview map grips, before icons, placement, orders and the map itself
			{"flag", "minimapAlways"},
			{"action", "ping_alert", "ping", {"=alert"}}, {"action", "ping_move", "ping", {"=move"}}, {"action", "ping_attack", "ping", {"=attack"}},
			{"action", "marker", "marker"}, {"action", "rename_unit", "renameunit"},   // UI-T17
			{"api", "hudPings.Ping", "ping"}, {"api", "hudPings.Marker", "marker"}, {"api", "hudPings.Goto", "goto"},
			{"api", "hudPings.Cancel", "cancel"},
			{"on", "hidden", "cancel"},
			{"api", "hudPings.Markers", "markers"}, {"api", "hudPings.Pings", "pings"}, {"api", "hudPings.Rename", "rename"},
			{"api", "hudPings.Move", "move"}, {"api", "hudPings.Delete", "delete"}, {"api", "hudPings.Renew", "renew"},
			{"callin", "MousePress", "press"}, {"callin", "MouseRelease", "release"},
			{"callin", "DrawWorld", "world", {"hudOrderLines.QueueKey"}}, {"callin", "DrawScreen", "screen", {"hudOrderLines.QueueKey"}},
			{"callin", "DrawInMiniMap", "map"},
		}};
	}
	void Update(float dt) override {
		SlideBar(dt);
		Refresh();
		if (pingButton.Kind() != armed) {
			Lit(false);
			armed = pingButton.Kind();
			Lit(true);
		}
		for (const auto& n: PingInbox::Take()) {
			if (n.recipient >= 0 && n.recipient != M::OwnTeam()) continue;
			if (n.what == PingInbox::Note::What::Ping) Pinged(n.team, n.kind, n.x, n.z);
			else if (n.what == PingInbox::Note::What::Marker) Marked(n.kind, n.team, n.id, n.x, n.z, n.text);
			else Refused(n.team, n.text);
		}
	}
	int Event(const std::string& name) override {
		Refresh();   // a view change or alliance break may precede the next Update
		if (name == "world") {
			markersShown = ArgBool(0);        // UI17 (ORD-041): markers only while Shift shows the orders, as the original
			if (!hidden) World();
		}
		else if (name == "cancel") {
			pingButton.Cancel();
			grabbed = 0;
		}
		else if (name == "screen") {
			markersShown = ArgBool(0);
			if (!hidden) { ScreenPings(); Named(); }
		}
		else if (name == "press") {
			lua_pushboolean(L, Grab(ArgNumber(0), ArgNumber(1), static_cast<int>(ArgNumber(2))));
			return 1;
		} else if (name == "release") Drop(ArgNumber(0), ArgNumber(1));
		else if (name == "map") {
			const float now = HudKit::Now();
			const bool reduced = ProfileIs("reducemotion", true);
			// PARITY (W029): the original's minimap is a world view with markers off (minimap.lua:116), so it draws the
			// same rings as the main view (worldview.lua:1073-1120): two a 1.2 s cycle, each growing in 1 s to a quarter
			// of the view's height across as it fades. The map view spans the map's depth.
			const float span = Input::MapSize().z;
			if (!hidden) for (const auto& p: pings) {
				if (reduced) {
					S::MapRing(Colour(p.kind, 1.0f), p.place.x, p.place.z, 150.0f, 12);   // DESIGN: a still ring
					continue;
				}
				for (const auto& ring: C::PingRings(now - p.at, p.Life()))
					S::MapRing(Colour(p.kind, ring.alpha), p.place.x, p.place.z, ring.reach * span * 0.5f, 32);   // DESIGN: half across, parts
			}
		}
		else if (name == "renameunit") {
			lua_pushboolean(L, NameSelected());
			return 1;
		} else if (name == "ping" || name == "marker" || name == "goto") {
			const auto m = Input::Mouse();
			lua_pushboolean(L, name == "ping" ? SendPing(ArgString(0), m.x, m.y) : name == "marker" ? Marker(m.x, m.y, true) : Goto());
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
		float Life() const { return C::PingShown(kind); }   // UI17: the life in 1.2 s cycles
	};
	struct Mark { U::Spot place; std::string name; };

	void Refresh() {
		const int owner = M::Spectating() || M::Replay() ? -1 : M::OwnTeam();
		if (owner != editingTeam) {
			editingTeam = owner;
			asked.clear();
			edited = grabbed = 0;
			pingButton.Cancel();
		}
		// A replay changes its focus locally, without a new synced marker event.
		if (const int focus = C::PingFocus(M::MyTeam(), M::Spectating(), M::FullView()); M::Replay() && replayFocus != focus) {
			replayFocus = focus;
			markers.clear();
			for (const auto& [team, list] : replayMarkers)
				if (Allied(team)) markers[team] = list;
		}
		if (pings.empty() && markers.empty()) return;
		const float now = HudKit::Now();
		std::erase_if(pings, [&](const Ping& p) { return now - p.at >= p.Life() || !Allied(p.team, p.kind == "launch"); });
		std::erase_if(markers, [](const auto& list) { return list.second.empty() || !Allied(list.first); });
	}

	bool OnMap(float x, float y) const {
		const auto box = Input::MinimapBox();
		return !hidden && !ProfileIs("minimapHidden", true) && box && box->Contains(x, y);
	}
	bool SendPing(const std::string& kind, float x, float y) {
		const auto at = CanSend() ? Input::GroundAt(x, y, OnMap(x, y)) : std::nullopt;
		if (at) RulesMsg("png:" + kind + ":" + Whole(at->x) + ":" + Whole(at->z));
		return at.has_value();
	}
	bool Grab(float x, float y, int button) {      // DESIGN (2026-12-11): the gesture and its reach
		if (pingButton.Armed()) {
			if (const auto kind = pingButton.Press(button, !hidden && CanSend())) {
				if (*kind == "marker") Marker(x, y, false);
				else if (!kind->empty()) SendPing(*kind, x, y);
				return true;
			}
		}
		const bool remove = C::MarkerDeletes(button, U::Keys().ctrl);   // UI17: the original's gestures
		if ((!remove && !C::MarkerDrags(button)) || !markersShown || hidden || !CanSend() || OnMap(x, y)) return false;
		float best = GRAB;
		grabbed = 0;
		for (const auto& [id, m]: markers[M::OwnTeam()]) {
			const auto at = S::OnScreen(m.place);
			const float distance = std::hypot(at.x - x, at.y - y);
			if (at.z >= 1.0f || distance > best) continue;
			best = distance;
			grabbed = id;
			grabX = x;
			grabY = y;
		}
		if (remove && grabbed != 0) RulesMsg("mrk:del:" + std::to_string(std::exchange(grabbed, 0)));
		return remove ? best < GRAB : grabbed != 0;
	}
	void Drop(float x, float y) {
		const int id = std::exchange(grabbed, 0);
		if (id == 0 || !CanSend()) return;
		const auto key = std::to_string(id);
		if (C::MarkerClick(x - grabX, y - grabY)) return;   // UI17: a click is no move
		if (const auto to = Input::GroundAt(x, y, OnMap(x, y))) RulesMsg("mrk:move:" + key + ":" + Whole(to->x) + ":" + Whole(to->z));
	}
	bool Marker(float x, float y, bool key) {      // only the key over the main view can name a selected unit
		const bool map = OnMap(x, y);
		const auto at = CanSend() ? Input::GroundAt(x, y, map) : std::nullopt;
		if (!at) return false;
		const auto over = key && !map ? Input::TraceAt(x, y) : Input::Trace{};
		if (over.kind == Input::Hit::Unit && U::Selected(over.id) && U::TeamOf(over.id) == M::OwnTeam()) {
			asked = "unm:" + std::to_string(over.id) + ":";   // 02-089
			edited = 0;
			Call("WG.hudNative.Prompt", {std::string("Unit name:"), std::string(NAME), std::string("named")});
			return true;
		}
		std::optional<int> near;
		float best = PICK * PICK;
		for (const auto& [id, m]: markers[M::OwnTeam()]) {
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
	bool NameSelected() {                          // UI-T17: the same dialog, for the first selected unit of mine (a panel button or a key)
		if (!CanSend()) return false;
		for (const int id: M::Selection()) {
			if (U::TeamOf(id) != M::OwnTeam()) continue;
			asked = "unm:" + std::to_string(id) + ":";
			edited = 0;
			Call("WG.hudNative.Prompt", {std::string("Unit name:"), std::string(NAME), std::string("named")});
			return true;
		}
		return false;
	}
	static void Rename(int id, const std::string& text) {   // an empty name deletes it
		RulesMsg(text.empty() ? "mrk:del:" + std::to_string(id) : "mrk:rename:" + std::to_string(id) + ":" + text);
	}
	void Change(const std::string& name) {
		if (!CanSend()) {
			asked.clear();
			return;
		}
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
	void Pinged(int team, const std::string& kind, float x, float z) {
		if (!Allied(team, kind == "launch")) return;
		const U::Spot at{x, Core::HudMarks::MarkHeight(U::Height(x, z)), z};
		pings.push_back({team, kind, at, HudKit::Now()});
		const bool need = kind == "need";
		if (need) Call("WG.hudChat.Marker", {static_cast<float>(team), HudData::T("hud.chat.need"), at.x, at.y, at.z});   // every ally's chat has the words, with a link to the place
		if (C::ScoreFlash(kind)) Call("WG.hudScore.Flash", {static_cast<float>(team)});   // PARITY: the sender's row, own pings too
		Call("WG.hudOverlays.AddPing", {at.x, at.y, at.z, std::string("Ping: ") + (need ? "need resources" : kind), static_cast<float>(team), kind});   // port 18-078, UI17: an arrow a ping
		const auto place = std::make_shared<HudKit::Table>(HudKit::Table{{{"x", at.x}, {"y", at.y}, {"z", at.z}}});
		Call("WG.sound.Play", {std::string(C::PingCue(kind)), place, std::make_shared<HudKit::Table>(HudKit::Table{{{"seen", true}}})});
	}
	void Marked(const std::string& op, int team, int id, float x, float z, const std::string& title) {
		if (M::Replay()) {
			if (op == "del") replayMarkers[team].erase(id);
			else replayMarkers[team][id] = {{x, Core::HudMarks::MarkHeight(U::Height(x, z)), z}, title};
		}
		if (!Allied(team)) return;
		auto& list = markers[team];
		if (team != M::OwnTeam() && op != "renew")
			Call("WG.hudOverlays.Marker", {op, static_cast<float>(team), static_cast<float>(id), x, z, title});
		if (op == "del") {
			list.erase(id);
			return;
		}
		const U::Spot at{x, Core::HudMarks::MarkHeight(U::Height(x, z)), z};
		const bool fresh = op == "add" && !list.contains(id);   // renewals restore the marker without a second chat link
		list[id] = {at, title};
		if (fresh) {
			pings.push_back({team, "marker", at, HudKit::Now()});   // PARITY: a new marker rings for 5 s
			const auto place = std::make_shared<HudKit::Table>(HudKit::Table{{{"x", at.x}, {"y", at.y}, {"z", at.z}}});
			Call("WG.sound.Play", {std::string(C::PingCue("marker")), place, std::make_shared<HudKit::Table>(HudKit::Table{{{"seen", true}}})});
		}
		if (fresh && !title.empty()) Call("WG.hudChat.Marker", {static_cast<float>(team), title, at.x, at.y, at.z});   // brief cr-match B
	}
	void Refused(int team, const std::string& why) {
		if (!CanSend() || team != M::OwnTeam() || why.find("markers") == std::string::npos) return;
		Call("WG.hudNative.Confirm", {"Marker refused: " + why + ". Delete one first.", std::string(NAME), std::string("seen")});
	}

	// ---- drawing ----
	bool FarPing() const {
		if (pings.empty()) return false;
		const auto cam = M::CameraState();
		if (cam.name != "kardashev") return false;
		const auto target = cam.state.find("zoomTarget"), low = cam.state.find("zoomMin"), high = cam.state.find("zoomMax");
		return target != cam.state.end() && low != cam.state.end() && high != cam.state.end()
			&& C::ScreenPing(target->second, low->second, high->second);
	}
	void ScreenPings() const {
		if (!FarPing() || HudZoom::OverlaysHidden(ProfileNumber("overlayzoom", 0.0f))) return;   // the signs on the ground stay
		const float now = HudKit::Now();
		const bool reduced = ProfileIs("reducemotion", true);
		for (const auto& p: pings) {
			if (C::LaunchMark(p.kind)) continue;     // its own ring on the ground is the mark
			const auto [x, y, depth] = S::OnScreen(p.place);
			if (depth >= 1.0f) continue;
			const float age = now - p.at;
			if (reduced) {
				S::Sprite(RING, Colour(p.kind, std::max(0.0f, 1.0f - age / p.Life())), x, y, 16.0f * Scale());   // DESIGN: pixels, a still ring
				continue;
			}
			// UI17 (PNG-005): the rings grow to a quarter of the view height across and fade
			for (const auto& ring: C::PingRings(age, p.Life())) {
				S::Sprite(RING, Colour(p.kind, ring.alpha), x, y, ring.reach * HudKit::ViewSize().height * 0.5f);   // DESIGN: half its width
			}
		}
		S::End();
	}
	void World() const {                           // UI17 (PNG-007): the signs lie at the spots, seen through anything, at every zoom
		if (pings.empty()) return;
		const float now = HudKit::Now();
		const bool still = ProfileIs("reducemotion", true);
		constexpr float UNIT = Core::Input::ELMOS_A_UNIT;
		S::DepthTest(false);
		for (const auto& p: pings) {
			const float age = now - p.at;
			if (C::LaunchMark(p.kind) && age >= 0.0f && age < C::PingLife(p.kind)) {
				constexpr int PARTS = 96;           // DESIGN
				S::GroundDisc(Colour(p.kind, C::LAUNCH_FILL), p.place, C::LAUNCH_RADIUS * UNIT, PARTS);
				S::GroundCircle(Colour(p.kind, 1.0f), C::LAUNCH_BORDER * Scale(), p.place, C::LAUNCH_RADIUS * UNIT, PARTS);
				continue;
			}
			const std::string sign = C::PingSign(p.kind, age);
			if (sign.empty()) continue;
			const auto [r, g, b] = C::PingSignColour(p.kind);
			S::GroundSprite(sign, {r, g, b, 1.0f}, {p.place.x, p.place.y + C::SIGN_OVER * UNIT, p.place.z}, C::SignHalf(age, still) * UNIT);
		}
		S::End();
	}
	void Named() const {                           // UI17: the named markers, sized in pixels
		if (!markersShown) return;
		const float s = Scale();
		for (const auto& [team, list]: markers) {
			const auto army = list.empty() ? std::nullopt : M::Army(team);
			if (!army) continue;
			const auto part = [&](int i) { return static_cast<float>(army->rgb[i]) / 255.0f; };   // DESIGN: bytes
			const HudDraw::Rgba colour{part(0), part(1), part(2), 1.0f};
			for (const auto& [id, m]: list) {
				const auto at = S::OnScreen(m.place);
				if (at.z >= 1.0f) continue;
				const float fill = C::MARKER_FILL * s * 0.5f, under = at.y - C::MARKER_NAME_UNDER * s, size = C::MARKER_NAME * s;
				if (!m.name.empty()) {
					const float half = HudDraw::TextWidth(m.name) * size * 0.5f + 6.0f * s, tall = size * 0.5f + 2.0f * s;   // DESIGN: the plate's margins
					HudDraw::Rect({0.03f, 0.05f, 0.07f, 0.7f}, {at.x - half, under - tall, at.x + half, under + tall});   // DESIGN
				}
				HudDraw::Rect(colour, {at.x - fill, at.y - fill, at.x + fill, at.y + fill});
				S::Sprite("LuaUI/skin/img/ping_marker.png", {1.0f, 1.0f, 1.0f, 1.0f}, at.x, at.y, C::MARKER_FRAME * s * 0.5f);
				if (!m.name.empty()) HudDraw::Text(m.name, at.x, under, size, {C::MARKER_GREEN[0], C::MARKER_GREEN[1], C::MARKER_GREEN[2], 1.0f}, HudDraw::Align::Middle);
			}
		}
		HudDraw::End();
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
	std::map<int, std::map<int, Mark>> replayMarkers;   // private replay state, never exposed directly to the HUD
	int replayFocus = -1;
	std::string asked;                            // the message a name dialog completes
	Core::HudPanels::PingButton pingButton;
	std::string armed;
	int edited = 0;                               // the marker it renames, 0: a new one
	int grabbed = 0;                              // the marker under a Ctrl press
	float grabX = 0.0f, grabY = 0.0f;
	int editingTeam = -1;
};

} // namespace

KT1_REGISTER_SYSTEM(HudPings, 8096, HudPings)

} // namespace KT1

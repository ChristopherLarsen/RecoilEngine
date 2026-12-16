/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudOverlays, information overlays.
//   Reclaim labels (UI-SPEC 6.9.3, REQ UI-150 v3 R3): while the key is on or Shift is held, each wreck and prop shows its Material.
//   Relation colours (UI-SPEC 6.9.4): armies in the colours of their role; again restores their own. Not in replays.
//   Off-screen indicators (UI-SPEC 6.9.5): a ping or map mark outside the view has an arrow at its edge; a click looks at it.
//   Unit labels (leaves 18-064, 18-140): army names over commanders in sight (option "playernames"), the names players gave
//   allied units under them (options "unitnames", "unitnamesize", "unitnamecolor").
//   Ally upgrades (leaves 18-067, 18-073): a notice when an ally's commander starts, cancels or completes an upgrade, and a
//   progress bar over it while it runs.
//   Economy overlay (UI-311, leaf 18-022): over each own unit in view that is drawn as a model, its net Energy and Material a second.
//
// Replaces:   code/LuaUI/Widgets/hud_overlays.lua
// Switch:     mod option kt1_hudoverlays. Unsynced
// Reads:      features in view, team colours, the map marks' call-in
// Lua:        WG.hudOverlays { SetReclaim, Reclaim, Labels, ReclaimShown, SetRelation, Relation, AddPing, Arrows, Pings }

#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/UI/ZoomFar.h"
#include "Game/UI/Groups/Group.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace KT1 {
namespace {

namespace C = Core::HudPanels;
namespace M = HudMatch;
namespace S = HudScene;
namespace U = HudUnits;

constexpr char NAME[] = "HudOverlays";
constexpr size_t LABELS = 1000;           // near the original: most drawn
constexpr float PING_LIFE = 6.0f;         // UI-SPEC 11.2 starting value, PLACEHOLDER
constexpr float GLIDE = 0.3f;             // DESIGN: seconds
using Rgb = std::array<float, 3>;

class HudOverlays final: public HudKit::Panel {
public:
	HudOverlays(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_overlays.lua")) {}

protected:
	void Attach() override {
		OnClick("png-economy", [this] { economy = !economy; });   // port 18-061, 081: the key's button
	}
	HudKit::Entry Doors() const override {
		return {-43, {   // DESIGN: the widget's layer
			{"action", "reclaimlabels", "toggle"},
			{"action", "relcolours", "relate"},
			{"action", "ecooverlay", "economy"},
			{"api", "hudOverlays.SetReclaim", "setreclaim"}, {"api", "hudOverlays.Reclaim", "reclaim"}, {"api", "hudOverlays.Labels", "labels"},
			{"api", "hudOverlays.ReclaimShown", "shown", {"hudOverlays.queueKey"}},   // the key stands in, for checks (UI-150-D)
			{"api", "hudOverlays.SetRelation", "setrelation"}, {"api", "hudOverlays.Relation", "relation"},
			{"api", "hudOverlays.AddPing", "add"}, {"api", "hudOverlays.Arrows", "arrows"}, {"api", "hudOverlays.Pings", "pings"},
			{"callin", "MapDrawCmd", "mark"},
			{"callin", "DrawScreen", "screen", {"hudOverlays.queueKey"}},
			{"callin", "MousePress", "press"},
			{"shutdown", "", "shutdown"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		if (name == "screen") {
			if (!begun) {                        // 20-093: on from the start when the option says so
				begun = true;
				if (ProfileIs("relstart", true)) Relate(true);
			}
			Screen();
		}
		else if (name == "toggle") reclaim = !reclaim;
		else if (name == "economy") economy = !economy;
		else if (name == "setreclaim") reclaim = ArgBool(0);
		else if (name == "relate") Relate(!relation);
		else if (name == "setrelation") Relate(ArgBool(0));
		else if (name == "answer") Answer();
		else if (name == "answered") Paint();
		else if (name == "shutdown") {
			if (relation) Relate(false);
		} else if (name == "add" || name == "mark") Add(name == "mark");
		else return Reply(name);
		return 0;
	}

private:
	struct Arrow { float x = 0, y = 0; C::EdgePing ping; };

	int Reply(const std::string& name) {
		if (name == "labels") lua_pushnumber(L, static_cast<float>(drawn));
		else if (name == "reclaim") lua_pushboolean(L, reclaim);
		else if (name == "shown") lua_pushboolean(L, Shown());
		else if (name == "relation") lua_pushboolean(L, relation);
		else if (name == "press") lua_pushboolean(L, Press());
		else if (name == "arrows" || name == "pings") {
			lua_newtable(L);
			int row = 0;
			const auto field = [&](const char* key, float v) {
				lua_pushnumber(L, v);
				lua_setfield(L, -2, key);
			};
			const auto add = [&](float x, float y, const float* z) {
				lua_newtable(L);
				field("x", x);
				field("y", y);
				if (z != nullptr) field("z", *z);
				lua_rawseti(L, -2, ++row);
			};
			if (name == "pings") for (const auto& p: pings) add(p.x, p.y, &p.z);
			else for (const auto& a: arrows) add(a.x, a.y, nullptr);
		} else return 0;
		return 1;
	}
	void Add(bool mapMark) {              // every attack alert pings (hud_alerts R5), so a fight sends hundreds a second
		enum { X = 2, Y, Z, TEXT };       // DESIGN: a map mark's places, after the player and the kind
		if (mapMark && ArgString(1) != "point") return;
		const int skip = mapMark ? 0 : X;
		const auto label = Arg(TEXT - skip);
		const auto* text = std::get_if<std::string>(&label);
		C::AddEdgePing(pings, {ArgNumber(X - skip), ArgNumber(Y - skip), ArgNumber(Z - skip), HudKit::Now(), text == nullptr ? std::string() : *text});
	}
	bool Shown() const {
		// port 02-052 #1: the momentary labels need Control held inside the Shift order view, not Shift alone (PARITY: 02-052)
		const auto keys = HudUnits::Keys();
		return reclaim || ((ArgNil(0) ? keys.shift : ArgBool(0)) && keys.ctrl);
	}

	// ---- relation colours ----
	void Relate(bool on) {
		if (M::Replay()) return;
		relation = on;
		if (!on) {
			for (const auto& [team, c]: saved) Call("Spring.SetTeamColor", {static_cast<float>(team), c[0], c[1], c[2]});   // DESIGN: red, green, blue
			saved.clear();
			return;
		}
		roles = {{"self", {0.25f, 0.85f, 0.3f}}, {"ally", {0.95f, 0.85f, 0.25f}}, {"enemy", {0.9f, 0.25f, 0.2f}}};   // PLACEHOLDER
		for (const auto& [role, c]: roles)    // the chosen palette (Q23)
			Call("WG.hudNative.Ask", {std::string(NAME), role, std::string("panel"), std::string("HudAccess"), std::string("relation"), role});
	}
	void Answer() {                           // the role, its colour
		const auto role = roles.find(ArgString(0));
		const int at = FIRST + 1;
		if (role == roles.end() || !lua_istable(L, at)) return;
		for (size_t i = 0; i < role->second.size(); ++i) {
			lua_rawgeti(L, at, static_cast<int>(i) + 1);
			role->second[i] = static_cast<float>(lua_tonumber(L, -1));
			lua_pop(L, 1);
		}
	}
	void Paint() {
		if (!relation) return;
		constexpr float FULL = 255.0f;        // DESIGN: bytes, half a step up so they come back whole
		for (const auto& army: M::Armies()) {
			const auto part = [&](int i) { return (static_cast<float>(army.rgb[i]) + 0.5f) / FULL; };   // DESIGN: half a step
			saved.try_emplace(army.team, Rgb{part(0), part(1), part(2)});   // DESIGN: red, green, blue
			const std::string role = army.team == M::MyTeam() ? "self" : M::Allied(M::MyTeam(), army.team) ? "ally" : "enemy";   // 15-006
			const Rgb c = Chosen(role, roles[role]);
			Call("Spring.SetTeamColor", {static_cast<float>(army.team), c[0], c[1], c[2]});   // DESIGN: red, green, blue
		}
	}

	// 20-093: a colour picked for the role (options relself, relally, relenemy), else the palette's
	Rgb Chosen(const std::string& role, Rgb palette) const {
		static const std::map<std::string, Rgb> PICKS = {   // PLACEHOLDER: the colours on offer
			{"green", {0.25f, 0.85f, 0.3f}}, {"yellow", {0.95f, 0.85f, 0.25f}}, {"red", {0.9f, 0.25f, 0.2f}},
			{"blue", {0.25f, 0.5f, 0.95f}}, {"cyan", {0.3f, 0.85f, 0.9f}}, {"purple", {0.7f, 0.35f, 0.9f}},
			{"orange", {0.95f, 0.55f, 0.15f}}, {"white", {0.95f, 0.95f, 0.95f}}};
		// 18-178 (relcol_<role>) first, then 20-093 (rel<role>)
		auto pick = PICKS.find(ProfileString(("relcol_" + role).c_str()));
		if (pick == PICKS.end()) pick = PICKS.find(ProfileString(("rel" + role).c_str()));
		return pick != PICKS.end() ? pick->second : palette;
	}

	// ---- drawing ----
	void Screen() {
		const bool bars = !ProfileIs("bars", false);
		Upgrades(bars);
		if (hidden) return;
		if (bars) Names();
		if (economy) Economy();
		Labels();
		Arrows();
	}
	// leaf 18-093: wrecks whose labels fall within the merge distance on screen (option "reclaimmerge", interface
	// pixels; 0: never) become one label with their Material summed, at their Material-weighted middle. Zoomed in the
	// labels stand apart and stay single; zoomed out nearby wrecks merge.
	struct Heap { float x = 0, y = 0, metal = 0; };
	std::vector<Heap> Heaps(const std::vector<S::Wreck>& list) const {
		constexpr float LIFT = 10.0f;                                    // PLACEHOLDER
		const float reach = ProfileNumber("reclaimmerge", 14.0f) * Scale();
		std::vector<Heap> heaps;
		for (const auto& w: list) {                                      // largest first: they seed the heaps
			const auto at = S::OnScreen({w.at.x, w.at.y + LIFT, w.at.z});
			if (at.z >= 1.0f) continue;
			Heap* into = nullptr;
			if (reach > 0.0f) {
				for (auto& h: heaps) {
					const float dx = h.x - at.x, dy = h.y - at.y;
					if (dx * dx + dy * dy <= reach * reach) {
						into = &h;
						break;
					}
				}
			}
			if (into == nullptr) {
				heaps.push_back({at.x, at.y, w.metal});
				continue;
			}
			const float sum = into->metal + w.metal;
			if (sum > 0.0f) {
				into->x = (into->x * into->metal + at.x * w.metal) / sum;
				into->y = (into->y * into->metal + at.y * w.metal) / sum;
			}
			into->metal = sum;
		}
		std::sort(heaps.begin(), heaps.end(), [](const Heap& a, const Heap& b) { return a.metal > b.metal; });
		heaps.resize(std::min(heaps.size(), LABELS));                    // largest win under the cap
		return heaps;
	}
	void Labels() {
		drawn = 0;
		if (!Shown() || HudZoom::FarOut()) return;   // 19-071: no reclaim labels zoomed far out
		auto list = S::WrecksInView();
		std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.metal > b.metal; });
		const auto heaps = Heaps(list);
		const auto size = ProfileString("textsize");
		for (auto h = heaps.rbegin(); h != heaps.rend(); ++h) {                                         // larger drawn last, on top
			constexpr float SMALL = 10.0f, FAINT = 0.6f;   // PLACEHOLDER
			HudDraw::Text(std::to_string(static_cast<int>(std::floor(h->metal + 0.5f))), h->x, h->y, C::TextPx(C::ReclaimSize(h->metal), Scale(), size),   // DESIGN: rounding
				{0.85f, 0.95f, 0.75f, h->metal < SMALL ? FAINT : 1.0f}, HudDraw::Align::Middle);   // PLACEHOLDER
			++drawn;
		}
		HudDraw::End();
	}
	// the selection set (control group) a unit of the player's is in, -1: none
	static int SetOf(int id) {
		const CUnit* owner = unitHandler.GetUnit(id);
		const CGroup* g = owner != nullptr ? owner->GetGroup() : nullptr;
		return g != nullptr ? g->id : -1;
	}
	void Names() {
		const bool players = !ProfileIs("playernames", false), given = ProfileIs("unitnames", true);   // the options' defaults: on, off
		const bool sets = ProfileIs("setnames", true);                   // port 19-058: selection-set numbers, DESIGN default off
		if (!players && !given && !sets) return;
		constexpr float OVER = 36.0f, UNDER = 20.0f, PLAYER = 14.0f;     // DESIGN (2026-12-11): interface pixels
		const float size = ProfileNumber("unitnamesize", 12.0f) * Scale();   // DESIGN (2026-12-11): the option's default
		const auto chosen = ProfileString("unitnamecolor");
		const HudDraw::Rgba colour = chosen == "white" ? HudDraw::Rgba{1.0f, 1.0f, 1.0f, 1.0f}
			: chosen == "yellow" ? HudDraw::Rgba{0.95f, 0.85f, 0.3f, 1.0f} : HudDraw::Rgba{0.15f, 0.75f, 0.2f, 1.0f};   // DESIGN (2026-12-11)
		constexpr float FULL = 255.0f;                                   // DESIGN: bytes
		for (const auto& army: M::Armies()) {
			if (army.gaia) continue;
			for (const int u: U::OfTeam(army.team)) {
				if (!U::OnScreen(L, u)) continue;
				const auto* d = U::Find(U::Seen(u).def);
				const bool commander = players && d != nullptr && d->CommandUnit();
				const auto name = given ? U::GivenName(u) : std::string();
				const int set = sets && army.team == M::MyTeam() ? SetOf(u) : -1;
				if (!commander && name.empty() && set < 0) continue;
				const auto unit = M::Unit(L, u);
				const auto at = S::OnScreen({unit.x, unit.y, unit.z});
				if (!unit.valid || at.z >= 1.0f) continue;
				if (commander) HudDraw::Text(army.name, at.x, at.y + OVER * Scale(), PLAYER * Scale(),
					{static_cast<float>(army.rgb[0]) / FULL, static_cast<float>(army.rgb[1]) / FULL, static_cast<float>(army.rgb[2]) / FULL, 1.0f}, HudDraw::Align::Middle);   // DESIGN: red, green, blue
				if (!name.empty()) HudDraw::Text(name, at.x, at.y - UNDER * Scale(), size, colour, HudDraw::Align::Middle);
				if (set >= 0) HudDraw::Text(std::to_string(set), at.x, at.y + (commander ? OVER + PLAYER : OVER) * Scale(), size, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Middle);   // DESIGN: white, over the unit
			}
		}
		HudDraw::End();
	}
	void Upgrades(bool bars) {
		if (M::Spectating()) {
			upgrading.clear();
			return;
		}
		constexpr float HALF = 40.0f, FROM = 52.0f, TO = 58.0f, TEXT = 11.0f;   // DESIGN (2026-12-11): interface pixels over the unit
		for (const auto& army: M::Armies()) {
			if (army.gaia || army.team == M::MyTeam() || !M::Allied(M::MyTeam(), army.team)) continue;   // 15-006
			for (const int u: U::OfTeam(army.team)) {
				const auto* d = U::Find(U::Seen(u).def);
				if (d == nullptr || !d->CommandUnit()) continue;
				const bool now = U::Rule(u, "cmd_upgrading") == 1.0f;
				const auto name = U::TextParam(u, "cmd_upgrade_name");
				const auto was = upgrading.find(u);
				if (now && (was == upgrading.end() || was->second != name)) {
					upgrading[u] = name;
					Notice(u, army.name + " started an upgrade: " + name);
				} else if (!now && was != upgrading.end()) {
					Notice(u, army.name + (U::Rule(u, "cmd_upgrade_done") == 1.0f ? " completed an upgrade: " : " cancelled an upgrade: ") + was->second);
					upgrading.erase(was);
				}
				if (!now || hidden || !bars || !U::OnScreen(L, u)) continue;
				const auto unit = M::Unit(L, u);
				const auto at = S::OnScreen({unit.x, unit.y, unit.z});
				if (!unit.valid || at.z >= 1.0f) continue;
				const float s = Scale(), done = std::clamp(U::Rule(u, "cmd_upgrade_progress").value_or(0.0f), 0.0f, 1.0f);
				HudDraw::Rect({0.0f, 0.0f, 0.0f, 0.65f}, {at.x - HALF * s, at.y + FROM * s, at.x + HALF * s, at.y + TO * s});          // DESIGN (2026-12-11)
				HudDraw::Rect({0.95f, 0.75f, 0.2f, 0.95f}, {at.x - HALF * s, at.y + FROM * s, at.x + (2.0f * done - 1.0f) * HALF * s, at.y + TO * s});   // DESIGN (2026-12-11)
				HudDraw::Text(name, at.x, at.y + (TO + TEXT) * s, TEXT * s, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Middle);
			}
		}
		HudDraw::End();
	}
	void Notice(int unit, const std::string& text) {
		Call("WG.hudAlerts.Raise", {std::string("ally_upgrade_") + std::to_string(unit), std::string("commander"), text, std::string()});
	}
	void Economy() {
		constexpr float TEXT = 10.0f, HALF = 22.0f, LINE = 11.0f, LEAST = 0.05f, WHOLE = 10.0f;   // DESIGN (2026-12-11)
		const HudDraw::Rgba gain{0.15f, 0.85f, 0.15f, 1.0f}, loss{0.95f, 0.2f, 0.15f, 1.0f};      // DESIGN (2026-12-11)
		for (const int u: U::OfTeam(M::MyTeam())) {
			if (!U::Drawn(u) || U::AsIcon(u)) continue;
			const auto flows = U::Resources(L, u);
			if (!flows) continue;
			const float energy = flows->energyMade - flows->energyUsed, metal = flows->metalMade - flows->metalUsed;
			if (std::fabs(energy) < LEAST && std::fabs(metal) < LEAST) continue;
			const auto unit = M::Unit(L, u);
			const auto at = S::OnScreen({unit.x, unit.y, unit.z});
			if (!unit.valid || at.z >= 1.0f) continue;
			const float s = Scale();
			HudDraw::Rect({0.0f, 0.0f, 0.0f, 0.55f}, {at.x - HALF * s, at.y - LINE * s, at.x + HALF * s, at.y + LINE * s});   // DESIGN (2026-12-11)
			const auto line = [&](float value, float y) {
				std::array<char, 16> text{};                             // DESIGN: room for the number
				std::snprintf(text.data(), text.size(), std::fabs(value) < WHOLE ? "%+.1f" : "%+.0f", value);
				HudDraw::Text(text.data(), at.x, y, TEXT * s, value < 0.0f ? loss : gain, HudDraw::Align::Middle);
			};
			line(metal, at.y + LINE * s * 0.5f);                         // Material over Energy
			line(energy, at.y - LINE * s * 0.5f);
		}
		HudDraw::End();
	}
	void Arrows() {
		arrows.clear();
		if (pings.empty()) return;
		constexpr float MARGIN = 28.0f, TIP = 16.0f, BACK = -0.7f, SIDE = 0.6f, DEGREES = 180.0f / std::numbers::pi_v<float>;   // PLACEHOLDER
		constexpr float LOW = 0.6f, SWING = 0.4f, RATE = 4.0f;   // PLACEHOLDER: the pulse
		const auto view = HudKit::ViewSize();
		const float now = HudKit::Now();
		std::erase_if(pings, [&](const auto& p) { return now - p.at > PING_LIFE; });
		for (auto p = pings.rbegin(); p != pings.rend(); ++p) {
			const auto at = S::OnScreen({p->x, p->y, p->z});
			if (at.z <= 1.0f && at.x >= 0.0f && at.y >= 0.0f && at.x <= view.width && at.y <= view.height) continue;
			const auto edge = C::AtEdge(at.x, at.y, at.z > 1.0f, view.width, view.height, MARGIN * Scale());
			const float pulse = ProfileIs("reducemotion", true) ? 1.0f : LOW + SWING * std::fabs(std::sin((now - p->at) * RATE));
			const float s = TIP * Scale();
			S::Triangle({0.98f, 0.8f, 0.25f, pulse}, edge.x, edge.y, edge.angle * DEGREES, {{s, 0.0f}, {s * BACK, s * SIDE}, {s * BACK, -s * SIDE}});   // PLACEHOLDER: attention colour
			arrows.push_back({edge.x, edge.y, *p});
		}
		HudDraw::End();
	}
	bool Press() {                        // an indicator: the view moves to its ping, keeping zoom and heading
		enum { X, Y, BUTTON };            // DESIGN: argument places
		constexpr float NEAR = 20.0f;     // PLACEHOLDER: pixels
		if (ArgNumber(BUTTON) != 1.0f) return false;
		for (const auto& a: arrows) {
			if (std::fabs(a.x - ArgNumber(X)) >= NEAR || std::fabs(a.y - ArgNumber(Y)) >= NEAR) continue;
			Call("Spring.SetCameraTarget", {a.ping.x, a.ping.y, a.ping.z, ProfileIs("reducemotion", true) ? 0.0f : GLIDE});
			return true;
		}
		return false;
	}

	bool reclaim = false, relation = false, begun = false, economy = false;
	std::map<int, std::string> upgrading;   // ally commander -> the upgrade it was last seen running
	size_t drawn = 0;
	std::map<int, Rgb> saved;             // team -> its own colour, while relation colours are on
	std::map<std::string, Rgb> roles;
	std::vector<C::EdgePing> pings;
	std::vector<Arrow> arrows;            // drawn this frame
};

} // namespace

KT1_REGISTER_SYSTEM(HudOverlays, 8097, HudOverlays)

} // namespace KT1

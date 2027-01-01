/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: HudOverlays, information overlays.
//   Reclaim labels (18-093 to 18-097): toggle, Ctrl+Shift or armed Reclaim shows Material on eligible wrecks and props.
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

#include "Game/KT1/Core/Common/EcoScale.h"
#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/KT1/Core/HudMarks/MarkHeight.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Core/HudEconomy/Panel.h"
#include "Game/KT1/Core/HudPanels/Reclaim.h"
#include "Game/KT1/Core/HudSelect/UnitLabels.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/Host/ScreenTexts.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Host/UiLooks.h"
#include "Game/KT1/UI/ZoomFar.h"
#include "lib/lua/include/LuaInclude.h"
#include "Game/KT1/Core/HudKit/Amount.h"

#include <algorithm>
#include <map>
#include <string>
#include <cmath>
#include <numbers>

namespace KT1 {
namespace {

namespace C = Core::HudPanels;
namespace UL = Core::HudSelect::Labels;
namespace M = HudMatch;
namespace S = HudScene;
namespace U = HudUnits;

constexpr char NAME[] = "HudOverlays";
constexpr float PING_LIFE = 6.0f;         // UI-SPEC 11.2 starting value, PLACEHOLDER
constexpr float GLIDE = 0.3f;             // DESIGN: seconds
constexpr float LOOK = 0.1f;              // DESIGN: seconds between two looks through all units for the ones with a label

class HudOverlays final: public HudKit::Panel {
public:
	HudOverlays(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_overlays.lua")) {}

protected:
	void Attach() override {
		SetEconomy(economy);
		OnClick("png-economy", [this] { SetEconomy(!economy); });
	}
	HudKit::Entry Doors() const override {
		return {-43, {   // DESIGN: the widget's layer
			{"action", "reclaimlabels", "toggle"},
			{"action", "relcolours", "relate"},
			{"action", "ecooverlay", "economy"},
			{"api", "hudOverlays.Economy", "geteconomy"}, {"api", "hudOverlays.Marker", "marker"},
			{"api", "hudOverlays.SetReclaim", "setreclaim"}, {"api", "hudOverlays.Reclaim", "reclaim"}, {"api", "hudOverlays.Labels", "labels"},
			{"api", "hudOverlays.ReclaimShown", "shown", {"hudOverlays.queueKey"}},   // the key stands in, for checks (UI-150-D)
			{"api", "hudOverlays.SetRelation", "setrelation"}, {"api", "hudOverlays.Relation", "relation"},
			{"api", "hudOverlays.AddPing", "add"}, {"api", "hudOverlays.Arrows", "arrows"}, {"api", "hudOverlays.Pings", "pings"},
			{"callin", "MapDrawCmd", "mark"},
			{"callin", "DrawScreen", "screen", {"hudOverlays.queueKey"}},
			{"callin", "MousePress", "press"},
		}};
	}
	void Update(float) override {}
	int Event(const std::string& name) override {
		const auto view = std::pair{M::MyTeam(), M::Spectating() && M::FullView()};
		const auto player = std::pair{M::MyPlayer(), M::OwnTeam()};
		const bool live = !M::Spectating() && !M::Replay() && M::Plays(player.first);
		if (view != pingView || player != pingPlayer) {
			arrows.clear();   // A new projection must precede another click.
			// UI17: a temporary ping's arrow lives with its ring. A controlled
			// allied focus switch may keep it, never a marker or a local alert.
			const int from = pingView.first, to = view.first, owner = player.second;
			if (live && pingLive && player == pingPlayer && owner >= 0 &&
			    M::MayFocus(from) && M::MayFocus(to) && Mutual(owner, from) && Mutual(owner, to)) {
				const float now = HudKit::Now();
				std::erase_if(pings, [&](const C::EdgePing& p) {
					return !Ordinary(p) || !Mutual(from, p.team) || LostAlly(p) || now - p.at >= C::PingShown(p.kind);
				});
			} else {
				pings.clear();
			}
			pingView = view;
			pingPlayer = player;
		}
		pingLive = live;
		if (name == "screen" || name == "press" || name == "arrows" || name == "pings") {
			std::erase_if(pings, LostAlly);
			std::erase_if(arrows, [](const Arrow& a) { return LostAlly(a.ping); });
		}
		if (name == "screen") {
			if (!begun) {                        // 20-093: on from the start when the option says so
				begun = true;
				if (ProfileIs("relstart", true)) Relate(true);
			}
			Screen();
		}
		else if (name == "toggle") reclaim = !reclaim;
		else if (name == "economy") SetEconomy(!economy);
		else if (name == "marker") Marker();
		else if (name == "setreclaim") reclaim = ArgBool(0);
		else if (name == "relate") Relate(!relation);
		else if (name == "setrelation") Relate(ArgBool(0));
		else if (name == "add" || name == "mark") Add(name == "mark");
		else return Reply(name);
		return 0;
	}

private:
	struct Arrow { float x = 0, y = 0; C::EdgePing ping; };
	static bool Ordinary(const C::EdgePing& p) {
		return p.team >= 0 && p.marker < 0 && (p.kind == "alert" || p.kind == "move" || p.kind == "attack");
	}
	static bool Mutual(int a, int b) {
		return a == b || (M::Allied(a, b) && M::Allied(b, a));
	}
	static bool LostAlly(const C::EdgePing& p) {
		if (p.team < 0) return false;   // map marks and local alerts
		const int me = M::MyTeam();
		// The alliance of the playing army can change while an ally stays in focus.
		if (Ordinary(p)) {
			const int owner = M::OwnTeam();
			if (owner < 0 || me < 0 || (owner != me && (!Mutual(owner, me) || !Mutual(owner, p.team)))) return true;
		}
		return !C::ReceivesPing(M::Spectating() && !M::Plays(M::MyPlayer()), M::Replay(), me == p.team, M::Allied(me, p.team), M::Allied(p.team, me), false, M::FullView());
	}

	int Reply(const std::string& name) {
		if (name == "labels") lua_pushnumber(L, hidden ? 0.0f : static_cast<float>(drawn));
		else if (name == "reclaim") lua_pushboolean(L, reclaim);
		else if (name == "geteconomy") lua_pushboolean(L, economy);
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
		const int team = mapMark ? -1 : static_cast<int>(ArgNumber(TEXT - skip + 1, -1));
		if (team >= 0 && !M::Army(team)) return;
		const std::string kind = mapMark || ArgNil(TEXT - skip + 2) ? std::string() : ArgString(TEXT - skip + 2);   // UI17: a ping's kind
		C::AddEdgePing(pings, {ArgNumber(X - skip), ArgNumber(Y - skip), ArgNumber(Z - skip), HudKit::Now(), text == nullptr ? std::string() : *text, team, -1, kind});
	}
	void Marker() {
		enum { OP, TEAM, ID, X, Z, TITLE };
		const int team = static_cast<int>(ArgNumber(TEAM, -1)), id = static_cast<int>(ArgNumber(ID, -1));
		if (team < 0 || id < 0 || !M::Army(team)) return;
		const float x = ArgNumber(X), z = ArgNumber(Z);
		C::EdgePing marker{x, Core::HudMarks::MarkHeight(U::Height(x, z)), z, HudKit::Now(), ArgString(TITLE), team, id, "marker"};
		if (LostAlly(marker)) return;
		std::erase_if(arrows, [&](const Arrow& a) { return a.ping.team == team && a.ping.marker == id; });
		C::ChangeEdgeMarker(pings, ArgString(OP), std::move(marker));
	}
	bool Shown() const {
		const auto keys = U::Keys();
		const bool shift = ArgNil(0) ? keys.shift : ArgBool(0);
		return !hidden && C::ReclaimRequested(reclaim, shift, keys.ctrl, U::ActiveId() == Input::RECLAIM);   // UI16: at every zoom, as the original
	}

	// ---- relation colours ----
	void Relate(bool on) {
		if (M::Replay()) return;
		if (relation == on) return;
		relation = on;
		Call("WG.hudAccess.SetRelationMode", {on});
	}

	// ---- drawing ----
	void Screen() {
		drawn = 0;
		const bool near = !HudZoom::OverlaysHidden(ProfileNumber("overlayzoom", 0.0f));   // the edge arrows stay at every zoom
		const bool bars = near && !ProfileIs("bars", false);
		ScreenTexts::nameTops.clear();
		FindLabelled();
		Upgrades(bars);
		if (hidden) return;
		if (bars) Names();
		if (economy && near) Economy();
		if (near) Labels();
		Arrows();
	}
	void Labels() {
		if (!Shown()) return;
		constexpr float LIFT = 10.0f;   // PLACEHOLDER: height above the feature
		const auto view = HudKit::ViewSize();
		const auto list = S::WrecksInView();
		// UI16: pieces merge in the world at their weighted centre, within a share of the camera distance, and only while the
		// camera is at or past the batching distance (reclaimdist, map units), so close in every wreck keeps its own label
		std::vector<C::ReclaimLabel> pieces;
		pieces.reserve(list.size());
		for (const auto& w: list) pieces.push_back({w.at.x, w.at.z, w.metal});
		const float batch = ProfileNumber("reclaimdist", C::RECLAIM_BATCH_ZOOM) * Core::Input::ELMOS_A_UNIT;
		C::BatchReclaim(pieces, C::ReclaimReach(HudZoom::Distance().value_or(0.0f), batch, ProfileNumber("reclaimmerge", 14.0f) > 0.0f));
		std::vector<C::ReclaimLabel> labels;
		labels.reserve(pieces.size());
		for (const auto& p: pieces) {
			const auto at = S::OnScreen({p.x, U::Height(p.x, p.y) + LIFT, p.y});
			// The lifted label can fall outside the view even when the feature's centre is visible.
			if (C::ReclaimAnchorVisible(at.x, at.y, at.z, view.width, view.height)) labels.push_back({at.x, at.y, p.metal, p.largest});
		}
		const float scale = Scale(), option = ProfileNumber("reclaimscale", C::RECLAIM_SCALE_DEFAULT);
		const auto size = ProfileString("textsize");
		for (auto h = labels.rbegin(); h != labels.rend(); ++h) {   // larger drawn last, on top
			const auto text = Core::HudKit::AmountText(h->metal);
			const float mass = Core::Eco().MassOut(h->metal);
			const float px = C::TextPx(C::ReclaimFont(mass, option), scale, size);
			const auto c = C::ReclaimColour(mass, Core::Eco().MassOut(h->largest));
			const float left = h->x + C::RECLAIM_LEFT * scale, middle = h->y - C::RECLAIM_DOWN * scale, side = C::RECLAIM_ICON * scale;
			HudDraw::Image("LuaUI/skin/img/reclaim_material.png", {left, middle - side * 0.5f, left + side, middle + side * 0.5f});
			HudDraw::Text(text, h->x + C::RECLAIM_TEXT * scale + HudDraw::TextWidth(text) * px * 0.5f, middle, px,
				{c[0], c[1], c[2], c[3]}, HudDraw::Align::Middle);
		}
		drawn = labels.size();
		HudDraw::End();
	}
	static bool Commander(int u) {
		const auto* d = U::Find(U::Seen(u).def);
		return d != nullptr && d->CommandUnit();
	}
	template<class IsCommander, class Named>
	static std::vector<int> Labelled(const IsCommander& commander, const Named& named, bool names) {
		std::vector<int> out;
		for (const auto& army: M::Armies()) {
			if (army.gaia) continue;
			for (const int u: U::OfTeam(army.team))
				if (commander(u) || (names && named(u))) out.push_back(u);
		}
		return out;
	}
	// The commanders and the units with a given name, all armies in team order. Every reader checks its units again, so a
	// list some frames old only delays a label that is new.
	void FindLabelled() {
		const float now = HudKit::Now();
		const std::pair key{pingView, ProfileIs("unitnames", true)};
		if (lookedAt >= 0.0f && now >= lookedAt && now - lookedAt < LOOK && key == lookedFor) return;
		lookedAt = now;
		lookedFor = key;
		const auto looks = UiLooks::Now();
		labelled = looks == UiLooks::PLAIN ? Labelled(Commander, [](int u) { return !U::GivenName(u).empty(); }, key.second)
			: Labelled(U::SeenAsCommander, U::HasGivenName, key.second);
		if (looks == UiLooks::CHECK)
			UiLooks::Compared("name labels", labelled == Labelled(Commander, [](int u) { return !U::GivenName(u).empty(); }, key.second));
	}
	void Names() {
		const bool players = !ProfileIs("playernames", false), given = ProfileIs("unitnames", true);   // the options' defaults: on, off
		if (!players && !given) return;
		const bool attached = !ProfileIs("lifebars_attached", false);
		const float scale = Scale(), size = ProfileNumber("unitnamesize", UL::NAME) * scale;
		const float tall = UL::NameSize(scale, HudKit::DpRatio());   // playtest 1291 item 13: fixed pixels were unreadable at 5120x2880
		const auto chosen = ProfileString("unitnamecolor");
		const HudDraw::Rgba colour = chosen == "white" ? HudDraw::Rgba{1.0f, 1.0f, 1.0f, 1.0f}
			: chosen == "yellow" ? HudDraw::Rgba{0.95f, 0.85f, 0.3f, 1.0f} : HudDraw::Rgba{0.15f, 0.75f, 0.2f, 1.0f};   // DESIGN (2026-12-11)
		constexpr float FULL = 255.0f;                                   // DESIGN: bytes
		for (const int u: labelled) {
			if (!U::LabelVisible(L, u, attached)) continue;
			const bool commander = players && Commander(u);
			const auto name = given ? U::GivenName(u) : std::string();
			if (!commander && name.empty()) continue;
			const auto army = M::Army(U::TeamOf(u));
			if (!army || army->gaia) continue;
			const auto unit = M::Unit(L, u);
			const auto at = S::OnScreen({unit.x, unit.y, unit.z});
			if (!unit.valid || at.z >= 1.0f) continue;
			const auto shown = commander ? Core::Front::PlayerName(ProfileChoice("playernames"), army->name,
				!M::Spectating() && !M::Allied(army->team, M::MyTeam()), army->team + 1) : std::nullopt;
			if (shown) {
				const float y = UL::ClearOf(ScreenTexts::times, at.x, at.y + UL::NameCentre(scale, tall), HudDraw::TextWidth(*shown) * tall, tall);
				HudDraw::Text(*shown, at.x, y, tall,
					{static_cast<float>(army->rgb[0]) / FULL, static_cast<float>(army->rgb[1]) / FULL, static_cast<float>(army->rgb[2]) / FULL, 1.0f}, HudDraw::Align::Middle);   // DESIGN: red, green, blue
				ScreenTexts::nameTops[u] = y + tall * 0.5f - at.y;
			}
			if (!name.empty() && !(shown && name == army->name)) HudDraw::Text(name, at.x, at.y - UL::UNDER * scale, size, colour, HudDraw::Align::Middle);
		}
		HudDraw::End();
	}
	void Upgrades(bool bars) {
		if (M::Spectating()) {
			upgrading.clear();
			return;
		}
		constexpr float HALF = 40.0f, FROM = 52.0f, TO = 58.0f, TEXT = 11.0f;   // DESIGN (2026-12-11): interface pixels over the unit
		const bool attached = !ProfileIs("lifebars_attached", false);
		for (const int u: labelled) {
			const int team = U::TeamOf(u), me = M::MyTeam();
			if (team < 0 || team == me || !M::Allied(me, team) || !Commander(u)) continue;   // 15-006
			const auto army = [team] { return M::Army(team).value_or(HudArmy{}); };
			const bool now = U::Rule(u, "cmd_upgrading") == 1.0f;
			const auto name = Core::HudOrders::UpgradeName(U::TextParam(u, "cmd_upgrade_name"), HudData::Plain);
			const auto was = upgrading.find(u);
			if (now && (was == upgrading.end() || was->second != name)) {
				upgrading[u] = name;
				Notice(u, army().name + " started an upgrade: " + name);
			} else if (!now && was != upgrading.end()) {
				Notice(u, army().name + (U::Rule(u, "cmd_upgrade_done") == 1.0f ? " completed an upgrade: " : " cancelled an upgrade: ") + was->second);
				upgrading.erase(was);
			}
			if (!now || hidden || !bars || !U::LabelVisible(L, u, attached)) continue;
			const auto unit = M::Unit(L, u);
			const auto at = S::OnScreen({unit.x, unit.y, unit.z});
			if (!unit.valid || at.z >= 1.0f) continue;
			const float s = Scale(), done = std::clamp(U::Rule(u, "cmd_upgrade_progress").value_or(0.0f), 0.0f, 1.0f);
			HudDraw::Rect({0.0f, 0.0f, 0.0f, 0.65f}, {at.x - HALF * s, at.y + FROM * s, at.x + HALF * s, at.y + TO * s});          // DESIGN (2026-12-11)
			HudDraw::Rect({0.95f, 0.75f, 0.2f, 0.95f}, {at.x - HALF * s, at.y + FROM * s, at.x + (2.0f * done - 1.0f) * HALF * s, at.y + TO * s});   // DESIGN (2026-12-11)
			HudDraw::Text(name, at.x, at.y + (TO + TEXT) * s, TEXT * s, {1.0f, 1.0f, 1.0f, 1.0f}, HudDraw::Align::Middle);
		}
		HudDraw::End();
	}
	void Notice(int unit, const std::string& text) {
		Call("WG.hudAlerts.Raise", {std::string("ally_upgrade_") + std::to_string(unit), std::string("commander"), text, std::string()});
	}
	void SetEconomy(bool on) {
		economy = on;
		if (auto* e = HudKit::El("png-economy")) {
			if (on) e->SetProperty("background-color", "#364f61");
			else e->RemoveProperty("background-color");
		}
	}
	void Economy() {
		constexpr float TEXT = 9.0f, LINE = 12.0f, PAD = 4.0f;   // DESIGN: two aligned resource rows
		const HudDraw::Rgba gain{0.56f, 0.94f, 0.69f, 1.0f}, loss{1.0f, 0.59f, 0.51f, 1.0f}, idle{0.71f, 0.76f, 0.79f, 1.0f};
		const float s = Scale(), font = C::TextPx(TEXT, s, ProfileString("textsize"));
		const float pitch = std::max(LINE * s, font + 2.0f * s);
		const auto view = HudKit::ViewSize();
		for (const int u: U::OfTeam(M::MyTeam())) {
			if (!U::LabelVisible(L, u, false) || U::AsIcon(u)) continue;
			const auto flows = U::Resources(L, u);
			if (!flows) continue;
			const auto energy = Core::HudEconomy::OverlayRate(flows->energyMade - flows->energyUsed);
			const auto metal = Core::HudEconomy::OverlayRate(flows->metalMade - flows->metalUsed);
			if (energy == "0" && metal == "0") continue;
			const auto unit = M::Unit(L, u);
			if (!unit.valid) continue;
			const auto at = S::OnScreen({unit.x, unit.y, unit.z});
			if (at.z >= 1.0f || at.x < 0 || at.x > view.width || at.y < 0 || at.y > view.height) continue;
			const float half = PAD * s + 0.5f * font * std::max(HudDraw::TextWidth(metal), HudDraw::TextWidth(energy));
			if (view.width < half * 2 || view.height < pitch * 2) continue;
			const float x = std::clamp(at.x, half, view.width - half), y = std::clamp(at.y, pitch, view.height - pitch);
			HudDraw::Rect({0.05f, 0.08f, 0.11f, 0.82f}, {x - half, y - pitch, x + half, y + pitch});
			// Match the material and power accents on the main economy panel.
			HudDraw::Rect({0.50f, 0.72f, 0.97f, 1.0f}, {x - half, y, x - half + 2 * s, y + pitch});
			HudDraw::Rect({0.98f, 0.68f, 0.26f, 1.0f}, {x - half, y - pitch, x - half + 2 * s, y});
			const auto line = [&](const std::string& text, float centre) {
				HudDraw::Text(text, x, centre, font, text == "0" ? idle : text.front() == '-' ? loss : gain, HudDraw::Align::Middle);
			};
			line(metal, y + pitch * 0.5f);
			line(energy, y - pitch * 0.5f);
		}
		HudDraw::End();
	}
	void Arrows() {
		arrows.clear();
		if (pings.empty()) return;
		constexpr float MARGIN = 28.0f, TIP = 16.0f, DEGREES = 180.0f / std::numbers::pi_v<float>;   // PLACEHOLDER
		constexpr float LOW = 0.6f, SWING = 0.4f, RATE = 4.0f;   // PLACEHOLDER: the pulse
		const auto view = HudKit::ViewSize();
		const float now = HudKit::Now();
		std::erase_if(pings, [&](const auto& p) { return now - p.at > (p.kind.empty() || p.marker >= 0 ? PING_LIFE : C::PingShown(p.kind)); });
		std::vector<C::EdgePanel> panels;
		const float scale = Scale();
		for (auto p = pings.begin(); p != pings.end(); ++p) {
			const auto at = S::OnScreen({p->x, p->y, p->z});
			if (at.z <= 1.0f && at.x >= 0.0f && at.y >= 0.0f && at.x <= view.width && at.y <= view.height) continue;
			if (arrows.empty()) {
				for (const auto* id: {"session", "pingbar", "score", "sc-line", "chat-chip", "quick", "vis-drawer", "relpanel", "clockbar", "minimap",
						"eco", "orders", "build", "ucard", "info", "selstrip", "groups", "alerts", "chatfeed"}) {
					if (const auto r = HudKit::PanelRect(id)) panels.push_back({r->x, r->y, r->width, r->height});
				}
			}
			const auto projected = C::AtEdge(at.x, at.y, at.z > 1.0f, view.width, view.height, MARGIN * scale);
			const auto edge = C::ClearPanels(projected, view.width, view.height, MARGIN * scale, panels);
			const float pulse = ProfileIs("reducemotion", true) ? 1.0f : LOW + SWING * std::fabs(std::sin((now - p->at) * RATE));
			const float s = TIP * scale;
			const auto hue = p->kind.empty() ? std::array<float, 3>{0.98f, 0.8f, 0.25f} : C::PingColour(p->kind);   // UI17 (PNG-010): by kind; PLACEHOLDER: an alert's
			S::Sprite("LuaUI/skin/img/ping_edge.png", {hue[0], hue[1], hue[2], pulse}, edge.x, edge.y, s, edge.angle * DEGREES);   // the picture points right
			arrows.push_back({edge.x, edge.y, *p});
		}
		// Paint the newest indicator last. Keep Press and the Lua arrow list newest first.
		std::reverse(arrows.begin(), arrows.end());
		HudDraw::End();
	}
	bool Press() {                        // an indicator: the view moves to its ping, keeping zoom and heading
		enum { X, Y, BUTTON };            // DESIGN: argument places
		const float radius = 20.0f * Scale();     // DESIGN: the triangle and its hit zone scale together
		if (hidden || ArgNumber(BUTTON) != 1.0f) return false;
		for (const auto& a: arrows) {
			if (std::fabs(a.x - ArgNumber(X)) >= radius || std::fabs(a.y - ArgNumber(Y)) >= radius) continue;
			Call("Spring.SetCameraTarget", {a.ping.x, a.ping.y, a.ping.z, ProfileIs("reducemotion", true) ? 0.0f : GLIDE});
			return true;
		}
		return false;
	}

	bool reclaim = false, relation = false, begun = false, economy = false;
	std::map<int, std::string> upgrading;   // ally commander -> the upgrade it was last seen running
	size_t drawn = 0;
	std::vector<C::EdgePing> pings;
	std::pair<int, bool> pingView{-1, false};
	std::pair<int, int> pingPlayer{-1, -1};
	bool pingLive = false;
	std::vector<Arrow> arrows;            // drawn this frame
	std::vector<int> labelled;            // FindLabelled's units, when and for which view and option they were found
	float lookedAt = -1.0f;
	std::pair<std::pair<int, bool>, bool> lookedFor;
};

} // namespace

KT1_REGISTER_SYSTEM(HudOverlays, 8097, HudOverlays)

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06: the connection overlay (code/LuaUI/Widgets/hud_connection.lua).

#include "Game/KT1/Core/HudPanels/CameraShare.h"
#include "Game/KT1/Core/HudPanels/Pings.h"
#include "Game/KT1/Core/HudSession/Pause.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>

namespace KT1 {
namespace {

namespace C = Core::HudPanels;
namespace S = Core::HudSession;
constexpr char NAME[] = "HudConnection";
constexpr float REFRESH = 0.5f;       // DESIGN: seconds, as the Lua
constexpr float SHARE_EVERY = 0.2f;   // DESIGN: seconds between two mouse positions sent to observers (24-081)

class HudConnection final: public HudKit::Panel {
public:
	HudConnection(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_connection.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-36, {   // DESIGN: the widget's layer
			{"callin", "AddConsoleLine", "console"},
			{"callin", "KeyPress", "key", {"textFocus"}},
			{"api", "hudConnection.Refresh", "refresh"},
			{"api", "hudConnection.Shown", "shown"},
			{"action", "connection", "askkey"},   // port 18-040: the disconnect screen on its own key
			{"api", "hudConnection.Feed", "feed"},
			{"callin", "RecvLuaMsg", "message"},
			{"callin", "DrawWorld", "cursors"},
			{"callin", "DrawScreen", "camscreen"},
			{"callin", "DrawInMiniMap", "cammap"},
			{"callin", "MousePress", "campress"},
		}};
	}
	void Taken() override {
		lastRml.reset();
		S::ConnectionAsk::open = false;
		Refresh();
	}
	void Update(float dt) override {
		Share(dt);
		ShareCamera(dt);
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		Refresh();
	}
	int Event(const std::string& name) override {
		if (name == "key") {
			constexpr int ESCAPE = 27, ENTER = 13;
			const int key = static_cast<int>(ArgNumber(1));
			const bool close = S::ConnectionAsk::open && !ArgBool(0) && (key == ESCAPE || key == ENTER);
			if (close) {
				S::ConnectionAsk::open = false;
				Refresh();
			}
			lua_pushboolean(L, close);
			return 1;
		}
		if (name == "message") return Heard(ArgString(0), static_cast<int>(ArgNumber(1)));
		if (name == "cursors") {
			Cursors();
			return 0;
		}
		if (name == "camscreen") {
			CamScreen();
			return 0;
		}
		if (name == "cammap") {
			CamMap();
			return 0;
		}
		if (name == "campress") {
			lua_pushboolean(L, CamPress());
			return 1;
		}
		if (name == "feed") {            // the test feed: name, ping, active, dead, ...; no argument ends it
			feed.reset();
			connection.Clear();
			if (!ArgNil(0)) feed.emplace();
			constexpr int FIELDS = 4;   // DESIGN: argument place or text format
			for (int i = 0; !ArgNil(i); i += FIELDS)
				feed->push_back({i / FIELDS + 1, ArgString(i), ArgNumber(i + 1), ArgBool(i + 2), ArgBool(i + 3)});   // DESIGN: argument place or text format
		} else if (name == "console") {
			const auto line = ArgString(0);
			if (connection.ConfirmVote(line, clients)) Refresh();
			if (desync.empty() && !S::DesyncWho(line).empty() && !ProfileIs("hideDesyncWarnings", true)) {
				desync = line;
				Refresh();
			}
		} else if (name == "askkey") {
			if (!feed && (HudMatch::Replay() || HudMatch::Players().size() <= 1)) return 0;
			S::ConnectionAsk::open = !S::ConnectionAsk::open;
			Refresh();
		} else if (name == "refresh") {
			Refresh();
		} else if (name == "shown") {
			lua_pushboolean(L, shown);
			return 1;
		}
		return 0;
	}

private:
	struct CamArrow { float x = 0, y = 0; C::CamView view; };

	// a player's mouse on the ground, to observers alone, a few times a second while it moves; profile shareMouse = false: not sent
	void Share(float dt) {
		sinceShare += dt;
		if (sinceShare < SHARE_EVERY) return;
		sinceShare = 0.0f;
		if (HudMatch::Spectating() || HudMatch::Replay() || ProfileIs("shareMouse", false)) return;
		const auto mouse = Input::Mouse();
		const auto at = Input::GroundAt(mouse.x, mouse.y);
		const auto map = Input::MapSize();
		if (!at || !C::InsideMap(at->x, at->z, map.x, map.z)) {
			sent.clear();
			return;
		}
		char text[48];                    // DESIGN: the message's length
		std::snprintf(text, sizeof(text), "kt1cur:%d:%d", static_cast<int>(at->x), static_cast<int>(at->z));
		const float now = HudKit::Now();
		if (sent == text && !C::Due(now, cursorSentAt, false)) return;
		sent = text;
		cursorSentAt = now;
		Call("Spring.SendLuaUIMsg", {sent, std::string("spectators")});
	}
	// a player's camera focus and distance, to observers alone, often while it moves and as a heartbeat standing still; profile shareCamera = false: not sent, never in a replay
	void ShareCamera(float) {
		if (HudMatch::Spectating() || HudMatch::Replay() || ProfileIs("shareCamera", false)) return;
		const auto cam = HudMatch::CameraState();
		const auto field = [&](const char* key) {
			const auto found = cam.state.find(key);
			return found == cam.state.end() ? 0 : static_cast<int>(found->second);
		};
		const int px = field("px"), pz = field("pz"), dist = field("dist");   // DESIGN: whole elmos, as the mouse share
		const bool changed = !camSent || px != lastCamX || pz != lastCamZ || dist != lastCamDist;
		const float now = HudKit::Now();
		if (camSent && !C::Due(now, lastCamAt, changed)) return;
		const std::string text = C::FormatCam(static_cast<float>(px), static_cast<float>(pz), static_cast<float>(dist));
		Call("Spring.SendLuaUIMsg", {text, std::string("spectators")});
		lastCamAt = now;
		lastCamX = px;
		lastCamZ = pz;
		lastCamDist = dist;
		camSent = true;
	}
	bool CamShown() const {
		return HudMatch::Spectating() && !HudMatch::Replay() && !ProfileIs("showCameras", false);
	}
	bool CursorShown() const {
		return HudMatch::Spectating() && !HudMatch::Replay() && ProfileIs("showCursors", true);
	}
	static bool CanFollow(const HudPlayer& who) {
		return who.active && !who.spectator && who.id != HudMatch::MyPlayer()
			&& C::CanFollow(HudMatch::Spectating(), HudMatch::Replay(), HudMatch::FullView(), HudMatch::MyTeam(), who.team);
	}
	static bool CanFollow(int player) {
		const auto who = HudMatch::Player(player);
		return who && CanFollow(*who);
	}
	static std::optional<HudDraw::Rgba> CamColour(int player, float alpha) {
		constexpr float FULL = 255.0f;   // DESIGN: bytes
		const auto who = HudMatch::Player(player);
		if (!who || !CanFollow(*who)) return std::nullopt;
		const auto army = HudMatch::Army(who->team);
		if (!army) return std::nullopt;
		return HudDraw::Rgba{static_cast<float>(army->rgb[0]) / FULL, static_cast<float>(army->rgb[1]) / FULL, static_cast<float>(army->rgb[2]) / FULL, alpha};
	}
	int Heard(const std::string& message, int player) {
		if (message.starts_with("kt1cam:")) {
			auto view = C::ParseCam(message, player);
			if (!view) return 0;
			if (CanFollow(player)) {
				const auto found = cameras.find(player);
				if (found != cameras.end()) {   // keep the drawn focus gliding from where it is
					view->cx = found->second.cx;
					view->cz = found->second.cz;
				}
				view->at = HudKit::Now();
				cameras[player] = *view;
			}
			lua_pushboolean(L, true);
			return 1;
		}
		if (!message.starts_with("kt1cur:")) return 0;
		if (CursorShown() && CanFollow(player)) {
			const auto map = Input::MapSize();
			if (auto view = C::ParseCursor(message, player, map.x, map.z, HudKit::Now())) {
				const auto old = cursors.find(player);
				if (old != cursors.end() && C::Live(old->second, view->at)) {
					view->cx = old->second.cx;
					view->cz = old->second.cz;
				}
				cursors[player] = *view;
			}
		}
		lua_pushboolean(L, true);
		return 1;
	}
	void Cursors() {
		if (!HudMatch::Spectating() || HudMatch::Replay()) {
			cursors.clear();
			cameras.clear();
			return;
		}
		if (cursors.empty() && cameras.empty()) return;
		constexpr float ALPHA = 0.9f, RADIUS = 20.0f, WIDTH = 2.0f;   // DESIGN: the ring
		constexpr float CAM_RADIUS = 35.0f;                                          // DESIGN: elmos, the camera ring
		constexpr int PARTS = 12;                                                    // DESIGN
		const float now = HudKit::Now();
		const bool showCameras = CamShown();
		HudScene::DepthTest(false);
		if (!CursorShown()) cursors.clear();
		std::erase_if(cursors, [&](const auto& entry) { return !C::Live(entry.second, now) || !CanFollow(entry.first); });
		for (auto& [id, cursor]: cursors) {
			const auto colour = CamColour(id, ALPHA);
			if (!colour) continue;
			C::StepToward(cursor);
			HudScene::GroundCircle(*colour, WIDTH, {cursor.cx, 0.0f, cursor.cz}, RADIUS, PARTS);
		}
		if (showCameras) {
			std::erase_if(cameras, [&](const auto& entry) { return !C::Live(now, entry.second.at); });
			for (auto& [id, cam]: cameras) {
				const auto colour = CamColour(id, ALPHA);
				if (!colour) continue;
				C::StepToward(cam);
				HudScene::GroundCircle(*colour, WIDTH, {cam.cx, 0.0f, cam.cz}, CAM_RADIUS, PARTS);
			}
		}
		HudScene::End();
		HudScene::DepthTest(true);
	}
	void CamScreen() {
		arrows.clear();
		if (!cursors.empty() && CursorShown()) {
			const auto view = HudKit::ViewSize();
			for (const auto& [id, cursor]: cursors) {
				const auto who = HudMatch::Player(id);
				const auto colour = CamColour(id, 1.0f);
				if (!who || !colour || !C::Live(cursor, HudKit::Now())) continue;
				const auto at = HudScene::OnScreen({cursor.cx, HudUnits::Height(cursor.cx, cursor.cz), cursor.cz});
				if (!C::Outside(at.x, at.y, at.z, view.width, view.height))
					HudDraw::Text(who->name, at.x, at.y - C::CAM_LABEL_LIFT * Scale(), C::CAM_LABEL_FONT * Scale(), *colour, HudDraw::Align::Centre);
			}
		}
		if (!CamShown() || cameras.empty()) return;
		constexpr float BACK = -0.7f, SIDE = 0.6f, DEGREES = 180.0f / std::numbers::pi_v<float>;   // DESIGN: the arrowhead, as HudOverlays
		const float now = HudKit::Now();
		std::erase_if(cameras, [&](const auto& entry) { return !C::Live(now, entry.second.at); });
		const auto view = HudKit::ViewSize();
		for (const auto& [id, cam]: cameras) {
			const auto colour = CamColour(id, 1.0f);
			const auto who = HudMatch::Player(id);
			if (!colour || !who) continue;
			const auto at = HudScene::OnScreen({cam.cx, HudUnits::Height(cam.cx, cam.cz), cam.cz});
			if (!C::Outside(at.x, at.y, at.z, view.width, view.height)) {
				HudDraw::Text(who->name, at.x, at.y + C::CAM_LABEL_LIFT * Scale(), C::CAM_LABEL_FONT * Scale(), *colour, HudDraw::Align::Centre);
				continue;
			}
			const auto edge = C::AtEdge(at.x, at.y, at.z > 1.0f, view.width, view.height, C::CAM_EDGE_MARGIN * Scale());
			const float tip = C::CAM_ARROW_TIP * Scale();
			HudScene::Triangle(*colour, edge.x, edge.y, edge.angle * DEGREES, {{tip, 0.0f, 0.0f}, {tip * BACK, tip * SIDE, 0.0f}, {tip * BACK, -tip * SIDE, 0.0f}});
			arrows.push_back({edge.x, edge.y, cam});
		}
		HudDraw::End();
	}
	void CamMap() {
		if (!CamShown() || cameras.empty()) return;
		const float now = HudKit::Now();
		std::erase_if(cameras, [&](const auto& entry) { return !C::Live(now, entry.second.at); });
		constexpr int PARTS = 12;   // DESIGN
		for (const auto& [id, cam]: cameras) {
			const auto colour = CamColour(id, 1.0f);
			if (!colour) continue;
			HudScene::MapRing(*colour, cam.cx, cam.cz, C::CAM_MAP_RING, PARTS);
		}
	}
	bool CamPress() {
		enum { X, Y, BUTTON };   // DESIGN: argument places
		if (ArgNumber(BUTTON) != 1.0f || !CamShown()) return false;
		const float reach = C::CAM_CLICK_REACH * Scale();
		for (const auto& a: arrows) {
			if (!CanFollow(a.view.player) || !C::Live(a.view, HudKit::Now())) continue;
			if (std::hypot(a.x - ArgNumber(X), a.y - ArgNumber(Y)) > reach) continue;
			Call("Spring.SetCameraTarget", {a.view.x, HudUnits::Height(a.view.x, a.view.z), a.view.z, ProfileIs("reducemotion", true) ? 0.0f : C::CAM_GLIDE});
			return true;
		}
		return false;
	}

	std::vector<S::Client> Clients() const {
		if (feed) return *feed;
		std::vector<S::Client> out;
		if (HudMatch::Replay()) return out;
		const auto players = HudMatch::Players();
		if (players.size() <= 1) return out;
		for (const auto& p: players) {
			const auto army = HudMatch::Army(p.team);
			out.push_back({p.id, p.name, p.ping, p.active, army && army->dead, p.load,
				!HudMatch::Spectating(), p.spectator, p.id == HudMatch::MyPlayer(), p.missing});
		}
		return out;
	}

	void Refresh() {
		clients = Clients();
		const bool behind = !HudMatch::Paused() && HudMatch::ActualSpeed() < HudMatch::WantedSpeed() * S::SLOW_PACE;
		auto page = connection.Render(clients, HudKit::Now(), S::VoteDelay(HudMatch::ModOption), behind, HudMatch::Paused(),
			hostQuiet.Seconds(!feed && HudMatch::HostSilent(static_cast<int>(S::SILENT_S)), HudKit::Now()));
		if (!desync.empty()) page.rml += S::DesyncNotice(desync, ProfileIs("hideDesyncWarnings", true));
		const bool asked = S::ConnectionAsk::open;
		const bool want = page.lagging > 0 || !desync.empty() || asked;
		if (asked) page.rml += "<div class=\"cn-row\"><span class=\"ksmall\" id=\"cn-close\">Close</span></div>";
		canDrop = std::move(page.canDrop);
		if (want && !shown) LOG("[HUD] connection overlay opened: %d client(s) silent or slow", page.lagging);
		shown = want;
		HudKit::Class("connection", "hidden", !want);
		if (!want || (lastRml && *lastRml == page.rml)) return;
		lastRml = page.rml;
		auto* previous = HudKit::El("cn-clients");
		const float scroll = previous ? previous->GetScrollTop() : 0.0f;
		if (auto* e = HudKit::El("connection")) e->SetInnerRML(page.rml);
		if (auto* rows = HudKit::El("cn-clients")) rows->SetScrollTop(scroll);
		if (!desync.empty()) {
			OnClick("cn-desync-ignore", [this] {
				SetProfile("hideDesyncWarnings", !ProfileIs("hideDesyncWarnings", true));
				Call("WG.hud.SaveProfile");
				Refresh();
			});
			OnClick("cn-desync-close", [this] {
				desync.clear();
				Refresh();
			});
		}
		if (asked) OnClick("cn-close", [this] {
			S::ConnectionAsk::open = false;
			Refresh();
		});
		for (size_t i = 0; i < clients.size(); ++i) {
			OnClick("cn-drop-" + std::to_string(i + 1), [this, i] {
				if (i >= clients.size() || !canDrop[i] || feed || HudMatch::Paused() || HudMatch::Spectating()) return;
				const auto target = HudMatch::Player(clients[i].id);
				if (!target || (!target->missing && (!target->active || target->spectator)) || target->ping < S::VoteDelay(HudMatch::ModOption)) return;
				if (!connection.RequestVote(target->id, HudKit::Now())) return;
				Command("kt1eject " + std::to_string(target->id));
				LOG("[HUD] vote to drop %s", target->name.c_str());
				Refresh();
			});
		}
	}

	S::Connection connection;
	S::HostQuiet hostQuiet;
	std::optional<std::vector<S::Client>> feed;
	std::vector<S::Client> clients;
	std::vector<bool> canDrop;
	std::optional<std::string> lastRml;
	bool shown = false;
	float since = 0.0f, sinceShare = 0.0f;
	std::string sent;
	float cursorSentAt = 0.0f;
	std::map<int, C::CamView> cursors;
	std::map<int, C::CamView> cameras;
	std::vector<CamArrow> arrows;   // drawn this frame
	float lastCamAt = 0.0f;
	int lastCamX = 0, lastCamZ = 0, lastCamDist = 0;
	bool camSent = false;
	std::string desync;          // suppress further warnings while the notice is open
};

} // namespace

KT1_REGISTER_SYSTEM(HudConnection, 8051, HudConnection)

} // namespace KT1

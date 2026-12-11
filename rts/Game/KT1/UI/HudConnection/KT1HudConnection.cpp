/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06: the connection overlay (code/LuaUI/Widgets/hud_connection.lua).

#include "Game/KT1/Core/HudSession/Pause.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudScene.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

#include <cstdio>
#include <map>

namespace KT1 {
namespace {

namespace S = Core::HudSession;
constexpr char NAME[] = "HudConnection";
constexpr float REFRESH = 0.5f;       // DESIGN: seconds, as the Lua
constexpr float SHARE_EVERY = 0.2f;   // DESIGN: seconds between two mouse positions sent to observers (24-081)
constexpr float CURSOR_LIFE = 3.0f;   // DESIGN: seconds a still mouse stays drawn

class HudConnection final: public HudKit::Panel {
public:
	HudConnection(): Panel(PanelInfo(NAME, "LuaUI/Widgets/hud_connection.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		return {-36, {   // DESIGN: the widget's layer
			{"callin", "AddConsoleLine", "console"},
			{"api", "hudConnection.Refresh", "refresh"},
			{"api", "hudConnection.Shown", "shown"},
			{"api", "hudConnection.Feed", "feed"},
			{"callin", "RecvLuaMsg", "message"},
			{"callin", "DrawWorld", "cursors"},
		}};
	}
	void Taken() override {
		lastRml.reset();
		S::ConnectionAsk::open = false;
		Refresh();
	}
	void Update(float dt) override {
		Share(dt);
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		Refresh();
	}
	int Event(const std::string& name) override {
		if (name == "message") return Heard(ArgString(0), static_cast<int>(ArgNumber(1)));
		if (name == "cursors") {
			Cursors();
			return 0;
		}
		if (name == "feed") {            // the test feed: name, ping, active, dead, ...; no argument ends it
			feed.reset();
			connection.Clear();
			if (!ArgNil(0)) feed.emplace();
			constexpr int FIELDS = 4;   // DESIGN: argument place or text format
			for (int i = 0; !ArgNil(i); i += FIELDS)
				feed->push_back({i / FIELDS + 1, ArgString(i), ArgNumber(i + 1), ArgBool(i + 2), ArgBool(i + 3)});   // DESIGN: argument place or text format
		} else if (name == "console") {
			if (const auto who = S::DesyncWho(ArgString(0)); !who.empty() && !desyncSeen) {
				desync = who;
				desyncSeen = true;
				Refresh();
			}
		} else if (name == "refresh") {
			Refresh();
		} else if (name == "shown") {
			lua_pushboolean(L, shown);
			return 1;
		}
		return 0;
	}

private:
	struct Cursor { float x = 0, z = 0, at = 0; };

	// a player's mouse on the ground, to observers alone, a few times a second while it moves; profile shareMouse = false: not sent
	void Share(float dt) {
		sinceShare += dt;
		if (sinceShare < SHARE_EVERY) return;
		sinceShare = 0.0f;
		if (HudMatch::Spectating() || HudMatch::Replay() || ProfileIs("shareMouse", false)) return;
		const auto mouse = Input::Mouse();
		const auto at = Input::GroundAt(mouse.x, mouse.y);
		if (!at) return;
		char text[48];                    // DESIGN: the message's length
		std::snprintf(text, sizeof(text), "kt1cur:%d:%d", static_cast<int>(at->x), static_cast<int>(at->z));
		if (sent == text) return;
		sent = text;
		Call("Spring.SendLuaUIMsg", {sent, std::string("spectators")});
	}
	int Heard(const std::string& message, int player) {
		int x = 0, z = 0;
		if (std::sscanf(message.c_str(), "kt1cur:%d:%d", &x, &z) != 2) return 0;   // DESIGN: two coordinates
		if (HudMatch::Spectating()) cursors[player] = {static_cast<float>(x), static_cast<float>(z), HudKit::Now()};
		lua_pushboolean(L, true);
		return 1;
	}
	void Cursors() const {
		if (cursors.empty() || !HudMatch::Spectating()) return;
		constexpr float FULL = 255.0f, ALPHA = 0.9f, RADIUS = 20.0f, WIDTH = 2.0f;   // DESIGN: the ring
		constexpr int PARTS = 12;                                                    // DESIGN
		const float now = HudKit::Now();
		HudScene::DepthTest(false);
		for (const auto& [id, c]: cursors) {
			const auto player = HudMatch::Player(id);
			if (!player || player->spectator || now - c.at > CURSOR_LIFE) continue;
			const auto army = HudMatch::Army(player->team);
			if (!army) continue;
			HudScene::GroundCircle({army->rgb[0] / FULL, army->rgb[1] / FULL, army->rgb[2] / FULL, ALPHA}, WIDTH, {c.x, 0.0f, c.z}, RADIUS, PARTS);
		}
		HudScene::End();
		HudScene::DepthTest(true);
	}

	std::vector<S::Client> Clients() const {
		if (feed) return *feed;
		std::vector<S::Client> out;
		for (const auto& p: HudMatch::Players()) {
			if (p.id == HudMatch::MyPlayer() || p.spectator) continue;
			const auto army = HudMatch::Army(p.team);
			out.push_back({p.id, p.name, p.ping, p.active, army && army->dead, p.load});
		}
		return out;
	}

	void Refresh() {
		clients = Clients();
		const bool behind = !HudMatch::Paused() && HudMatch::ActualSpeed() < HudMatch::WantedSpeed() * S::SLOW_PACE;
		auto page = connection.Render(clients, HudKit::Now(), S::DropGrace(HudMatch::ModOption("drop_grace")), behind);
		if (!desync.empty()) page.rml += S::DesyncNotice(desync);
		const bool asked = S::ConnectionAsk::open;
		const bool want = page.lagging > 0 || !desync.empty() || asked;
		if (asked) page.rml += "<div class=\"cn-row\"><span class=\"ksmall\" id=\"cn-close\">Close</span></div>";
		canDrop = std::move(page.canDrop);
		if (want && !shown) LOG("[HUD] connection overlay opened: %d client(s) silent or slow", page.lagging);
		shown = want;
		HudKit::Class("connection", "hidden", !want);
		if (!want || (lastRml && *lastRml == page.rml)) return;
		lastRml = page.rml;
		if (auto* e = HudKit::El("connection")) e->SetInnerRML(page.rml);
		if (!desync.empty()) OnClick("cn-desync-close", [this] {
			desync.clear();
			Refresh();
		});
		if (asked) OnClick("cn-close", [this] {
			S::ConnectionAsk::open = false;
			Refresh();
		});
		for (size_t i = 0; i < clients.size(); ++i) {
			OnClick("cn-drop-" + std::to_string(i + 1), [this, i] {
				if (i >= clients.size() || !canDrop[i]) return;
				Command("kt1eject " + std::to_string(clients[i].id));
				LOG("[HUD] vote to drop %s", clients[i].name.c_str());
			});
		}
	}

	S::Connection connection;
	std::optional<std::vector<S::Client>> feed;
	std::vector<S::Client> clients;
	std::vector<bool> canDrop;
	std::optional<std::string> lastRml;
	bool shown = false;
	float since = 0.0f, sinceShare = 0.0f;
	std::string sent;
	std::map<int, Cursor> cursors;
	std::string desync;          // port 18-108: shown until closed, once a match
	bool desyncSeen = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudConnection, 8051, HudConnection)

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06: the connection overlay (code/LuaUI/Widgets/hud_connection.lua).

#include "Game/KT1/Core/HudSession/Pause.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/KT1Register.h"
#include "System/Log/ILog.h"

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace S = Core::HudSession;
constexpr char NAME[] = "HudConnection";
constexpr float REFRESH = 0.5f;       // DESIGN: seconds, as the Lua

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
		}};
	}
	void Taken() override {
		lastRml.reset();
		Refresh();
	}
	void Update(float dt) override {
		since += dt;
		if (since < REFRESH) return;
		since = 0.0f;
		Refresh();
	}
	int Event(const std::string& name) override {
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
	std::vector<S::Client> Clients() const {
		if (feed) return *feed;
		std::vector<S::Client> out;
		for (const auto& p: HudMatch::Players()) {
			if (p.id == HudMatch::MyPlayer() || p.spectator) continue;
			const auto army = HudMatch::Army(p.team);
			out.push_back({p.id, p.name, p.ping, p.active, army && army->dead});
		}
		return out;
	}

	void Refresh() {
		clients = Clients();
		auto page = connection.Render(clients, HudKit::Now(), S::DropGrace(HudMatch::ModOption("drop_grace")));
		if (!desync.empty()) page.rml += S::DesyncNotice(desync);
		const bool want = page.lagging > 0 || !desync.empty();
		canDrop = std::move(page.canDrop);
		if (want && !shown) LOG("[HUD] connection overlay opened: %d client(s) silent", page.lagging);
		shown = want;
		HudKit::Class("connection", "hidden", !want);
		if (!want || (lastRml && *lastRml == page.rml)) return;
		lastRml = page.rml;
		if (auto* e = HudKit::El("connection")) e->SetInnerRML(page.rml);
		if (!desync.empty()) OnClick("cn-desync-close", [this] {
			desync.clear();
			Refresh();
		});
		for (size_t i = 0; i < clients.size(); ++i) {
			OnClick("cn-drop-" + std::to_string(i + 1), [this, i] {
				if (i >= clients.size() || !canDrop[i]) return;
				Command("kickbynum " + std::to_string(clients[i].id));
				LOG("[HUD] drop requested for %s", clients[i].name.c_str());
			});
		}
	}

	S::Connection connection;
	std::optional<std::vector<S::Client>> feed;
	std::vector<S::Client> clients;
	std::vector<bool> canDrop;
	std::optional<std::string> lastRml;
	bool shown = false;
	std::string desync;          // port 18-108: shown until closed, once a match
	bool desyncSeen = false;
	float since = 0.0f;
};

} // namespace

KT1_REGISTER_SYSTEM(HudConnection, 8051, HudConnection)

} // namespace KT1

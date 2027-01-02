/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The lobby (code/LuaUI/frontend/screens/lobby.lua; UI-SPEC SCR-03): host or join by address, and the game room: players with
// their ready flags, chat, map and option votes, the host's start. The room keeps running behind the other screens.

#include "FrontScreens.h"

#include "Game/KT1/Core/HudHost/HudLook.h"

#include <set>
#include "LobbyNet.h"

#include "Game/GameVersion.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "System/Log/ILog.h"

namespace KT1::Front {
namespace {

namespace F = Core::Front;

constexpr const char* DEFAULT_NAME = "Owner";
constexpr const char* RANDOM = "Random";
constexpr float ERROR_TOAST = 4.0f, CONNECT_TOAST = 6.0f, HOST_TOAST = 40.0f;   // DESIGN: seconds
constexpr float START_TOAST = 30.0f;         // KT1 lint: allow frame-literal seconds the toast stays
constexpr int LINES = 40;                    // DESIGN: chat lines kept in the document

struct Choice {
	const char* key;
	const char* label;
	std::vector<Value> values;
};
const std::vector<Choice>& Choices() {
	static const std::vector<Choice> list = {
		{"m1_victory", "lobby.opt_victory", {Value("command"), Value("team_command"), Value("core"), Value("annihilation"), Value("sandbox")}},
		{"start_base", "lobby.opt_start_base", {Value(0), Value(1)}},
		{"arrival_full", "skirmish.opt.arrival_full.label", {Value(1), Value(0)}},
		{"unit_cap", "lobby.opt_unit_cap", {Value(125), Value(250), Value(375), Value(500), Value(625), Value(750), Value(875), Value(1000), Value(1250), Value(1500), Value(2000)}},   // DESIGN: the unit caps offered
		{"allow_observers", "lobby.opt_observing", {Value(0), Value(1)}},
		{"disconnect_delay", "skirmish.opt.disconnect_delay.label", {Value(90), Value(30), Value(10)}},
		{"random_map", "skirmish.opt.random_map.label", {Value(0), Value(2), Value(1)}}};
	return list;
}
std::string Shown(const Choice& c, const Value& v) {
	const std::string key = c.key;
	if (key == "m1_victory") return T("skirmish.opt.m1_victory.v." + v.Str());
	if (key == "allow_observers") return T(v.Int(0) == 1 ? "lobby.on" : "lobby.off");
	if (key == "disconnect_delay") return T("skirmish.opt.disconnect_delay.v." + v.Text());
	if (key == "random_map") return T(v.Text() == "2" ? "skirmish.opt.random_map.v.2" : v.Text() == "1" ? "skirmish.opt.random_map.v.1" : "lobby.off");
	if (key == "start_base" || key == "arrival_full") return T(v.Int(0) == 1 ? "lobby.on" : "lobby.off");
	return v.Text();
}
template <class V> V Cycle(const std::vector<V>& list, const V& now, int by) {
	const int n = static_cast<int>(list.size());
	const auto it = std::find(list.begin(), list.end(), now);
	const int at = it == list.end() ? 0 : static_cast<int>(it - list.begin());
	return list[((at + by) % n + n) % n];
}
Args Numbered(const std::vector<std::string>& list) {
	Args out;
	for (size_t i = 0; i < list.size(); ++i) out[std::to_string(i + 1)] = list[i];
	return out;
}
std::string Say(const char* key, const std::vector<std::string>& args = {}) { return T(key, Numbered(args)); }
std::string SayE(const char* key, const std::vector<std::string>& args = {}) { return Esc(Say(key, args)); }
std::string Note(const std::string& text, const char* padding = "1dp 6dp") {
	return std::string("<div class=\"fe-note\" style=\"padding: ") + padding + ";\">" + Esc(text) + "</div>";
}
std::string Cell(const char* cls, int width, const std::string& inner, const std::string& id = {}) {
	return std::string("<div class=\"") + cls + "\" style=\"width: " + std::to_string(width) + "dp;\"" + (id.empty() ? "" : " id=\"" + id + "\"") + ">" + inner + "</div>";
}
std::string Joined(const std::vector<std::string>& list) {
	std::string out;
	for (const auto& s: list) out += (out.empty() ? "" : ", ") + s;
	return out;
}
std::string FactionLabel(const std::string& f) { return f == RANDOM ? T("lobby.random") : f; }
std::string Strength(const F::RoomPlayer& p) { return T(p.difficulty == "cheating" ? "lobby.ai_cheating" : "lobby.ai_normal"); }
std::string LevelOf(const F::RoomPlayer& p) { return p.level.empty() ? *F::AI_LEVEL_NAMES.begin() : p.level; }
std::string LevelText(const F::RoomPlayer& p) { return TE("skirmish.level." + LevelOf(p)); }
std::string Who(const F::Room& r, const F::RoomPlayer& p) { return p.ai ? SayE("lobby.player_ai", {p.name}) : p.name == r.host ? SayE("lobby.player_host", {p.name}) : Esc(p.name); }
std::string Or(const Value& v, const std::string& def) { return v.IsNil() ? def : v.Text(); }
Value Field(const char* key, Value v) {
	Value out = Value::Table();
	out.Set(key, std::move(v));
	return out;
}

class LobbyScreen final: public Screen {
public:
	LobbyScreen(Host& h, Screen& s): host(h), skirmish(s), propose(h, "lb-propose"), votes(h, "lb-votes"), players(h, "lb-players"), foot(h, "lb-foot") {}

	void Enter() override {
		up = true;
		if (!lobby) Connect();
		if (lobby->Now() != nullptr) RenderRoom();
		else RenderBrowse();
		if (!pendingError.IsNil()) ShowError(std::exchange(pendingError, Value()));
	}
	void Leave() override {
		up = false;
		host.BlurText();
	}
	void Update(float dt) override {
		Tick(dt);
	}
	void Background(float dt) override {
		Tick(dt);
	}
	bool Key(int key, bool) override {
		if (view != View::Room || key != Key::ESC) return false;
		LeaveRoom();
		return true;
	}
	std::vector<Value> Call(const std::string& access, const std::vector<Value>& args) override {
		if (access == "View") return {Value(view == View::Room ? "room" : "browse")};
		if (access == "Status") return {Value(lobby ? "ok" : "warn"), Value(T("lobby.badge_direct")), Value(T("lobby.status_direct"))};
		if (access == "Explain" && !args.empty()) {
			const auto [title, text] = Explain(args[0]);
			return {Value(title), Value(text)};
		}
		if (access != "Client" || !lobby) return {};
		Value state = Value::Table(), chat = Value::Table();
		int n = 0;
		for (const auto& l: lobby->Chat()) {
			Value line = Field("text", l.text);
			line.Set("from", l.from);
			line.Set("kind", l.kind);
			chat.Set(++n, std::move(line));
		}
		state.Set("status", "online");
		state.Set("chat", std::move(chat));
		if (const auto* r = lobby->Now()) state.Set("room", r->ToValue());
		return {state};
	}

private:
	enum class View { Browse, Room };
	using Players = std::vector<F::RoomPlayer>;

	std::string PlayerName() const {
		const auto& kept = host.Recall("playerName");
		const auto name = F::LobbyName(kept.IsNil() ? DEFAULT_NAME : kept.Text());
		return name.empty() ? DEFAULT_NAME : name;
	}
	void Connect() {
		F::LobbyWorld w;
		w.listen = LobbyNet::Listen;
		w.connect = LobbyNet::Connect;
		w.text = [](const char* key, const std::vector<std::string>& args) { return Say(key, args); };
		w.optionsText = [](const auto& options) { return Facts::OptionsText(options); };
		w.rated = [](const auto& options) {
			F::Config cfg;
			cfg.options = options;
			return Facts::Rated(cfg);
		};
		w.pick = [](int n) { return Facts::Pick(n); };
		w.log = [](const std::string& line) { LOG("[LOBBY] %s", line.c_str()); };
		w.installed = Facts::Installed;
		w.catalog = &host.data.Catalog();
		w.game = Facts::Script().game;
		w.engine = SpringVersion::GetSync();             // as the match's own handshake (PreGame): the headless build is the same engine
		F::LobbyEvents e;
		e.room = [this] { RoomChanged(); };
		e.chat = [this] { if (up) Chat(); };
		e.ping = [this] { if (up) Pings(); };
		e.error = [this](const Value& v) { Failed(v); };
		e.host = [this](const F::Config& cfg) { StartMatch(cfg); };
		e.join = [this](const Value& start) { HostStarts(start); };
		lobby = std::make_unique<F::Lobby>(std::move(w), std::move(e), PlayerName());
		host.lobbyClass = "ok";
	}
	// whoever leaves, or whose host closed the room, no longer follows the host's start
	void LeaveRoom() {
		joining = Value();
		lobby->Leave();
	}
	void Tick(float dt) {
		if (!joining.IsNil()) {
			joinIn -= dt;
			if (joinIn <= 0.0f) {
				host.Echo("lobby: joining the host's game now");
				host.Join(std::exchange(joining, Value()));
			}
		}
		if (!lobby) return;
		const auto* r = lobby->Now();
		host.roomHost = r != nullptr && r->host == lobby->Me() && r->status == "waiting";
		if (!host.togetherPath.empty() && host.roomHost) lobby->StartReplay(host.togetherPath);
		host.togetherPath.clear();
		lobby->Pump(dt);
		// the seconds left run down here: the host tells them with each change of the room only
		const int before = static_cast<int>(voteAge);
		voteAge += dt;
		if (!up || view != View::Room || static_cast<int>(voteAge) == before) return;
		if (const auto* now = lobby->Now(); now != nullptr)
			for (const auto& v: now->votes) if (auto* e = host.El("vl" + std::to_string(v.id))) e->SetInnerRML(VoteLine(v));
	}

	// the start
	void StartMatch(const F::Config& cfg) {
		if (!cfg.replay.empty()) return StartReplay(cfg);
		const auto& catalog = host.data.Catalog();
		if (const auto v = F::Check(cfg, catalog); !v.ok) return host.Toast(Say("lobby.cannot_start", {T(v.key, One(v.arg))}), ERROR_TOAST);
		host.Echo("lobby start: " + cfg.map + ", " + std::to_string(cfg.Count()) + " slots");
		host.Toast(T("lobby.starting_match"), START_TOAST);
		const auto match = F::Resolve(cfg, catalog, [](int n) { return Facts::Pick(n); });
		host.Remember("lastMatch", cfg.ToValue());
		host.RememberFolders();
		host.Restart("start", "app.starting_match", F::MatchScript::Text(match, Facts::Script()));
	}
	// the engine hosts a demo like a game: it listens where the script says and takes joiners as spectators
	void StartReplay(const F::Config& cfg) {
		host.Echo("lobby start: replay " + host.togetherFile);
		// the replay bar reads the demo it plays from these
		HudMatch::SetConfig("KardashevReplayFile", host.togetherFile);
		HudMatch::SetConfig("KardashevReplayPath", cfg.replay);
		HudMatch::SetConfig("KardashevReplaySeek", "");
		host.Restart("replay", "app.loading_replay", "[GAME]\n{\n\tDemoFile=" + cfg.replay + ";\n\tHostIP=0.0.0.0;\n\tHostPort=" + std::to_string(cfg.port)
			+ ";\n\tIsHost=1;\n\tMyPlayerName=" + lobby->Me() + ";\n}\n");
	}
	// the host's engine needs a few seconds to listen before the joiners restart
	void HostStarts(const Value& start) {
		host.Echo("lobby: the host starts; joining " + start.At("hostIP").Text() + ":" + start.At("port").Text() + " as " + start.At("name").Text() + " in " + start.At("wait").Text() + " s");
		host.Toast(T("lobby.host_starting"), HOST_TOAST);
		joining = Value::Table();
		for (const char* key: {"hostIP", "port", "name", "password"}) joining.Set(key, start.At(key));
		joinIn = static_cast<float>(start.At("wait").Int(0));
	}

	// events
	void Failed(const Value& e) {
		const bool coded = !e.At("code").IsNil();
		if (e.At("code").Str() == "closed") joining = Value();
		if (!up) {
			if (coded) pendingError = e;              // shown when the screen is next opened
		} else if (coded) ShowError(e);
		else {
			++errorsShown;
			host.Toast(e.At("text").Text(), ERROR_TOAST);
		}
	}
	void RoomChanged() {
		voteAge = 0.0f;
		if (!up) return;
		const bool in = lobby->Now() != nullptr;
		if (in && view != View::Room) RenderRoom();
		else if (!in && view == View::Room) RenderBrowse();
		else if (in) {
			RefreshPlayers();
			RefreshVotes();
			RefreshFoot();
			RenderPropose();
		}
	}
	// a title, what happened and what to do
	static std::pair<std::string, std::string> Explain(const Value& e) {
		const auto code = e.At("code").Str("other");
		const auto both = [&e](const char* game, const char* engine) { return Say("lobby.game_engine", {e.At(game).Text(), e.At(engine).Text()}); };
		if (code == "version") return {T("lobby.e_version_title"), Say("lobby.e_version", {both("hostGame", "hostEngine"), both("yourGame", "yourEngine")})};
		if (code == "full") return {T("lobby.e_full_title"), Say("lobby.e_full", {Or(e.At("players"), T("lobby.arg_all")), Or(e.At("max"), T("lobby.arg_its"))})};
		for (const char* plain: {"started", "name", "closed", "lost", "address"})
			if (code == plain) return {T("lobby.e_" + code + "_title"), T("lobby.e_" + code)};
		if (code == "unreachable") return {T("lobby.e_unreach_title"), Say("lobby.e_unreach", {Or(e.At("host"), T("lobby.arg_address")), Or(e.At("port"), "")})};
		if (code == "listen") return {T("lobby.e_listen_title"), Say("lobby.e_listen", {e.At("text").Text()})};
		return {T("lobby.e_other_title"), Or(e.At("text"), T("lobby.e_other"))};
	}
	void ShowError(const Value& e) {
		++errorsShown;
		const auto [title, text] = Explain(e);
		host.Echo("lobby error [" + e.At("code").Text() + "]: " + text);
		host.Close();
		Dialog d;
		d.title = title;
		d.text = text;
		d.buttons.push_back({.label = T("lobby.ok"), .primary = true, .cancel = true});
		host.Open(std::move(d));
	}

	// host or join
	std::string Typed(const char* id) const {
		const auto* e = host.El(id);
		return e == nullptr ? "" : e->GetAttribute<Rml::String>("value", "");
	}
	// a changed name starts afresh
	void EnsureName() {
		auto name = F::LobbyName(Typed("lb-name"));
		if (name.empty()) name = DEFAULT_NAME;
		if (lobby && name == lobby->Me()) return;
		host.Remember("playerName", Value(name));
		Connect();
	}
	F::Config Setup() const {
		const auto got = skirmish.Call("Cfg", {});
		return got.empty() || got[0].IsNil() ? F::Config() : F::Config::FromValue(got[0]);
	}
	void HostGame(bool lan) {
		const int port = Value(Typed("lb-port")).Int(F::Lobby::PORT);
		EnsureName();
		host.Remember("lobbyPort", Value(port));
		auto cfg = Setup();
		if (cfg.map.empty()) {                        // no setup yet
			cfg.options = {{"m1_victory", Value("command")}, {"start_base", Value(0)}, {"unit_cap", Value(1000)}};   // DESIGN: the room's defaults
			if (!host.data.Catalog().maps.empty()) cfg.map = host.data.Catalog().maps.front().name;
		}
		const auto data = HudMatch::ModOption("fe_data");   // the game data set is the host's choice (Q132)
		if (data == "parity" || data == "design") cfg.options["data"] = Value(data);
		cfg.options.try_emplace("disconnect_delay", Value(90));
		cfg.options.try_emplace("arrival_full", Value(1));
		lobby->Host(cfg.map, cfg.options, port, lan);
	}
	void JoinGame(bool spectate) {
		const auto address = Typed("lb-addr");
		EnsureName();
		host.Remember("lastAddress", Value(address));
		const int before = errorsShown;
		lobby->Join(address, spectate);
		if (errorsShown == before) host.Toast(T("lobby.connecting_toast"), CONNECT_TOAST);   // a malformed address answers at once
	}
	std::string Direct() {
		auto map = Setup().map;
		map = map.empty() ? T("lobby.current_map") : F::ShortName(map);
		const auto row = [](const char* label, const char* id, int length, const std::string& buttons) {
			return std::string("<div class=\"fe-row\"><div class=\"fe-label\">") + SayE(label) + "</div><input id=\"" + id + "\" class=\"fe-in\" type=\"text\" maxlength=\""
				+ std::to_string(length) + "\" value=\"\"/>" + buttons + "</div>";
		};
		auto& pane = host.screen;
		pane.On("lg-host", [this] { HostGame(false); });
		pane.On("lg-host-lan", [this] { HostGame(true); });
		pane.On("lg-join", [this] { JoinGame(false); });
		pane.On("lg-join-obs", [this] { JoinGame(true); });
		return "<div style=\"padding: 8dp 0dp;\">" + row("lobby.your_name", "lb-name", 24, "") + Head(T("lobby.host_head")) + Note(Say("lobby.direct_note", {map}), "2dp 6dp")   // DESIGN: letters of a name
			+ row("lobby.port", "lb-port", 5, Button("lg-host-lan", T("lobby.host_lan")) + Button("lg-host", T("lobby.host_here"), "primary")) + Head(T("lobby.join_head"))   // DESIGN: digits of a port
			+ row("lobby.host_address", "lb-addr", 60, Button("lg-join-obs", T("lobby.join_observer")) + Button("lg-join", T("lobby.join"), "primary"))   // DESIGN: letters of an address
			+ Note(T("lobby.direct_note2"), "8dp 6dp") + "</div>";
	}
	void RenderBrowse() {
		view = View::Browse;
		auto& pane = host.screen;
		const std::string badge = "<span class=\"fe-badge ok\">" + TE("lobby.badge_direct") + "</span> " + TE("lobby.status_direct");
		pane.On("lb-t-custom", [this] { RenderBrowse(); });
		pane.On("lb-t-replays", [this] { host.Go("replays"); });
		pane.On("lb-back", [this] { host.Back(); });
		pane.Html("<div class=\"th-screen th\" id=\"lb-root\"><div class=\"fe-page\"><div class=\"fe-title\">" + TE("lobby.title") + "</div><div class=\"fe-sub\">" + TE("lobby.sub_direct") + badge
			+ "</div><div class=\"tabs\">" + TabButton("lb-t-custom", T("lobby.tab_direct"), true) + TabButton("lb-t-replays", T("lobby.tab_replays"), false) + "</div>" + Direct()
			+ "<div class=\"fe-foot\" style=\"margin-top: 0dp;\">" + Button("lb-back", T("lobby.back")) + "</div></div></div>");
		const auto field = [this](const char* id, const std::string& value) { host.TextInput(id, value, [](const std::string&) {}); };
		field("lb-name", PlayerName());
		field("lb-port", Or(host.Recall("lobbyPort"), std::to_string(F::Lobby::PORT)));
		field("lb-addr", Or(host.Recall("lastAddress"), "127.0.0.1:8470"));
	}

	// the room
	void RenderRoom() {
		view = View::Room;
		const auto& r = *lobby->Now();
		host.Class("fe-body", "bulkhead", Bulkhead());
		if (Bulkhead()) host.screen.Html(Plates(r));
		else host.screen.Html("<div class=\"th-screen th\" id=\"lb-root\"><div class=\"fe-page\"><div class=\"fe-title\">" + Esc(r.name) + "</div><div class=\"fe-sub\">"
			+ SayE("lobby.room_sub_direct", {r.host, std::to_string(r.players.size()), std::to_string(r.max)})
			+ "</div><div class=\"fe-col-a\"><div id=\"lb-propose\"></div><div id=\"lb-votes\"></div></div><div class=\"fe-col-b\"><div id=\"lb-players\"></div><div style=\"height: 8dp;\"></div>"
			"<div class=\"fe-chatlog\" id=\"lb-chat\"></div><div style=\"height: 4dp;\"></div>" + ChatField() + "</div>"
			"<div style=\"clear: both;\"></div><div class=\"fe-foot\" id=\"lb-foot\"></div></div></div>");
		host.TextField("lb-input", [this](const std::string& text) { Hint(text.empty()); });
		Listen(host.El("lb-input"), "change", [this](Rml::Event& e) {
			if (!e.GetParameter<bool>("linebreak", false)) return;
			auto* input = e.GetCurrentElement();
			const auto text = F::BuildStamp::Trim(input->GetAttribute<Rml::String>("value", ""));
			if (!text.empty()) lobby->Send("say", Field("text", text));
			input->SetAttribute("value", "");
			Hint(true);
		});
		RenderPropose();
		RefreshPlayers();
		Chat();
		RefreshVotes();
		RefreshFoot();
	}
	bool Bulkhead() const {
		return Core::HudHost::LookOf(host.Recall(Core::HudHost::LOOK_KEY).Text()) == Core::HudHost::Look::Bulkhead;
	}
	// The room in the Bulkhead look (the mock-up lobby.html): the map, the seats by team, the options and the chat, and the bar.
	// The same panes under the same ids as the glass page; the sheet bulkhead.rcss places them.
	std::string Plates(const F::Room& r) const {
		return "<div class=\"th-screen th\" id=\"lb-root\"><div class=\"bk-head\">" + Esc(r.name) + "<div class=\"bk-bar\"></div></div><div class=\"bk-sub\">"
			+ SayE("lobby.room_sub_direct", {r.host, std::to_string(r.players.size()), std::to_string(r.max)}) + "</div><div class=\"bk-net\" id=\"lb-net\"></div>"
			"<div class=\"bk-plate bk-lmap\"><div id=\"lb-preview\"></div><div id=\"lb-propose\"></div></div>"
			"<div class=\"bk-plate bk-seats\"><div id=\"lb-players\"></div><div id=\"lb-votes\"></div></div>"
			"<div class=\"bk-plate bk-side\"><div id=\"lb-options\"></div><div class=\"bk-h2\">" + TE("lobby.bk_chat") + "</div><div class=\"fe-chatlog\" id=\"lb-chat\"></div>"
			+ ChatField() + "</div>"
			"<div class=\"bk-foot\"><div id=\"lb-foot\"></div></div></div>";
	}
	// RmlUi's input has no placeholder: the hint lies over the empty field
	static std::string ChatField() {
		return "<div class=\"lb-say\"><input id=\"lb-input\" type=\"text\" maxlength=\"200\" value=\"\"/><div class=\"lb-hint\" id=\"lb-hint\">" + TE("lobby.chat_hint") + "</div></div>";
	}
	void Hint(bool empty) { host.Class("lb-hint", "off", !empty); }
	// How the players are connected, and that they have one version: the host turns any other away (Lobby::Hello). Alone there is
	// nobody to say it of.
	void Net(const F::Room& r) {
		auto* e = host.El("lb-net");
		if (e == nullptr) return;
		const bool alone = r.Humans() + static_cast<int>(r.observers.size()) < 2;   // DESIGN: another person beside me
		e->SetInnerRML(alone ? TE("lobby.status_direct") : "<div class=\"ok\">" + TE("lobby.net_direct") + "</div>" + TE("lobby.net_version"));
	}
	// the commander's render for a race; the random choice and an unknown race have none
	static const char* Picture(const std::string& faction) {
		static constexpr std::pair<const char*, const char*> OF[] = {{"Human", "hum_cmd_01"}, {"Arachnid", "ara_cmd_01"}, {"The Grey", "y_cmd_01"}, {"Hadean", "z_cmd_01"}};
		for (const auto& [side, unit]: OF) if (faction == side) return unit;
		return nullptr;
	}
	void Seats(const F::Room& r) {
		Net(r);
		std::set<int> teams;
		for (const auto& p: r.players) teams.insert(p.team);
		std::string t;
		for (const int team: teams) {
			t += "<div class=\"bk-h2\">" + SayE("lobby.team", {std::to_string(team)}) + "</div>";
			int i = 0;
			for (const auto& p: r.players) {
				const auto n = std::to_string(++i);
				if (p.team != team) continue;
				const bool mine = p.name == lobby->Me(), sets = Sets(r, p);
				const bool movable = !mine && !p.ai && Leads(r);
				const char* picture = Picture(p.faction);
				t += std::string("<div class=\"bk-seat") + (mine ? " me" : "") + "\"><div class=\"bk-c\" id=\"rp-c" + n + "\" style=\"background-color: " + F::ColourOf(p.colour, 1).hex
					+ ";\"></div><div class=\"bk-u\">" + (picture == nullptr ? std::string() : std::string("<img src=\"../../unitpics/") + picture + ".png\"/>") + "</div><div class=\"bk-who\">"
					+ (p.ai ? Who(r, p) : Esc(p.name)) + (!p.ai && p.name == r.host ? "<div class=\"bk-lv\">" + SayE("lobby.player_host", {""}) + "</div>" : std::string())   // a long name does not hide the mark
					+ (p.ai ? std::string("<div class=\"bk-lv") + (sets ? " pick" : "") + "\" id=\"rp-l" + n + "\">" + LevelText(p) + "</div>" : std::string())
					+ "</div><div class=\"bk-rc" + (mine || sets ? " pick" : "") + "\" id=\"rp-f" + n + "\">"
					+ Esc(FactionLabel(p.faction)) + "</div>";
				if (mine || p.ai) t += std::string("<div class=\"bk-rc") + (mine || sets ? " pick" : "") + " bk-tm\" id=\"rp-t" + n + "\">" + SayE("lobby.team", {std::to_string(p.team)}) + "</div>";
				else if (movable) t += "<div class=\"bk-rc pick bk-tm\" id=\"rp-o" + n + "\">" + TE("lobby.to_observer") + "</div>";
				else t += "<div class=\"bk-tm\"></div>";
				if (p.ai) t += std::string("<div class=\"bk-ms") + (sets ? " pick" : "") + "\" id=\"rp-x" + n + "\">" + (sets ? TE("lobby.ai_remove") : std::string()) + "</div><div class=\"bk-rd" + (sets ? " pick" : "") + "\" id=\"rp-d" + n + "\">" + Esc(Strength(p)) + "</div></div>";
				else t += "<div class=\"bk-ms\" id=\"rp-ms" + n + "\">" + (mine ? std::string() : PingText(p)) + "</div><div class=\"bk-rd" + (p.ready ? " y" : "") + "\">"
					+ TE(p.ready ? "lobby.ready" : "lobby.not_ready") + "</div></div>";
				if (movable) players.On("rp-o" + n, [this, name = p.name] { lobby->Send("observe", Field("name", name)); });
				if (mine || sets) BindSeat(r, p, n);
			}
		}
		for (int i = static_cast<int>(r.players.size()); i < r.max; ++i) {
			const auto id = "rp-a" + std::to_string(i + 1);
			t += "<div class=\"bk-seat open\"><div class=\"bk-who\">" + TE("lobby.bk_open") + "</div>";
			if (Leads(r)) {
				t += "<div class=\"bk-rc pick bk-ai\" id=\"" + id + "\">" + TE("lobby.ai_add") + "</div>";
				players.On(id, [this] { lobby->Send("ai", Field("do", "add")); });
			}
			t += "</div>";
		}
		if (!r.observers.empty()) t += Note(Say("lobby.observers", {Joined(r.observers)}), "6dp 4dp");
		players.Html(t);
		if (auto* e = host.El("lb-preview")) {
			const auto* m = host.data.Catalog().Find(r.map);
			e->SetInnerRML((m != nullptr && !m->preview.empty() && Facts::Exists(m->preview) ? "<img class=\"bk-pic\" src=\"../../" + m->preview + "\"/>" : std::string())
				+ "<div class=\"bk-map\">" + Esc(r.map) + "</div>");
		}
	}
	std::vector<std::string> Races() const {
		std::vector<std::string> out = {RANDOM};
		for (const auto& s: host.data.Catalog().sides) out.push_back(s);
		return out;
	}
	// only the ping cells: the row's other cells may be under the pointer
	static std::string PingText(const F::RoomPlayer& p) { return p.ping < 0 ? "-" : SayE("lobby.ms", {std::to_string(p.ping)}); }
	void Pings() {
		const auto* r = lobby->Now();
		if (r == nullptr || view != View::Room) return;
		int n = 0;
		for (const auto& p: r->players)
			if (auto* e = host.El("rp-ms" + std::to_string(++n)); e != nullptr && p.name != lobby->Me()) e->SetInnerRML(PingText(p));
	}
	void RefreshPlayers() {
		const auto* r = lobby->Now();
		if (r == nullptr) return;
		if (Bulkhead()) return Seats(*r);
		static constexpr std::pair<const char*, int> COLUMNS[] = {{"lobby.col_ready", 60}, {"lobby.col_player", 150}, {"lobby.col_level", 90}, {"lobby.col_faction", 100}, {"lobby.col_team", 64}, {"lobby.col_colour", 60}, {"lobby.col_ping", 60}, {"lobby.col_map", 80}};   // DESIGN: dp, the column's width
		const auto width = [](int c) { return COLUMNS[c].second; };
		std::string t = "<div class=\"fe-table-head\">";
		for (const auto& [key, w]: COLUMNS) t += Cell("fe-th", w, TE(key));
		t += "</div>";
		int i = 0;
		for (const auto& p: r->players) {
			const auto n = std::to_string(++i);
			const bool mine = p.name == lobby->Me(), sets = Sets(*r, p);
			int c = 0;
			t += std::string("<div class=\"fe-tr") + (mine ? " me" : "") + "\">";
			t += Cell("fe-td", width(c++), std::string("<span class=\"fe-ready") + (p.ready ? " on" : "") + "\"></span> " + T(p.ready ? "lobby.yes" : "lobby.no"));
			t += Cell("fe-td", width(c++), Who(*r, p));
			t += Cell("fe-td", width(c++), p.ai ? LevelText(p) : "-", p.ai ? "rp-l" + n : std::string());
			t += Cell("fe-td", width(c++), Esc(FactionLabel(p.faction)), "rp-f" + n);
			t += Cell("fe-td", width(c++), SayE("lobby.team", {std::to_string(p.team)}), "rp-t" + n);
			t += Cell("fe-td", width(c++), std::string("<div class=\"fe-swatch\" style=\"background-color: ") + F::ColourOf(p.colour, 1).hex + ";\"></div>", "rp-c" + n);
			t += Cell("fe-td", width(c++), p.ai ? Esc(Strength(p)) : mine ? "-" : PingText(p), (p.ai ? "rp-d" : "rp-ms") + n);
			// The host moves another player to the observers from the row. PARITY: lua.nx2 lua/ui/lobby/lobby.lua:652-655
			// ('remove_to_observer' in the host's slot menu); KT1 has no slot menu, the row's last cell is the control.
			const bool movable = !mine && !p.ai && Leads(*r);
			t += Cell("fe-td", width(c++), TE(sets ? "lobby.ai_remove" : movable ? "lobby.to_observer" : "lobby.map_ok"), sets ? "rp-x" + n : movable ? "rp-o" + n : std::string()) + "</div>";
			if (movable) players.On("rp-o" + n, [this, name = p.name] { lobby->Send("observe", Field("name", name)); });
			if (mine || sets) BindSeat(*r, p, n);
		}
		if (Leads(*r) && static_cast<int>(r->players.size()) < r->max) {
			t += "<div class=\"fe-row\">" + Button("rp-a", T("lobby.ai_add")) + "</div>";
			players.On("rp-a", [this] { lobby->Send("ai", Field("do", "add")); });
		}
		if (!r->observers.empty()) t += Note(Say("lobby.observers", {Joined(r->observers)}), "6dp 4dp");
		players.Html(t);
	}
	bool Leads(const F::Room& r) const { return r.host == lobby->Me() && r.status == "waiting"; }
	bool Sets(const F::Room& r, const F::RoomPlayer& p) const { return p.ai && Leads(r); }
	// the cells of my own seat, or of a computer army's that I set as the host
	void BindSeat(const F::Room& r, const F::RoomPlayer& p, const std::string& n) {
		const auto change = [this, ai = p.ai, name = p.name](const char* what, Value v) {
			Value a = Field("value", std::move(v));
			if (!ai) return lobby->Send(what, std::move(a));
			a.Set("do", what);
			a.Set("name", name);
			lobby->Send("ai", std::move(a));
		};
		int colour = p.colour;
		for (int i = 0; i < F::MOST_ARMIES; ++i) {
			colour = colour % F::MOST_ARMIES + 1;
			if (!r.ColourUsed(colour)) break;
		}
		players.On("rp-f" + n, [change, next = Cycle(Races(), p.faction, 1)] { change("faction", Value(next)); });
		players.On("rp-t" + n, [change, next = p.team % std::max(1, r.max) + 1] { change("team", Value(next)); });
		players.On("rp-c" + n, [change, colour] { change("colour", Value(colour)); });
		if (!p.ai) return;
		players.On("rp-d" + n, [change, next = p.difficulty == "cheating" ? "normal" : "cheating"] { change("difficulty", Value(next)); });
		players.On("rp-l" + n, [change, next = Cycle(std::vector<std::string>(F::AI_LEVEL_NAMES.begin(), F::AI_LEVEL_NAMES.end()), LevelOf(p), 1)] { change("level", Value(next)); });
		players.On("rp-x" + n, [change] { change("remove", Value()); });
	}
	void Chat() {
		auto* e = host.El("lb-chat");
		if (e == nullptr || !lobby) return;
		const auto& log = lobby->Chat();
		const size_t from = log.size() > LINES + 1 ? log.size() - LINES - 1 : 0;
		std::string t;
		for (size_t i = from; i < log.size(); ++i) {
			const auto& l = log[i];
			if (l.kind == "system") t += "<div class=\"fe-chatline sys\">" + Esc(l.text) + "</div>";
			else t += "<div class=\"fe-chatline\"><span class=\"who\">" + Esc(l.from) + ":</span> " + Esc(l.text) + "</div>";
		}
		e->SetInnerRML(t);
		e->SetScrollTop(e->GetScrollHeight());
	}
	std::string VoteLine(const F::RoomVote& v) const {
		return SayE("lobby.vote_line", {v.by, std::to_string(v.yes), std::to_string(v.no), std::to_string(v.needed), std::to_string(std::max(0, v.left - static_cast<int>(voteAge)))});
	}
	void RefreshVotes() {
		const auto* r = lobby->Now();
		if (r == nullptr) return;
		std::string t = Head(T("lobby.votes"));
		if (r->votes.empty()) t += Note(T("lobby.no_votes"), "2dp 6dp");
		for (const auto& v: r->votes) {
			const auto id = std::to_string(v.id);
			const auto what = v.kind == "map" ? Say("lobby.vote_map_value", {v.value.Text()}) : Say("lobby.vote_option_value", {v.key, v.value.Text()});
			t += "<div class=\"fe-card\" style=\"padding: 6dp;\">" + Esc(what) + "<br/><span class=\"k\" id=\"vl" + id + "\">"
				+ VoteLine(v) + "</span><br/>";
			if (!v.mine.empty()) t += "<span class=\"k\">" + TE(v.mine == "yes" ? "lobby.voted_yes" : "lobby.voted_no") + "</span>";
			else if (!r->Observes(lobby->Me())) {
				t += Button("vy" + id, T("lobby.yes"), "primary") + Button("vn" + id, T("lobby.no"));
				for (const bool yes: {true, false}) votes.On((yes ? "vy" : "vn") + id, [this, vote = v.id, yes] {
					Value a = Field("id", vote);
					a.Set("yes", yes);
					lobby->Send("vote", std::move(a));
				});
			}
			t += "<div style=\"clear: both; height: 2dp;\"></div></div>";
		}
		votes.Html(t);
	}
	void RefreshFoot() {
		const auto* r = lobby->Now();
		if (r == nullptr) return;
		const F::RoomPlayer* mine = nullptr;
		std::vector<std::string> waiting;
		for (const auto& p: r->players) {
			if (p.name == lobby->Me()) mine = &p;
			if (!p.ready) waiting.push_back(p.name);
		}
		const bool isHost = r->host == lobby->Me(), allReady = r->AllReady();
		std::string status;
		if (r->status == "countdown") status = Say("lobby.status_countdown", {std::to_string(r->countdown)});
		else if (r->players.size() < 2) status = T("lobby.status_wait_player");   // DESIGN: a match has two sides
		else if (allReady) status = T(isHost ? "lobby.status_ready_host" : "lobby.status_ready_guest");
		else status = Say("lobby.status_waiting", {Joined(waiting)});
		std::string t = Button("rm-leave", T("lobby.leave"), "left") + "<div class=\"fe-warn\" style=\"float: left; width: 520dp; margin-left: 10dp;\">" + Esc(status) + "</div>";
		if (isHost && r->status == "waiting") {
			t += Button("rm-replay", T("lobby.watch_replay"));
			foot.On("rm-replay", [this] { host.Go("replays"); });
		}
		if (isHost) t += Button("rm-start", T("lobby.start"), allReady && r->status == "waiting" ? "primary" : "disabled");
		std::string ready;   // the glass buttons float right, so their first is the outermost; Bulkhead's row runs left to right, and its large one stands last
		if (mine != nullptr) {
			ready = Button("rm-ready", T(mine->ready ? "lobby.not_ready" : "lobby.ready"), mine->ready ? "" : "primary");
			if (!Bulkhead()) t += ready;
			foot.On("rm-ready", [this, now = mine->ready] { lobby->Send("ready", Field("value", !now)); });
		}
		// A player may step out to the observers; an observer asks for a free seat, which the host grants. PARITY:
		// lua.nx2 lua/ui/lobby/lobby.lua:4021-4033, 5436-5447 (the observer button and its request).
		if (r->status == "waiting" && mine != nullptr) {
			t += Button("rm-observe", T("lobby.become_observer"));
			foot.On("rm-observe", [this] { lobby->Send("observe"); });
		} else if (r->status == "waiting" && r->Observes(lobby->Me())) {
			const bool free = r->Humans() < r->max;   // a computer army gives its seat up (Room::ToPlayer)
			t += Button("rm-seat", T("lobby.take_seat"), free ? "primary" : "disabled");
			if (free) foot.On("rm-seat", [this] { lobby->Send("seat"); });
		}
		if (Bulkhead()) t += ready;
		foot.On("rm-start", [this] { Start(); });
		foot.On("rm-leave", [this] { LeaveRoom(); });
		foot.Html(t);
	}
	// With observers off, the host is asked before those seated are removed. PARITY: lua.nx2 lua/ui/lobby/lobby.lua:2226-2234
	void Start() {
		const auto* r = lobby->Now();
		if (r == nullptr) return;
		if (r->observers.empty() || !r->AllReady() || *r->StartRefusal(true) != '\0' || *r->StartRefusal(false) == '\0') return lobby->Send("start");
		host.Confirm(T("lobby.start"), Say("lobby.kick_observers", {Joined(r->observers)}), T("lobby.start"),
			[this] { if (lobby) lobby->Send("start", Field("kick", true)); });
	}
	void RenderPropose() {
		const auto* r = lobby->Now();
		if (r == nullptr) return;
		std::vector<std::string> maps;
		for (const auto& m: host.data.Catalog().maps) if (m.maxOpponents + 1 >= r->Humans()) maps.push_back(F::ShortName(m.name));
		const int count = static_cast<int>(maps.size());
		mapAt = std::max(0, std::min(mapAt, count - 1));
		const std::string map = maps.empty() ? "" : maps[mapAt];
		const auto& choices = Choices();
		const auto& choice = choices[choiceAt];
		const auto option = [r](const Choice& c) {
			const auto o = r->options.find(c.key);
			return o == r->options.end() ? c.values.front() : o->second;
		};
		const auto kept = wanted.find(choice.key);
		const Value now = kept == wanted.end() ? option(choice) : kept->second;
		const bool seated = !r->Observes(lobby->Me());   // who only watches proposes nothing
		const auto go = [seated](const char* id, const char* key) { return seated ? "<div class=\"fe-row\">" + Button(id, T(key)) + "</div>" : std::string(); };
		std::string t = Head(Say("lobby.room_map", {r->map, std::to_string(r->max)})) + Stepper("pm-map", T("lobby.propose_map"), map.empty() ? "-" : map) + go("pm-map-go", "lobby.propose_map_go") + Head(T("lobby.options"));
		// Bulkhead lists the options in force in the side plate; the pickers stay with the map
		if (auto* side = Bulkhead() ? host.El("lb-options") : nullptr) {
			std::string list = "<div class=\"bk-h2\">" + TE("lobby.options") + "</div>";
			for (const auto& c: choices) list += "<div class=\"bk-op\"><span>" + TE(c.label) + "</span><span class=\"v\">" + Esc(Shown(c, option(c))) + "</span></div>";
			side->SetInnerRML(list);
		}
		if (r->rated) t += Note(T("match.rated.label") + ": " + T(*r->rated ? "match.rated.yes" : "match.rated.no"));
		if (r->Frozen()) t += "<div class=\"fe-warn\" style=\"padding: 1dp 6dp;\">" + TE("lobby.frozen_note") + "</div>";
		if (!Bulkhead()) for (const auto& c: choices) t += Note(Say("lobby.option_line", {T(c.label), Shown(c, option(c))}));
		t += Stepper("pm-key", T("lobby.propose_option"), T(choice.label)) + Stepper("pm-val", T("lobby.to"), Shown(choice, now)) + go("pm-opt-go", "lobby.propose_option_go");
		propose.Step("pm-map", [this, count](int by) {
			if (count > 0) mapAt = (mapAt + by + count) % count;
			RenderPropose();
		});
		propose.Step("pm-key", [this](int by) {
			const int n = static_cast<int>(Choices().size());
			choiceAt = (choiceAt + by + n) % n;
			RenderPropose();
		});
		propose.Step("pm-val", [this, &choice, now](int by) {
			wanted[choice.key] = Cycle(choice.values, now, by);
			RenderPropose();
		});
		const auto ask = [this](const char* kind, const std::string& key, Value v) {
			Value a = Field("kind", kind);
			if (!key.empty()) a.Set("key", key);
			a.Set("value", std::move(v));
			lobby->Send("propose", std::move(a));
		};
		propose.On("pm-map-go", [ask, map] { if (!map.empty()) ask("map", "", Value(map)); });
		propose.On("pm-opt-go", [ask, &choice, now] { ask("option", choice.key, now); });
		propose.Html(t);
	}

	Host& host;
	Screen& skirmish;                    // the room's map and options start from its setup
	Pane propose, votes, players, foot;
	std::unique_ptr<F::Lobby> lobby;
	View view = View::Browse;
	bool up = false;
	int errorsShown = 0;
	Value pendingError, joining;         // joining: the host's engine is coming up
	float joinIn = 0.0f;
	float voteAge = 0.0f;                // seconds since the room was last told
	int mapAt = 0, choiceAt = 0;         // what would be proposed
	std::map<std::string, Value> wanted;
};

} // namespace

std::unique_ptr<Screen> MakeLobby(Host& host, Screen& skirmish) { return std::make_unique<LobbyScreen>(host, skirmish); }

} // namespace KT1::Front

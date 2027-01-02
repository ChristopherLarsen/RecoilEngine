/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the direct-connect lobby (code/LuaUI/frontend/lobby/backend_direct.lua, client.lua; game-build
// docs/net/LOBBY.md): one front end hosts, others join by address; the host is the authority for the room. The sockets, the
// strings and the options' text are the caller's. No engine include.

#ifndef KT1_CORE_FRONT_LOBBY_H
#define KT1_CORE_FRONT_LOBBY_H

#include "LobbyLink.h"
#include "Room.h"

namespace KT1::Core::Front {

struct LobbyWorld {
	std::function<std::unique_ptr<LobbyListener>(const std::string& address, int port, std::string& error)> listen;
	std::function<std::unique_ptr<LobbySocket>(const std::string& host, int port, std::string& error)> connect;
	std::function<std::string(const char* key, const std::vector<std::string>& args)> text;
	std::function<std::optional<std::string>(const std::map<std::string, Value>&)> optionsText;   // mch_logic.lua OptionsText
	std::function<bool(const std::map<std::string, Value>&)> rated;
	std::function<int(int)> pick;                     // 0 to n - 1
	std::function<void(const std::string&)> log;
	std::function<bool(const std::string&)> installed;
	const Catalog* catalog = nullptr;
	std::string game, engine;                         // both sides must have the same
};
struct LobbyEvents {
	std::function<void()> room, chat, status;         // room: it changed, or there is none now
	std::function<void()> ping;                       // a player's ping changed, nothing else
	std::function<void(const Value&)> error;          // { text, code, ... }
	std::function<void(const Config&)> host;          // the match starts here
	std::function<void(const Value&)> join;           // { hostIP, port, name, password, wait }
};
struct LobbyChat { std::string from, text, kind; };   // kind: chat, system, error

class Lobby {
public:
	static constexpr int PORT = 8470;
	Lobby(LobbyWorld w, LobbyEvents e, std::string name): events(std::move(e)), world(std::move(w)), me(std::move(name)) {}
	const LobbyEvents events;

	const std::string& Me() const { return me; }
	const Room* Now() const { return shown ? &*shown : nullptr; }
	const std::vector<LobbyChat>& Chat() const { return chat; }

	void Host(const std::string& map, std::map<std::string, Value> options, int wanted, bool lan) {
		port = wanted;
		const std::string address = lan ? "*" : "127.0.0.1";
		std::string why;
		auto made = world.listen(address, port, why);
		if (made == nullptr) return Error("listen", T("lobby.cannot_listen", {address, std::to_string(port), why}));
		world.log("listening on " + address + ":" + std::to_string(port));
		listener = std::move(made);
		role = Role::Host;
		room = Room();
		room.name = T("lobby.room_name", {me});
		room.host = me;
		room.map = ShortName(map);
		room.max = MapMax(room.map);
		room.options = std::move(options);
		room.players.push_back({me, FirstRace()});
		world.log("hosting " + room.map + " on TCP " + std::to_string(port));
		Sys("lobby.room_created", {T("lobby.this_machine"), std::to_string(port)});
		PushRoom();
	}
	void Join(const std::string& given, bool spectate) {
		const std::string address = BuildStamp::Trim(given);
		std::string host = address;
		int at = PORT;
		bool good = std::none_of(address.begin(), address.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; });
		if (const size_t colon = address.find(':'); colon != std::string::npos) {
			host = address.substr(0, colon);
			const auto digits = address.substr(colon + 1);
			good = good && std::all_of(digits.begin(), digits.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
			if (good && !digits.empty()) at = Value(digits).Int(PORT);
		}
		if (!good || host.empty()) return Error("address", T("lobby.enter_address"));
		std::string why;
		auto socket = world.connect(host, at, why);
		world.log("connect " + host + ":" + std::to_string(at) + (socket ? "" : " -> " + why));
		if (socket == nullptr) return Error("unreachable", T("lobby.cannot_connect", {host, std::to_string(at), why}), Place(host, at));
		mine = -1;
		link = std::make_unique<Link>();
		link->net.socket = std::move(socket);
		link->since = clock;
		link->host = host;
		link->port = at;
		link->spectate = spectate;
		role = Role::Client;
		world.log("joining " + host + ":" + std::to_string(at));
	}
	void Leave() {
		if (role == Role::Host) {
			Broadcast(Refusal("closed", T("lobby.refuse_closed")));
			for (auto& p: peers) p->net.Flush();
			listener.reset();
			peers.clear();
			tasks.clear();
		}
		link.reset();
		starting.reset();                      // who leaves starts no match, and the old link's end closes no new one
		closeAt.reset();
		role = Role::None;
		Gone();
	}
	void Send(const std::string& cmd, Value args = Value::Table()) {
		if (role == Role::Host) {
			if (cmd == "ready") SetOptions(args, room.options);
			Apply(me, cmd, args);
		} else if (role == Role::Client && link != nullptr && link->state == State::Online) {
			if (cmd == "ready" && shown) SetOptions(args, shown->options);
			Value m = Message("cmd");
			m.Set("c", cmd);
			m.Set("a", std::move(args));
			link->net.Put(m);
		}
	}

	// the host of a waiting room plays a replay for everyone in it (25-013); false: not possible now
	bool StartReplay(const std::string& file) {
		if (role != Role::Host || file.empty() || file.find_first_of(";\r\n") != std::string::npos || room.status != "waiting") return false;
		Config cfg;
		cfg.replay = file;
		cfg.port = port + 1;
		room.status = "started";
		for (auto& p: peers) {
			Value m = Message("start");
			// The recorded roster already owns the participants' names. Like
			// the replay host, join with a suffix outside the lobby alphabet.
			m.Set("name", p->name + " (spec)");
			m.Set("port", cfg.port);
			m.Set("wait", HOST_WAIT);
			p->net.Put(m);
		}
		starting = std::move(cfg);
		startAt = clock + 1.0f;   // DESIGN: seconds for the joiners' messages to go, as for a match
		return true;
	}

	void Pump(float dt) {
		clock += dt;
		std::vector<Task> due;
		for (size_t i = tasks.size(); i-- > 0;) {
			if (tasks[i].t > clock) continue;
			due.push_back(std::move(tasks[i]));
			tasks.erase(tasks.begin() + static_cast<std::ptrdiff_t>(i));
		}
		std::stable_sort(due.begin(), due.end(), [](const Task& x, const Task& y) { return x.t < y.t; });
		for (const auto& task: due) task.fn();
		if (role == Role::Host && listener != nullptr) PumpHost();
		else if (role == Role::Client) PumpClient();
		if (starting && clock >= startAt) {
			for (auto& p: peers) p->net.Flush();
			const auto cfg = *std::exchange(starting, std::nullopt);
			closeAt = clock + 1.0f;
			events.host(cfg);
		}
		if (closeAt && clock >= *closeAt) {
			closeAt.reset();
			for (auto& p: peers) p->net.Flush();
			peers.clear();
			link.reset();
		}
	}

private:
	// DESIGN: the lobby's times in seconds and its limits (docs/net/LOBBY.md)
	static constexpr float VOTE = 30.0f, CONNECT = 8.0f, ANSWER = 10.0f;   // KT1 lint: allow frame-literal seconds
	static constexpr float SILENT = 20.0f;            // DESIGN: a host unheard for so long is gone; its window may hang for some seconds
	static constexpr float PING = 2.0f;               // DESIGN: seconds between two measurements of a peer
	static constexpr int COUNT = 3, HOST_WAIT = 14, JOIN_WAIT = 12, ACCEPTS = 4, PASSWORD = 10, LINE = 200, CHAT = 200;
	enum class Role { None, Host, Client };
	enum class State { Connecting, Joining, Online };

	struct Peer {
		LobbyNet net;
		std::string name;
		float since = 0.0f;
		bool joined = false, observer = false, drop = false;
		float pinged = 0.0f;                         // the host's clock when the open ping went out, or the last one
		bool waits = false, measured = false;        // waits: a ping is out
		int ping = -1;
	};
	struct Link {
		LobbyNet net;
		std::string host;
		int port = 0;
		State state = State::Connecting;
		float since = 0.0f, heard = 0.0f;            // heard: the clock at the host's last message (it pings every PING seconds)
		bool spectate = false;
	};
	struct Task {
		float t;
		std::function<void()> fn;
	};

	std::string T(const char* key, const std::vector<std::string>& args = {}) const { return world.text(key, args); }
	static Value Message(const char* t) {
		Value m = Value::Table();
		m.Set("t", t);
		return m;
	}
	static Value Place(const std::string& host, int at) {
		Value e = Value::Table();
		e.Set("host", host);
		e.Set("port", at);
		return e;
	}
	static Value Refusal(const char* code, const std::string& reason, Value m = Value::Table()) {
		m.Set("t", "refuse");
		m.Set("code", code);
		m.Set("reason", reason);
		return m;
	}
	static void Refuse(Peer& peer, const Value& refusal) {
		peer.net.Put(refusal);
		peer.drop = true;
	}
	void At(float delay, std::function<void()> fn) { tasks.push_back({clock + delay, std::move(fn)}); }
	// code empty: a refused command, only a toast
	void Error(const std::string& code, const std::string& text, Value e = Value::Table()) {
		if (!code.empty()) e.Set("code", code);
		e.Set("text", text);
		events.error(e);
	}
	void SetOptions(Value& args, const std::map<std::string, Value>& options) const {
		if (const auto text = world.optionsText(options)) args.Set("opt", *text);
	}
	void Say(const std::string& from, const std::string& text, const std::string& kind) {
		chat.push_back({from, text, kind});
		if (chat.size() > CHAT) chat.erase(chat.begin());
		events.chat();
	}
	void Gone() {
		shown.reset();
		chat.clear();
		events.room();
	}

	// the room (the host)
	std::string FirstRace() const { return world.catalog->sides.empty() ? "" : world.catalog->sides.front(); }
	const Map* FindMap(const std::string& name) const {
		for (const auto& m: world.catalog->maps) if (ShortName(m.name) == ShortName(name)) return &m;
		return nullptr;
	}
	int MapMax(const std::string& name) const {
		const auto* m = FindMap(name);
		return m == nullptr ? 4 : m->maxOpponents + 1;   // DESIGN: a map the game does not know
	}
	std::string FullMap(const std::string& name) const {
		if (const auto* m = FindMap(name)) return m->name;
		return name;   // Preserve an unknown vote so launch validation can reject it.
	}
	// PARITY: lua.nx2 lua/ui/lobby/lobby.lua:4508-4531 (the lobby shows each peer's measured ping). Here the host measures every
	// member; a member's row for the host shows its own. A message of its own: a whole room each time would redraw the page
	void Measure(Peer& p) {
		if (!p.joined || p.drop || p.waits || (p.measured && clock - p.pinged < PING)) return;
		p.waits = true;
		p.pinged = clock;
		p.net.Put(Message("ping"));
	}
	void Measured(Peer& p) {
		if (!p.waits) return;
		p.waits = false;
		p.measured = true;
		const int ms = static_cast<int>(std::lround((clock - p.pinged) * 1000.0f));
		if (auto* seat = room.Find(p.name); seat != nullptr && seat->ping != ms) seat->ping = ms;   // a new seat too
		else if (ms == p.ping) return;
		p.ping = ms;
		Value m = Message("pings");
		m.Set("name", p.name);
		m.Set("ms", ms);
		Broadcast(m);
		Ping(p.name, ms);
	}
	void Ping(const std::string& name, int ms) {
		if (!shown) return;
		if (name == me) mine = ms;
		if (auto* seat = shown->Find(name); seat != nullptr) seat->ping = ms;
		if (name == me) if (auto* seat = shown->Find(shown->host); seat != nullptr) seat->ping = ms;
		if (events.ping) events.ping();
	}
	void Show(Room r) {
		if (role == Role::Client) if (auto* seat = r.Find(r.host); seat != nullptr) seat->ping = mine;
		for (auto& p: r.players) p.faction = world.catalog->SideName(p.faction);   // a host of an earlier build may name it otherwise
		for (auto& v: r.votes) if (const auto a = v.answered.find(me); a != v.answered.end()) v.mine = a->second;
		shown = std::move(r);
		events.room();
	}
	void Broadcast(const Value& m) {
		for (auto& p: peers) p->net.Put(m);
	}
	void PushRoom() {
		Room copy = room;
		copy.rated = world.rated(room.options) && std::none_of(room.players.begin(), room.players.end(), [](const RoomPlayer& p) { return p.ai && p.difficulty == "cheating"; });
		for (auto& v: copy.votes) {
			v.needed = room.Humans() / 2 + 1;
			v.left = std::max(0, static_cast<int>(std::ceil(v.expires - clock)));
		}
		Value m = Message("room");
		m.Set("room", copy.ToValue());
		Broadcast(m);
		Show(std::move(copy));
	}
	void Announce(const std::string& from, const std::string& text, const char* kind) {
		Value m = Message("chat");
		m.Set("from", from);
		m.Set("text", text);
		m.Set("kind", kind);
		Broadcast(m);
		Say(from, text, kind);
	}
	void Sys(const char* key, const std::vector<std::string>& args = {}) { Announce(T("lobby.sender"), T(key, args), "system"); }
	void CancelCountdown(const char* key, const std::vector<std::string>& args = {}) {
		if (room.status != "countdown") return;
		room.status = "waiting";
		Sys(key, args);
		PushRoom();
	}

	// votes
	void Resolve(int id) {
		const auto it = std::find_if(room.votes.begin(), room.votes.end(), [id](const RoomVote& v) { return v.id == id; });
		if (it == room.votes.end()) return;
		const int n = room.Humans();
		const bool passed = it->yes * 2 > n, failed = it->no * 2 >= n && !passed;
		if (!passed && !failed && clock < it->expires) return;
		const RoomVote vote = *it;
		room.votes.erase(it);
		const std::vector<std::string> what = {vote.kind == "map" ? T("lobby.vote_map") : vote.key, vote.value.Text()};
		if (passed) {
			if (vote.kind == "map") ChangeMap(vote.value.Text());
			else room.options[vote.key] = vote.value;
			for (auto& p: room.players) p.ready = p.ai;
		}
		Sys(passed ? "lobby.vote_passed" : "lobby.vote_failed", what);
		CancelCountdown("lobby.cancel_vote");
		PushRoom();
	}
	void ChangeMap(const std::string& map) {
		room.map = map;
		room.max = MapMax(map);
		// PARITY: lua.nx2 lua/ui/lobby/lobby.lua:2126-2134: beyond the new map's seats a computer army goes and a player becomes
		// an observer. DESIGN: KT1 seats have no numbers, so the computer armies go first
		while (static_cast<int>(room.players.size()) > room.max) {
			if (room.DropAi()) continue;
			const auto name = room.players.back().name;
			room.players.pop_back();
			room.observers.push_back(name);
			Moved(name, true);
		}
	}
	// tells the room which kind of seat a member has now
	void Moved(const std::string& name, bool observer) {
		for (auto& peer: peers) if (peer->name == name) peer->observer = observer;
		Sys(observer ? "lobby.now_observer" : "lobby.now_player", {name});
	}
	void Propose(const std::string& by, const Value& a) {
		RoomVote vote;
		vote.kind = a.At("kind").Str();
		vote.key = a.At("key").Str();
		vote.value = a.At("value");
		// DESIGN: room for any option or map name, and votes enough for a full room, yet never more than a message carries
		constexpr size_t LONGEST = 200, MOST_VOTES = 32;
		if (vote.kind.size() > LONGEST || vote.key.size() > LONGEST || vote.value.IsTable() || vote.value.Text().size() > LONGEST || room.votes.size() >= MOST_VOTES) return;
		for (const auto& v: room.votes) {
			if (v.kind != vote.kind || (vote.kind != "map" && v.key != vote.key)) continue;
			return Tell(by, "", T("lobby.vote_open"));
		}
		const int id = nextVote++;
		vote.id = id;
		vote.by = by;
		vote.expires = clock + VOTE;
		vote.Answer(by, true);
		room.votes.push_back(vote);
		Sys("lobby.proposes", {by, vote.kind == "map" ? T("lobby.vote_map") : vote.key, vote.value.Text()});
		At(VOTE + 0.5f, [this, id] {   // DESIGN: just after it runs out
			Resolve(id);
			PushRoom();
		});
		Resolve(id);
		PushRoom();
	}

	// the start: the host restarts as the game host, the others as joiners
	std::string Password() const {
		static constexpr std::string_view LETTERS = "abcdefghjkmnpqrstuvwxyz23456789";
		std::string out;
		for (int i = 0; i < PASSWORD; ++i) out += LETTERS[world.pick(static_cast<int>(LETTERS.size()))];
		return out;
	}
	void StartMatch() {
		std::map<std::string, std::string> passwords;
		Config cfg;
		Room going = room;
		if (!room.ObserversAllowed()) going.observers.clear();   // the host agreed to it at the start (Room StartRefusal)
		cfg.slots = going.Slots(me, [&](const std::string& name) { return passwords[name] = Password(); });
		cfg.map = FullMap(room.map);
		cfg.options = room.options;
		// The match registry uses observers, and its default differs from the lobby's.
		cfg.options.erase("allow_observers");
		cfg.options["observers"] = Value(room.ObserversAllowed() ? 1 : 0);
		cfg.port = port + 1;
		cfg.watch = room.Observes(me);   // OBS-06: a host may observe the match it runs
		// The host draws once, before telling any peer to leave the room.
		if (RandomAtStart(cfg)) {
			const auto maps = RandomMaps(cfg, *world.catalog, {}, world.installed);
			if (maps.empty()) return CancelCountdown("skirmish.no_random_map");
			cfg.map = maps[world.pick(static_cast<int>(maps.size()))]->name;
		}
		// Check the resolved room before any participant is instructed to disconnect.
		if (const auto v = Check(cfg, *world.catalog); !v.ok)
			return CancelCountdown("lobby.cannot_start", {T(v.key.c_str(), {v.arg})});
		room.status = "started";                      // the options are frozen from here
		room.observers = std::move(going.observers);
		for (auto& p: peers) {
			if (p->observer && !room.Observes(p->name)) {
				Refuse(*p, Refusal("observers", T("lobby.refuse_kicked")));
				continue;
			}
			Value m = Message("start");
			m.Set("name", p->name);
			if (const auto word = passwords.find(p->name); word != passwords.end()) m.Set("password", word->second);
			m.Set("port", cfg.port);
			m.Set("wait", HOST_WAIT);
			p->net.Put(m);
		}
		starting = std::move(cfg);                    // once the joiners' messages have gone
		startAt = clock + 1.0f;
	}
	void Tick(int n, int gen) {
		if (room.status != "countdown" || room.gen != gen) return;
		if (n <= 0) return StartMatch();
		room.countdown = n;
		PushRoom();
		At(1.0f, [this, n, gen] { Tick(n - 1, gen); });
	}
	void BeginCountdown() {
		if (room.status != "waiting") return;
		room.status = "countdown";
		++room.gen;
		Sys("lobby.starting_in", {std::to_string(COUNT)});
		Tick(COUNT, room.gen);
	}

	// why not, to the one who asked alone
	void Tell(const std::string& who, const char* code, const std::string& text) {
		if (who == me) return Error(code, text);
		for (auto& peer: peers) {
			if (peer->name != who) continue;
			Value m = Message("chat");
			m.Set("from", "");
			m.Set("text", text);
			m.Set("kind", "error");
			peer->net.Put(m);
		}
	}

	// a command of a player (the host's own, or a peer's)
	void Apply(const std::string& who, const std::string& cmd, const Value& a) {
		if (const std::string why = room.Refusal(who, cmd); !why.empty()) {
			Tell(who, "", T(why.c_str()));
			return;
		}
		auto* p = room.Find(who);
		if (cmd == "say") {
			const auto text = a.At("text").Str();
			if (!text.empty() && (p != nullptr || room.Observes(who))) Announce(who, text.substr(0, LINE), "chat");
			return;
		}
		if (cmd == "ai") return Computer(who, a);
		if (cmd == "observe" || cmd == "seat") return Move(who, a.At("name").Str(who), cmd == "observe");
		if (cmd == "start") {                         // the host's alone, whether it plays or observes (OBS-06)
			if (who != room.host) return;
			const char* why = room.AllReady() ? room.StartRefusal(a.At("kick").Truthy()) : "lobby.all_ready";
			if (*why == '\0') BeginCountdown();
			else if (who == me) Error("", T(why));
			return;
		}
		if (p == nullptr) return;
		if (cmd == "ready") Ready(*p, a);
		else if (cmd == "faction" || cmd == "team" || cmd == "colour") {
			if (!Change(*p, cmd, a.At("value"))) return;
			p->ready = false;
			CancelCountdown("lobby.cancel_setting", {who});
			PushRoom();
		} else if (cmd == "propose") Propose(who, a);
		else if (cmd == "vote") {
			for (auto& v: room.votes) {
				if (v.id != a.At("id").Int(0)) continue;
				const int id = v.id;
				v.Answer(who, a.At("yes").Truthy());
				Resolve(id);
				PushRoom();
				break;
			}
		}
	}
	// an army's race, team or colour; false: not possible
	bool Change(RoomPlayer& p, const std::string& what, const Value& v) const {
		if (what == "faction") {
			const std::string side = world.catalog->SideName(v.Text());
			const auto& sides = world.catalog->sides;
			if (side != "Random" && std::find(sides.begin(), sides.end(), side) == sides.end()) return false;
			p.faction = side;
		}
		else if (what == "team") p.team = v.Int(1);
		else if (what == "colour") {
			const int colour = v.Int(0);
			if (colour < 1 || colour > MOST_ARMIES || room.ColourUsed(colour)) return false;
			p.colour = colour;
		} else return false;
		return true;
	}
	// The host's computer armies: do = add; or a name with remove, faction, team, colour, difficulty or level. PARITY: lua.nx2
	// lua/ui/lobby/lobby.lua:1120, 1144 (race, colour and team of a computer army are the host's), :674, 7092 (RemoveAI),
	// :678-679 (the slot menu lists the kinds of computer army). Its name is nobody's to choose there (:1923 AssignAINames).
	void Computer(const std::string& who, const Value& a) {
		if (who != room.host) return;
		const auto what = a.At("do").Str();
		if (what == "add") {
			if (const char* why = room.AddAi(); *why != '\0') return Error("", T(why));
			return PushRoom();
		}
		auto* p = room.Find(a.At("name").Str());
		if (p == nullptr || !p->ai) return;
		if (what == "remove") room.players.erase(room.players.begin() + (p - room.players.data()));
		else if (what == "difficulty") p->difficulty = a.At("value").Str() == "cheating" ? "cheating" : "normal";
		else if (what == "level") {
			const auto level = a.At("value").Str();
			if (std::find(AI_LEVEL_NAMES.begin(), AI_LEVEL_NAMES.end(), level) == AI_LEVEL_NAMES.end()) return;
			p->level = level;
		} else if (!Change(*p, what, a.At("value"))) return;
		PushRoom();
	}
	// observe: a player becomes an observer; seat: an observer takes a free seat. The host moves anyone, others only
	// themselves; an observer's own seat request is granted by the host at once. PARITY: lua.nx2
	// lua/ui/lobby/lobby.lua:5436-5447 (the requests), :7027 (ConvertObserverToPlayer), :652-655 (the host's
	// 'remove_to_observer').
	void Move(const std::string& by, const std::string& name, bool toObserver) {
		if (by != room.host && by != name) return;
		const char* why = toObserver ? room.ToObserver(name) : room.ToPlayer(name, FirstRace());
		if (*why != '\0') {
			if (by == me) Error("", T(why));
			return;
		}
		Moved(name, toObserver);
		CancelCountdown("lobby.cancel_setting", {name});
		PushRoom();
	}
	void Ready(RoomPlayer& p, const Value& a) {
		const bool yes = a.At("value").Truthy();
		if (yes) {
			const auto& opt = a.At("opt");
			const auto differs = CompareOptionTexts(world.optionsText(room.options), opt.IsNil() ? std::nullopt : std::optional(opt.Text()));
			if (differs) return RefuseReady(p, *differs);
		}
		p.ready = yes;
		if (!yes) CancelCountdown("lobby.cancel_unready", {p.name});
		PushRoom();
	}
	void RefuseReady(RoomPlayer& p, const OptionDifference& d) {
		p.ready = false;
		const std::string who = p.name, reason = T("lobby.refuse_options", {d.id, d.host, d.player});
		world.log("ready of " + who + " refused: option " + d.id + " differs (host " + d.host + ", player " + d.player + ")");
		Tell(who, "options", reason);
		Sys("lobby.refused_options", {who, d.id});
		PushRoom();
	}

	// the host's connections
	void Hello(Peer& peer, const Value& m) {
		const auto& game = m.At("game");
		const auto& engine = m.At("engine");
		world.log("hello from " + m.At("name").Text() + " (" + game.Text() + ", " + engine.Text() + ")");
		if (game.Str() != world.game || engine.Str() != world.engine) {
			Value e = Value::Table();
			e.Set("hostGame", world.game);
			e.Set("hostEngine", world.engine);
			e.Set("yourGame", game.Text());
			e.Set("yourEngine", engine.Text());
			return Refuse(peer, Refusal("version", T("lobby.refuse_version", {world.game, world.engine, game.Text(), engine.Text()}), std::move(e)));
		}
		const auto name = LobbyName(m.At("name").IsNil() ? "" : m.At("name").Text());
		if (!name.empty() && !room.Frozen()) room.YieldName(name);
		if (name.empty() || room.Find(name) != nullptr || room.Observes(name)) return Refuse(peer, Refusal("name", T("lobby.refuse_name")));
		// PARITY: lua.nx2 lua/ui/lobby/lobby.lua:7255-7261 (TryAddPlayer: with no slot free a human is made an observer,
		// whatever AllowObservers says)
		const bool full = static_cast<int>(room.players.size()) >= room.max;
		const bool spectate = m.At("spectate").Truthy() || (full && !room.Frozen());
		if (spectate) {
			if (const std::string why = room.AddObserver(name); !why.empty()) return Refuse(peer, Refusal("observer", T(why.c_str())));
		} else {
			if (full) {
				Value e = Value::Table();
				e.Set("players", static_cast<int>(room.players.size()));
				e.Set("max", room.max);
				return Refuse(peer, Refusal("full", T("lobby.refuse_full"), std::move(e)));
			}
			if (room.Frozen()) return Refuse(peer, Refusal("started", T("lobby.refuse_started")));
			room.players.push_back({name, FirstRace(), room.FreeTeam(), room.FreeColour()});
		}
		peer.name = name;
		peer.joined = true;
		peer.observer = spectate;
		Value w = Message("welcome");
		w.Set("name", name);
		if (spectate) w.Set("observer", true);
		peer.net.Put(w);
		Sys(spectate ? "lobby.joined_observer" : "lobby.joined", {name});
		PushRoom();
	}
	void Drop(const std::shared_ptr<Peer>& peer, bool lost) {
		std::erase(peers, peer);
		peer->net.socket.reset();
		if (!peer->joined) return;
		if (peer->observer) {
			std::erase(room.observers, peer->name);
			Sys("lobby.left", {peer->name});
		} else {
			std::erase_if(room.players, [&peer](const RoomPlayer& p) { return p.name == peer->name; });
			Sys(lost ? "lobby.left_lost" : "lobby.left", {peer->name});
			CancelCountdown("lobby.cancel_left", {peer->name});
		}
		PushRoom();
	}
	void PumpHost() {
		for (int i = 0; i < ACCEPTS; ++i) {
			auto socket = listener->Accept();
			if (socket == nullptr) break;
			world.log("accepted a connection");
			peers.push_back(std::make_shared<Peer>());
			peers.back()->net.socket = std::move(socket);
			peers.back()->since = clock;
		}
		const auto list = peers;
		for (const auto& peer: list) {
			for (const auto& m: peer->net.Read()) {
				const auto t = m.At("t").Str();
				if (t == "hello" && !peer->joined) Hello(*peer, m);
				else if (t == "pong") Measured(*peer);
				else if (t == "cmd" && peer->joined && m.At("a").IsTable()) Apply(peer->name, m.At("c").Text(), m.At("a"));
			}
			Measure(*peer);
			peer->net.Flush();
			if (peer->net.closed) Drop(peer, true);
			else if ((peer->drop && peer->net.out.empty()) || (!peer->joined && clock - peer->since > ANSWER)) Drop(peer, false);
		}
	}

	// the joiner
	void Fail(const std::string& code, const std::string& text, Value e = Value::Table()) {
		link.reset();
		role = Role::None;
		Gone();
		Error(code, text, std::move(e));
	}
	void PumpClient() {
		if (link == nullptr) return;
		if (link->state == State::Connecting) {
			if (link->net.socket->Connected()) {
				world.log("connected; sending hello");
				link->state = State::Joining;
				link->since = clock;
				Value m = Message("hello");
				m.Set("name", me);
				m.Set("game", world.game);
				m.Set("engine", world.engine);
				if (link->spectate) m.Set("spectate", true);
				link->net.Put(m);
			} else if (std::string why; link->net.socket->Failed(why)) {
				Fail("unreachable", T("lobby.cannot_connect", {link->host, std::to_string(link->port), why}), Place(link->host, link->port));
				return;
			} else {
				if (clock - link->since > CONNECT)
					Fail("unreachable", T("lobby.cannot_reach", {link->host, std::to_string(link->port)}), Place(link->host, link->port));
				return;
			}
		}
		for (const auto& m: link->net.Read()) {
			link->heard = clock;
			if (!Heard(m)) return;
		}
		link->net.Flush();
		if (link->net.closed && !closeAt) Fail("lost", T("lobby.lost_connection"));
		else if (link->state == State::Online && !closeAt && clock - link->heard > SILENT) Fail("lost", T("lobby.lost_connection"));
		else if (link->state == State::Joining && clock - link->since > ANSWER) Fail("unreachable", T("lobby.no_answer"), Place(link->host, link->port));
	}
	// false: the connection is over
	bool Heard(const Value& m) {
		const auto t = m.At("t").Str();
		if (t == "ping") {
			link->net.Put(Message("pong"));
			return true;
		}
		if (t == "pings") {
			Ping(m.At("name").Str(), m.At("ms").Int(-1));
			return true;
		}
		world.log("from the host: " + t);
		if (t == "welcome") link->state = State::Online;
		else if (t == "refuse") {
			Fail(m.At("code").Str("other"), m.At("reason").Str(T("lobby.refused")), m);
			return false;
		} else if (t == "room" && m.At("room").IsTable()) Show(Room::FromValue(m.At("room")));
		else if (t == "chat") Say(m.At("from").Text(), m.At("text").Text(), m.At("kind").Str());
		else if (t == "start") {
			closeAt = clock + 1.0f;
			Value e = m;
			e.Set("hostIP", link->host);
			if (e.At("wait").IsNil()) e.Set("wait", JOIN_WAIT);
			events.join(e);
		}
		return link != nullptr;
	}

	LobbyWorld world;
	std::string me;
	Role role = Role::None;
	float clock = 0.0f;
	int port = PORT, nextVote = 1;
	Room room;                                        // the host's own
	std::optional<Room> shown;                        // what the screen shows
	int mine = -1;                                    // a joiner's own ping to the host
	std::vector<LobbyChat> chat;
	std::unique_ptr<LobbyListener> listener;
	std::vector<std::shared_ptr<Peer>> peers;
	std::unique_ptr<Link> link;
	std::vector<Task> tasks;
	std::optional<Config> starting;                   // the host's start, held back
	float startAt = 0.0f;
	std::optional<float> closeAt;                     // the lobby's connections close once flushed
};

} // namespace KT1::Core::Front

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: a lobby room and its rules (code/LuaUI/frontend/lobby/room_rules.lua): players, observers, votes, frozen
// options, the start slots; and how it goes over the wire. No engine include.

#ifndef KT1_CORE_FRONT_ROOM_H
#define KT1_CORE_FRONT_ROOM_H

#include "Launch.h"

namespace KT1::Core::Front {

struct RoomPlayer {
	std::string name, faction;
	int team = 1, colour = 1;
	bool ready = false;
	int ping = -1;                               // ms to the host and back; the host's row: the reader's own. -1: not measured yet
	bool ai = false;                             // a computer army: the host's to set, always ready, no vote
	std::string difficulty, level;               // a computer army's, as Slot; empty: none
};
struct RoomVote {
	int id = 0;
	std::string kind, key, by, mine;             // mine: my own answer (yes, no), empty: none yet
	Value value;
	std::map<std::string, std::string> answered;
	int yes = 0, no = 0, needed = 0, left = 0;
	float expires = 0.0f;                        // the host's clock
	void Answer(const std::string& who, bool agree) {
		if (answered.emplace(who, agree ? "yes" : "no").second) ++(agree ? yes : no);
	}
};

struct Room {
	std::string name, host, map, status = "waiting";   // waiting, countdown, started
	int max = 0, countdown = 0, gen = 0;         // gen: which countdown
	std::map<std::string, Value> options;
	std::vector<RoomPlayer> players;
	std::vector<std::string> observers;
	std::vector<RoomVote> votes;
	std::optional<bool> rated;

	bool Frozen() const { return status != "waiting"; }
	RoomPlayer* Find(const std::string& who) {
		for (auto& p: players) if (p.name == who) return &p;
		return nullptr;
	}
	bool Observes(const std::string& who) const { return std::find(observers.begin(), observers.end(), who) != observers.end(); }
	int Humans() const { return static_cast<int>(std::count_if(players.begin(), players.end(), [](const RoomPlayer& p) { return !p.ai; })); }
	// a computer army's name nobody in the room has: a command names its army by it
	std::string FreeAiName() const {
		for (int i = 1; i <= MOST_ARMIES; ++i) if (!Taken(AiName(i))) return AiName(i);
		for (int i = 1;; ++i) if (const auto name = AiName(i) + std::to_string(i); !Taken(name)) return name;
	}
	bool AllReady() const { return players.size() >= 2 && std::all_of(players.begin(), players.end(), [](const RoomPlayer& p) { return p.ready; }); }
	bool ColourUsed(int c) const { return std::any_of(players.begin(), players.end(), [c](const RoomPlayer& p) { return p.colour == c; }); }
	int FreeColour() const {
		for (int c = 1; c <= MOST_ARMIES; ++c) if (!ColourUsed(c)) return c;
		return 1;
	}
	int FreeTeam() const {   // the lowest team number nobody has: a seat given up leaves its number free
		int t = 1;
		while (std::any_of(players.begin(), players.end(), [t](const RoomPlayer& p) { return p.team == t; })) ++t;
		return t;
	}
	// The host puts a computer army on a free seat. PARITY: lua.nx2 lua/ui/lobby/lobby.lua:678-679 (the host's slot menu) and
	// :570-608 (GetAIPlayerData: ready from the start, the first free colour). Level, difficulty and race as the setup
	// screen's "fill with computer armies" (Setup::FillWithAi).
	const char* AddAi() {
		if (Frozen()) return "lobby.options_frozen";
		if (static_cast<int>(players.size()) >= max) return "lobby.refuse_full";
		const auto option = [this](const char* key) {
			const auto o = options.find(key);
			return o == options.end() ? std::string() : o->second.Text();
		};
		RoomPlayer p;
		p.name = FreeAiName();
		p.faction = "Random";
		p.team = FreeTeam();
		p.colour = FreeColour();
		p.ready = p.ai = true;
		p.difficulty = option("ai_difficulty") == "cheating" ? "cheating" : "normal";
		p.level = option("ai_level");
		players.push_back(std::move(p));
		return "";
	}
	// the last computer army goes; false: there is none
	bool DropAi() {
		const auto it = std::find_if(players.rbegin(), players.rend(), [](const RoomPlayer& p) { return p.ai; });
		if (it == players.rend()) return false;
		players.erase(std::next(it).base());
		return true;
	}
	// a person's name wins: a computer army that has it takes another
	void YieldName(const std::string& name) {
		if (auto* p = Find(name); p != nullptr && p->ai) p->name = FreeAiName();
	}
	// why `who` may not do `cmd`: a string key; empty: allowed
	const char* Refusal(const std::string& who, const std::string& cmd) const {
		if (cmd == "ai") return Frozen() ? "lobby.options_frozen" : "";   // the host's alone, whether it plays or observes (Lobby::Computer)
		static const std::set<std::string> changes = {"propose", "vote", "faction", "team", "colour", "ready"};
		if (!changes.contains(cmd)) return "";
		if (Observes(who)) return "lobby.observer_only";
		return Frozen() && cmd != "ready" ? "lobby.options_frozen" : "";
	}
	bool ObserversAllowed() const {
		const auto allow = options.find("allow_observers");
		return allow != options.end() && allow->second.Int(0) != 0;   // PARITY: lua.nx2 lua/ui/lobby/lobbyOptions.lua:361, 365 AllowObservers, default No
	}
	const char* AddObserver(const std::string& who) {
		if (Observes(who) || Find(who) != nullptr) return "lobby.refuse_name";   // one name, one seat of either kind
		// Seated whatever allow_observers says: the option counts at the start only (StartRefusal).
		// No observer cap. PARITY: lua.nx2 lua/ui/lobby/lobby.lua:7217 (TryAddObserver: gameInfo.Observers is an open list,
		// a new observer takes the next free index, no limit); the engine's client limit stays.
		if (Frozen()) return "lobby.refuse_started";
		observers.push_back(who);
		return "";
	}
	// a seated player becomes an observer. PARITY: lua.nx2 lua/ui/lobby/lobby.lua:652-655 (the host's slot menu
	// 'remove_to_observer') and :6983 (ConvertPlayerToObserver: the seat is freed, the player is appended to the
	// observers, whatever AllowObservers says). KT1 also refuses it once the room is frozen.
	const char* ToObserver(const std::string& who) {
		if (Frozen()) return "lobby.refuse_started";
		const auto it = std::find_if(players.begin(), players.end(), [&who](const RoomPlayer& p) { return p.name == who && !p.ai; });
		if (it == players.end()) return "lobby.refuse_name";
		players.erase(it);
		observers.push_back(who);
		return "";
	}
	// an observer takes a free seat. PARITY: lobby.lua:5436-5447 (an observer's request to the host) and :7027
	// (ConvertObserverToPlayer: refused when the seat is taken, else default options and the first free colour).
	// KT1 seats have no numbers: a free seat is fewer players than the map's maximum. With none free a computer army gives
	// its seat up (lobby.lua:7032-7041).
	const char* ToPlayer(const std::string& who, const std::string& faction) {
		if (Frozen()) return "lobby.refuse_started";
		if (!Observes(who)) return "lobby.refuse_name";
		if (static_cast<int>(players.size()) >= max && !DropAi()) return "lobby.refuse_full";
		std::erase(observers, who);
		players.push_back({who, faction, FreeTeam(), FreeColour()});
		return "";
	}
	// why the host may not start with the observers it has; kick: the host agreed that they go. PARITY: lua.nx2
	// lua/ui/lobby/lobby.lua:2191-2235 (TryLaunch: with observers off an observing host cannot launch; other observers
	// are removed once the host says yes)
	const char* StartRefusal(bool kick) const {
		if (ObserversAllowed() || observers.empty()) return "";
		if (Observes(host)) return "lobby.host_needs_seat";
		return kick ? "" : "lobby.refuse_observing";
	}
	// the start: players, then observers; each remote one with a password
	std::vector<Slot> Slots(const std::string& me, const std::function<std::string(const std::string&)>& password) const {
		std::vector<Slot> out;
		for (const auto& p: players) {
			Slot s;
			s.kind = p.ai ? "ai" : p.name == me ? "me" : "human";
			s.name = p.name;
			s.faction = p.faction;
			s.team = p.team;
			s.colour = p.colour;
			if (p.ai) {
				s.difficulty = p.difficulty;
				s.level = p.level;
			}
			if (s.kind == "human") s.password = password(p.name);
			out.push_back(std::move(s));
		}
		for (const auto& o: observers) {
			Slot s;
			s.kind = "observer";
			s.name = o;
			if (o != me) s.password = password(o);
			out.push_back(std::move(s));
		}
		return out;
	}

	Value ToValue() const {
		Value out = Value::Table(), list = Value::Table();
		out.Set("id", 1);
		out.Set("name", name);
		out.Set("host", host);
		out.Set("map", map);
		out.Set("max", max);
		out.Set("status", status);
		if (status == "countdown") out.Set("countdown", countdown);
		for (const auto& [key, value]: options) list.Set(key, value);
		out.Set("options", std::exchange(list, Value::Table()));
		for (const auto& p: players) list.Set(list.Length() + 1, PlayerValue(p));
		out.Set("players", std::exchange(list, Value::Table()));
		for (const auto& o: observers) list.Set(list.Length() + 1, o);
		out.Set("observers", std::exchange(list, Value::Table()));
		for (const auto& v: votes) list.Set(list.Length() + 1, VoteValue(v));
		out.Set("votes", std::move(list));
		if (rated) out.Set("rated", *rated);
		return out;
	}
	static Room FromValue(const Value& v) {
		Room out;
		out.name = v.At("name").Str();
		out.host = v.At("host").Str();
		out.map = v.At("map").Str();
		out.max = std::clamp(v.At("max").Int(0), 0, MOST_ARMIES);   // the seats are drawn one by one
		out.status = v.At("status").Str("waiting");
		out.countdown = v.At("countdown").Int(0);
		for (const auto& [key, value]: v.At("options").entries) if (key.kind == Value::Kind::String) out.options[key.s] = value;
		for (int i = 1; i <= v.At("players").Length(); ++i) {
			const auto& p = v.At("players").At(i);
			out.players.push_back({p.At("name").Str(), p.At("faction").Str(), p.At("team").Int(1), p.At("colour").Int(1), p.At("ready").Truthy(), p.At("ping").Int(-1),
				p.At("ai").Truthy(), p.At("difficulty").Str(), p.At("level").Str()});
		}
		for (int i = 1; i <= v.At("observers").Length(); ++i) out.observers.push_back(v.At("observers").At(i).Str());
		for (int i = 1; i <= v.At("votes").Length(); ++i) out.votes.push_back(ReadVote(v.At("votes").At(i)));
		if (v.At("rated").kind == Value::Kind::Bool) out.rated = v.At("rated").b;
		return out;
	}

private:
	bool Taken(const std::string& who) const {
		return Observes(who) || std::any_of(players.begin(), players.end(), [&who](const RoomPlayer& p) { return p.name == who; });
	}
	static Value PlayerValue(const RoomPlayer& p) {
		Value out = Value::Table();
		out.Set("name", p.name);
		out.Set("faction", p.faction);
		out.Set("team", p.team);
		out.Set("colour", p.colour);
		out.Set("ready", p.ready);
		out.Set("ping", p.ping);
		if (p.ai) out.Set("ai", true);
		if (!p.difficulty.empty()) out.Set("difficulty", p.difficulty);
		if (!p.level.empty()) out.Set("level", p.level);
		return out;
	}
	static Value VoteValue(const RoomVote& v) {
		Value out = Value::Table(), answered = Value::Table();
		for (const auto& [who, answer]: v.answered) answered.Set(who, answer);
		out.Set("id", v.id);
		out.Set("kind", v.kind);
		if (!v.key.empty()) out.Set("key", v.key);
		out.Set("value", v.value);
		out.Set("by", v.by);
		out.Set("yes", v.yes);
		out.Set("no", v.no);
		out.Set("needed", v.needed);
		out.Set("left", v.left);
		out.Set("answered", std::move(answered));
		if (!v.mine.empty()) out.Set("mine", v.mine);
		return out;
	}
	static RoomVote ReadVote(const Value& v) {
		RoomVote out;
		out.id = v.At("id").Int(0);
		out.kind = v.At("kind").Str();
		out.key = v.At("key").Str();
		out.value = v.At("value");
		out.by = v.At("by").Str();
		out.yes = v.At("yes").Int(0);
		out.no = v.At("no").Int(0);
		out.needed = v.At("needed").Int(0);
		out.left = v.At("left").Int(0);
		for (const auto& [who, answer]: v.At("answered").entries) out.answered[who.Text()] = answer.Str();
		return out;
	}
};

// the first option two canonical option texts (mch_logic.lua SimText) differ in; none: the same
struct OptionDifference { std::string id, host, player; };
inline std::optional<OptionDifference> CompareOptionTexts(const std::optional<std::string>& host, const std::optional<std::string>& player) {
	if (host == player) return std::nullopt;
	const auto parse = [](const std::optional<std::string>& text) {
		std::map<std::string, std::string> out;
		for (const auto& part: Split(text.value_or("nil"), ';')) {
			const size_t eq = part.find('=');
			if (eq != std::string::npos && eq > 0) out[part.substr(0, eq)] = part.substr(eq + 1);
		}
		return out;
	};
	const auto a = parse(host), b = parse(player);
	std::set<std::string> ids;
	for (const auto& [id, value]: a) ids.insert(id);
	for (const auto& [id, value]: b) ids.insert(id);
	const auto get = [](const auto& m, const std::string& id) { return m.contains(id) ? m.at(id) : std::string("nil"); };
	for (const auto& id: ids) if (get(a, id) != get(b, id)) return OptionDifference{id, get(a, id), get(b, id)};
	return OptionDifference{"?", "nil", "nil"};
}

// a player's name as the lobby takes it
inline std::string LobbyName(const std::string& given) {
	constexpr size_t LONGEST = 24;               // DESIGN: the name field's length
	std::string out;
	for (const char c: given) if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-') out += c;
	return out.substr(0, LONGEST);
}

} // namespace KT1::Core::Front

#endif

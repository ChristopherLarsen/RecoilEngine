/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the chat rules (code/LuaUI/hud/chat_logic.lua; brief relations-chat-pings-setup.md part 2, UI-GAP-027, UI-355, UI-357).

#ifndef KT1_CORE_HUD_CHAT_H
#define KT1_CORE_HUD_CHAT_H

#include "Game/KT1/Core/HudClockbar/Speed.h"
#include "Game/KT1/Core/HudKit/Format.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::HudChat {

using HudKit::Fmt;
using HudKit::Lower;
using HudKit::Trim;

constexpr float FONT_MIN = 12, FONT_MAX = 18, FONT_DEFAULT = 14;   // REQ relations-chat-pings-setup.md part 2; the default PLACEHOLDER
constexpr float FADE_MIN = 5, FADE_MAX = 30, FADE_DEFAULT = 15;    // REQ relations-chat-pings-setup.md part 2; 15 s UI-SPEC 11.2. KT1 lint: allow frame-literal seconds
constexpr size_t SCROLLBACK = 200;        // PLACEHOLDER: lines kept for the window
constexpr int WINDOW_LINES = 20;          // PLACEHOLDER: lines shown while the window is open
constexpr int FEED_LINES = 8;             // PLACEHOLDER
constexpr int HINT_ROWS = 5;              // PLACEHOLDER (UI-357: a few rows at a time)
constexpr float QUICK_SHARE = 0.25f;      // REQ UI-SPEC 11.2: the quick share
constexpr std::array<const char*, 4> TAUNTS = {"Is that all you have?", "Nice try.", "Better luck next match.", "Still standing."};   // DESIGN (original text)

struct Target {
	enum class Kind { All, Allies, Player } kind = Kind::All;
	std::string name = {};
	int id = -1, team = -1;   // the resolved player, never a prefix after selection
	bool operator==(const Target&) const = default;
};
struct Action {
	enum class Kind { None, Say, Whisper, GiftUnits, GiftResources, Mute, Unmute, Clear, Taunt, Recall, ToEngineers, Error, Help, Engine, Seek, Console, Session, Recipient } kind = Kind::None;
	std::string text = {}, name = {};
	bool allies = false;
	std::optional<float> share = {};
	enum class Resource { Both, Material, Power } resource = Resource::Both;
	std::optional<Target> saved = {};
	bool Gift() const { return kind == Kind::GiftUnits || kind == Kind::GiftResources; }
	bool Addressed() const { return !name.empty() && (Gift() || kind == Kind::Whisper || kind == Kind::Recipient); }
};

// Only a fresh command can search by prefix. At dispatch the recipient must
// still play under this exact ID/name. A gift must still go to the same army.
inline bool Eligible(int player, int self, bool active, bool plays) {
	return player >= 0 && player != self && active && plays;
}
inline bool Deliverable(const Action& action, const Target& live, bool canGift) {
	if (!action.Addressed() || live.kind != Target::Kind::Player || live.id < 0 || live.name != action.name) return false;
	if (action.saved && (action.saved->id != live.id || action.saved->name != live.name)) return false;
	return !action.Gift() || (canGift && live.team >= 0 && (!action.saved || action.saved->team == live.team));
}
struct Context {
	Target target = {};
	bool spectator = false;
	std::vector<std::string> players = {};
	int roll = 1;
	bool console = false;   // port 27-023: console mode, every line is an engine command
	bool replay = false;
	int frame = 0;
	bool multiplayer = false;
	bool defeated = false;  // no army left: a player's chat, without the commands an army needs
};

// A literal spelling outranks a folded name, which outranks a prefix.
// A tie at the best rank is never resolved by roster order.
inline std::optional<std::string> FindPlayer(const std::vector<std::string>& players, const std::string& query) {
	const auto literal = Trim(query);
	if (literal.empty()) return std::nullopt;
	const auto q = Lower(literal);
	enum class Match { None, Prefix, Folded, Literal };
	Match best = Match::None;
	const std::string* hit = nullptr;
	for (const auto& n: players) {
		const auto name = Lower(n);
		if (!HudKit::StartsWith(name, q)) continue;
		const auto rank = n == literal ? Match::Literal : name == q ? Match::Folded : Match::Prefix;
		if (rank < best) continue;
		hit = rank == best ? nullptr : &n;
		best = rank;
	}
	if (hit == nullptr) return std::nullopt;
	return *hit;
}

struct Split { std::string first, rest; };
inline Split FirstWord(const std::string& s) {
	size_t i = 0;
	while (i < s.size() && !HudKit::Space(s[i])) ++i;
	size_t j = i;
	while (j < s.size() && HudKit::Space(s[j])) ++j;
	return {s.substr(0, i), s.substr(j)};
}

inline Action NoPlayer(const std::string& q) { return {Action::Kind::Error, q.empty() ? "Name a player." : "No player " + q + "."}; }
inline Action Saved(const Context& ctx, Action::Kind kind, const std::string& text = {}) {
	if (ctx.spectator) return {Action::Kind::Error, "Observers cannot whisper."};
	const auto& target = ctx.target;
	if (target.id < 0 || target.name.empty() || std::count(ctx.players.begin(), ctx.players.end(), target.name) != 1) return NoPlayer(target.name);
	Action a{kind, text, target.name};
	a.saved = target;
	return a;
}
inline Action Whisper(const Context& ctx, const std::string& who, const std::string& text) {
	if (ctx.spectator) return {Action::Kind::Error, "Observers cannot whisper."};
	const auto n = FindPlayer(ctx.players, who);
	if (!n) return NoPlayer(who);
	if (Trim(text).empty()) return {Action::Kind::Recipient, {}, *n};
	return {Action::Kind::Whisper, Trim(text), *n};
}
inline Action Named(Action::Kind kind, const Context& ctx, const std::string& who) {
	const auto n = FindPlayer(ctx.players, who);
	if (!n) return NoPlayer(who);
	return {kind, {}, *n};
}
inline std::optional<float> Share(const std::string& word) {      // "50" or "0.5"
	char* end = nullptr;
	const auto trimmed = Trim(word);
	const float s = std::strtof(trimmed.c_str(), &end);
	if (trimmed.empty() || *end != 0 || !std::isfinite(s)) return std::nullopt;
	constexpr float PERCENT = 100.0f;                              // DESIGN: percent
	return std::clamp(s > 1.0f ? s / PERCENT : s, 0.0f, 1.0f);
}

// port 18-115 (taunt.lua): "/taunt" a preset by the roll, "/taunt N" preset N (1-based; out of range: an error), any other
// text as typed
inline Action Taunt(const std::string& rest, int roll) {
	if (rest.empty()) return {Action::Kind::Taunt, TAUNTS[static_cast<size_t>(roll - 1) % TAUNTS.size()]};
	if (std::all_of(rest.begin(), rest.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; })) {
		const long n = rest.size() > 3 ? 0 : std::strtol(rest.c_str(), nullptr, 10);   // DESIGN: more than three digits is out of range
		if (n < 1 || n > static_cast<long>(TAUNTS.size())) return {Action::Kind::Error, Fmt("Taunts are numbered 1 to %d.", static_cast<int>(TAUNTS.size()))};
		return {Action::Kind::Taunt, TAUNTS[static_cast<size_t>(n - 1)]};
	}
	return {Action::Kind::Taunt, rest};
}

// RR-10: with other people in the match, console mode runs only these: they change the picture, the sound or the log on this
// computer and nothing else. The engine's take, controlunit, aikill, spectator and the rest have no counterpart in the original
constexpr std::array<const char*, 11> SHARED_CONSOLE = {"clock", "debuginfo", "echo", "fps", "fullscreen",   // DESIGN
	"hideinterface", "info", "mutesound", "screenshot", "speed", "vsync"};
inline bool ConsoleAllows(const std::string& word) {
	return std::any_of(SHARED_CONSOLE.begin(), SHARED_CONSOLE.end(), [&](const char* c) { return word == c; });
}

// one typed line as an action; an unknown /command is a local error and is never sent (DS-000192); a lone / is chat
inline Action Parse(const std::string& typed, const Context& ctx) {
	auto text = Trim(typed);
	if (text.empty()) return {};
	if (ctx.console) {   // port 27-023: console mode runs the line as an engine command, but these words stay chat's own
		const auto bare = text[0] == '/' ? text.substr(1) : text;
		const auto word = Lower(FirstWord(bare).first);
		if (word == "console" || word == "clear" || word == "help") text = "/" + bare;
		else if (ctx.multiplayer && (!ConsoleAllows(word) || bare.find_first_of("\r\n") != std::string::npos))
			return {Action::Kind::Error, "In a match with other players the console runs display commands only."};
		else return {Action::Kind::Engine, Trim(bare)};
	}
	if (text[0] == '/') {
		size_t i = 1;
		while (i < text.size() && (std::isalpha(static_cast<unsigned char>(text[i])) != 0 || text[i] == '-')) ++i;
		const auto word = Lower(text.substr(1, i - 1)), rest = Trim(text.substr(i));
		const auto [who, more] = FirstWord(rest);
		using K = Action::Kind;
		if (word == "all" || word == "allies" || word == "team") return {rest.empty() ? K::Recipient : K::Say, rest, {}, word != "all"};
		if (word == "whisper" || word == "w" || word == "pm") return Whisper(ctx, who, more);
		if ((ctx.spectator && word == "taunt") || ((ctx.spectator || ctx.defeated) && (word == "gift-units" || word == "gift-resources" || word == "recall" || word == "surrender")))
			return {K::Error, ctx.spectator ? "This command is unavailable to observers." : "Your army is out of the match."};
		if (word == "gift-units") return rest.empty() ? Action{K::GiftUnits} : Named(K::GiftUnits, ctx, rest);
		if (word == "gift-resources") {
			// The percentage-first syntax selects one resource. Keep the existing player-first quick share.
			const auto [type, recipient] = FirstWord(more);
			const auto key = Lower(type);
			if (key == "mass" || key == "m" || key == "energy" || key == "e") {
				int percent = 0;
				const auto [end, error] = std::from_chars(who.data(), who.data() + who.size(), percent);
				if (error != std::errc{} || end != who.data() + who.size() || percent < 1 || percent > 100)
					return {K::Error, "Give a percentage from 1 to 100."};
				auto a = recipient.empty() && ctx.target.kind == Target::Kind::Player
					? Saved(ctx, K::GiftResources) : Named(K::GiftResources, ctx, recipient);
				if (a.kind != K::GiftResources) return a;
				a.share = static_cast<float>(percent) / 100.0f;
				a.resource = (key == "m" || key == "mass") ? Action::Resource::Material : Action::Resource::Power;
				return a;
			}
			if (who.empty()) return NoPlayer(who);
			auto a = Named(K::GiftResources, ctx, who);
			if (a.kind == K::GiftResources && !more.empty()) {
				a.share = Share(more);
				if (!a.share) return {K::Error, "Give a resource share, as /gift-resources Ann 50."};
			}
			return a;
		}
		if (word == "mute") return Named(K::Mute, ctx, rest);
		if (word == "unmute") return Named(K::Unmute, ctx, rest);
		if (word == "console") return {K::Console};   // port 27-023: toggles console mode
		if (word == "clear") return {K::Clear};
		if (word == "help") return {K::Help};
		if (ctx.multiplayer && (word == "pause" || word == "resume" || word == "speed" || word == "save" || word == "load" || word == "restart" || word == "end-mission"))
			return {K::Error, "This command requires a single-player match."};
		if (word == "pause" || word == "resume") return {K::Engine, word == "pause" ? "pause 1" : "pause 0"};
		if (word == "speed") {
			char* end = nullptr;
			const float speed = std::strtof(rest.c_str(), &end);
			if (*end != 0 || !std::isfinite(speed) || speed <= 0.0f) return {K::Error, "Give a speed, as /speed 2."};
			return {K::Engine, "setspeed " + rest};
		}
		if (word == "to-tick") {
			if (!ctx.replay) return {K::Error, "Jumping to a tick is only available in replays."};
			int tick = 0;
			const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), tick);
			if (error != std::errc{} || end != rest.data() + rest.size() || tick < 0)
				return {K::Error, "Give a replay tick, as /to-tick 1000."};
			if (tick <= ctx.frame) return {K::Error, "Choose a tick ahead of the current one."};
			// the replay bar's fast-forward takes it (text: the frame); it pauses there and gives the user's speed back
			return {K::Seek, std::to_string(tick)};
		}
		if (word == "to-engineers") return {K::ToEngineers};
		// Session actions need the game menu's eligibility, save metadata and confirmation paths.
		if (word == "save" || word == "load" || word == "restart" || word == "end-mission")
			return ctx.replay ? Action{K::Error, "Unavailable during replay."} : Action{K::Session, word, rest};
		if (word == "debug") return {K::Engine, "debug"};

		if (word == "taunt") return Taunt(rest, ctx.roll);
		if (word == "recall" || word == "surrender") return {K::Recall};   // surrender: the on-screen name (owner 2026-11-08)
		if (const auto name = FirstWord(Trim(text.substr(1))).first; !name.empty())
			return {K::Error, "There is no command /" + name + ". /help lists them."};
	}
	if (ctx.target.kind == Target::Kind::Player) return Saved(ctx, Action::Kind::Whisper, text);
	return {Action::Kind::Say, text, {}, ctx.target.kind == Target::Kind::Allies};
}

// UIA-091: an observer in a live game reaches observers only
inline std::string SayCommand(const Action& a, bool liveObserver) {
	if (liveObserver) return "say s:" + a.text;
	return std::string("say ") + (a.allies ? "a:" : "") + a.text;
}

inline std::string CameraAudience(const Action& a, bool liveObserver) {
	if (liveObserver) return "spectators";
	if (a.allies) return "allies";
	// SendNetChat also honors channel prefixes on manually entered lines.
	if (a.text.size() >= 2 && a.text[1] == ':') {
		if (a.text[0] == 'a' || a.text[0] == 'A') return "allies";
		if (a.text[0] == 's' || a.text[0] == 'S') return "spectators";
	}
	return "";
}

inline Target NextTarget(const Target& cur, const std::vector<std::string>& players, bool spectator) {
	using K = Target::Kind;
	if (cur.kind == K::All) return {K::Allies};
	if (spectator || players.empty()) return {};
	if (cur.kind == K::Allies) return {K::Player, players[0]};
	const auto i = std::find(players.begin(), players.end(), cur.name);
	return i == players.end() || i + 1 == players.end() ? Target{} : Target{K::Player, *(i + 1)};
}
// PARITY (ChatFeedInterface): a feed row fades out over its last min(2, fade/2) seconds, then goes
inline float FeedOpacity(float age, float fade) {
	const float ramp = std::min(2.0f, fade / 2.0f);
	if (age >= fade) return 0.0f;
	return age <= fade - ramp ? 1.0f : (fade - age) / ramp;
}
// PARITY (ChatController.ActivateChat): the default channel flips with Shift; Enter is the default, Shift+Enter the other
inline bool ToAllies(bool defaultAllies, bool shift) { return defaultAllies != shift; }
inline std::string TargetLabel(const Target& t, bool liveObserver = false) {
	if (liveObserver && t.kind != Target::Kind::Player) return "Observers:";
	return t.kind == Target::Kind::All ? "All:" : t.kind == Target::Kind::Allies ? "Allies:" : "To " + t.name + ":";
}

// port 27-023: the console's typed lines, newest last. Up goes to older lines, Down to newer ones and back to the line being typed.
constexpr size_t CONSOLE_HISTORY = 50;    // DESIGN: lines kept (owner brief 2026-12-14)
constexpr size_t SENT_HISTORY = 32;       // PARITY: the original keeps the last 32 sent lines (ChatEditInterface MaxCommandHistorySize)
struct History {
	std::deque<std::string> lines = {};
	int at = -1;                          // -1: the line being typed
	std::string draft = {};
	size_t cap = CONSOLE_HISTORY;         // lines kept

	void Push(const std::string& line) {
		at = -1;
		draft.clear();
		const auto t = Trim(line);
		if (t.empty() || (!lines.empty() && lines.back() == t)) return;
		lines.push_back(t);
		while (lines.size() > cap) lines.pop_front();
	}
	// Up: the next older line, kept at the oldest; the line typed so far is kept for the way back
	std::optional<std::string> Older(const std::string& current) {
		if (lines.empty()) return std::nullopt;
		if (at < 0) {
			draft = current;
			at = static_cast<int>(lines.size());
		}
		at = std::max(0, at - 1);
		return lines[static_cast<size_t>(at)];
	}
	// Down: the next newer line, then the draft
	std::optional<std::string> Newer() {
		if (at < 0) return std::nullopt;
		if (++at >= static_cast<int>(lines.size())) {
			at = -1;
			return draft;
		}
		return lines[static_cast<size_t>(at)];
	}
};

struct Command { const char *name, *args, *desc; };
constexpr std::array<Command, 22> COMMANDS = {{   // DESIGN (original text), sorted by name
	{"all", "[message]", "Chat goes to everyone"},
	{"allies", "[message]", "Chat goes to your team"},
	{"clear", "", "Empty the chat window"},
	{"console", "", "Toggle console mode: lines run as engine commands"},   // port 27-023
	{"gift-resources", "<percent> <mass|energy> [player]", "Give a share of your stored resources"},
	{"gift-units", "[player]", "Give the selection to an ally"},
	{"debug", "", "Show the engine debug overlay"},
	{"end-mission", "", "End the mission"},
	{"help", "", "List the commands"},
	{"load", "[name]", "Load a saved game"},
	{"mute", "<player>", "Mute a player for this game"},
	{"pause", "", "Pause the game"},
	{"recall", "", "Vote yes on a team recall vote"},
	{"restart", "", "Restart the game"},
	{"resume", "", "End a pause"},
	{"save", "[name]", "Save the game"},
	{"speed", "<factor>", "Set the game speed"},
	{"taunt", "[number]", "Send a taunt"},
	{"to-engineers", "", "Keep only the engineers of the selection"},   // port 17-113
	{"to-tick", "<tick>", "Jump forward to a replay tick and pause"},
	{"unmute", "<player>", "Unmute a player"},
	{"whisper", "<player> [message]", "Send to one player"},
}};
inline std::vector<Command> Hints(const std::string& text) {
	std::vector<Command> out;
	if (text.empty() || text[0] != '/' || std::any_of(text.begin(), text.end(), HudKit::Space)) return out;
	const auto q = Lower(text.substr(1));
	for (const auto& c: COMMANDS) if (HudKit::StartsWith(c.name, q)) out.push_back(c);
	return out;
}

// UI-355 Tab: completes a command or a player name; on its own result it cycles the candidates
struct Cycle { std::string head, result; std::vector<std::string> list; size_t i = 0; };
inline std::optional<Cycle> Complete(const std::string& text, const std::vector<std::string>& players, const std::optional<Cycle>& cycle) {
	if (cycle && cycle->result == text) {
		auto c = *cycle;
		c.i = (c.i + 1) % c.list.size();
		c.result = c.head + c.list[c.i];
		return c;
	}
	size_t i = text.size();
	while (i > 0 && !HudKit::Space(text[i - 1])) --i;
	Cycle c{text.substr(0, i), {}, {}, 0};
	const auto word = text.substr(i);
	if (c.head.empty() && !word.empty() && word[0] == '/') {
		c.head = "/";
		for (const auto& h: Hints(word)) c.list.emplace_back(h.name);
	} else if (!word.empty()) {
		for (const auto& n: players) if (HudKit::StartsWith(Lower(n), Lower(word))) c.list.push_back(n);
	}
	if (c.list.empty()) return std::nullopt;
	c.result = c.head + c.list[0];
	return c;
}

// a line that starts with a log tag, "[KT1 defs] ...": never an answer to a typed console line
inline bool IsLog(std::string_view msg) {
	msg.remove_prefix(std::min(msg.find_first_not_of(" \t"), msg.size()));
	if (msg.starts_with("Warning: [")) msg.remove_prefix(sizeof("Warning: ") - 1);
	return msg.starts_with("[");
}
// Dev/test mode retains diagnostics for history. Only the explicit display option echoes them in the live feed.
inline bool ShowLine(bool diagnostic, bool open, bool echo = false) { return open || !diagnostic || echo; }

// A page counts wrapped rows, not messages. Keep it clear of the controls
// below and the newest alert above even with a raised chat window.
struct Page { int rows, lift; };
constexpr int CHAT_CONTROLS = 344;   // DESIGN: Glass layout C feed bottom, dp
inline Page ChatPage(int height, int fontHeight, int lift, bool open) {
	constexpr int alerts = 210;   // DESIGN: layout C, dp
	const int available = std::max(fontHeight, height - CHAT_CONTROLS - alerts);
	const int offset = std::clamp(lift, 0, std::max(0, available - fontHeight));
	return {std::min(open ? WINDOW_LINES : FEED_LINES, (available - offset) / fontHeight), offset};
}

// DESIGN #652, L25023. On compact Glass layouts the passive feed can cover the Move sign
// left of centre. At 1536 dp across the feed starts at 728 dp, beyond its full pulse.
// Reserve the pulse above mid-screen, budgeting a full page so incoming lines never move it.
inline Page GlassChatPage(int width, int height, int fontHeight, int lift, bool open, bool positioned) {
	constexpr int clearWidth = 1536, halfBand = 52;   // DESIGN: dp, including pixel rounding
	const auto page = ChatPage(height, fontHeight, lift, open);
	if (open || positioned || width >= clearWidth) return page;
	const int middle = (height + 1) / 2;
	const int bottom = height - CHAT_CONTROLS - page.lift;
	if (bottom - page.rows * fontHeight > middle + halfBand) return page;
	return ChatPage(height, fontHeight, std::max(lift, middle + halfBand - CHAT_CONTROLS), false);
}

// An active caption may run below the alert budget. Trim old rows from the raised feed first.
inline int GlassCaptionRows(Page page, int height, int fontHeight, int captionBottom) {
	constexpr int gap = 4;   // DESIGN: dp between the caption and the oldest message
	const int room = height - CHAT_CONTROLS - page.lift - captionBottom - gap;
	return std::clamp(room / fontHeight, 1, page.rows);
}

// dev and test runs keep the log lines
inline bool LogOption(const std::string& key, const std::string& value) {
	return !value.empty() && value != "0" && (key.ends_with("_test") || key.starts_with("dev") || key == "e2e" || key.starts_with("ui_test"));
}

// An observer's name may include a bracketed clan tag. Match the complete engine label.
inline std::optional<std::string> ObserverLine(const std::string& msg, const std::string& name) {
	for (const char* suffix: {"] ", " (replay)] "}) {
		const auto prefix = "[" + name + suffix;
		if (msg.starts_with(prefix)) return "<" + name + "> " + msg.substr(prefix.size());
	}
	return std::nullopt;
}

// "<name> rest"; nothing without a sender
inline std::optional<Split> Sender(const std::string& msg) {
	if (msg.empty() || msg[0] != '<') return std::nullopt;
	const auto end = msg.find('>');
	if (end == std::string::npos || end == 1) return std::nullopt;
	size_t i = end + 1;
	while (i < msg.size() && HudKit::Space(msg[i])) ++i;
	return Split{msg.substr(1, end - 1), msg.substr(i)};
}
struct Classified { std::string kind = "system", name = {}; };
// Game.cpp appends " whispered " to the already space-terminated sender
// label. A public line beginning with "whispered " has only one space.
inline bool ObservedWhisper(std::string_view msg, const Split& sender) {
	return msg.substr(sender.first.size() + 2).starts_with("  whispered ");
}
inline Classified Classify(const std::string& msg, bool isPublic = false) {
	const auto s = Sender(msg);
	if (!s) return msg.starts_with("You whispered ") ? Classified{"whisper", {}} : Classified{};
	if (isPublic) return {"chat", s->first};
	if (s->rest.starts_with("Private:") || ObservedWhisper(msg, *s)) return {"whisper", s->first};
	return {s->rest.starts_with("Allies:") ? "ally" : s->rest.starts_with("Spectators:") ? "spec" : "chat", s->first};
}
// RR-17: a console line as the feed shows it, or nothing: chat, and the few notes of the match a player needs, in our words.
// Any other line is the engine's or a check's own and stays in the log. PARITY: the original's feed holds chat and a few lines
// of its own; the speed line has the player's name and the signed step (lua/ui/uimain.lua:167-175)
inline std::optional<std::string> FeedLine(const std::string& msg) {
	if (Sender(msg) || msg.starts_with("You whispered ")) return msg;
	const auto between = [&](std::string_view head, std::string_view tail) -> std::optional<std::string> {
		if (msg.size() <= head.size() + tail.size() || !msg.starts_with(head) || !msg.ends_with(tail)) return std::nullopt;
		return msg.substr(head.size(), msg.size() - head.size() - tail.size());
	};
	// "Speed set to 2.0 [name]"; the host's own control goes through the server, which has no name to show
	if (const auto set = between("Speed set to ", "]")) {
		const auto open = set->find(" [");
		if (open == std::string::npos || open == 0 || set->find_first_not_of("0123456789.") != open) return std::nullopt;
		const auto name = set->substr(open + 2);
		return (name.empty() || name == "server" ? "Game speed " : name + ": game speed ") +
			Fmt("%+d", HudClockbar::RateOf(std::strtof(set->c_str(), nullptr)));
	}
	if (const auto name = between("", " unpaused the game")) return *name + " resumed the match";
	if (const auto name = between("", " paused the game")) return *name + " paused the match";
	for (const std::string_view who: {"Player ", "Spectator "}) {   // System/MsgStrings.h PlayerLeft, PlayerResigned
		if (!msg.starts_with(who)) continue;
		const auto cut = [&](std::string_view verb) { return msg.rfind(verb); };
		if (const auto at = cut(" left the game: "); at != std::string::npos && at > who.size()) {
			const auto name = msg.substr(who.size(), at - who.size());
			return name + (msg.ends_with("timeout") ? " lost the connection" : msg.ends_with("kicked") ? " was removed from the match" : " left the match");
		}
		if (const auto at = cut(" resigned from the game: "); at != std::string::npos && at > who.size()) return msg.substr(who.size(), at - who.size()) + " resigned";
	}
	if (msg == "Spectators cannot pause the game") return "Observers cannot pause the match";
	if (msg == "Spectators cannot change game speed") return "Observers cannot change the game speed";
	if (msg == "No pauses remaining") return "You have no pauses left";
	if (msg.starts_with("Wait ") && msg.find(" s before resuming a game another player paused") != std::string::npos) return msg;
	if (msg.starts_with("[MCH] ")) {        // the match rules' own notes; their other lines are for the log
		const auto note = msg.substr(sizeof("[MCH] ") - 1);
		for (const char* head: {"A surrender vote is open", "The surrender vote ", "A lone army surrendered", "cheats are on ", "cheat /"})
			if (note.starts_with(head)) return note;
		for (const char* part: {" offers an alliance to ", " accepted the alliance with ", " rejected the alliance offer from ", " broke the alliance with ", " is ignoring your alliance offers"})
			if (note.find(part) != std::string::npos) return note;
		return std::nullopt;
	}
	for (const char* own: {"Free camera o", "Zoom locked: ", "Zoom unlocked: ", "No engineers in the selection.", "Chat camera view "})   // our input's answers to a key
		if (msg.starts_with(own)) return msg;
	return std::nullopt;
}

// The option that shows a gift's line: units (their line links to the place) and resources are muted apart
// (the original's muteSharedUnits and muteSharedResources).
inline const char* GiftOption(bool units) { return units ? "chatgifts" : "chatgifts_resources"; }
// The giver and recipient must both still be allies of the viewing army.
// Full-view observers can see everything. A replay in restricted view follows its army.
inline bool ReceivesGift(bool muted, bool observer, bool replay, bool fullView, bool addressed, bool giverAlly, bool receiverAlly) {
	if (muted) return false;
	if (observer && fullView) return true;
	return (!observer || replay) && addressed && giverAlly && receiverAlly;
}
// a match message of a gift: "[MCH] ... sent <n> ..." or "... gave <n> unit..."
inline bool Gift(const std::string& msg) {
	if (!msg.starts_with("[MCH]")) return false;
	const auto has = [&](const std::string& verb, const std::string& after) {
		for (auto at = msg.find(verb); at != std::string::npos; at = msg.find(verb, at + 1)) {
			size_t i = at + verb.size();
			const size_t first = i;
			while (i < msg.size() && std::isdigit(static_cast<unsigned char>(msg[i])) != 0) ++i;
			if (i > first && msg.compare(i, after.size(), after) == 0) return true;
		}
		return false;
	};
	return has(" sent ", " ") || has(" gave ", " unit");
}
// UI-GAP-027 v3 R2: "name to allies: text"; a line without a sender comes back unchanged
struct Heading { std::string line; std::optional<std::string> sender; };
inline Heading Head(const std::string& msg, bool isPublic = false) {
	const auto s = Sender(msg);
	if (!s) return {msg, std::nullopt};
	if (isPublic) {
		// Remove just the sender label's separator. Keep the entire literal body.
		size_t body = s->first.size() + 2;   // <name>
		if (body < msg.size() && msg[body] == ' ') ++body;
		return {s->first + " to all: " + msg.substr(body), s->first};
	}
	if (ObservedWhisper(msg, *s)) return {s->first + " " + s->rest, s->first};
	size_t i = 0;
	while (i < s->rest.size() && std::isalpha(static_cast<unsigned char>(s->rest[i])) != 0) ++i;
	if (i > 0 && i < s->rest.size() && s->rest[i] == ':') {
		const auto ch = s->rest.substr(0, i);
		const char* words = ch == "Allies" ? "to allies:" : ch == "Spectators" ? "to observers:" : ch == "Private" ? "to you:" : nullptr;
		size_t j = i + 1;
		while (j < s->rest.size() && HudKit::Space(s->rest[j])) ++j;
		if (words != nullptr) return {s->first + " " + words + " " + s->rest.substr(j), s->first};
	}
	return {s->first + " to all: " + s->rest, s->first};
}

struct Badge { std::string letter; bool observer = false; };
inline Badge BadgeFor(const std::string& side, bool spectator) {
	if (spectator || side.empty()) return {"O", true};
	return {std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(side[0])))), false};
}

inline Split SplitName(const std::string& text, const std::optional<std::string>& known) {
	if (const auto s = Sender(text)) return {"<" + s->first + ">", s->rest};
	if (known && text.starts_with(*known)) {
		size_t i = known->size();
		while (i < text.size() && HudKit::Space(text[i])) ++i;
		return {*known, text.substr(i)};
	}
	return {"", text};
}
inline std::vector<std::string> Wrap(const std::string& text, int columns) {
	const auto cols = static_cast<size_t>(std::max(1, columns));
	std::vector<std::string> out;
	std::string cur;
	size_t i = 0;
	while (i < text.size()) {
		while (i < text.size() && HudKit::Space(text[i])) ++i;
		size_t j = i;
		while (j < text.size() && !HudKit::Space(text[j])) ++j;
		auto word = text.substr(i, j - i);
		i = j;
		if (word.empty()) break;
		while (word.size() > cols) {
			if (!cur.empty()) out.push_back(std::exchange(cur, {}));
			out.push_back(word.substr(0, cols));
			word = word.substr(cols);
		}
		if (cur.empty()) cur = word;
		else if (cur.size() + 1 + word.size() <= cols) cur += " " + word;
		else out.push_back(std::exchange(cur, word));
	}
	if (!cur.empty() || out.empty()) out.push_back(cur);
	return out;
}
struct Row { std::string text, name; bool badge = false, camera = false; };
// UI-GAP-027 R1, R2: the first row has the badge and, with a target, the camera icon after the name
inline std::vector<Row> Rows(const std::string& text, int cols, bool hasTarget, const std::optional<std::string>& known) {
	const auto [name, rest] = SplitName(text, known);
	std::vector<Row> rows;
	for (const auto& t: Wrap(name.empty() ? rest : name + " " + rest, cols)) {
		const bool first = rows.empty();
		Row row{t, "", first, first && hasTarget};
		if (first && !name.empty() && t.starts_with(name)) {
			row.name = name;
			size_t i = name.size();
			while (i < t.size() && HudKit::Space(t[i])) ++i;
			row.text = t.substr(i);
		}
		rows.push_back(std::move(row));
	}
	return rows;
}

using View = std::map<std::string, float>;
constexpr std::array<const char*, 7> VIEW_FIELDS = {"px", "py", "pz", "dist", "height", "rx", "ry"};
struct Link {
	enum class Kind { None, Point, Area, View } kind = Kind::None;
	std::array<float, 4> at = {};           // point x, y, z; area x1, z1, x2, z2
	std::string camera = {};                // a view's camera kind
	View view = {};
};
inline Link TakeLink(std::map<std::string, Link>& sent, const std::string& name, const std::string& kind) {
	if (kind == "whisper") return {};
	const auto it = sent.find(name);
	if (it == sent.end()) return {};
	Link link = std::move(it->second);
	sent.erase(it);
	return link;
}
// R7: the sender's view as a short message for the other clients, and back
inline std::string EncodeView(const std::string& camera, const View& view) {
	std::string out = "chv:";
	for (const char c: camera) if (c != ':') out += c;
	for (const char* key: VIEW_FIELDS) {
		const auto v = view.find(key);
		out += v == view.end() ? ":" : Fmt(":%.3f", v->second);
	}
	return out;
}
inline std::vector<std::string> Fields(const std::string& s) {
	std::vector<std::string> out(1);
	for (const char c: s) {
		if (c == ':') out.emplace_back();
		else out.back() += c;
	}
	return out;
}
inline std::optional<float> Float(const std::string& s) {
	char* end = nullptr;
	const float v = std::strtof(s.c_str(), &end);
	return s.empty() || *end != 0 ? std::nullopt : std::optional(v);
}
inline std::optional<Link> Decode(const std::string& msg) {       // chv: a view, chc: a place
	if (msg.starts_with("chv:")) {
		const auto f = Fields(msg);
		Link l{Link::Kind::View, {}, f[1], {}};
		for (size_t k = 0; k < VIEW_FIELDS.size() && k + 2 < f.size(); ++k) if (const auto v = Float(f[k + 2])) l.view[VIEW_FIELDS[k]] = *v;   // DESIGN: after the mark and the kind
		return l;
	}
	if (msg.starts_with("chc:")) {
		const auto f = Fields(msg);
		constexpr size_t PLACE = 4;                                // DESIGN: the mark and three numbers
		if (f.size() != PLACE) return std::nullopt;
		Link l{Link::Kind::Point};
		for (size_t k = 1; k < PLACE; ++k) {
			const auto digits = f[k].starts_with("-") ? f[k].substr(1) : f[k];
			if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return std::nullopt;
			l.at[k - 1] = std::strtof(f[k].c_str(), nullptr);
		}
		return l;
	}
	return std::nullopt;
}
// Route through the match chat command so server mutes apply. The native packet has a byte limit.
inline std::vector<std::string> ChatCommands(const std::string& prefix, std::string_view text, size_t limit) {
	std::vector<std::string> out;
	while (!text.empty()) {
		size_t n = std::min(limit, text.size());
		// A public continuation beginning with a: or s: would change channels in SendNetChat.
		if (prefix == "say " && n && n + 1 < text.size() && text[n + 1] == ':' && std::string_view("aAsS").find(text[n]) != std::string_view::npos) --n;
		while (n && n < text.size() && (static_cast<unsigned char>(text[n]) & 0xc0) == 0x80) --n;
		if (n == 0) return {};
		out.push_back(prefix + std::string(text.substr(0, n)));
		text.remove_prefix(n);
	}
	return out;
}

inline std::vector<std::string> WhisperCommands(int player, std::string_view text, size_t limit) {
	if (player < 0) return {};
	return ChatCommands("wbynum " + std::to_string(player) + " ", text, limit);
}
inline std::vector<std::string> SayCommands(const Action& a, bool liveObserver, size_t limit) {
	const auto cmd = SayCommand(a, liveObserver);
	const auto audience = CameraAudience(a, liveObserver);
	const size_t start = audience.empty() ? sizeof("say ") - 1 : sizeof("say a:") - 1;
	return ChatCommands(cmd.substr(0, start), std::string_view(cmd).substr(start), limit);
}
inline bool PresetTaunt(const std::string& msg) {
	const auto sender = Sender(msg);
	return sender && std::find(TAUNTS.begin(), TAUNTS.end(), sender->rest) != TAUNTS.end();
}

// R3: an area in the view: the current camera moved to its middle, at the distance it just fills the view from
inline View AreaView(const Link& link, View cam, float aspect) {
	constexpr float FOV = 45.0f, HALF = 2.0f, DEGREES = 3.14159265358979f / 180.0f;   // DESIGN: the engine's default field of view; units
	const float w = std::abs(link.at[2] - link.at[0]), d = std::abs(link.at[3] - link.at[1]);   // DESIGN: field places
	const auto fov = cam.find("fov");
	const float half = std::tan((fov == cam.end() ? FOV : fov->second) / HALF * DEGREES);
	const float reach = std::max(w / aspect, d) / (HALF * half);
	cam["px"] = (link.at[0] + link.at[2]) / HALF;                  // DESIGN: field places
	cam["pz"] = (link.at[1] + link.at[3]) / HALF;                  // DESIGN: field places
	if (cam.contains("height")) cam["height"] = reach;
	if (cam.contains("dist")) cam["dist"] = reach;
	return cam;
}
// R8: a marker's view: centred on it, the same distance, tilt and heading for every marker
inline Link MarkerView(const std::string& camera, float x, float y, float z) {
	if (camera == "kardashev") {
		// PARITY:18-180 marker camera width in map units. The native camera measures pitch from +Y and north is zero.
		constexpr float WIDTH = 211.12f, ELEVATION = 1.28074908f, HALF_PI = 1.57079633f;
		return {Link::Kind::View, {}, camera, {{"px", x}, {"py", y}, {"pz", z}, {"zoom", WIDTH}, {"rx", HALF_PI + ELEVATION},
			{"ry", 0.0f}, {"tiltHeld", 1.0f}, {"track", 0.0f}, {"restoreView", 1.0f}}};
	}
	return {Link::Kind::View, {}, camera, {{"px", x}, {"py", y}, {"pz", z}, {"height", 900.0f}, {"dist", 900.0f}, {"rx", -1.0f}, {"ry", 0.0f}}};   // DESIGN: other controllers
}
// R4: the message without the sender's name and the channel wording
inline std::string CopyText(const std::string& text, const std::optional<std::string>& known) {
	auto rest = SplitName(text, known).rest;
	constexpr size_t TO = 3;                                       // DESIGN: "to "
	if (!rest.starts_with("to ")) return rest;
	const auto end = rest.find(':');
	if (end == std::string::npos || end == TO) return rest;
	size_t i = end + 1;
	while (i < rest.size() && HudKit::Space(rest[i])) ++i;
	return rest.substr(i);
}
inline bool Shown(const Link& link, bool linksOn) { return linksOn || link.kind == Link::Kind::None; }
inline std::string MarkerLine(const std::string& owner, const std::string& name) { return owner + " to allies: " + name; }

} // namespace KT1::Core::HudChat

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06 alerts: the rows, throttles, merging and the jump sequence of hud_alerts.lua (UI-GAP-001 v3). No engine include.

#ifndef KT1_CORE_HUD_ALERTS_ALERTS_H
#define KT1_CORE_HUD_ALERTS_ALERTS_H

#include "../HudKit/Format.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <vector>

namespace KT1::Core::HudAlerts {

constexpr float SHOW_TIME = 6.0f;          // DESIGN (EVALUATION quick win 8a): seconds on screen of a row that is not critical
constexpr size_t MAX_SHOWN = 4;            // PLACEHOLDER
constexpr float JUMP_WINDOW = 4.0f;        // REQ UI-GAP-001 v3 R3 (proposed): seconds
constexpr float RETENTION = 60.0f;         // REQ UI-GAP-001 v3 R3 (proposed): seconds
constexpr float MERGE_RADIUS = 30.0f;      // REQ UI-GAP-001 v3 R6 (proposed): map units; KT1 lint: allow frame-literal (not frames)
constexpr float MERGE_TIME = 10.0f;        // REQ UI-GAP-001 v3 R6 (proposed): seconds
constexpr float ELMOS_PER_MU = 8.0f;       // REQ OUT-0001: elmos a map unit
constexpr float CAP_REPEAT = 60.0f;        // DESIGN: seconds between two unit cap announcements
// commander integrity announced at these fractions, once each (behaviour report 2026-11-10 s2)
inline constexpr std::array COMMANDER_STEPS{0.75f, 0.5f, 0.25f, 0.15f, 0.10f, 0.05f};   // REQ (behaviour report 2026-11-10 s2)

struct Category { const char* id; const char* label; };
inline constexpr std::array<Category, 5> CATEGORIES{{
	{"attack", "Units and base under attack"}, {"commander", "Commander health and loss"}, {"built", "Construction complete"},
	{"resource", "Resources low, empty or full"}, {"limits", "Unit cap reached"},
}};

inline float Throttle(std::string_view kind) {   // PLACEHOLDER: seconds between two rows of a kind
	if (kind == "attack") return 20.0f;             // PLACEHOLDER
	if (kind == "commander_attack") return 15.0f;   // PARITY: lua/aibrain.lua VOSounds OnPlayCommanderUnderAttackVO timeout, sim seconds
	if (kind == "staging_none" || kind == "staging_busy") return 5.0f;   // PARITY: lua/aibrain.lua VOSounds OnPlayNoStagingPlatformsVO, OnPlayBusyStagingPlatformsVO timeout, sim seconds
	if (kind == "transfer_failed") return 10.0f;    // PARITY: lua/aibrain.lua:252 VOSounds OnFailedUnitTransfer timeout, sim seconds
	if (kind == "resource" || kind.starts_with("resource:")) return 30.0f;           // PLACEHOLDER; KT1 lint: allow frame-literal (not frames)
	if (kind == "unit_lost") return 3.0f;           // PLACEHOLDER
	if (kind == "transport_full") return 5.0f;      // PLACEHOLDER (A13 13-082): once per 5 s
	return 0.0f;
}
// The kinds whose row is the original's voice line: one lock, in sim seconds, taken by the row. The sound manager adds
// neither its own lock nor a merge, or a repeat on the beat (0, 15, 30 s) would be lost between two clocks.
inline bool SimPaced(std::string_view kind) {
	return kind == "commander_attack" || kind == "staging_none" || kind == "staging_busy" || kind == "transfer_failed";
}
// PARITY: lua/sim/units/ACUUnit.lua DoTakeDamage warns whoever did it; our own rows for other units leave out friendly fire
inline bool WarnsOfHit(bool commander, float damage, bool alliedAttacker) { return damage > 0.0f && (commander || !alliedAttacker); }
// ui-scan UI25 (coordinator 12-25): the alerts whose text row and edge arrow the original lacks. It voices some of them
// (PARITY: lua.nx2:lua/aibrain.lua VOSounds: commander under attack, transport full, transfer refused, air pads) and
// shows none as text; the voice stays. Off unless the option alertrows is on. The unit cap keeps its row, the stand-in
// for the original's banner at the unit counter (PNG-034).
inline bool RowExtra(std::string_view kind) {
	constexpr std::array<std::string_view, 12> EXTRA{"attack", "unit_lost", "commander_health", "commander_attack", "commander_lost",
		"built", "upgraded", "transferred", "transfer_failed", "transport_full", "staging_none", "staging_busy"};
	return kind.starts_with("resource:") || std::find(EXTRA.begin(), EXTRA.end(), kind) != EXTRA.end();
}
inline bool Indicated(std::string_view kind, std::string_view category) {   // R5: marked on the overview map
	return kind == "attack" || kind == "commander_attack" || kind == "commander_health" || category == "attack" || category == "commander";
}

// cargo_refused_f first appears on refusal. On HUD attach or transfer, ignore old notes outside the display window.
inline bool NewRefusal(const std::map<int, float>& seen, int unit, float stamp, float frame, float fps) {
	const auto was = seen.find(unit);
	if (was != seen.end()) return stamp > was->second;
	return stamp > 0.0f && stamp <= frame && frame - stamp <= SHOW_TIME * fps;
}

struct Pos { float x = 0, y = 0, z = 0; };

// Upgrade replacement destroys the old structure, creates a finished one,
// then publishes upgraded_from. Match both events on the next HUD update.
struct StructureChanges {
	struct Completion { int unit; std::string title; std::optional<Pos> pos; };
	std::vector<Completion> built;
	std::map<int, std::optional<Pos>> lost;
	template<class Origin, class Finished, class Lost>
	void Dispatch(Origin origin, Finished finished, Lost destroyed) {
		for (const auto& item: built) {
			const auto from = origin(item.unit);
			if (from) lost.erase(static_cast<int>(*from));
			finished(item, from.has_value());
		}
		for (const auto& [id, pos]: lost) destroyed(id, pos);
		built.clear();
		lost.clear();
	}
};
struct Row { int id = 0; std::string text, level; float t = 0; std::optional<Pos> pos; };
struct Placed { std::string kind; Pos pos; float t = 0; };

// A spectator in the all-armies view has no focused army. A viewed army is never a chat identity.
struct Focus {
	int team = -1;
	bool observer = false, fullView = false;
	bool operator==(const Focus&) const = default;
	bool Watches(int id) const { return id >= 0 && team == id && !(observer && fullView); }
	bool CanShare(int activePlayerTeam) const { return !observer && Watches(activePlayerTeam); }
};

class Alerts {
public:
	// Clear the previous army's rows, jump sequence, throttles and one-shot thresholds together.
	// Row ids must stay unique because a click can still be queued for the previous view.
	bool Refocus(Focus now) {
		const bool changed = focus && *focus != now;
		if (changed) {
			const int keep = nextId;
			*this = Alerts{};
			nextId = keep;
		}
		focus = now;
		return changed;
	}
	// R6: an alert of the same kind near a recent one merges into it, keeping the newest position; newest last
	void Remember(const std::string& kind, const Pos& pos, float now) {
		Prune(now);
		for (size_t i = placed.size(); i-- > 0;) {
			if (now - placed[i].t >= MERGE_TIME) break;   // older from here on
			const float dx = placed[i].pos.x - pos.x, dz = placed[i].pos.z - pos.z, r = MERGE_RADIUS * ELMOS_PER_MU;
			if (placed[i].kind != kind || dx * dx + dz * dz > r * r) continue;
			placed.erase(placed.begin() + i);
			break;
		}
		placed.push_back({kind, pos, now});
	}
	// a new row unless its kind is throttled; true: added. clock: the throttle's seconds when they are not the screen's (SimPaced)
	// quiet: the throttle as for a row, and no row (UI25: its voice alone)
	bool Raise(const std::string& kind, const std::string& text, const std::string& level, std::optional<Pos> pos, float now,
		std::optional<float> clock = std::nullopt, bool quiet = false) {
		constexpr float SLACK = 0.01f;   // DESIGN: under one sim step; seconds as float drift late in a match
		const float at = clock.value_or(now);
		const auto found = last.find(kind);
		if (found != last.end() && at >= found->second && at - found->second < Throttle(kind) - SLACK) return false;
		last[kind] = at;
		if (quiet) return true;
		rows.push_back({++nextId, text, level, now, pos});
		if (rows.size() > MAX_SHOWN) rows.erase(rows.begin(), rows.end() - MAX_SHOWN);
		return true;
	}
	// critical rows stay until clicked; true: something went
	bool Expire(float now) {
		return std::erase_if(rows, [&](const Row& r) { return r.level != "critical" && now - r.t > SHOW_TIME; }) > 0;
	}
	std::optional<Row> Find(int id) const {
		for (const auto& r: rows) if (r.id == id) return r;
		return std::nullopt;
	}
	void Remove(int id) { std::erase_if(rows, [&](const Row& r) { return r.id == id; }); }
	std::vector<Placed> Live(float now) const {   // newest first
		std::vector<Placed> out;
		for (size_t i = placed.size(); i-- > 0;) if (now - placed[i].t <= RETENTION) out.push_back(placed[i]);
		return out;
	}
	// R3: the newest first, then older within the window, stopping at the oldest; first: a new sequence starts
	struct JumpTo { std::optional<Placed> target; bool first = false; };
	JumpTo Jump(float now) {
		const auto list = Live(now);
		if (list.empty()) return {};
		JumpTo out;
		if (jumpAt && now - *jumpAt <= JUMP_WINDOW) jumpIndex = std::min(jumpIndex + 1, list.size() - 1);
		else {
			jumpIndex = 0;
			out.first = true;
		}
		jumpAt = now;
		out.target = list[jumpIndex];
		return out;
	}
	// the lowest commander health step this hit crossed for the first time, in percent
	std::optional<int> CommanderStep(int unit, float part) {
		int& step = commander[unit];
		int hit = -1;
		for (int i = step; i < static_cast<int>(COMMANDER_STEPS.size()); ++i) if (part < COMMANDER_STEPS[i]) hit = i;
		if (hit < 0) return std::nullopt;
		step = hit + 1;
		return static_cast<int>(COMMANDER_STEPS[hit] * 100.0f + 0.5f);   // DESIGN: percent
	}
	void Forget(int unit) { commander.erase(unit); }
	// MCH-003: announced at the cap, once until the count drops below it and not within CAP_REPEAT of the previous one
	bool Cap(std::optional<float> count, std::optional<float> cap, float now) {
		if (!count || !cap || *cap <= 0.0f || *count < *cap) {
			capAnnounced = false;
			return false;
		}
		if (capAnnounced || (capAt && now - *capAt < CAP_REPEAT)) return false;
		capAnnounced = true;
		capAt = now;
		return true;
	}
	const std::vector<Row>& Rows() const { return rows; }
	std::string Rml() const {
		std::string out;
		for (size_t i = 0; i < rows.size(); ++i)
			out += "<div class=\"alert " + rows[i].level + (rows[i].pos ? " pos" : "") + "\" id=\"al-" + std::to_string(i + 1) + "\">" + HudKit::Esc(rows[i].text) + "</div>";
		return out;
	}

private:
	void Prune(float now) {
		if (prunedAt && now - *prunedAt < 1.0f) return;
		prunedAt = now;
		std::erase_if(placed, [&](const Placed& p) { return now - p.t > RETENTION; });
	}
	std::vector<Row> rows;
	std::optional<Focus> focus;
	std::vector<Placed> placed;
	std::map<std::string, float> last;
	std::map<int, int> commander;
	std::optional<float> jumpAt, prunedAt, capAt;
	size_t jumpIndex = 0;
	int nextId = 0;
	bool capAnnounced = false;
};

// 18-072: the messages a player may reword and send to allies too (the original's notify customiser); key, default text
struct Message { const char* key; const char* text; };
inline constexpr std::array<Message, 7> MESSAGES{{
	{"units_attack", "Units under attack"}, {"base_attack", "Base under attack"}, {"commander_attack", "Commander under attack"},
	{"commander_lost", "Commander destroyed"}, {"enhanced", "Enhancement complete"}, {"upgraded", "Upgrade complete"},
	{"unit_cap", "Unit cap reached"},
}};

// The sound manager recognises the event by its standard line, independent of the player's wording.
inline std::string DefaultText(const char* key) {
	for (const auto& m: MESSAGES) if (std::string_view(m.key) == key) return m.text;
	return key;
}

inline std::string InputValue(std::string_view text) {
	std::string value;
	for (const char c: HudKit::Esc(text)) {
		if (c == '"') value += "&quot;";
		else value += c;
	}
	return value;
}

// the manager's message rows: the text (empty: the default) and whether allies hear it
template<class Text, class Allies>
std::string MessagesRml(Text text, Allies allies) {
	std::string out;
	for (size_t i = 0; i < MESSAGES.size(); ++i) {
		const std::string n = std::to_string(i + 1);
		out += "<div class=\"orow\"><input type=\"text\" class=\"otext\" id=\"nt-" + n + "\" value=\"" + InputValue(text(MESSAGES[i].key))
			+ "\" placeholder=\"" + HudKit::Esc(MESSAGES[i].text) + "\"/><div class=\"obtn-s\" id=\"na-" + n + "\">"
			+ (allies(MESSAGES[i].key) ? "Allies" : "Me") + "</div></div>";
	}
	return out;
}

// the notification manager's rows
template<class Enabled>
std::string ManagerRml(Enabled enabled) {
	std::string out;
	for (size_t i = 0; i < CATEGORIES.size(); ++i)
		out += std::string("<div class=\"orow\"><div class=\"olabel\">") + CATEGORIES[i].label + "</div><div class=\"obtn-s\" id=\"nm-"
			+ std::to_string(i + 1) + "\">" + (enabled(CATEGORIES[i].id) ? "On" : "Off") + "</div></div>";
	return out;
}

} // namespace KT1::Core::HudAlerts

#endif

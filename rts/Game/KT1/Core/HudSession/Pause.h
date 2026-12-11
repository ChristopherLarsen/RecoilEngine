/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U06 session shell: who may pause and resume (LuaUI/hud/pause_rules.lua; UI-520, UI-521, MCH-007 R4) and the connection
// overlay's rows (UIA-107). No engine include.

#ifndef KT1_CORE_HUD_SESSION_PAUSE_H
#define KT1_CORE_HUD_SESSION_PAUSE_H

#include "../HudKit/Format.h"

#include <limits>
#include <map>
#include <optional>

namespace KT1::Core::HudSession {

constexpr float RESUME_MIN = 10.0f;   // REQ (BATCH4_FOLLOWUP_INTERFACE_ANSWERS #27): a resume is accepted past this many seconds

struct PauseState {
	bool replay = false, solo = false, observer = false, gameOver = false, paused = false, mine = false;
	float allowance = std::numeric_limits<float>::infinity(), used = 0.0f, elapsed = 0.0f;
};

inline bool CanPause(const PauseState& s) {
	if (s.replay) return !s.paused;
	if (s.gameOver || s.observer || s.paused) return false;
	return s.solo || s.allowance - s.used > 0.0f;
}

// may resume; otherwise the whole seconds still to wait, when there is a wait
struct Resume { bool ok = false; std::optional<int> wait; };
inline Resume CanResume(const PauseState& s) {
	if (s.replay || s.solo || s.mine) return {true, std::nullopt};
	if (s.observer) return {false, std::nullopt};
	if (s.elapsed > RESUME_MIN) return {true, std::nullopt};
	return {false, static_cast<int>(std::ceil(RESUME_MIN - s.elapsed))};
}

inline std::string Banner(bool paused, bool byMe, const std::string& name) {
	std::string text = paused ? "Game Paused" : "Game Resumed";
	if (!byMe && !name.empty()) text += "\nBy " + name;
	return text;
}
inline const char* ChatLine(bool paused) { return paused ? "Paused the game" : "Resumed the game"; }

constexpr float SILENT_S = 3.0f;      // PLACEHOLDER: silence before the overlay opens
inline float DropGrace(const std::string& option) {
	if (option == "strict") return 10.0f;   // PLACEHOLDER: drop grace by match setting, seconds
	if (option == "quick") return 30.0f;    // PLACEHOLDER; KT1 lint: allow frame-literal (not frames)
	return 60.0f;                           // PLACEHOLDER
}

struct Client { int id = 0; std::string name; float ping = 0.0f; bool active = false, dead = false; };
struct ConnectionPage { std::string rml; int lagging = 0; std::vector<bool> canDrop; };

// port 18-108: the player named by the server's sync mismatch line; empty for any other line, chat included
inline std::string DesyncWho(const std::string& line) {
	constexpr std::string_view HEAD = "Sync error for ";
	if (line.starts_with("<") || line.starts_with("[")) return {};
	const auto a = line.find(HEAD), b = line.find(" in frame ", a);
	if (a == std::string::npos || b == std::string::npos) return {};
	return line.substr(a + HEAD.size(), b - a - HEAD.size());
}
inline std::string DesyncNotice(const std::string& who) {
	return "<div class=\"cn-row\"><span class=\"cn-name cn-lag\">Out of sync: " + HudKit::Esc(who)
		+ ". The players no longer see the same game.</span><span class=\"ksmall\" id=\"cn-desync-close\">Close</span></div>";
}

class Connection {
public:
	ConnectionPage Render(const std::vector<Client>& clients, float now, float grace) {
		ConnectionPage page;
		page.rml = "<div class=\"dlg-title\">Connection</div>";
		int row = 0;
		for (const auto& c: clients) {
			++row;
			const bool silent = c.active && c.ping >= SILENT_S;
			float seconds = 0.0f;
			if (silent) seconds = now - since.try_emplace(c.id, now).first->second + SILENT_S;
			else since.erase(c.id);
			const bool drop = silent && seconds >= grace;
			page.lagging += silent;
			page.canDrop.push_back(drop);
			const std::string state = !c.active ? "<span class=\"cn-gone\">not connected</span>"
				: silent ? HudKit::Fmt("<span class=\"cn-lag\">silent %d s</span>", static_cast<int>(std::floor(seconds)))
				: HudKit::Fmt("%d ms", static_cast<int>(std::floor(c.ping * 1000.0f)));   // DESIGN: milliseconds
			page.rml += "<div class=\"cn-row\"><span class=\"cn-name\">" + HudKit::Esc(c.name) + (c.dead ? " (defeated)" : "")
				+ "</span><span class=\"cn-state\">" + state + "</span>"
				+ (c.active ? HudKit::Fmt("<span class=\"ksmall%s\" id=\"cn-drop-%d\">Drop</span>", drop ? "" : " disabled", row) : std::string()) + "</div>";
		}
		return page;
	}
	void Clear() { since.clear(); }

private:
	std::map<int, float> since;       // player -> first seen silent
};

} // namespace KT1::Core::HudSession

#endif

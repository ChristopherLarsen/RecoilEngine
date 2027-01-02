/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The score board's rows: their markup, and the figures written into them while the match runs.

#ifndef KT1_UI_HUD_SCORE_ROWS_H
#define KT1_UI_HUD_SCORE_ROWS_H

#include "Game/KT1/Core/HudScore/Line.h"
#include "Game/KT1/Core/HudScore/Rows.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudScoreReads.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <cmath>
#include <optional>
#include <set>
#include <string>

namespace KT1::ScoreRows {

namespace Score = Core::HudScore;
using Core::HudKit::Esc;

inline std::string Decimal(float value) {
	char buffer[64];
	spring_lua_format(value, "%.1f", buffer);
	return buffer;
}

inline std::string Whole(float value) {
	return std::to_string(static_cast<LUA_INTFRM_T>(value));
}

inline std::string Format(std::optional<float> value) {
	if (!value) return {};
	const float magnitude = std::abs(*value);
	// DESIGN: the existing scoreboard abbreviates these widths and rounds integer values as Lua did.
	if (magnitude >= 1.0e6f) return Decimal(*value / 1.0e6f) + "M";
	if (magnitude >= 1.0e4f) return Decimal(*value / 1.0e3f) + "k"; // DESIGN: hud_score abbreviation
	if (magnitude >= 100.0f) return Whole(std::floor(*value + 0.5f)); // DESIGN: hud_score whole number
	return Decimal(*value);
}

inline std::string Cell(std::string_view id, const std::string& team, const std::string& value) {
	return "<div class=\"" + std::string(id) + "\" id=\"" + std::string(id) + "-" + team + "\">" + value + "</div>";
}

inline std::string Colour(const HudScoreRow& row) { return Core::HudKit::Fmt("#%02x%02x%02x", row.color[0], row.color[1], row.color[2]); }

struct Look { int player = 0; Score::ScoreValues values{}; Score::Mode mode = Score::Mode::Income; bool score = false, observer = false, draw = false; std::optional<std::set<int>> winners; };
inline std::string Row(const HudScoreRow& row, const Look& look, const std::string& badge) {
	const auto team = std::to_string(row.team);
	const char* relation = row.team == look.player ? " me" : (row.ally ? " ally" : "");
	std::string html = std::string("<div class=\"sb-row") + relation + (row.dead ? " dead" : "") + "\" id=\"sb-t" + team
		+ "\">" + Score::RowMarks(row.dead, Colour(row), team, badge);
	html += Cell("sb-name", team, Esc(row.name));   // PARITY score.lua:661-670: a beaten army has the skull, no words
	// Keep the hit targets alive while figures update, including hover-to-storage.
	for (const char* id: {"sb-score", "sb-r1", "sb-r2", "sb-u"}) html += Cell(id, team, "");
	if (look.observer) {
		html += "<div class=\"sb-stat-label sb-kills\">Kills</div>";
		html += Cell("sb-k", team, "");
		html += "<div class=\"sb-stat-label\">Losses</div>";
		html += Cell("sb-l", team, "");
		html += Cell("sb-res", team, std::string(Score::Outcome(look.winners.has_value(), look.draw,
			look.winners && look.winners->contains(row.team), row.dead)));
	}
	return html + "</div>";
}

// the Bulkhead look's list: the same cells, with the race after the name
inline std::string ListRow(const HudScoreRow& row, const Look& look, const std::string& race) {
	const auto team = std::to_string(row.team);
	std::string html = std::string("<div class=\"sb-row") + (row.team == look.player ? " me" : row.ally ? " ally" : "") + (row.dead ? " dead" : "") + "\" id=\"sb-t" + team
		+ "\"><div class=\"sb-swatch\" style=\"background-color: " + Colour(row) + ";\"></div>";
	html += Cell("sb-name", team, Esc(row.name) + "<span class=\"sb-race\">" + Esc(race) + "</span>");
	for (const char* id: {"sb-score", "sb-r1", "sb-r2", "sb-u"}) html += Cell(id, team, "");
	return html + "</div>";
}

inline void Figures(const HudScoreRow& row, const Look& look) {
	const auto team = std::to_string(row.team);
	const auto score = Score::Score(row.stats, row.totals, look.values);
	if (!Bulkhead() || look.observer) HudKit::Text("sb-score-" + team, Format(score));
	else HudKit::Text("sb-score-" + team, row.dead ? Esc(HudData::T("hud.score.defeated")) : score ? Score::InThousands(*score) : std::string());
	HudKit::Text("sb-r1-" + team, Format(Score::Figure(row.resources[0], look.mode)));
	HudKit::Text("sb-r2-" + team, Format(Score::Figure(row.resources[1], look.mode)));
	char count[64] = {};
	if (row.count) {
		const float n = *row.count;
		// The player list includes walls at one tenth. Keep finer cap costs and whole counts intact.
		if (!look.observer && std::trunc(n) != n && std::round(n * 10.0f) / 10.0f == n)
			spring_lua_ftoa(n, count, 1);
		else
			lua_number2str(count, n);
	}
	HudKit::Text("sb-u-" + team, count);
	if (!look.observer) return;
	HudKit::Text("sb-k-" + team, row.stats ? std::to_string(row.stats->unitsKilled) : "");
	HudKit::Text("sb-l-" + team, row.stats ? std::to_string(row.stats->unitsDied) : "");
}

} // namespace KT1::ScoreRows

#endif

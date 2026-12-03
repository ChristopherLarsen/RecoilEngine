/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U02: live scoreboard rows and heading at the Lua score widget's original refresh.

#include "Game/KT1/Host/HudScoreReads.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/UI/HudHost/HudDocument.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "lib/lua/include/LuaInclude.h"
#include "lib/lua/include/LuaUser.h"

#include <RmlUi/Core.h>
#include <cstdio>
#include <string>

namespace KT1 {
namespace {

namespace Score = Core::HudScore;
constexpr char NAME[] = "HudScore";
constexpr char OWNER[] = "data-kt1-hud-score";

Rml::ObserverPtr<Rml::Element> ownedRows;
std::string lastMarkup;

bool InHud(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return false;
	auto* ui = RmlGui::GetLuaState();
	return ui != nullptr && CLuaHandle::GetHandle(L) == CLuaHandle::GetHandle(ui);
}

void Release() {
	if (auto* rows = ownedRows.get()) rows->RemoveAttribute(OWNER);
	ownedRows.reset();
	lastMarkup.clear();
}

int LRelease(lua_State* L) {
	if (InHud(L)) Release();
	return 0;
}

std::string Escape(std::string_view text) {
	std::string out;
	for (const char c : text) {
		switch (c) {
			case '&': out += "&amp;"; break;
			case '<': out += "&lt;"; break;
			case '>': out += "&gt;"; break;
			default: out += c; break;
		}
	}
	return out;
}

std::string Decimal(float value) {
	char buffer[64];
	spring_lua_format(value, "%.1f", buffer);
	return buffer;
}

std::string Whole(float value) {
	return std::to_string(static_cast<LUA_INTFRM_T>(value));
}

std::string Format(std::optional<float> value) {
	if (!value) return {};
	const float magnitude = std::abs(*value);
	// DESIGN: the existing scoreboard abbreviates these widths and rounds integer values as Lua did.
	if (magnitude >= 1.0e6f) return Decimal(*value / 1.0e6f) + "M";
	if (magnitude >= 1.0e4f) return Decimal(*value / 1.0e3f) + "k"; // DESIGN: hud_score abbreviation
	if (magnitude >= 100.0f) return Whole(std::floor(*value + 0.5f)); // DESIGN: hud_score whole number
	return Decimal(*value);
}

void Text(Rml::Element& element, const std::string& content) {
	if (element.GetInnerRML() != content) element.SetInnerRML(content);
}

std::string Cell(std::string_view id, const std::string& team, const std::string& value) {
	return "<div class=\"" + std::string(id) + "\" id=\"" + std::string(id) + "-" + team + "\">" + value + "</div>";
}

std::string LuaString(lua_State* L, int index) {
	size_t size = 0;
	const char* value = lua_tolstring(L, index, &size);
	return value == nullptr ? std::string{} : std::string(value, size);
}

std::optional<std::string> Badge(lua_State* L, const std::string& side) {
	lua_getfield(L, 12, side.c_str());
	const auto badge = lua_isstring(L, -1) ? std::optional<std::string>(LuaString(L, -1)) : std::nullopt;
	lua_pop(L, 1);
	return badge;
}

bool Winning(lua_State* L, int team) {
	lua_rawgeti(L, 11, team);
	const bool won = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return won;
}

std::string Row(lua_State* L, const HudScoreRow& row, int player, const Score::ScoreValues& values, Score::Mode mode,
	bool showScore, bool observer, const std::string& badge) {
	const auto team = std::to_string(row.team);
	const char* relation = row.team == player ? " me" : (row.ally ? " ally" : "");
	char color[8]; // '#rrggbb' and terminator
	std::snprintf(color, sizeof(color), "#%02x%02x%02x", row.color[0], row.color[1], row.color[2]);
	std::string html = std::string("<div class=\"sb-row") + relation + (row.dead ? " dead" : "") + "\" id=\"sb-t" + team
		+ "\"><div class=\"sb-swatch\" style=\"background-color: " + color + ";\"></div>" + badge;
	html += Cell("sb-name", team, Escape(row.name) + (row.dead ? " (defeated)" : ""));
	if (showScore) html += Cell("sb-score", team, Format(Score::Score(row.stats, row.totals, values)));
	html += Cell("sb-r1", team, Format(Score::Figure(row.resources[0], mode, true)));
	html += Cell("sb-r2", team, Format(Score::Figure(row.resources[1], mode, false)));
	// DESIGN: Lua tostring uses its general single-precision formatter on the published count.
	char number[64] = {};
	if (row.count) lua_number2str(number, *row.count);
	html += Cell("sb-u", team, number);
	if (observer) {
		html += Cell("sb-k", team, std::to_string(row.stats ? row.stats->unitsKilled : 0));
		html += Cell("sb-l", team, std::to_string(row.stats ? row.stats->unitsDied : 0));
		const char* result = lua_istable(L, 11) ? (Winning(L, row.team) ? "Won" : "Lost") : (row.dead ? "Defeated" : "Playing");
		html += Cell("sb-res", team, result);
	}
	return html + "</div>";
}

int LRefresh(lua_State* L) {
	if (!InHud(L)) return 0;
	const auto* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return 0;
	auto* document = OwnedHudDocument();
	auto* panel = document == nullptr ? nullptr : document->GetElementById("score");
	if (panel == nullptr) return 0;
	auto* rows = panel->GetElementById("sb-rows");
	auto* clock = panel->GetElementById("sb-clock");
	auto* speed = panel->GetElementById("sb-speed");
	auto* units = panel->GetElementById("sb-units");
	auto* match = panel->GetElementById("sb-match");
	if (!rows || !clock || !speed || !units || !match || !lua_istable(L, 12)) return 0;

	const bool showScore = lua_toboolean(L, 2);
	const bool observer = lua_toboolean(L, 3);
	const auto modeText = LuaString(L, 1);
	const auto mode = modeText == "stored" ? Score::Mode::Stored : (modeText == "net" ? Score::Mode::Net : Score::Mode::Income);
	Score::ScoreValues values{};
	if (showScore) {
		if (!lua_istable(L, 4)) return 0;
		const auto number = [L](const char* key) {
			lua_getfield(L, 4, key);
			const auto value = lua_tonumber(L, -1);
			lua_pop(L, 1);
			return value;
		};
		values = {number("part_weight"), number("energy_coefficient"), number("kill_mass_offset"),
			number("kill_energy_offset"), number("kill_bonus")};
		if (!std::isfinite(values.energyCoefficient) || values.energyCoefficient == 0) return 0;
	}
	const auto view = ReadHudScore(L, mode, showScore, observer);
	if (!view) return 0;
	std::string markup;
	for (const auto& row : view->rows) {
		const auto badge = Badge(L, row.side);
		if (!badge) return 0;
		markup += Row(L, row, view->playerTeam, values, mode, showScore, observer, *badge);
	}

	// DESIGN: identical stamp to the Lua scoreboard clock, including the 60-second boundary.
	const int elapsed = luaL_checkinteger(L, 10);
	char time[64];
	std::snprintf(time, sizeof(time), "%02d:%02d", elapsed / 60, elapsed % 60); // DESIGN: minutes and seconds
	Text(*clock, time);
	Text(*speed, "speed " + Decimal(lua_tonumber(L, 13)) + " / " + Decimal(lua_tonumber(L, 14)));
	Text(*units, "units " + Whole(view->count) + (view->cap && *view->cap >= 0 ? " / " + Whole(*view->cap) : ""));
	Text(*match, Score::MatchLine(LuaString(L, 5), LuaString(L, 6), lua_tonumber(L, 7), lua_tonumber(L, 8), lua_toboolean(L, 9)));

	if (ownedRows.get() != rows) {
		Release();
		ownedRows = rows->GetObserverPtr();
	}
	if (!rows->HasAttribute(OWNER)) rows->SetAttribute(OWNER, true);
	lua_pushboolean(L, true);
	if (lastMarkup == markup) return 1;

	rows->SetInnerRML(markup);
	lastMarkup = std::move(markup);
	// The widget binds the original click/listener policy to any newly created rows.
	lua_createtable(L, view->rows.size(), 0);
	int i = 1;
	for (const auto& row : view->rows) {
		lua_createtable(L, 0, 2);
		LuaPushNamedNumber(L, "team", row.team);
		LuaPushNamedBool(L, "ally", row.ally);
		lua_rawseti(L, -2, i++);
	}
	return 2;
}

class HudScore : public Rule {
public:
	HudScore() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_score.lua (live scoreboard rows and heading)", false};
		info.persist = Core::Registry::Persist::Stateless;
		return info;
	}

	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Refresh", LRefresh);
		LuaPushNamedCFunc(L, "Release", LRelease);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudScore, 8002, HudScore)

} // namespace KT1

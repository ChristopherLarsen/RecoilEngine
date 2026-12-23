/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "ScoreReads.h"

#include "Game/Game.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Front/Launch.h"
#include "Game/KT1/Host/HudClockbarReads.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Core/MatchStats/StatsState.h"
#include "Game/KT1/Rules/MatchStats/MatchStatsApi.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
// KT1 lint: allow draw-sim-include the recorded statistics
#include "Sim/Misc/Team.h"
// KT1 lint: allow draw-sim-include the recorded statistics
#include "Sim/Misc/TeamHandler.h"
#include "System/FileSystem/VFSModes.h"

#include <cstdio>

namespace KT1::Front {
namespace {

namespace F = Core::Front;
namespace M = HudMatch;

std::optional<Core::HudScore::ScoreValues> Values() {
	const auto* values = HudData::Table("gamedata/hud_values");
	const auto* root = values == nullptr ? nullptr : values->Find("score");
	if (root == nullptr) return std::nullopt;
	const auto number = [root](const char* key) {
		float out = 0.0f;
		const auto* n = root->Find(key);
		return n != nullptr && KT1::Data::ReadNumber(n->text, out) == KT1::Data::NumberError::Ok ? out : 0.0f;
	};
	return Core::HudScore::ScoreValues{number("part_weight"), number("energy_coefficient"), number("kill_mass_offset"), number("kill_energy_offset"), number("kill_bonus")};
}

F::Snapshot Of(const TeamStatistics& s, float frame) {
	F::Snapshot out;
	out.time = std::floor(frame / M::FramesPerSecond());
	out.metalUsed = s.metalUsed, out.metalProduced = s.metalProduced, out.metalExcess = s.metalExcess;
	out.energyUsed = s.energyUsed, out.energyProduced = s.energyProduced, out.energyExcess = s.energyExcess;
	out.produced = s.unitsProduced, out.died = s.unitsDied, out.received = s.unitsReceived, out.sent = s.unitsSent;
	out.captured = s.unitsCaptured, out.outCaptured = s.unitsOutCaptured, out.killed = s.unitsKilled, out.damage = s.damageDealt;
	return out;
}
void History(F::ScoreArmy& a, const CTeam& team, int32_t closes) {
	const auto& h = team.statHistory;
	const bool closed = Core::HudScore::Closed(closes, M::Frame());   // PARITY:MR3 nothing after a beaten army's closing frame
	const size_t count = closed && !h.empty() ? Core::HudScore::ClosedIndex(h.size(), closes, [&h](size_t i) { return h[i].frame; }) + 1 : h.size();
	a.history.reserve(count);
	for (size_t i = 0; i < count; ++i) {
		const bool running = i + 1 == h.size();
		// CTeam timestamps the running entry with the next archive deadline.
		auto sample = Of(h[i], static_cast<float>(running ? M::Frame() : h[i].frame));
		Core::MatchStats::Fighting totals;
		if (running) sample.fighting = a.totals;
		else if (MatchStatsApi::FightingAt(a.team, h[i].frame, totals))
			sample.fighting = Core::HudScore::Totals{totals.massDestroyed, totals.massLost, totals.energyDestroyed, totals.energyLost, totals.commanders};
		a.AppendSnapshot(sample, running);
	}
}

std::string Result(lua_State* L, const HudArmy& a, const std::vector<int>& winners) {
	const auto how = M::String(M::GameParam("mch_end_how")), lost = M::String(M::TeamParam(L, a.team, "mch_defeat_how"));
	const bool won = std::find(winners.begin(), winners.end(), a.allyTeam) != winners.end();
	return T("stats.result." + F::Score::ArmyResult(lost, a.dead, won, how));
}

// what an army did, per sub-tab, sub-view and column (score_dialog.lua)
void Fill(F::ScoreArmy& a, const CTeam& team, bool allied, float seconds, const std::optional<Core::HudScore::ScoreValues>& values) {
	const auto l = a.Last();
	auto& v = a.values;
	if (values && !a.history.empty()) v["general/count/score"] = F::Score::Points3(l, a.totals, *values);
	v["general/count/kills"] = l.killed, v["general/count/built"] = l.produced, v["general/count/losses"] = l.died;
	v["general/count/mass"] = l.metalProduced, v["general/count/energy"] = l.energyProduced;
	v["general/mass_value/kills"] = a.totals.massDestroyed, v["general/mass_value/built"] = l.metalUsed, v["general/mass_value/losses"] = a.totals.massLost;
	v["general/energy_value/kills"] = a.totals.energyDestroyed, v["general/energy_value/built"] = l.energyUsed, v["general/energy_value/losses"] = a.totals.energyLost;
	for (const std::string c: F::Score::CLASSES) {
		v["units/kills/" + c] = a.Class("kills_" + c);
		v["units/built/" + c] = a.Class("built_" + c);
		v["units/losses/" + c] = a.Class("lost_" + c);
	}
	v["resources/total/mass_collected"] = l.metalProduced, v["resources/total/mass_spent"] = l.metalUsed, v["resources/total/mass_wasted"] = l.metalExcess;
	v["resources/total/energy_collected"] = l.energyProduced, v["resources/total/energy_spent"] = l.energyUsed, v["resources/total/energy_wasted"] = l.energyExcess;
	// R6 Rate: as the match ended where it is disclosed, else the match's average
	const auto rate = [&v](const std::string& r, float in, float out, float wasted) {
		v["resources/rate/" + r + "_collected"] = in, v["resources/rate/" + r + "_spent"] = out, v["resources/rate/" + r + "_wasted"] = wasted;
	};
	if (allied) {
		const auto &in = team.resPrevIncome, &out = team.resPrevExpense;
		rate("mass", in.metal, out.metal, F::Score::WastedRate(in.metal, out.metal, team.res.metal, team.resStorage.metal));
		rate("energy", in.energy, out.energy, F::Score::WastedRate(in.energy, out.energy, team.res.energy, team.resStorage.energy));
	} else {
		rate("mass", l.metalProduced / seconds, l.metalUsed / seconds, l.metalExcess / seconds);
		rate("energy", l.energyProduced / seconds, l.energyUsed / seconds, l.energyExcess / seconds);
	}
}

// 18-027: the recorder's per-class counts over time
void ClassHistory(F::ScoreArmy& a) {
	namespace NS = Core::MatchStats;
	std::vector<int32_t> flat;
	if (!MatchStatsApi::ClassSeries(a.team, flat)) return;
	for (size_t i = 0; i + NS::State::SAMPLE <= flat.size(); i += NS::State::SAMPLE) {
		std::map<std::string, float> counts;
		for (int32_t k = 0; k < NS::KINDS; ++k)
			for (int32_t c = 0; c < NS::CLASSES; ++c)
				counts[std::string(NS::KIND_NAMES[k]) + "_" + NS::CLASS_NAMES[c]] = static_cast<float>(flat[i + 1 + k * NS::CLASSES + c]);
		a.classHistory.emplace_back(std::floor(static_cast<float>(flat[i]) / M::FramesPerSecond()), std::move(counts));
	}
}

F::ScoreArmy ReadArmy(lua_State* L, const Host& host, const HudArmy& from, const std::vector<int>& winners) {
	F::ScoreArmy a;
	a.team = from.team, a.ally = from.allyTeam, a.me = from.team == (M::Replay() ? M::MyTeam() : gu->myPlayingTeam);
	a.name = from.name, a.side = from.side.empty() ? "?" : from.side;
	for (const auto& s: host.data.Catalog().sides) if (F::Lower(s) == F::Lower(from.side)) a.side = s;   // the engine lower-cases sides
	a.colour = Core::HudKit::Fmt("#%02x%02x%02x", from.rgb[0], from.rgb[1], from.rgb[2]);   // DESIGN: red, green, blue
	a.result = Result(L, from, winners);
	// st_* is public and ClassSeries reads the recorder directly. Gate both
	// before fetching them, just like the full team history.
	const auto access = Core::HudScore::VisibleStats(LuaUtils::IsAlliedTeam(L, a.team), false, game->IsGameOver(), false);
	if (!access.details) return a;
	const auto param = [L, &a](const std::string& key) { return M::Float(M::TeamParam(L, a.team, key), 0.0f); };
	for (const std::string kind: {"built_", "lost_", "kills_"}) for (const char* c: F::Score::CLASSES) a.classes[kind + c] = param("st_" + kind + c);
	ClassHistory(a);
	a.totals = {param("mch_score_md"), param("mch_score_ml"), param("mch_score_ed"), param("mch_score_el"), param("mch_score_kills")};
	History(a, *teamHandler.Team(a.team), static_cast<int32_t>(param(Core::HudScore::CLOSES)));
	return a;
}

} // namespace

ScoreFacts ReadScore(const Host& host, const std::vector<int>& winners) {
	ScoreFacts out;
	auto* L = RmlGui::GetLuaState();
	if (L == nullptr || game == nullptr) return out;
	const auto score = M::ModOption("score");
	const bool observer = M::Spectating() || M::Replay(), over = game->IsGameOver();
	const bool scoresOn = score != "0" && score != "false";
	if (Core::HudScore::VisibleStats(false, observer, over, scoresOn).score)
		out.values = Values();
	for (const auto& army: M::Armies()) if (!army.gaia) out.armies.push_back(ReadArmy(L, host, army, winners));
	out.time = M::Seconds();
	for (const auto& a: out.armies) out.time = std::max(out.time, a.Last().time);
	out.matchTime = KT1::MatchClockSeconds(out.time);
	for (auto& a: out.armies) {
		const bool visible = M::Float(M::TeamParam(L, a.team, "st_show_score"), 1.0f) != 0.0f;
		const bool allied = LuaUtils::IsAlliedTeam(L, a.team);
		const auto access = Core::HudScore::VisibleStats(allied, observer, over, scoresOn, visible);
		Fill(a, *teamHandler.Team(a.team), allied, std::max(out.time, 1.0f), access.score ? out.values : std::nullopt);
	}
	const auto deaths = M::GameParam("st_cmdkills");
	out.recorder = !std::holds_alternative<std::monostate>(deaths);
	for (int i = 1; i <= static_cast<int>(M::Float(deaths, 0.0f)); ++i) {
		int frame = 0, victim = -1, killer = -1;
		const auto line = M::String(M::GameParam(("st_cmdkill_" + std::to_string(i)).c_str()));
		if (std::sscanf(line.c_str(), "%d,%d,%d", &frame, &victim, &killer) == 3)   // DESIGN: frame, victim, killer
			out.deaths.push_back({static_cast<float>(frame) / M::FramesPerSecond(), victim, killer});
	}
	return out;
}

std::string Badge(const F::Catalog& catalog, const std::string& side, const std::string& style) {
	// PLACEHOLDER (no faction icon art): the race's tag on its colour
	struct Look { const char* race; const char* tag; const char* colour; };
	static constexpr Look LOOKS[] = {{"human", "HU", "#3f6f9e"}, {"arachnid", "AR", "#6f8f3a"}, {"grey", "GR", "#7a7f86"}, {"hadean", "HA", "#a4482c"}};   // DESIGN: placeholder colours
	Look look{"", "?", "#4a4f55"};             // DESIGN: a side the table does not name
	const auto s = F::Lower(side);
	for (const auto& r: catalog.races) {
		if (s.empty() || (s != F::Lower(r.side) && s != F::Lower(r.display) && s != r.key && std::find(r.aliases.begin(), r.aliases.end(), s) == r.aliases.end())) continue;
		for (const auto& l: LOOKS) if (r.key == l.race) look = l;
		break;
	}
	return "<div class=\"faction-badge\" title=\"" + Esc(side) + "\" style=\"display: inline-block; width: 18dp; height: 13dp; margin: 1dp 6dp 0dp 0dp; font-size: 10dp; "
		"text-align: center; color: #ffffff; background-color: " + look.colour + "; " + style + "\">" + look.tag + "</div>";
}

} // namespace KT1::Front

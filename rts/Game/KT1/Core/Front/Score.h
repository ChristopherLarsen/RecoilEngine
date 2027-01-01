/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the score screen's rules (UI-380 v3; code/LuaUI/lib/score_dialog.lua and stats_chart.lua): its pages, sub-tabs
// and sub-views, the rows and their order, the graph's lines, the chart's columns. No engine include.

#ifndef KT1_CORE_FRONT_SCORE_H
#define KT1_CORE_FRONT_SCORE_H

#include "LuaText.h"

#include "Game/KT1/Core/HudScore/Rows.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::Front {

// the engine's statistics at one time
struct Snapshot {
	float time = 0.0f;
	float metalUsed = 0.0f, metalProduced = 0.0f, metalExcess = 0.0f, energyUsed = 0.0f, energyProduced = 0.0f, energyExcess = 0.0f;
	float produced = 0.0f, died = 0.0f, received = 0.0f, sent = 0.0f, captured = 0.0f, outCaptured = 0.0f, killed = 0.0f, damage = 0.0f;
	std::optional<HudScore::Totals> fighting;
};
struct CommandDeath { float time = 0.0f; int victim = -1, killer = -1; };

struct ScoreArmy {
	int team = 0, ally = 0;
	bool me = false;
	std::string name, side, colour, result;
	std::vector<Snapshot> history;
	size_t snapshots = 0;                          // the stored statistics snapshots, the running entry not counted (UI-380 R10)
	std::map<std::string, float> classes;         // "built_air": the recorder's counts
	std::vector<std::pair<float, std::map<std::string, float>>> classHistory;   // 18-027: the same counts over time (seconds)
	HudScore::Totals totals;                      // of the fighting
	std::map<std::string, float> values;          // "general/count/score"
	Snapshot Last() const { return history.empty() ? Snapshot() : history.back(); }
	// UI-380: a running sample supplies totals even before the first archived
	// snapshot. It can also finish the same displayed second as that snapshot.
	void AppendSnapshot(const Snapshot& sample, bool running) {
		if (!running) ++snapshots;
		if (!history.empty() && history.back().time == sample.time) history.back() = sample;
		else history.push_back(sample);
	}
	float Class(const std::string& key) const {
		const auto c = classes.find(key);
		return c == classes.end() ? 0.0f : c->second;
	}
};

struct Score {
	// 15-033: a match can continue after this army has already received its result.
	static std::string ArmyResult(const std::string& lost, bool dead, bool won, const std::string& how) {
		if (lost == "resigned" || lost == "recalled") return lost;
		if (!lost.empty() || dead) return "defeated";
		if (how == "draw") return "draw";
		if (won) return "won";
		return how.empty() ? "in_play" : "defeated";
	}
	static std::string Banner(int playedSide, bool dead, const std::vector<int>& winners, const std::string& how) {
		if (playedSide < 0) return "unknown";
		if (dead) return "defeat";
		if (winners.empty()) return how == "draw" ? "draw" : "unknown";
		return std::find(winners.begin(), winners.end(), playedSide) != winners.end() ? "victory" : "defeat";
	}
	using Names = std::vector<std::string>;
	struct Sub { Names columns, views; };
	static const Sub& Of(const std::string& sub) {  // R4 to R6; "super" is the experimental class
		static const auto* subs = new std::map<std::string, Sub>{
			{"general", {{"score", "kills", "built", "losses", "mass", "energy"}, {"count", "mass_value", "energy_value"}}},
			{"units", {{"commander", "land", "naval", "air", "structure", "super"}, {"kills", "built", "losses"}}},
			{"resources", {{"mass_collected", "mass_spent", "mass_wasted", "energy_collected", "energy_spent", "energy_wasted"}, {"total", "rate"}}}};
		const auto s = subs->find(sub);
		return s == subs->end() ? subs->begin()->second : s->second;
	}
	static constexpr const char* PAGES[] = {"standard", "chart", "graph", "dual"};   // R1
	static constexpr const char* SUBS[] = {"general", "units", "resources"};         // R3
	static constexpr std::pair<const char*, const char*> QUICK[] = {{"score", "score"}, {"mass_in", "mass_produced"}, {"energy_in", "energy_produced"},
		{"total_built", "units_built"}, {"total_kills", "kills"}};
	static const Names& Stats() {                  // R9
		static const auto* stats = [] {
			auto* list = new Names{"units_built", "units_alive", "energy_produced", "mass_produced", "score", "kills", "losses", "energy_rate", "energy_spent", "energy_wasted",
				"mass_rate", "mass_spent", "mass_wasted"};
			for (const std::string c: {"air", "land", "naval", "super", "structure"}) for (const std::string k: {"built_", "killed_", "lost_"}) list->push_back(k + c);
			list->insert(list->end(), {"commanders_killed", "commanders_lost"});
			return list;
		}();
		return *stats;
	}

	// as the dialog opens: on the graph of the score (R1)
	std::string page = "graph", sub = "general", view = "count", graph = "score", chart = "overview";
	int column = 1;
	bool descending = true, logarithmic = false;

	void SetSub(const std::string& to) {           // R3, R7: its first column, descending, on its first sub-view
		sub = to;
		view = Of(sub).views.front();
		column = 1;
		descending = true;
	}
	bool SetView(const std::string& to) {
		const auto& views = Of(sub).views;
		const bool known = std::find(views.begin(), views.end(), to) != views.end();
		if (known) view = to;
		return known;
	}
	bool SetPage(const std::string& to) {          // true: another page shows
		if (to == page || std::find(std::begin(PAGES), std::end(PAGES), to) == std::end(PAGES)) return false;
		page = to;
		if (page == "dual") graph = "score", chart = "overview";   // R10
		return true;
	}
	void ClickHeader(int i) {                      // R7
		if (i < 1 || i > static_cast<int>(Of(sub).columns.size())) return;
		descending = column == i ? !descending : true;
		column = i;
	}
	void PickGraph(const std::string& stat) {
		if (std::find(Stats().begin(), Stats().end(), stat) != Stats().end()) graph = stat;
	}

	// R7: a whole number rounded down; an amount a second to one decimal (docs/engine/rules/ecoscale.md)
	float Cell(const ScoreArmy& a, const std::string& col) const {
		const bool viewless = sub == "general" && (col == "score" || col == "mass" || col == "energy");
		const auto v = a.values.find(sub + "/" + (viewless ? Of(sub).views.front() : view) + "/" + col);
		return v == a.values.end() ? 0.0f : view == "rate" && !viewless ? std::floor(v->second * 10.0f + 0.5f) / 10.0f : std::floor(v->second);
	}
	std::vector<const ScoreArmy*> Rows(const std::vector<ScoreArmy>& armies) const {
		std::vector<const ScoreArmy*> out;
		for (const auto& a: armies) out.push_back(&a);
		const auto& col = Of(sub).columns[column - 1];
		std::stable_sort(out.begin(), out.end(), [&](const ScoreArmy* x, const ScoreArmy* y) {
			return descending ? Cell(*x, col) > Cell(*y, col) : Cell(*x, col) < Cell(*y, col);
		});
		return out;
	}
	// R6: income less spending plus what is stored over the store's size
	static float WastedRate(float income, float spending, float stored, float capacity) { return std::max(0.0f, income - spending + stored - capacity); }
	// R9: an enemy commander it killed
	static int Marks(const std::vector<ScoreArmy>& armies, const std::vector<CommandDeath>& deaths, const ScoreArmy& a) {
		int n = 0;
		for (const auto& d: deaths)
			for (const auto& v: armies) if (d.killer == a.team && v.team == d.victim && v.team != a.team && v.ally != a.ally) ++n;
		return n;
	}

	// one army's line: time, value
	using Points = std::vector<std::pair<float, float>>;
	static Points Line(const ScoreArmy& a, const std::string& stat, const std::vector<CommandDeath>& deaths, const HudScore::ScoreValues* values) {
		Points out;
		for (size_t i = 0; i < a.history.size(); ++i) {
			const auto& h = a.history[i];
			const Snapshot* before = i > 0 && h.time > a.history[i - 1].time ? &a.history[i - 1] : nullptr;
			float v = 0.0f;
			if (const auto f = Field(h, stat)) v = *f;
			else if (stat == "energy_rate") v = before == nullptr ? 0.0f : (h.energyProduced - before->energyProduced) / (h.time - before->time);
			else if (stat == "mass_rate") v = before == nullptr ? 0.0f : (h.metalProduced - before->metalProduced) / (h.time - before->time);
			else if (stat == "score") v = values == nullptr ? 0.0f : Points3(h, FightingAt(a, h), *values);
			else if (stat.starts_with("commanders_")) {
				for (const auto& d: deaths) if (d.time <= h.time && (stat == "commanders_lost" ? d.victim == a.team : d.killer == a.team && d.victim != a.team)) v += 1.0f;
			} else if (!a.classHistory.empty()) return ClassLine(a, stat);
			else v = Final(a, stat);               // by class without the recorder's samples: the final count only
			out.emplace_back(h.time, v);
		}
		return out;
	}
	// 18-027: a class's line from the recorder's samples, ending on the final count
	static Points ClassLine(const ScoreArmy& a, const std::string& stat) {
		Points out;
		const std::string key = stat.starts_with("killed_") ? "kills_" + stat.substr(7) : stat;
		for (const auto& [time, counts]: a.classHistory) {
			const auto c = counts.find(key);
			out.emplace_back(time, c == counts.end() ? 0.0f : c->second);
		}
		const float end = std::max(a.Last().time, out.back().first);
		if (end > out.back().first) out.emplace_back(end, Final(a, stat));
		else out.back().second = Final(a, stat);
		return out;
	}
	// 15-073: later losses, high-value kills and commander bonuses must not rewrite earlier samples.
	static HudScore::Totals FightingAt(const ScoreArmy& a, const Snapshot& h) {
		if (h.fighting) return *h.fighting;
		const auto last = a.Last();
		if (h.time == last.time) return a.totals;
		// DESIGN: pre-v3 saves store counts only. Keep their estimate where possible,
		// but never spread a value backwards when no corresponding units were counted.
		const auto share = [](float now, float end) { return end > 0.0f ? std::clamp(now / end, 0.0f, 1.0f) : 0.0f; };
		const float k = share(h.killed, last.killed), d = share(h.died, last.died);
		const auto& t = a.totals;
		return {t.massDestroyed * k, t.massLost * d, t.energyDestroyed * k, t.energyLost * d, std::floor(t.kills * k)};
	}
	static float Points3(const Snapshot& h, const HudScore::Totals& t, const HudScore::ScoreValues& v) {
		return HudScore::Score(HudScore::Stats{h.metalUsed, h.energyUsed, 0, 0}, t, v).value_or(0.0f);
	}
	static float Sample(const Points& p, float at) {
		if (p.empty()) return 0.0f;
		if (at <= p.front().first) return p.front().second;
		for (size_t i = 1; i < p.size(); ++i) {
			if (at > p[i].first) continue;
			const float f = (at - p[i - 1].first) / std::max(1e-6f, p[i].first - p[i - 1].first);
			return p[i - 1].second + (p[i].second - p[i - 1].second) * f;
		}
		return p.back().second;
	}

	// R8: the chart
	using Stack = std::vector<std::pair<std::string, float>>;
	static constexpr const char* CLASSES[] = {"air", "land", "naval", "super", "commander", "structure"};
	static constexpr const char* CHARTS[] = {"mass", "energy", "built", "kills"};
	static Stack Overview(const ScoreArmy& a, const std::string& chart) {
		const auto h = a.Last();
		if (chart == "mass") return {{"collected", h.metalProduced}, {"wasted", h.metalExcess}};
		if (chart == "energy") return {{"collected", h.energyProduced}, {"wasted", h.energyExcess}};
		Stack out;
		for (const char* c: CLASSES) out.emplace_back(c, a.Class(chart + "_" + c));
		return out;
	}
	static Stack Detail(const ScoreArmy& a, const std::string& chart) {
		const auto h = a.Last();
		if (chart == "mass") return {{"in", h.metalProduced}, {"out", h.metalUsed}, {"wasted", h.metalExcess}};
		if (chart == "energy") return {{"in", h.energyProduced}, {"out", h.energyUsed}, {"wasted", h.energyExcess}};
		Stack out = Overview(a, chart);
		for (auto& [name, value]: out) if (chart == "kills" && name == "commander") value = a.Class("built_commander");   // PARITY: the reference's quirk (2026-11-13)
		return out;
	}
	static float Total(const Stack& s) {
		float sum = 0.0f;
		for (const auto& [name, value]: s) sum += value;
		return sum;
	}

private:
	static std::optional<float> Field(const Snapshot& h, const std::string& stat) {
		static constexpr std::pair<const char*, float Snapshot::*> FIELDS[] = {{"units_built", &Snapshot::produced}, {"energy_produced", &Snapshot::energyProduced},
			{"mass_produced", &Snapshot::metalProduced}, {"kills", &Snapshot::killed}, {"losses", &Snapshot::died}, {"energy_spent", &Snapshot::energyUsed},
			{"energy_wasted", &Snapshot::energyExcess}, {"mass_spent", &Snapshot::metalUsed}, {"mass_wasted", &Snapshot::metalExcess}};
		for (const auto& [name, field]: FIELDS) if (stat == name) return h.*field;
		if (stat == "units_alive") return h.produced + h.received + h.captured - h.died - h.sent - h.outCaptured;
		return std::nullopt;
	}
	static float Final(const ScoreArmy& a, const std::string& stat) {   // killed_air -> kills_air
		return a.Class(stat.starts_with("killed_") ? "kills_" + stat.substr(7) : stat);
	}
};

} // namespace KT1::Core::Front

#endif

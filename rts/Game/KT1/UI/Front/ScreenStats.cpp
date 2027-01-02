/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "ScreenStats.h"

#include "Game/KT1/Host/HudKit.h"
#include "Game/UI/MouseHandler.h"

#include <cmath>

namespace KT1::Front {
namespace {

namespace F = Core::Front;
using F::Score;
using Core::HudKit::Fmt;

constexpr int COLUMNS = 150;                  // DESIGN: the graph's dots per line
constexpr float LEFT = 0.5f, WIDE = 98.5f, BOTTOM = 1.0f, HIGH = 96.0f, MARK = 0.4f, RISER = 0.5f;   // DESIGN: per cent of the graph's box
constexpr float MILLION = 1e6f, TEN_THOUSAND = 1e4f, THOUSAND = 1e3f;   // DESIGN: the labels' units
constexpr int HOUR = 3600, MINUTE = 60;       // DESIGN: seconds
constexpr float STACK = 60.0f;                // DESIGN: dp of a whole stack
constexpr int STACK_CELL = 96;                // DESIGN: dp, the total's line and a whole stack below it

struct Word { const char* id; const char* key; };
constexpr Word COLUMN_KEYS[] = {{"mass", "stats.r1"}, {"energy", "stats.r2"}, {"commander", "stats.class_commander"}, {"land", "stats.class_land"}, {"naval", "stats.class_naval"},
	{"air", "stats.class_air"}, {"structure", "stats.class_structure"}, {"super", "stats.class_super"}, {"mass_collected", "stats.r1_collected"},
	{"mass_spent", "stats.r1_spent"}, {"mass_wasted", "stats.r1_wasted"}, {"energy_collected", "stats.r2_collected"}, {"energy_spent", "stats.r2_spent"},
	{"energy_wasted", "stats.r2_wasted"}};
constexpr Word VIEW_KEYS[] = {{"count", "stats.view_count"}, {"mass_value", "stats.view_mass_value"}, {"energy_value", "stats.view_energy_value"}, {"rate", "stats.rate_view"}};
constexpr Word VIEW_IDS[] = {{"count", "stg-count"}, {"mass_value", "stg-mass"}, {"energy_value", "stg-energy"}, {"kills", "stu-kills"}, {"built", "stu-built"},
	{"losses", "stu-lost"}, {"total", "stv-total"}, {"rate", "stv-rate"}};
constexpr Word SUB_NAMES[] = {{"general", "General"}, {"units", "Units"}, {"resources", "Resources"}};   // ids, not shown
constexpr Word CHART_KEYS[] = {{"overview", "stats.chart_overview"}, {"mass", "stats.chart_mass"}, {"energy", "stats.chart_energy"}, {"built", "stats.chart_built"},
	{"kills", "stats.chart_kills"}};
constexpr Word STACK_COLOURS[] = {{"air", "#7fc4e8"}, {"land", "#9ccf7a"}, {"naval", "#5a8fd8"}, {"super", "#d89ae0"}, {"commander", "#f0c060"}, {"structure", "#b0b6bb"},
	{"wasted", "#c06060"}};

template<size_t N> std::string Of(const Word (&words)[N], const std::string& id, const std::string& other) {
	for (const auto& w: words) if (id == w.id) return w.key;
	return other;
}
std::string Clock(float seconds) {
	const int t = static_cast<int>(seconds);
	const int h = t / HOUR, m = t / MINUTE % MINUTE, sec = t % MINUTE;
	return h > 0 ? Fmt("%d:%02d:%02d", h, m, sec) : Fmt("%d:%02d", m, sec);
}
std::string Whole(float v) { return std::to_string(static_cast<long long>(v)); }
std::string Number(float v) {
	if (v >= MILLION) return HudKit::Number(v / MILLION, "%.1f") + "M";
	if (v >= TEN_THOUSAND) return HudKit::Number(v / THOUSAND, "%.1f") + "k";
	return Whole(std::floor(v + 0.5f));   // DESIGN: to the nearest
}
std::string Short(float value) {               // stats_chart.lua Label
	const float v = std::floor(value);
	if (v >= MILLION) return HudKit::Number(v / MILLION, "%.1f") + "M";
	return v >= THOUSAND ? HudKit::Number(v / THOUSAND, "%.1f") + "k" : Whole(v);
}
std::string Percent(float v) { return HudKit::Number(v, "%.2f") + "%"; }
std::string Swatch(const std::string& colour) { return "<div class=\"st-sw\" style=\"background-color: " + colour + ";\"></div>"; }
std::string RowOpen(const F::ScoreArmy& a, const char* style = "") { return std::string("<div class=\"st-tr") + (a.me ? " me" : "") + "\"" + style + ">"; }
std::string Cell(bool best, int width) { return std::string("<div class=\"st-td num") + (best ? " best" : "") + "\" style=\"width: " + std::to_string(width) + "dp;\">"; }

} // namespace

void Stats::Show(StatsOptions o) {
	opts = std::move(o);
	th.Reset();
	th.rerender = [this] { Render(); };
	s = {};
	facts = ReadScore(host, opts.winners);
	Render();
}

std::string Stats::Name(const Army& a) const { return Swatch(a.colour) + Badge(host.data.Catalog(), a.side) + Esc(a.name); }

std::string Stats::TableHead(int width) {
	std::string t = "<div class=\"st-thead\"><div class=\"st-th st-army\">" + TE("stats.army") + "</div><div class=\"st-th\" style=\"width: 130dp;\">" + TE("stats.result") + "</div>";
	int i = 0;
	for (const auto& c: Score::Of(s.sub).columns) {
		const bool active = s.column == ++i;
		const auto text = TE(Of(COLUMN_KEYS, c, "stats." + c)), id = "stc" + std::to_string(i);
		t += std::string("<div class=\"st-th num sort") + (active ? " active" : "") + "\" id=\"" + id + "\" style=\"width: " + std::to_string(width) + "dp;\" title=\"" + text + "\">" + text
			+ (!active ? "" : s.descending ? "<span class=\"st-chev\"></span>" : "<span class=\"st-chev up\"></span>") + "</div>";
		host.screen.On(id, [this, i] {
			s.ClickHeader(i);
			Render();
		});
	}
	return t + "</div>";
}
std::string Stats::TableRow(const Army& a, const std::vector<float>& best, int width) const {
	std::string t = RowOpen(a) + "<div class=\"st-td st-army\">" + Name(a) + " <span class=\"st-side\">" + Esc(a.side)
		+ "</span></div><div class=\"st-td\" style=\"width: 130dp;\">" + Esc(a.result) + "</div>";
	size_t i = 0;
	for (const auto& c: Score::Of(s.sub).columns) {
		const float v = s.Cell(a, c), top = best[i++];
		t += Cell(v > 0.0f && v == top, width) + (s.view == "rate" ? T("stats.rate", One(Whole(v))) : Number(v)) + "</div>";
	}
	return t + "</div>";
}
std::string Stats::Table() {
	const int width = s.sub == "resources" ? 200 : 150;   // DESIGN: dp a column
	std::string t = TableHead(width) + "<div class=\"st-tbody\">";
	std::vector<float> best;                    // ties all win; zero never wins
	for (const auto& c: Score::Of(s.sub).columns) {
		best.push_back(0.0f);
		for (const auto& a: facts.armies) best.back() = std::max(best.back(), s.Cell(a, c));
	}
	for (const auto* a: s.Rows(facts.armies)) t += TableRow(*a, best, width);
	t += "</div>";
	if (s.sub == "resources") t += "<div class=\"th-help st-note\">" + T("stats.wasted_note") + "</div>";
	return t;
}
std::string Stats::Standard() {
	std::string t = "<div class=\"th-tabs st-subtabs\">";
	for (const std::string sub: Score::SUBS) {
		const auto id = "stt-" + Of(SUB_NAMES, sub, sub);
		t += th.Tab(id, T("stats.tab_" + sub), sub == s.sub);
		host.screen.On(id, [this, sub] {
			if (s.sub == sub) return;
			s.SetSub(sub);
			Render();
		});
	}
	t += "</div><div class=\"st-subs\">";
	for (const auto& view: Score::Of(s.sub).views) {
		const auto id = Of(VIEW_IDS, view, view);
		t += th.Chip(id, T(Of(VIEW_KEYS, view, "stats." + view)), view == s.view);
		host.screen.On(id, [this, view] {
			s.SetView(view);
			Render();
		});
	}
	return t + "</div><div class=\"st-table\">" + Table() + "</div>";
}

std::string Stats::OverviewCell(int row, const char* chart, const Score::Stack& stack, bool best) {
	const float total = Score::Total(stack);
	std::string t = std::string("<div class=\"st-td num") + (best ? " best" : "") + "\" style=\"width: 150dp; height: " + std::to_string(STACK_CELL) + "dp;\"><div>" + Short(total) + (best ? " *" : "") + "</div>";   // DESIGN: dp a column
	for (const auto& [name, value]: stack) {
		const int h = total > 0.0f ? std::max(0, static_cast<int>(std::floor(STACK * value / total))) : 0;
		const auto id = "stcs-" + std::to_string(row) + "-" + chart + "-" + name;
		t += "<div id=\"" + id + "\" title=\"" + Number(value) + "\" style=\"height: " + std::to_string(h) + "dp; width: 36dp; margin-left: auto; background-color: " + Of(STACK_COLOURS, name, "#6cb0c8") + ";\"></div>";
		host.screen.On(id, [this, chart] {
			s.chart = chart;
			Render();
		});
	}
	return t + "</div>";
}
std::string Stats::Overview() {
	std::map<std::string, float> best;
	for (const char* c: Score::CHARTS) for (const auto& a: facts.armies) best[c] = std::max(best[c], Score::Total(Score::Overview(a, c)));
	std::string t = "<div class=\"st-thead\"><div class=\"st-th st-army\" style=\"width: 260dp;\">" + TE("stats.army") + "</div>";
	for (const auto& page: CHART_KEYS)          // a heading over each column of stacks
		if (std::string_view(page.id) != "overview") t += "<div class=\"st-th num\" style=\"width: 150dp;\">" + TE(page.key) + "</div>";
	t += "</div>";
	int row = 0;
	for (const auto& a: facts.armies) {
		++row;
		t += RowOpen(a, " style=\"height: 110dp;\"") + "<div class=\"st-td st-army\" style=\"width: 260dp;\">" + Name(a) + "</div>";
		for (const char* c: Score::CHARTS) {
			const auto stack = Score::Overview(a, c);
			t += OverviewCell(row, c, stack, best[c] > 0.0f && Score::Total(stack) == best[c]);
		}
		t += "</div>";
	}
	return t;
}
std::string Stats::Detail() {
	std::string t;
	int row = 0;
	for (const auto& a: facts.armies) {
		++row;
		t += RowOpen(a) + "<div class=\"st-td st-army\" style=\"width: 260dp;\">" + Name(a) + "</div>";
		int column = 0;
		for (const auto& [name, value]: Score::Detail(a, s.chart)) {
			const auto label = TE((s.chart == "mass" || s.chart == "energy" ? "stats.chart_" : "stats.class_") + name);
			const auto id = "stcd-" + std::to_string(row) + "-" + std::to_string(++column);
			t += "<div class=\"st-td num\" id=\"" + id + "\" style=\"width: 130dp;\" title=\"" + label + "\">" + Short(value) + "<br/>" + label + "</div>";
			host.screen.On(id, [this] {
				s.chart = "overview";
				Render();
			});
		}
		t += "</div>";
	}
	return t + "<div class=\"th-help st-note\">" + TE("stats.chart_back") + "</div>";
}
std::string Stats::Chart() {
	std::string t = "<div class=\"st-subs\">";
	for (const auto& page: CHART_KEYS) {
		const auto id = std::string("stch-") + page.id;
		t += th.Chip(id, T(page.key), s.chart == page.id);
		host.screen.On(id, [this, &page] {
			s.chart = page.id;
			Render();
		});
	}
	return t + "</div><div class=\"st-table\">" + (s.chart == "overview" ? Overview() : Detail()) + "</div>";
}

float Stats::Height(float v) const {
	if (maxValue <= 0.0f) return BOTTOM;
	return BOTTOM + HIGH * (s.logarithmic ? std::log(1.0f + v) / std::log(1.0f + maxValue) : v / maxValue);
}
// small squares of the document itself: one per column and line, placed in per cent of the box
std::string Stats::Dots() {
	maxValue = 0.0f, maxTime = 1.0f, points = 0;
	lines.clear();
	for (const auto& d: facts.deaths) maxTime = std::max(maxTime, d.time);
	for (const auto& a: facts.armies) {
		// The graph must respect the same per-army visibility as the score table.
		if (s.graph == "score" && !a.values.contains("general/count/score")) lines.emplace_back();
		else lines.push_back(Score::Line(a, s.graph, facts.deaths, facts.values ? &*facts.values : nullptr));
		for (const auto& [time, value]: lines.back()) maxValue = std::max(maxValue, value), maxTime = std::max(maxTime, time), ++points;
	}
	std::string t;
	for (size_t i = 0; i < lines.size(); ++i) {
		const bool line = lines[i].size() > 1;
		const int last = lines[i].empty() ? -1 : line ? COLUMNS : 0;
		for (int c = 0; c <= last; ++c) {
			const float share = static_cast<float>(c) / COLUMNS;
			if (c > 0) {   // a riser joins this dot to the one before it, so a steep line has no gaps
				const float from = Height(Score::Sample(lines[i], maxTime * static_cast<float>(c - 1) / COLUMNS)), to = Height(Score::Sample(lines[i], maxTime * share));
				if (std::abs(to - from) > RISER)
					t += "<div style=\"position: absolute; left: " + Percent(LEFT + WIDE * share) + "; bottom: " + Percent(std::min(from, to)) + "; width: 3dp; height: "
						+ Percent(std::abs(to - from)) + "; background-color: " + facts.armies[i].colour + ";\"></div>";
			}
			t += "<div style=\"position: absolute; left: " + Percent(LEFT + WIDE * share) + "; bottom: " + Percent(Height(Score::Sample(lines[i], maxTime * share)))
				+ "; width: " + (line ? "0.8%" : "6dp") + "; height: 3dp; background-color: " + facts.armies[i].colour + ";\"></div>";
		}
	}
	t += "<div style=\"position: absolute; left: 0.5%; bottom: 0.5%; width: 99%; height: 1dp; background-color: #e8f0f338;\"></div>";
	for (const auto& d: facts.deaths) {        // a mark on the victim's line where its command unit died
		for (size_t i = 0; i < lines.size(); ++i) {
			if (facts.armies[i].team != d.victim) continue;
			t += "<div class=\"st-mark\" style=\"left: " + Percent(LEFT + WIDE * std::min(1.0f, d.time / maxTime) - MARK) + "; bottom: "
				+ Percent(Height(Score::Sample(lines[i], d.time)) - 1.0f) + ";\"></div>";
		}
	}
	return t + "<div id=\"st-cursor\" class=\"hidden\" style=\"position: absolute; top: 0dp; height: 100%; width: 1dp; background-color: #bfe7f0;\"></div>"
		"<div class=\"th-label\" style=\"position: absolute; left: 8dp; top: 6dp;\">" + T("stats.max", One(Number(maxValue))) + "</div>";
}
// R9: the title, the players in their colours with one mark per enemy commander killed, the lines
std::string Stats::Graph(bool picks) {
	std::string t = "<div class=\"th-label st-gtitle\" id=\"st-gtitle\">" + TE("stats.graph." + s.graph) + "</div><div class=\"st-legend\">";
	for (const auto& a: facts.armies) {
		t += "<span class=\"st-key\"><span class=\"st-sw\" style=\"background-color: " + a.colour + ";\"></span>" + Esc(a.name);
		for (int n = Score::Marks(facts.armies, facts.deaths, a); n > 0; --n) t += "<span class=\"st-kill\"></span>";
		t += "</span>";
	}
	t += "</div><div class=\"st-graph\" id=\"st-graph\">" + Dots() + "</div>";
	t += "<div class=\"th-help st-readout\" id=\"st-readout\">" + T(points == 0 ? "stats.no_data" : "stats.hover") + "</div>";
	return picks ? t + Picks() : t;
}
std::string Stats::Picks() {
	std::string t = "<div class=\"st-picks\">";
	const auto chip = [this, &t](const std::string& id, const std::string& key, const std::string& stat) {
		t += th.Chip(id, T(key), stat == s.graph);
		host.screen.On(id, [this, stat] {
			s.PickGraph(stat);
			Render();
		});
	};
	int i = 0;
	for (const auto& [name, stat]: Score::QUICK) chip("gs" + std::to_string(++i), std::string("stats.quick.") + name, stat);
	t += th.Btn("st-log", T(s.logarithmic ? "stats.scale_log" : "stats.scale_linear"), "st-logbtn") + "</div><div class=\"st-picks st-list\">";
	i = 0;
	for (const auto& stat: Score::Stats()) chip("gl" + std::to_string(++i), "stats.graph." + stat, stat);
	host.screen.On("st-log", [this] {
		s.logarithmic = !s.logarithmic;
		Render();
	});
	return t + "</div><div class=\"th-help st-note\">" + T(facts.recorder ? "stats.marks_note" : "stats.marks_off") + "</div>";
}

void Stats::Tabs(std::string& t) {
	for (const std::string page: Score::PAGES) {
		t += th.Tab("stp-" + page, T("stats.tab_" + page), page == s.page);
		host.screen.On("stp-" + page, [this, page] { if (s.SetPage(page)) Render(); });
	}
	if (!opts.go) return;
	t += th.Tab("st-continue", opts.continueLabel.empty() ? T("stats.continue") : opts.continueLabel, false);
	host.screen.On("st-continue", [this] { Fn(opts.go)(); });
}
void Stats::Render() {
	th.Begin();
	const char* cls = opts.outcome == "victory" ? "win" : opts.outcome == "defeat" ? "lose" : "";
	const bool known = opts.outcome == "victory" || opts.outcome == "defeat" || opts.outcome == "draw";
	std::string t = "<div class=\"th-screen th\" id=\"st-root\"><div class=\"st-head\"><div class=\"th-brand\">" + TE("main.game_name") + "</div><div class=\"st-out " + cls + "\">"
		+ TE(known ? "stats." + opts.outcome : "stats.match_over") + "</div><div class=\"th-label st-time\">" + T("stats.game_time", One(Clock(facts.matchTime)))
		+ "</div>" + (facts.replayLost ? "<div class=\"st-lost\" id=\"st-lost\">" + TE("stats.replay_lost") + "</div>" : "") + "</div><div class=\"th-glass st-main\"><div class=\"th-tabs\">";
	Tabs(t);
	t += "</div>";
	size_t snapshots = 0;
	for (const auto& a: facts.armies) snapshots = std::max(snapshots, a.snapshots);   // UI-380-L: before the first snapshot, No Score
	if (s.page == "standard") t += Standard();
	else if (snapshots == 0) t += "<div class=\"th-help st-note\" id=\"st-noscore\">" + TE("stats.no_score") + "</div>";   // R10
	else {
		if (s.page != "chart") t += Graph(s.page != "dual");
		if (s.page == "dual") s.chart = "overview";
		if (s.page != "graph") t += Chart();
	}
	t += "</div><div class=\"st-foot\">";
	const auto button = [this, &t](const char* id, const char* key, const Fn& fn) {
		if (!fn) return;
		t += th.Btn(id, T(key), "cta");
		host.screen.On(id, fn);
	};
	button("st-close", "stats.close", opts.close);
	host.screen.Html(t + "</div>" + Theme::Layer() + "</div>");
	th.Apply();
}

std::string Stats::Readout(float time) const {
	std::string text;
	for (size_t i = 0; i < lines.size(); ++i) {
		const std::pair<float, float>* best = nullptr;
		for (const auto& p: lines[i]) if (best == nullptr || std::abs(p.first - time) < std::abs(best->first - time)) best = &p;
		if (best != nullptr) text += "<span class=\"st-at\">" + Esc(T("stats.readout", {{"1", facts.armies[i].name}, {"2", Number(best->second)}, {"3", Clock(std::max(0.0f, best->first - (facts.time - facts.matchTime)))}})) + "</span>";
	}
	return text;
}
// the sample nearest to the cursor's time, and a cursor line
void Stats::Update(float) {
	th.Update();
	if ((s.page != "graph" && s.page != "dual") || points == 0 || mouse == nullptr) return;
	auto* el = host.El("st-graph");
	auto* readout = host.El("st-readout");
	auto* cursor = host.El("st-cursor");
	if (el == nullptr || readout == nullptr || cursor == nullptr) return;
	const float w = el->GetOffsetWidth(), x = mouse->lastx - el->GetAbsoluteLeft(), y = mouse->lasty - el->GetAbsoluteTop();
	const bool over = w > 10.0f && x >= 0.0f && x <= w && y >= 0.0f && y <= el->GetOffsetHeight();   // DESIGN: a laid-out graph
	if (over) cursor->SetProperty("left", Percent(x / w * 100.0f));   // DESIGN: per cent
	cursor->SetClass("hidden", !over);
	const auto rml = over ? Readout(x / w * maxTime) : TE("stats.hover");
	if (readout->GetInnerRML() != rml) readout->SetInnerRML(rml);
}

void Stats::Tab(const std::string& name) {
	for (const auto& sub: SUB_NAMES) {
		if (name != sub.key) continue;
		s.page = "standard";
		s.SetSub(sub.id);
		return;
	}
	s.SetPage(F::Lower(name));
}
Value Stats::State() const {
	Value out = Value::Table();
	for (const auto& [key, value]: {std::pair{"page", &s.page}, std::pair{"sub", &s.sub}, std::pair{"view", &s.view}, std::pair{"graph", &s.graph}, std::pair{"chart", &s.chart}})
		out.Set(Value(key), Value(*value));
	out.Set(Value("sortCol"), Value(s.column));
	out.Set(Value("sortDesc"), Value(s.descending));
	return out;
}
Value Stats::Armies() const {
	Value out = Value::Table();
	int n = 0;
	for (const auto& a: facts.armies) {
		const auto h = a.Last();
		Value last = Value::Table(), row = Value::Table();
		for (const auto& [key, value]: {std::pair{"unitsKilled", h.killed}, std::pair{"unitsProduced", h.produced}, std::pair{"unitsDied", h.died}, std::pair{"metalProduced", h.metalProduced},
				std::pair{"energyProduced", h.energyProduced}, std::pair{"metalUsed", h.metalUsed}, std::pair{"energyUsed", h.energyUsed}, std::pair{"damageDealt", h.damage}})
			last.Set(Value(key), Value::Float(value));
		row.Set(Value("team"), Value(a.team));
		row.Set(Value("ally"), Value(a.ally));
		row.Set(Value("name"), Value(a.name));
		row.Set(Value("last"), last);
		out.Set(Value(++n), row);
	}
	return out;
}
Value Stats::Events() const {
	Value out = Value::Table();
	int n = 0;
	for (const auto& d: facts.deaths) {
		Value row = Value::Table();
		row.Set(Value("t"), Value::Float(d.time));
		row.Set(Value("victim"), Value(d.victim));
		row.Set(Value("killer"), Value(d.killer));
		out.Set(Value(++n), row);
	}
	return out;
}
std::vector<Value> Stats::Call(const std::string& access, const std::vector<Value>& args) {
	const auto text = args.empty() ? std::string() : args[0].Text();
	if (access == "State") return {State()};
	if (access == "Armies") return {Armies()};
	if (access == "Events") return {Events()};
	if (access == "ScoreOf" && !args.empty()) {
		for (const auto& a: facts.armies) {
			const auto score = a.values.find("general/count/score");
			if (a.team == args[0].At(Value("team")).Int(-1)) return {Value::Float(score == a.values.end() ? 0.0f : score->second)};
		}
		return {Value(0)};
	}
	if (access == "Outcome") return {Value(opts.outcome), Value::Float(facts.time)};
	if (access == "SortState") return {Value(s.column), Value(s.descending)};
	if (access == "Focused") return th.focus.empty() ? std::vector<Value>{} : std::vector<Value>{Value(th.focus)};
	if (access == "Marks") {
		int n = 0;
		for (const auto& d: facts.deaths) for (const auto& a: facts.armies) n += a.team == d.victim;
		return {Value(host.El("st-graph") == nullptr ? 0 : n)};
	}
	if (access == "Order") {
		Value list = Value::Table();
		int n = 0;
		for (const auto* a: s.Rows(facts.armies)) list.Set(Value(++n), Value(a->team));
		return {list};
	}
	if (access == "SetTab") Tab(text);
	else if (access == "GraphStat") s.PickGraph(text);
	else if (access == "UnitsSub") s.SetView(text == "lost" ? "losses" : text);
	else if (access == "Sort") s.ClickHeader(std::atoi(text.c_str()));
	else return {};
	Render();
	return {};
}

} // namespace KT1::Front

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the score screen after a match (code/LuaUI/frontend/screens/stats.lua; UI-SPEC SCR-14, UI-380 v3).

#ifndef KT1_UI_FRONT_SCREEN_STATS_H
#define KT1_UI_FRONT_SCREEN_STATS_H

#include "FrontTheme.h"
#include "ScoreReads.h"

namespace KT1::Front {

struct StatsOptions {
	std::string outcome = "unknown";    // victory, defeat, draw
	std::vector<int> winners;           // ally teams
	std::string continueLabel;
	Fn go, rematch, close;              // none: no such button
};

class Stats final: public Screen {
public:
	explicit Stats(Host& h): host(h), th(h) {}
	void Show(StatsOptions o);
	void Enter() override {
		StatsOptions o;
		o.go = [this] { host.Back(); };
		Show(std::move(o));
	}
	void Update(float) override;
	bool Key(int key, bool shift) override { return th.Key(key, shift); }
	std::vector<Value> Call(const std::string& access, const std::vector<Value>& args) override;

private:
	using Army = Core::Front::ScoreArmy;
	void Render();
	void Tabs(std::string& t);
	std::string Standard();
	std::string Table();
	std::string TableHead(int width);
	std::string TableRow(const Army& a, const std::vector<float>& best, int width) const;
	std::string Chart();
	std::string Overview();
	std::string OverviewCell(int row, const char* chart, const Core::Front::Score::Stack& stack, bool best);
	std::string Detail();
	std::string Graph(bool picks);
	std::string Picks();
	std::string Dots();
	std::string Readout(float time) const;
	float Height(float value) const;
	std::string Name(const Army& a) const;
	void Tab(const std::string& name);
	Value State() const;
	Value Armies() const;
	Value Events() const;

	Host& host;
	Theme th;
	StatsOptions opts;
	Core::Front::Score s;
	ScoreFacts facts;
	std::vector<Core::Front::Score::Points> lines;
	float maxValue = 0.0f, maxTime = 1.0f;
	size_t points = 0;
};

} // namespace KT1::Front

#endif

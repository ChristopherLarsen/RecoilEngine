/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Tutorial core cases: tut_director.lua's steps played, skipped, left, set back, saved and read back.

#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Core/Tutorial/Tutorial.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Tutorial;

constexpr int32_t EVERY = 15;   // DESIGN: the script's

class Fake final : public World {
public:
	struct U { std::string name; int32_t team; Pos at; };
	int32_t frame = 0, next = 10;
	float wetBelow = -1;            // DESIGN: dry everywhere
	std::map<int32_t, U> units;
	std::map<std::string, float> params;
	std::vector<std::string> log, grants;
	std::vector<Pos> points;
	Director* director = nullptr;
	int32_t held = 0;

	int32_t Frame() const override { return frame; }
	float Height(float x, float) const override { return x < wetBelow ? -1.0f : 1.0f; }
	void Turn(float a, float& c, float& s) const override { c = std::cos(a); s = std::sin(a); }
	std::vector<Pos> MexPoints() const override { return points; }
	int32_t Command(int32_t team) const override {
		for (const auto& [id, u] : units) if (u.team == team && u.name == "cmd") return id;
		return NONE;
	}
	bool Place(int32_t id, Pos& at) const override {
		const auto it = units.find(id);
		if (it == units.end()) return false;
		at = it->second.at;
		return true;
	}
	int32_t Built(int32_t team, const std::string& name) const override {
		int32_t n = 0;
		for (const auto& [id, u] : units) if (u.team == team && u.name == name) ++n;
		return n;
	}
	int32_t Create(const std::string& name, float x, float z, int32_t team) override {
		units[next] = {name, team, {x, z}};
		return next++;
	}
	void Kill(int32_t id) override {
		const auto it = units.find(id);
		if (it == units.end()) return;
		const U u = it->second;
		units.erase(it);
		director->Destroyed(id, u.team, u.name == "cmd" ? u.name : "");
	}
	void HoldFire(int32_t) override { ++held; }
	void Grant(int32_t, bool metal, float f) override { grants.push_back((metal ? "m" : "e") + std::to_string(static_cast<int>(f * 100))); }
	void Param(const char* key, float v) override { params[key] = v; }
	void Log(const std::string& t) override { log.push_back(t); }
	bool Logged(const std::string& part) const {
		for (const std::string& l : log) if (l.find(part) != std::string::npos) return true;
		return false;
	}
};

Step Make(const char* id, const char* kind) { Step s; s.id = id; s.kind = kind; return s; }
Script TheScript() {
	Script s;
	s.mapX = s.mapZ = 4000;
	s.fps = 30;
	s.values = {320, 760, 100, 180, 40, "tank", 2, EVERY};
	s.steps = {Make("welcome", "ack"), Make("camera", "client"), Make("move", "arrive"), Make("mex", "built"), Make("tanks", "built"), Make("attack", "kill")};
	s.steps[1].events = {"pan", "zoom"};
	s.steps[2].ring = "marker";
	s.steps[2].radius = 70.0f;
	s.steps[3].unit = "mex";
	s.steps[3].ring = "mex";
	s.steps[3].metal = 0.5f;
	s.steps[3].gives = {{"mex", true, std::nullopt, 0, 1}};
	s.steps[4].unit = "tank";
	s.steps[4].n = 2;
	s.steps[4].gives = {{"tank", false, -140.0f, 200, 2}};
	s.steps[5].ring = "targets";
	s.steps[5].needs = {{"tank", "tanks", 1}};
	return s;
}

struct Game {
	Script script = TheScript();
	State state;
	Fake w;
	Director d{script, state, w};
	Game() {
		w.director = &d;
		w.points = {{1250, 1200}, {1200, 1400}, {1900, 1900}};
		w.units[1] = {"cmd", 0, {1200, 1200}};
		d.Ready(0, 1);
		d.Begin(1200, 1200);
	}
	bool Run() {   // to the next check; true: the end's time is over
		w.frame += EVERY;
		return d.Frame(w.frame);
	}
	void Act() {
		const Step& step = script.steps[static_cast<size_t>(state.step) - 1];
		if (step.kind == "ack") d.Message("ack");
		for (const std::string& e : step.events) d.Message("ev:" + e);
		if (step.kind == "arrive") w.units[w.Command(0)].at = {state.ring.x, state.ring.z};
		for (int32_t i = w.Built(0, step.unit); step.kind == "built" && i < step.n; ++i) w.Create(step.unit, 1300, 1300, 0);
		if (step.kind == "kill") for (const int32_t u : std::vector<int32_t>(state.targets)) w.Kill(u);
	}
	void PlayTo(int32_t step) {
		for (int k = 0; k < 100 && state.step < step; ++k) { Act(); Run(); }
	}
};
} // namespace

KT1_CASE("TUT-PLAY", "every step in order to the end; the run is over two seconds later") {
	Game g;
	g.PlayTo(4);
	KT1_CHECK(g.state.ring.on && g.state.ring.x == 1200 && g.state.ring.z == 1400);   // the nearest point far enough off
	KT1_CHECK(g.w.grants == std::vector<std::string>{"m50"});
	g.PlayTo(6);
	KT1_CHECK(g.state.targets.size() == 2 && g.w.held == 2 && g.state.ring.r == 80);
	g.PlayTo(7);
	KT1_CHECK(g.w.Logged("ACCEPT PASS: 6 of 6 steps in order, 0 skipped, 6 completed by play"));
	KT1_CHECK(g.w.params["tut_done"] == 1 && g.w.params["tut_wr"] == 0 && !g.state.protect);
	int over = 0;
	for (int k = 0; k < 10; ++k) over += g.Run() ? 1 : 0;
	KT1_CHECK(over == 1);
}

KT1_CASE("TUT-SKIP", "a skipped step places its units; every step can be skipped") {
	Game g;
	for (int k = 0; k < 6; ++k) g.d.Message("skip");
	KT1_CHECK(g.w.Logged("ACCEPT PASS: 6 of 6 steps in order, 6 skipped, 0 completed by play"));
	KT1_CHECK(g.w.Built(0, "mex") == 1 && g.w.Built(0, "tank") == 2 && g.w.Built(1, "tank") == 0);
	KT1_CHECK(g.w.params["tut_msg"] == 3 && g.w.params["tut_msg_rev"] == 6);
	g.d.Message("skip");
	KT1_CHECK(g.state.step == 7);
}

KT1_CASE("TUT-SAFE", "a lost need goes back to its step; the command unit comes back; leaving ends the shield") {
	Game g;
	g.PlayTo(6);
	KT1_CHECK(g.d.Shields(0, true) && !g.d.Shields(1, true) && !g.d.Shields(0, false));
	for (const auto& [id, u] : std::map<int32_t, Fake::U>(g.w.units)) if (u.name == "tank" && u.team == 0) g.w.Kill(id);
	g.Run();
	KT1_CHECK(g.state.step == 5 && g.state.order.size() == 4 && g.w.params["tut_msg"] == 1);
	g.w.Kill(g.w.Command(0));
	KT1_CHECK(g.w.Command(0) != NONE && g.w.params["tut_msg"] == 2);
	g.PlayTo(7);
	KT1_CHECK(g.w.Logged("ACCEPT PASS") && g.w.Built(1, "tank") == 0);
	Game left;
	left.d.Message("end");
	left.d.Message("ack");
	left.Run();
	KT1_CHECK(left.state.step == 1 && left.w.params["tut_active"] == 0 && !left.d.Shields(0, true));
}

KT1_CASE("TUT-SPOT", "a marker on water: another direction; wet everywhere: straight ahead") {
	Game g;
	g.w.wetBelow = 1500;
	g.PlayTo(3);
	KT1_CHECK(g.state.ring.on && g.state.ring.x >= 1500);
	Game wet;
	wet.w.wetBelow = 9000;
	wet.PlayTo(3);
	KT1_CHECK(std::abs(wet.state.ring.x - (1200 + 320 * std::sqrt(0.5f))) < 0.1f);
}

KT1_CASE("TUT-SAVE", "the state read back is the state written, and plays on") {
	Game g;
	g.PlayTo(6);
	g.d.Message("ev:x");
	KT1::Core::Registry::Writer out;
	KT1::Core::Registry::WalkOut a(out);
	a(g.state);
	Game h;
	h.w = g.w;
	h.w.director = &h.d;
	const std::string bytes = out.Bytes();
	KT1::Core::Registry::Reader in(bytes);
	KT1::Core::Registry::WalkIn b(in);
	b(h.state);
	KT1_CHECK(b.Ok() && h.state.targets == g.state.targets && h.state.seen == g.state.seen && h.state.ring.x == g.state.ring.x);
	g.PlayTo(7);
	h.PlayTo(7);
	KT1_CHECK(h.w.log == g.w.log && h.state.quitAt == g.state.quitAt);
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: the order lines' geometry (WORLDDRAW D12). The cases are game-build
// tools/ui/hudstyle/test_orderline_geom.py's (GEO-01 .. GEO-16 and its planted faults) on the port; the golden cases
// (OGEO-GOLD-*) hold values the Lua gives for the same inputs (lupa, LuaJIT), to the last bit where the arithmetic is the
// same (see OrderGeomGoldTest.cpp).

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/OrderGeom.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::OrderGeom;

namespace {

double Hill(double x, double z) {   // the Python check's ground: a hill of 80 round (500, 0), a lake below zero past 900
	if (x > 900) return -20;
	const double d = std::sqrt((x - 500) * (x - 500) + z * z);
	return std::max(double(0), 80 - d * (double(4) / 10));
}

Leg MkLeg(int id, int tag, double x, double z) {
	Leg l;
	l.id = id; l.fam = "movement"; l.tag = tag; l.x = x; l.y = 0; l.z = z;
	return l;
}
Entry E(int id, double x, double z, double tx, double tz, int cmd = 10) {
	Entry e;
	e.unit = id; e.x = x; e.z = z;
	e.legs = {MkLeg(cmd, id, tx, tz), MkLeg(10, id + 100, tx + 300, tz)};
	return e;
}
std::vector<std::pair<double, double>> XZ(const Poly& p) {
	std::vector<std::pair<double, double>> v;
	for (const P3& q : p) v.push_back({q.x, q.z});
	return v;
}
std::vector<Group*> Groups(std::vector<Entry>& es, Grouper& gr) {
	for (Entry& e : es) gr.Add(e);
	return gr.List();
}
double WorstTurn(std::vector<std::pair<double, double>> P) {
	std::vector<std::pair<double, double>> Q;
	for (size_t k = 0; k < P.size(); ++k)
		if (k == 0 || std::hypot(P[k].first - P[k - 1].first, P[k].second - P[k - 1].second) > 1e-6) Q.push_back(P[k]);
	double w = 0;
	for (size_t i = 0; i + 2 < Q.size(); ++i) {
		const double ux = Q[i + 1].first - Q[i].first, uz = Q[i + 1].second - Q[i].second;
		const double vx = Q[i + 2].first - Q[i + 1].first, vz = Q[i + 2].second - Q[i + 1].second;
		const double nu = std::hypot(ux, uz), nv = std::hypot(vx, vz);
		if (nu < 1e-9 || nv < 1e-9) continue;
		const double c = std::max(double(-1), std::min(double(1), (ux * vx + uz * vz) / (nu * nv)));
		w = std::max(w, std::acos(c) * 180 / std::acos(double(-1)));
	}
	return w;
}
const double MAX_TURN = 30;

} // namespace

KT1_CASE("OGEO-01", "a leg follows the planned path ahead of the unit and ends on the target") {
	const Poly path = {{-40, 0, 0}, {0, 0, 0}, {100, 0, 50}, {200, 0, 50}, {300, 0, 0}};
	Leg leg; leg.x = 305; leg.z = 0;
	const auto p = XZ(LegPoints(10, 0, leg, &path, false));
	KT1_CHECK((p == std::vector<std::pair<double, double>>{{10, 0}, {100, 50}, {200, 50}, {305, 0}}));
}

KT1_CASE("OGEO-02", "a path that leads elsewhere is not used: a straight cut") {
	const Poly path = {{-40, 0, 0}, {0, 0, 0}, {100, 0, 50}, {200, 0, 50}, {300, 0, 0}};
	Leg leg; leg.x = 305; leg.z = 600;
	KT1_CHECK((XZ(LegPoints(10, 0, leg, &path, false)) == std::vector<std::pair<double, double>>{{10, 0}, {305, 600}}));
}

KT1_CASE("OGEO-03", "the line follows the ground within TOL, LIFT above the hilltop, water level at least, simplified") {
	double u = 0;
	const Follow4 f = Follow({{0, 0, 0}, {1000, 0, 0}}, Hill, 0, C().LIFT, u);
	double worst = 0, top = -1e9, lakeMin = 1e9;
	for (int k = 0; k <= 1000; k += 8) {
		const double x = k;
		for (size_t i = 0; i + 1 < f.size(); ++i)
			if (f[i].x <= x && x <= f[i + 1].x) {
				const double y = f[i].y + (f[i + 1].y - f[i].y) * (x - f[i].x) / std::max(f[i + 1].x - f[i].x, double(1) / 1000000000);
				const double g = x > 900 ? -20 : std::max(double(0), 80 - std::fabs(x - 500) * (double(4) / 10));
				worst = std::max(worst, std::fabs(y - (std::max(g, double(0)) + C().LIFT)));
				break;
			}
	}
	for (const P4& p : f) { top = std::max(top, p.y); if (p.x > 900) lakeMin = std::min(lakeMin, p.y); }
	KT1_CHECK_MSG(worst <= C().TOL + 0.5, "worst " + std::to_string(worst));
	KT1_CHECK(std::fabs(top - (80 + C().LIFT)) < 4);
	KT1_CHECK(lakeMin == C().LIFT);
	KT1_CHECK(std::fabs(u - 1000) < 1e-6);
	KT1_CHECK(double(f.size()) < 1000 / C().STEP);
}

KT1_CASE("OGEO-04", "four units with one queue share one line, centred; a fifth far away has its own") {
	std::vector<Entry> es = {E(1, 0, 0, 1000, 0), E(2, 40, 0, 1000, 0), E(3, 0, 40, 1000, 0), E(4, 40, 40, 1004, 0),
	                         E(5, 3000, 3000, 1000, 0)};
	Grouper gr;
	const auto list = Groups(es, gr);
	KT1_CHECK_EQ(list.size(), size_t(2));
	const Group* big = list[0]->n == 4 ? list[0] : list[1];
	const Group* one = list[0]->n == 4 ? list[1] : list[0];
	KT1_CHECK_EQ(big->n, 4);
	KT1_CHECK_EQ(one->n, 1);
	KT1_CHECK(std::fabs(big->x - 20) < 1e-6);
	KT1_CHECK(std::fabs(big->legs[0].x - 1001) < 1e-6);
	const SharedLineT s = SharedLine(*big);
	KT1_CHECK(s.x == big->x && s.z == big->z && s.starts == 0 && s.legs == &big->legs);
}

KT1_CASE("OGEO-05", "another order, another point (40 elmos off) or another target unit is another group") {
	{ std::vector<Entry> es = {E(1, 0, 0, 1000, 0), E(2, 40, 0, 1000, 0, 16)}; Grouper g; KT1_CHECK_EQ(Groups(es, g).size(), size_t(2)); }
	{ std::vector<Entry> es = {E(1, 0, 0, 1000, 0), E(2, 40, 0, 1040, 0)}; Grouper g; KT1_CHECK_EQ(Groups(es, g).size(), size_t(2)); }
	{
		std::vector<Entry> es = {E(1, 0, 0, 1000, 0), E(2, 40, 0, 1000, 0)};
		es[0].legs[0].target = 77; es[1].legs[0].target = 78;
		Grouper g; KT1_CHECK_EQ(Groups(es, g).size(), size_t(2));
	}
	{   // the planted fault: a grouper that ignores the queue (all order ids 10) puts the two in one group
		std::vector<Entry> es = {E(1, 0, 0, 1000, 0, 10), E(2, 40, 0, 1000, 0, 16)};
		for (Entry& e : es) for (Leg& l : e.legs) l.id = 10;
		Grouper g; KT1_CHECK_EQ(Groups(es, g).size(), size_t(1));
	}
}

KT1_CASE("OGEO-07", "instances: ribbon pieces stop short for the arrowhead, which ends on the target; MAX_INST caps") {
	std::vector<float> buf;
	const Follow4 ff = Follow({{0, 0, 0}, {200, 0, 0}}, Hill, 0);
	const int n = EmitRibbon(buf, 0, ff, Col{}, 1, 5, false, 20, false, 0);
	const int n2 = EmitArrow(buf, n, ff, Col{}, 1, 10, 26, 0);
	const int NF = C().NF;
	KT1_CHECK(n >= 1);
	KT1_CHECK_EQ(n2, n + 1);
	KT1_CHECK(std::fabs(buf[(n - 1) * NF + 7] - 180) < 1e-4);
	KT1_CHECK(std::fabs(buf[n * NF + 4] - 200) < 1e-4);
	std::vector<float> cap;
	int m = 0;
	for (int i = 0; i < C().MAX_INST + 50; ++i) m = Put(cap, m, {0, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0, false, false, 0, 0, 0});
	KT1_CHECK_EQ(m, C().MAX_INST);
}

KT1_CASE("OGEO-08", "planned paths: a budget per frame, every unit read in time, a change is a new path or two nodes on") {
	struct W { std::shared_ptr<Poly> path; double x = 0; };
	std::vector<W> world(21);
	for (int u = 1; u <= 20; ++u) world[u].path = std::make_shared<Poly>(Poly{{0, 0, 0}, {100, 0, 0}, {200, 0, 0}, {300, 0, 0}, {400, 0, 0}});
	int q = 0;
	Paths P([&](int u) { ++q; return world[u].path; }, [&](int u, double& x, double& z) { x = world[u].x; z = 0; return true; });
	P.budget = 8;
	std::vector<int> units;
	for (int u = 1; u <= 20; ++u) units.push_back(u);
	int maxPf = 0, firstRead = 0;
	for (int f = 1; f <= 3; ++f) {
		const int before = q;
		firstRead += int(P.Frame(units).size());
		maxPf = std::max(maxPf, q - before);
	}
	int allRead = 0;
	for (int u = 1; u <= 20; ++u) allRead += P.Cached(u) ? 1 : 0;
	KT1_CHECK(maxPf <= 8);
	KT1_CHECK_EQ(allRead, 20);
	KT1_CHECK_EQ(firstRead, 20);
	world[3].path = std::make_shared<Poly>(Poly{{0, 0, 0}, {50, 0, 80}, {400, 0, 0}});
	world[5].x = 200;
	world[7].x = 50;
	std::map<int, bool> changed;
	for (int f = 4; f <= 6; ++f) for (int u : P.Frame(units)) changed[u] = true;
	KT1_CHECK_EQ(changed.size(), size_t(2));
	KT1_CHECK(changed.count(3) && changed.count(5));
	Paths P2([&](int u) { return world[u].path; }, [](int, double& x, double& z) { x = 0; z = 0; return true; });
	P2.budget = 2;
	KT1_CHECK(P2.Get(1) != nullptr);
	KT1_CHECK(P2.Get(2) != nullptr);
	KT1_CHECK(P2.Get(3) == nullptr);
}

KT1_CASE("OGEO-09", "slots: power-of-two sizes, a freed slot reused, a full buffer refuses") {
	Slots S(64);
	int a1, c1, a2, c2, a3, c3, a4, c4;
	KT1_CHECK(S.Alloc(5, a1, c1));
	KT1_CHECK(S.Alloc(20, a2, c2));
	S.Free(a1);
	KT1_CHECK(S.Alloc(7, a3, c3));
	const bool full = !S.Alloc(64, a4, c4);
	KT1_CHECK(a1 == 0 && c1 == 8 && a2 == 8 && c2 == 32 && a3 == 0 && full && S.high == 40);
}

KT1_CASE("OGEO-10", "incremental grouping: leaving refits, a far order is a group of its own, the last leaving empties") {
	std::vector<Entry> es = {E(1, 0, 0, 1000, 0), E(2, 40, 0, 1000, 0), E(3, 0, 40, 1000, 0), E(4, 40, 40, 1000, 0)};
	Grouper gr;
	for (Entry& e : es) gr.Add(e);
	KT1_CHECK_EQ(gr.List().size(), size_t(1));
	Group* g = es[0].group;
	Group* left = gr.Remove(es[3]);
	KT1_CHECK(left == g && g->n == 3);
	KT1_CHECK(std::fabs(g->x - double(40) / 3) < 1e-6);
	Entry e4 = E(4, 40, 40, 5000, 5000);
	Group* g4 = gr.Add(e4);
	KT1_CHECK(g4 != g && g4->n == 1);
	KT1_CHECK_EQ(gr.List().size(), size_t(2));
	gr.Remove(es[0]); gr.Remove(es[1]); gr.Remove(es[2]); gr.Remove(e4);
	KT1_CHECK_EQ(gr.List().size(), size_t(0));
	std::vector<Entry> many;
	for (int i = 1; i <= 500; ++i) many.push_back(E(i, (i % 25) * 300, (i / 25) * 300, (i % 25) * 300 + 2000, (i / 25) * 300));
	Grouper gm;
	for (Entry& e : many) gm.Add(e);
	KT1_CHECK_EQ(gm.List().size(), size_t(500));
}

namespace {
Poly Stairs() {
	Poly s{{0, 0, 0}};
	double x = 0, z = 0;
	for (int i = 1; i <= 20; ++i) { x += 16; s.push_back({x, 0, z}); z += 16; s.push_back({x, 0, z}); }
	for (int k = 1; k <= 10; ++k) s.push_back({320, 0, double(320 + 32 * k)});
	return s;
}
double FarFrom(const Poly& sm, const Poly& S) {
	double far = 0;
	for (const P3& p : sm) {
		double best = 1e9;
		for (size_t i = 0; i + 1 < S.size(); ++i) {
			const double dx = S[i + 1].x - S[i].x, dz = S[i + 1].z - S[i].z, L = dx * dx + dz * dz;
			const double t = L ? std::max(double(0), std::min(double(1), ((p.x - S[i].x) * dx + (p.z - S[i].z) * dz) / L)) : 0;
			best = std::min(best, std::hypot(p.x - S[i].x - t * dx, p.z - S[i].z - t * dz));
		}
		far = std::max(far, best);
	}
	return far;
}
}

KT1_CASE("OGEO-11", "a planned path's stairs and corner come out smooth; the ends stay; a straight path stays two points") {
	const Poly S = Stairs();
	const Poly sm = Smooth(S);
	KT1_CHECK(WorstTurn(XZ(sm)) <= MAX_TURN);
	KT1_CHECK(sm.front().x == S.front().x && sm.front().z == S.front().z && sm.back().x == S.back().x && sm.back().z == S.back().z);
	KT1_CHECK(FarFrom(sm, S) <= 40);
	KT1_CHECK_EQ(Smooth({{0, 0, 0}, {100, 0, 0}, {200, 0, 0}, {300, 0, 0}}).size(), size_t(2));
	KT1_CHECK(WorstTurn(XZ(S)) > MAX_TURN);   // GEO-PLANT-2: a smoother that does nothing fails the check
}

KT1_CASE("OGEO-12", "the straight drive: open, a wall, two orders, past DIRECT_MAX, at the goal; 64-elmo steps miss a wall") {
	auto open = [](double, double) { return true; };
	auto wall = [](double x, double) { return !(x > 490 && x < 510); };
	KT1_CHECK(DirectLine(0, 0, 900, 300, 1, open));
	KT1_CHECK(!DirectLine(0, 0, 900, 0, 1, wall));
	KT1_CHECK(!DirectLine(0, 0, 900, 0, 2, open));
	KT1_CHECK(!DirectLine(0, 0, 1100, 0, 1, open));
	KT1_CHECK(DirectLine(0, 0, 0, 0, 1, open));
	Consts& K = MutableC();
	const double keep = K.DIRECT_STEP;
	K.DIRECT_STEP = 64;
	const bool missed = DirectLine(0, 0, 900, 0, 1, wall);
	K.DIRECT_STEP = keep;
	KT1_CHECK(missed);
}

KT1_CASE("OGEO-13", "a shared line grows with its units: sqrt(n), rising, capped at GROW_MAX") {
	const int ks[] = {1, 2, 4, 8, 16, 64, 1000};
	double prev = 0;
	for (int k : ks) { const double s = GroupScale(k); KT1_CHECK(s >= prev); prev = s; }
	KT1_CHECK(GroupScale(1) == 1);
	KT1_CHECK(GroupScale(2) > 1 && GroupScale(2) < 1.5);
	KT1_CHECK(GroupScale(1000) == C().GROW_MAX);
}

namespace {
std::vector<Poly> L3() { return {{{0, 0, 0}, {200, 0, 0}}, {{200, 0, 0}, {200, 0, 200}}, {{200, 0, 200}, {0, 0, 200}}}; }
std::vector<std::pair<double, double>> Join(const Poly& a, const Poly& b) {
	auto v = XZ(a);
	for (size_t k = 1; k < b.size(); ++k) v.push_back({b[k].x, b[k].z});
	return v;
}
}

KT1_CASE("OGEO-14", "a joint where the order changes is rounded through the waypoint; an unmarked joint keeps its corner") {
	std::vector<Poly> A = L3(), B = L3();
	RoundJoints(A, {true, false});
	RoundJoints(B, {true, true});
	std::vector<Poly> S = {{{0, 0, 0}, {30, 0, 0}}, {{30, 0, 0}, {30, 0, 30}}};
	RoundJoints(S, {true});
	auto eq = [](const P3& a, const P3& b) { return a.x == b.x && a.z == b.z; };
	KT1_CHECK(eq(A[0].back(), A[1].front()) && eq(B[1].back(), B[2].front()) && eq(S[0].back(), S[1].front()));
	const auto joint1 = Join(A[0], A[1]);
	double near = 0;
	for (size_t k = 1; k + 1 < joint1.size(); ++k) {
		const double d = std::hypot(joint1[k].first - 200, joint1[k].second);
		if (d < 100) near = std::max(near, d);
	}
	KT1_CHECK(near <= C().JOINT_R + 1e-6);
	KT1_CHECK(WorstTurn(joint1) <= MAX_TURN);
	KT1_CHECK(std::fabs(WorstTurn(Join(A[1], A[2])) - 90) < 1e-9);
	auto both = Join(B[0], B[1]);
	for (size_t k = 1; k < B[2].size(); ++k) both.push_back({B[2][k].x, B[2][k].z});
	KT1_CHECK(WorstTurn(both) <= MAX_TURN);
	double minX = 1e9;
	for (const P3& p : S[0]) minX = std::min(minX, p.x);
	KT1_CHECK(WorstTurn(Join(S[0], S[1])) <= MAX_TURN && minX == 0);
	bool through = false;
	for (const auto& p : joint1) through = through || (p.first == 200 && p.second == 0);
	KT1_CHECK(through && A[0].back().x == 200 && A[0].back().z == 0);
	KT1_CHECK(joint1.front().first == 0 && joint1.front().second == 0 && A[2].back().x == 0 && A[2].back().z == 200);
	// GEO-PLANT-4: JOINT_R 0 leaves the corner
	Consts& K = MutableC();
	const double keep = K.JOINT_R;
	K.JOINT_R = 0;
	std::vector<Poly> P = {{{0, 0, 0}, {200, 0, 0}}, {{200, 0, 0}, {200, 0, 200}}};
	RoundJoints(P, {true});
	K.JOINT_R = keep;
	KT1_CHECK(WorstTurn(Join(P[0], P[1])) > MAX_TURN);
}

KT1_CASE("OGEO-15", "ferry route pieces and arrowhead carry style 1, an order's 0") {
	const Follow4 f = Follow({{0, 0, 0}, {300, 0, 0}}, [](double, double) { return double(0); }, 0);
	std::vector<float> buf;
	const int n = EmitRibbon(buf, 0, f, Col{}, 0, 4, true, 15, false, 1);
	const int n2 = EmitArrow(buf, n, f, Col{}, 0, 9, 26, 1);
	const int n3 = EmitRibbon(buf, n2, f, Col{}, 0, 4, false, 0, false, 0);
	KT1_CHECK(n >= 1);
	for (int i = 0; i < n3; ++i) KT1_CHECK_EQ(buf[i * C().NF + 18], i < n2 ? 1.0f : 0.0f);
}

KT1_CASE("OGEO-16", "PTH-003 R1: an unreachable goal ends the line at the path's last node; ShortByGap from the path alone") {
	auto S = [](const Poly& p) {
		std::string s;
		for (const P3& q : p) { if (!s.empty()) s += " "; s += std::to_string(int(q.x)) + "," + std::to_string(int(q.z)); }
		return s;
	};
	const Poly path = {{0, 0, 0}, {100, 0, 50}, {200, 0, 50}, {300, 0, 0}, {360, 0, 0}};
	Leg leg; leg.x = 360; leg.z = 0;
	Leg far; far.x = 305; far.z = 600;
	const Poly at = {{300, 0, 0}, {360, 0, 0}};
	KT1_CHECK_EQ(S(LegPoints(10, 0, leg, &path, true)), std::string("10,0 100,50 200,50 300,0"));
	KT1_CHECK_EQ(S(LegPoints(10, 0, far, &path, false)), std::string("10,0 305,600"));
	KT1_CHECK_EQ(S(LegPoints(10, 0, leg, nullptr, true)), std::string("10,0 360,0"));
	KT1_CHECK_EQ(S(LegPoints(300, 0, leg, &at, true)), std::string("300,0"));
	const Poly lake = {{0, 0, 0}, {16, 0, 0}, {32, 0, 0}, {130, 0, 0}};
	const Poly nearP = {{0, 0, 0}, {16, 0, 0}, {32, 0, 0}, {44, 0, 0}};
	Leg l1; l1.x = 130; l1.z = 0;
	Leg l2; l2.x = 44; l2.z = 0;
	Leg l3; l3.x = 300; l3.z = 0;
	KT1_CHECK(ShortByGap(&lake, l1, 4));
	KT1_CHECK(!ShortByGap(&nearP, l2, 4));
	KT1_CHECK(!ShortByGap(&lake, l1, 2));
	KT1_CHECK(!ShortByGap(&lake, l3, 4));
}

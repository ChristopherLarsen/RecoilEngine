/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: replace/append feedback and the factory rally decal (see QueueRally.h).

#include "Game/KT1/Core/OrderGeom/QueueRally.h"

#include <cmath>
#include <cstdio>

namespace KT1::Core::OrderGeom {

std::string RouteKey(const std::vector<V3>& pts) {
	std::string s;
	char b[64];
	for (size_t i = 1; i < pts.size(); ++i) {
		std::snprintf(b, sizeof(b), "%d:%d", int(std::floor(pts[i][0] / 8)), int(std::floor(pts[i][2] / 8)));
		if (i > 1) s += "|";
		s += b;
	}
	return s;
}

void QueueFeedback::OnCommand(int unit, bool shift, bool build, const V3* point, int queueLen, double now) {
	auto it = last.find(unit);
	if (it == last.end()) return;
	if (shift && build) return;
	if (shift) {
		if (!point) return;
		for (const Append& a : appends)
			if (std::fabs(a.p[0] - (*point)[0]) < V.appendNear && std::fabs(a.p[2] - (*point)[2]) < V.appendNear && now - a.t < V.dedupS) return;
		appends.push_back({now, *point, queueLen + 1});
		++appended;
		return;
	}
	const std::vector<V3>& pts = it->second;
	if (pts.size() < 2) return;
	const std::string key = RouteKey(pts);
	for (const Ghost& g : ghosts) if (g.key == key && now - g.t < V.dedupS) return;
	ghosts.push_back({key, now, pts});
	++replaced;
}

void QueueFeedback::Frame(double now, std::vector<GhostDraw>& g, std::vector<AppendDraw>& a) {
	g.clear(); a.clear();
	// the Lua walks backwards, removing the expired and drawing the rest: the same draws, newest first
	for (size_t i = ghosts.size(); i-- > 0;) if (now - ghosts[i].t > V.replaceS) ghosts.erase(ghosts.begin() + i);
	for (size_t i = appends.size(); i-- > 0;) if (now - appends[i].t > V.appendS) appends.erase(appends.begin() + i);
	for (size_t i = ghosts.size(); i-- > 0;) {
		const double f = 1 - (now - ghosts[i].t) / V.replaceS;
		g.push_back({i, double(8) / 10 * f, 4 - 8 * (1 - f), 7 * f + 2});
	}
	for (size_t i = appends.size(); i-- > 0;) {
		const double f = (now - appends[i].t) / V.appendS;
		a.push_back({i, 1 - f, 10 + 22 * f, 8 + 14 * f});
	}
}

bool RallyFamily(int c) {
	return c == 10 || c == 16 || c == 39404 || c == 20 || c == 15 || c == 25 || c == 40 || c == 90;
}

bool RallyOf(const std::vector<RallyOrder>& orders, Rally& out) {
	int n = 0;
	for (const RallyOrder& o : orders)
		if (RallyFamily(o.id) && o.hasPoint) { out.p = o.p; out.cmd = o.id; ++n; }
	out.n = n;
	return n > 0;
}

std::string RallyKey(const Rally* r) {
	if (!r) return "";
	char b[96];
	std::snprintf(b, sizeof(b), "%d:%.0f:%.0f", r->n, r->p[0], r->p[2]);
	return b;
}

bool RallyMarks::Frame(int fac, const Rally* r, double now, double& k) {
	const std::string key = RallyKey(r);
	auto lk = lastKey.find(fac);
	if (lk != lastKey.end() && lk->second != key && r) risen[fac] = now;
	lastKey[fac] = key;
	if (!r) return false;
	k = 1;
	auto it = risen.find(fac);
	if (it != risen.end()) {
		const double age = now - it->second;
		if (age < V.riseS) k = double(2) / 10 + double(8) / 10 * age / V.riseS; else risen.erase(it);
	}
	return true;
}

void RallyMarks::Decal(double x, double z, double k, std::vector<XZ>& ring, std::vector<XZ>& pole, std::vector<XZ>& pennant) const {
	const double R = V.decalD / 2 * k, ri = R - V.ringW;
	const double pi = std::acos(double(-1));
	ring.clear(); pole.clear(); pennant.clear();
	for (int i = 0; i <= V.ringSeg; ++i) {
		const double t = double(i) / V.ringSeg * 2 * pi, c = std::cos(t), s = std::sin(t);
		ring.push_back({x + c * R, z + s * R});
		ring.push_back({x + c * ri, z + s * ri});
	}
	const double f = ri * (double(9) / 10);
	// PLACEHOLDER shape in units of the ring radius, +v map north (exact decimals, not float literals)
	const double P[4][2] = {{-double(3) / 10, -double(5) / 10}, {-double(2) / 10, -double(5) / 10},
	                        {-double(2) / 10, double(5) / 10}, {-double(3) / 10, double(5) / 10}};
	const double N[3][2] = {{-double(2) / 10, double(5) / 10}, {double(4) / 10, double(28) / 100}, {-double(2) / 10, double(6) / 100}};
	for (const auto& q : P) pole.push_back({x + q[0] * f, z - q[1] * f});
	for (const auto& q : N) pennant.push_back({x + q[0] * f, z - q[1] * f});
}

} // namespace KT1::Core::OrderGeom

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: a port of game-build code/LuaUI/hud/orderline_geom.lua (see OrderGeom.h). Each function keeps the
// Lua's order of operations so the doubles come out as the Lua's.

#include "Game/KT1/Core/OrderGeom/OrderGeom.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace KT1::Core::OrderGeom {

namespace {
constexpr double HUGE_ = std::numeric_limits<double>::infinity();
double Sq(double v) { return v * v; }
double Tenth(int k) { return double(k) / 10; }
double Hundredth(int k) { return double(k) / 100; }
// Lua's tostring of an integer-valued number from math.floor: "%d" (no exponent at grid sizes)
std::string IntStr(double v) { char b[32]; std::snprintf(b, sizeof b, "%.0f", v); return b; }
}

Consts::Consts() {
	TOL = double(3) / 2;
	JOINT_MID = Tenth(8);
	CURVE_ALPHA = double(1) / 2;
	GLOW_W = Tenth(26);
	THIN = Tenth(2);
	THIN_MIN = Tenth(8);
	FAN_GAP = Tenth(24);
	AIR_FIRST_W = Tenth(6);
}
static Consts gConsts;
const Consts& C() { return gConsts; }
Consts& MutableC() { return gConsts; }

double GroupScale(int n) {
	if (n <= 1) return 1;
	return std::min(C().GROW_MAX, std::sqrt(double(n)));
}
double LineHalf(double base, int n) { return base * GroupScale(n); }
double ThinHalf(double radius, bool hasRadius) { return std::max(C().THIN_MIN, C().THIN * (hasRadius ? radius : 16)); }

void RoundJoints(std::vector<Poly>& legs, const std::vector<bool>& at) {
	const Consts& K = C();
	for (size_t i = 0; i + 1 < legs.size(); ++i) {
		Poly& a = legs[i];
		const Poly& b = legs[i + 1];
		if (!(i < at.size() && at[i] && a.size() >= 2 && b.size() >= 2)) continue;
		const P3 P = a[a.size() - 1], A = a[a.size() - 2], B = b[1];
		double d1x = P.x - A.x, d1z = P.z - A.z;
		double d2x = B.x - P.x, d2z = B.z - P.z;
		const double l1 = std::sqrt(d1x * d1x + d1z * d1z), l2 = std::sqrt(d2x * d2x + d2z * d2z);
		if (!(l1 > double(1) / 1000 && l2 > double(1) / 1000)) continue;
		d1x /= l1; d1z /= l1; d2x /= l2; d2z /= l2;
		if (!(d1x * d2x + d1z * d2z < double(999) / 1000)) continue;
		const double r = std::min({K.JOINT_R, Hundredth(45) * l1, Hundredth(45) * l2});
		const double q0x = P.x - d1x * r, q0z = P.z - d1z * r, q2x = P.x + d2x * r, q2z = P.z + d2z * r;
		const double py = P.y;
		double tx = d1x + d2x, tz = d1z + d2z;
		const double tl = std::sqrt(tx * tx + tz * tz);
		tx /= tl; tz /= tl;
		auto Hermite = [py](double ax, double az, double max, double maz, double bx, double bz, double mbx, double mbz, double t) {
			const double t2 = t * t, t3 = t * t * t;
			const double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
			return P3{h00 * ax + h10 * max + h01 * bx + h11 * mbx, py, h00 * az + h10 * maz + h01 * bz + h11 * mbz};
		};
		const int half = std::max(1, int(std::floor(double(K.JOINT_SEG) / 2)));
		a.back() = P3{q0x, py, q0z};
		for (int k = 1; k <= half - 1; ++k)
			a.push_back(Hermite(q0x, q0z, d1x * r, d1z * r, P.x, P.z, tx * r * K.JOINT_MID, tz * r * K.JOINT_MID, double(k) / half));
		a.push_back(P3{P.x, py, P.z});
		Poly rest{P3{P.x, py, P.z}};
		for (int k = 1; k <= half - 1; ++k)
			rest.push_back(Hermite(P.x, P.z, tx * r * K.JOINT_MID, tz * r * K.JOINT_MID, q2x, q2z, d2x * r, d2z * r, double(k) / half));
		rest.push_back(P3{q2x, py, q2z});
		for (size_t k = 1; k < b.size(); ++k) rest.push_back(b[k]);
		legs[i + 1] = std::move(rest);
	}
}

Poly Ahead(const Poly& path, double ux, double uz) {
	if (path.empty()) return {};
	double best = HUGE_;
	size_t bi = 0;
	for (size_t i = 0; i < path.size(); ++i) {
		const double d = Sq(path[i].x - ux) + Sq(path[i].z - uz);
		if (d < best) { best = d; bi = i; }
	}
	return Poly(path.begin() + bi + 1, path.end());
}

bool ShortByGap(const Poly* path, const Leg& leg, int lowEnd, bool hasLowEnd) {
	const int n = path ? int(path->size()) : 0;
	if (n < 2 || !hasLowEnd || lowEnd < n - 1) return false;
	const P3& e = (*path)[n - 1];
	const P3& p = (*path)[n - 2];
	if (Sq(e.x - leg.x) + Sq(e.z - leg.z) > 64) return false;
	return Sq(p.x - leg.x) + Sq(p.z - leg.z) > Sq(C().SHORT_GAP);
}

bool OrdStop(const Leg& leg, double x, double z, P3& out) {
	if (Sq(x - leg.x) + Sq(z - leg.z) > Sq(C().STOP_R)) return false;
	out = P3{x, leg.y, z};
	return true;
}

Poly LegPoints(double sx, double sz, const Leg& leg, const Poly* path, bool shortPath) {
	Poly pts{P3{sx, 0, sz}};
	const bool hasAhead = path != nullptr;
	Poly ahead;
	if (hasAhead) ahead = Ahead(*path, sx, sz);
	if (shortPath && hasAhead) {
		size_t last = ahead.size();
		while (last > 0 && Sq(ahead[last - 1].x - leg.x) + Sq(ahead[last - 1].z - leg.z) <= 64) --last;
		for (size_t i = 0; i < last; ++i) pts.push_back(ahead[i]);
		return pts;
	}
	if (hasAhead && !ahead.empty()) {
		const P3& last = ahead.back();
		if (Sq(last.x - leg.x) + Sq(last.z - leg.z) <= Sq(C().PATH_END_R))
			for (const P3& p : ahead) pts.push_back(p);
	}
	const P3 e = pts.back();
	if (pts.size() > 1 && Sq(e.x - leg.x) + Sq(e.z - leg.z) <= 64) pts.pop_back();
	pts.push_back(P3{leg.x, leg.hasY ? leg.y : 0, leg.z});
	return pts;
}

namespace {
void Simplify(const Poly& pts, double tol, size_t first, size_t last, std::vector<bool>& keep) {
	const double ax = pts[first].x, az = pts[first].z, bx = pts[last].x, bz = pts[last].z;
	const double dx = bx - ax, dz = bz - az;
	const double len = std::sqrt(dx * dx + dz * dz);
	double worst = -1;
	size_t wi = 0;
	bool has = false;
	for (size_t i = first + 1; i < last; ++i) {
		const double px = pts[i].x - ax, pz = pts[i].z - az;
		const double d = len > double(1) / 1000000 ? std::fabs(px * dz - pz * dx) / len : std::sqrt(px * px + pz * pz);
		if (d > worst) { worst = d; wi = i; has = true; }
	}
	if (has && worst > tol) {
		keep[wi] = true;
		Simplify(pts, tol, first, wi, keep);
		Simplify(pts, tol, wi, last, keep);
	}
}
}

Poly Smooth(const Poly& pts) {
	if (pts.size() < 3) return pts;
	std::vector<bool> keep(pts.size(), false);
	keep.front() = keep.back() = true;
	Simplify(pts, C().SMOOTH_TOL, 0, pts.size() - 1, keep);
	Poly cur;
	for (size_t i = 0; i < pts.size(); ++i) if (keep[i]) cur.push_back(pts[i]);
	const double q1 = double(1) / 4, q3 = double(3) / 4;
	for (int round = 0; round < C().CHAIKIN; ++round) {
		if (cur.size() < 3) break;
		Poly nxt{cur.front()};
		for (size_t i = 0; i + 1 < cur.size(); ++i) {
			const P3 &a = cur[i], &b = cur[i + 1];
			nxt.push_back(P3{a.x * q3 + b.x * q1, a.y * q3 + b.y * q1, a.z * q3 + b.z * q1});
			nxt.push_back(P3{a.x * q1 + b.x * q3, a.y * q1 + b.y * q3, a.z * q1 + b.z * q3});
		}
		nxt.push_back(cur.back());
		nxt.erase(nxt.begin() + 1);                // table.remove(nxt, 2)
		nxt.erase(nxt.begin() + (nxt.size() - 2)); // table.remove(nxt, #nxt - 1)
		cur = std::move(nxt);
	}
	return cur;
}

Follow4 Follow(const Poly& pts, const std::function<double(double, double)>& Height, double u0, double lift, double& uEnd) {
	const Consts& K = C();
	Follow4 raw;
	std::vector<bool> corner;
	double u = u0;
	auto Put_ = [&](double x, double z) { raw.push_back(P4{x, std::max(Height(x, z), double(0)) + lift, z, u}); corner.push_back(false); };
	Put_(pts[0].x, pts[0].z);
	corner[0] = true;
	for (size_t i = 1; i < pts.size(); ++i) {
		const double ax = pts[i - 1].x, az = pts[i - 1].z, bx = pts[i].x, bz = pts[i].z;
		const double len = std::sqrt(Sq(bx - ax) + Sq(bz - az));
		const int n = std::max(1, int(std::ceil(len / K.STEP)));
		for (int k = 1; k <= n; ++k) {
			const double t = double(k) / n;
			u = u + len / n;
			Put_(ax + (bx - ax) * t, az + (bz - az) * t);
		}
		corner[raw.size() - 1] = true;
	}
	Follow4 out{raw[0]};
	P4 A = raw[0];
	double lo = -HUGE_, hi = HUGE_;
	auto Window = [&](const P4& p, double& l, double& h, double& sl) {
		const double du = std::max(p.u - A.u, double(1) / 1000000);
		l = (p.y - K.TOL - A.y) / du; h = (p.y + K.TOL - A.y) / du; sl = (p.y - A.y) / du;
	};
	for (size_t i = 1; i < raw.size(); ++i) {
		const P4& p = raw[i];
		double l, h, sl;
		Window(p, l, h, sl);
		if (sl < lo || sl > hi) {
			A = raw[i - 1];
			out.push_back(A);
			Window(p, l, h, sl);
			lo = l; hi = h;
		} else {
			lo = std::max(lo, l); hi = std::min(hi, h);
		}
		if (corner[i]) {
			out.push_back(p);
			A = p; lo = -HUGE_; hi = HUGE_;
		}
	}
	uEnd = u;
	return out;
}

// ---- grouping
namespace {
std::string Sig(const std::vector<Leg>& legs) {
	std::string s;
	for (size_t i = 0; i < legs.size(); ++i) { if (i) s += ","; s += std::to_string(legs[i].id); }
	return s;
}
}

void Fit(Group& g) {
	const int n = int(g.members.size());
	g.n = n;
	if (n == 0) return;
	double sx = 0, sz = 0;
	std::vector<P3> sum;
	for (Entry* m : g.members) {
		sx += m->x; sz += m->z;
		for (size_t i = 0; i < m->legs.size(); ++i) {
			if (sum.size() <= i) sum.push_back(P3{0, 0, 0});
			const Leg& l = m->legs[i];
			sum[i].x += l.x; sum[i].y += (l.hasY ? l.y : 0); sum[i].z += l.z;
		}
	}
	g.x = sx / n; g.z = sz / n;
	const Entry* lead = g.members[0];
	g.legs.clear();
	for (size_t i = 0; i < sum.size(); ++i) {
		// the Lua takes the leader's leg i: a leader with fewer legs than another member errors in Lua; not reached
		Leg m = i < lead->legs.size() ? lead->legs[i] : Leg{};
		m.x = sum[i].x / n; m.y = sum[i].y / n; m.z = sum[i].z / n; m.hasY = true;
		g.legs.push_back(m);
	}
	double best = HUGE_;
	for (Entry* m : g.members) {
		const double d = Sq(m->x - g.x) + Sq(m->z - g.z);
		if (d < best) { best = d; g.leader = m; }
	}
}

Group* Grouper::Add(Entry& e) {
	const Consts& K = C();
	auto Near = [&](const Group& g) {
		if (Sq(e.x - g.x) + Sq(e.z - g.z) > Sq(K.GROUP_SPREAD)) return false;
		for (size_t i = 0; i < e.legs.size(); ++i) {
			if (i >= g.legs.size()) return false;   // Lua: g.legs[i] nil errors; a group shares the signature, so equal length
			const Leg& l = g.legs[i];
			if (Sq(e.legs[i].x - l.x) + Sq(e.legs[i].z - l.z) > Sq(K.SHARE_R)) return false;
			if (e.legs[i].target != l.target) return false;
		}
		return true;
	};
	Group* g = nullptr;
	if (!e.legs.empty() && !e.factory) {
		e.sig = (e.air ? "air:" : "") + Sig(e.legs);
		const Leg& l = e.legs[0];
		const double cx = std::floor(l.x / K.GROUP_R), cz = std::floor(l.z / K.GROUP_R);
		for (int dx = -1; dx <= 1 && !g; ++dx)
			for (int dz = -1; dz <= 1 && !g; ++dz) {
				auto it = cells.find(e.sig + "|" + IntStr(cx + dx) + "|" + IntStr(cz + dz));
				if (it == cells.end()) continue;
				for (Group* c : it->second) if (c->n > 0 && Near(*c)) { g = c; break; }
			}
	}
	if (g) {
		g->members.push_back(&e);
	} else {
		owned.push_back(std::make_unique<Group>());
		g = owned.back().get();
		g->members.push_back(&e);
		list.push_back(g);
		if (!e.sig.empty() && !e.legs.empty()) {   // Lua: `if e.sig` (set by an earlier Add too)
			g->cell = e.sig + "|" + IntStr(std::floor(e.legs[0].x / K.GROUP_R)) + "|" + IntStr(std::floor(e.legs[0].z / K.GROUP_R));
			g->hasCell = true;
			cells[g->cell].push_back(g);
		}
	}
	e.group = g;
	Fit(*g);
	return g;
}

Group* Grouper::Remove(Entry& e) {
	Group* g = e.group;
	if (!g) return nullptr;
	for (size_t i = 0; i < g->members.size(); ++i) if (g->members[i] == &e) { g->members.erase(g->members.begin() + i); break; }
	e.group = nullptr;
	Fit(*g);
	if (g->n == 0) {
		for (size_t i = 0; i < list.size(); ++i) if (list[i] == g) { list.erase(list.begin() + i); break; }
		if (g->hasCell) {
			auto it = cells.find(g->cell);
			if (it != cells.end())
				for (size_t i = 0; i < it->second.size(); ++i) if (it->second[i] == g) { it->second.erase(it->second.begin() + i); break; }
		}
	}
	return g;
}

// ---- instances
int Put(std::vector<float>& buf, int n, const Instance& in) {
	const Consts& K = C();
	if (n >= K.MAX_INST) return n;
	const size_t o = size_t(n) * K.NF;
	if (buf.size() < o + K.NF) buf.resize(o + K.NF, 0);
	const double v[24] = {in.x0, in.y0, in.z0, in.u0, in.x1, in.y1, in.z1, in.u1, in.r, in.g, in.b, in.a,
	                      in.w, double(in.kind), in.anim ? 1.0 : 0.0, in.follow ? 1.0 : 0.0,
	                      in.born, double(in.shape), double(in.style), 0, 0, 0, 0, 0};
	for (int k = 0; k < 24; ++k) buf[o + k] = float(v[k]);
	return n + 1;
}

int EmitRibbon(std::vector<float>& buf, int n, const Follow4& f, const Col& col, double born, double w, bool anim,
               double stop, bool follow, int style) {
	const double endU = f.back().u - stop;
	for (size_t i = 1; i < f.size(); ++i) {
		const P4 p = f[i - 1];
		P4 q = f[i];
		if (p.u >= endU) break;
		if (q.u > endU) {
			const double t = (endU - p.u) / (q.u - p.u);
			q = P4{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t, endU};
		}
		n = Put(buf, n, {p.x, p.y, p.z, p.u, q.x, q.y, q.z, q.u, col.r, col.g, col.b, col.a, w, 0, anim, follow, born, 0, style});
	}
	return n;
}

Follow4 TrimEnd(const Follow4& f, double d) {
	const P4& e = f.back();
	const double endU = e.u - d;
	if (d <= 0 || f.size() < 2 || endU <= f[0].u + 4) return f;
	Follow4 out;
	for (size_t i = 0; i + 1 < f.size(); ++i) {
		if (f[i].u >= endU) break;
		out.push_back(f[i]);
		const P4& q = f[i + 1];
		if (q.u > endU) {
			const double t = (endU - f[i].u) / (q.u - f[i].u);
			out.push_back(P4{f[i].x + (q.x - f[i].x) * t, f[i].y + (q.y - f[i].y) * t, f[i].z + (q.z - f[i].z) * t, endU});
			break;
		}
	}
	return out.size() >= 2 ? out : f;
}

int EmitArrow(std::vector<float>& buf, int n, const Follow4& f, const Col& col, double born, double w, double len, int style) {
	const P4& e = f.back();
	const double endU = e.u - len;
	int i = int(f.size()) - 1;                        // Lua 1-based i = #f - 1
	while (i > 1 && f[i - 1].u > endU) --i;
	const int si = std::max(i, 1);
	const P4& s = f[si - 1];
	const P4& q = si < int(f.size()) ? f[si] : e;
	const double t = q.u > s.u ? std::min(double(1), std::max(double(0), (endU - s.u) / (q.u - s.u))) : 0;
	const double bx = s.x + (q.x - s.x) * t, by = s.y + (q.y - s.y) * t, bz = s.z + (q.z - s.z) * t;
	const double dx = e.x - bx, dz = e.z - bz;
	if (dx * dx + dz * dz < 1) return n;
	return Put(buf, n, {bx, by, bz, 0, e.x, e.y, e.z, len, col.r, col.g, col.b, col.a, w, 2, false, false, born, 0, style});
}

int EmitNode(std::vector<float>& buf, int n, double x, double y, double z, const Col& col, double mw, bool follow) {
	return Put(buf, n, {x, y, z, 0, x, y, z, 0, col.r, col.g, col.b, 1, mw, 1, false, follow, -1, C().NODE_SHAPE, 0});
}

int Nearest(const Poly* path, double x, double z) {
	double best = HUGE_;
	int bi = 0;
	if (path)
		for (size_t i = 0; i < path->size(); ++i) {
			const double d = Sq((*path)[i].x - x) + Sq((*path)[i].z - z);
			if (d < best) { best = d; bi = int(i) + 1; }
		}
	return bi;
}

std::string PathSig(const Poly* path) {
	if (!path || path->empty()) return "";
	const P3& e = path->back();
	char b[64];
	std::snprintf(b, sizeof b, "%d:%d:%d", int(path->size()), int(std::floor(e.x + 0.5)), int(std::floor(e.z + 0.5)));
	return b;
}

bool DirectLine(double sx, double sz, double gx, double gz, int nCmds, const std::function<bool(double, double)>& Pass) {
	if (nCmds != 1) return false;
	const double dx = gx - sx, dz = gz - sz;
	const double len = std::sqrt(dx * dx + dz * dz);
	if (len > C().DIRECT_MAX) return false;
	const int n = int(std::ceil(len / C().DIRECT_STEP));
	for (int k = 1; k <= n; ++k) {
		const double t = double(k) / n;
		if (!Pass(sx + dx * t, sz + dz * t)) return false;
	}
	return true;
}

// ---- planned paths
Paths::Cached_& Paths::Read(int unit) {
	++used; ++queries;
	Cached_ c;
	c.path = query(unit);
	double x, z;
	const bool has = pos(unit, x, z);
	c.sig = PathSig(c.path.get());
	c.near = has ? Nearest(c.path.get(), x, z) : 0;
	return cache[unit] = std::move(c);
}

const Poly* Paths::Get(int unit) {
	auto it = cache.find(unit);
	if (it != cache.end()) return it->second.path.get();
	if (used >= budget) return nullptr;
	return Read(unit).path.get();
}

std::vector<int> Paths::Frame(const std::vector<int>& units) {
	std::vector<int> changed;
	const int n = int(units.size());
	const int k = std::min(n, std::max(0, budget - used));
	for (int j = 0; j < k; ++j) {
		rr = rr % n + 1;
		const int u = units[rr - 1];
		auto it = cache.find(u);
		const bool hadOld = it != cache.end();
		Cached_ old;
		if (hadOld) old = it->second;
		Cached_& c = Read(u);
		if (!hadOld || old.sig != c.sig || std::abs(c.near - old.near) >= C().AHEAD_STEP) changed.push_back(u);
		else c.near = old.near;
	}
	maxPerFrame = std::max(maxPerFrame, used);
	used = 0;
	return changed;
}

// ---- slots
bool Slots::Alloc(int n, int& first, int& cap) {
	cap = 8;
	while (cap < n) cap *= 2;
	auto it = free.find(cap);
	if (it != free.end() && !it->second.empty()) {
		first = it->second.back();
		it->second.pop_back();
	} else if (high + cap <= max) {
		first = high;
		high += cap;
	} else {
		return false;
	}
	size[first] = cap;
	return true;
}
void Slots::Free(int first) {
	auto it = size.find(first);
	if (it == size.end()) return;
	const int cap = it->second;
	size.erase(it);
	free[cap].push_back(first);
}

// ---- connectors and curves
Poly ConnectorPoints(double sx, double sz, const std::vector<Leg>& legs, const std::vector<const P3*>* ends) {
	Poly pts{P3{sx, 0, sz}};
	for (size_t i = 0; i < legs.size(); ++i) {
		const P3* e = ends && i < ends->size() ? (*ends)[i] : nullptr;
		if (e) pts.push_back(P3{e->x, e->y, e->z});
		else pts.push_back(P3{legs[i].x, legs[i].hasY ? legs[i].y : 0, legs[i].z});
	}
	return pts;
}

std::vector<Poly> Curve(const Poly& pts) {
	const Consts& K = C();
	const int m = int(pts.size());
	std::vector<Poly> legs;
	if (m < 2) return legs;
	auto P = [&](int i) -> P3 {   // 1-based
		if (i < 1) return P3{2 * pts[0].x - pts[1].x, 0, 2 * pts[0].z - pts[1].z};
		if (i > m) return P3{2 * pts[m - 1].x - pts[m - 2].x, 0, 2 * pts[m - 1].z - pts[m - 2].z};
		return pts[i - 1];
	};
	auto Knot = [&](const P3& a, const P3& b) {
		const double d = std::sqrt(Sq(b.x - a.x) + Sq(b.z - a.z));
		return std::max(std::pow(d, K.CURVE_ALPHA), double(1) / 10000);
	};
	for (int i = 1; i <= m - 1; ++i) {
		const P3 p0 = P(i - 1), p1 = pts[i - 1], p2 = pts[i], p3 = P(i + 2);
		const double t0 = 0;
		const double t1 = t0 + Knot(p0, p1);
		const double t2 = t1 + Knot(p1, p2);
		const double t3 = t2 + Knot(p2, p3);
		const double len = std::sqrt(Sq(p2.x - p1.x) + Sq(p2.z - p1.z));
		const int n = std::max(1, std::min(K.CURVE_MAX, int(std::ceil(len / K.CURVE_STEP))));
		Poly leg{P3{p1.x, p1.y, p1.z}};
		for (int k = 1; k <= n - 1; ++k) {
			const double t = t1 + (t2 - t1) * k / n;
			auto L = [t](const P3& a, const P3& b, double ta, double tb) {
				const double u = (tb - t) / (tb - ta), v = (t - ta) / (tb - ta);
				return P3{a.x * u + b.x * v, 0, a.z * u + b.z * v};
			};
			const P3 a1 = L(p0, p1, t0, t1), a2 = L(p1, p2, t1, t2), a3 = L(p2, p3, t2, t3);
			const P3 b1 = L(a1, a2, t0, t2), b2 = L(a2, a3, t1, t3);
			leg.push_back(L(b1, b2, t1, t2));
		}
		leg.push_back(P3{p2.x, p2.y, p2.z});
		legs.push_back(std::move(leg));
	}
	return legs;
}

const Intensity& IntensityOf(const std::string& state) {
	static const Intensity normal{Hundredth(20), 0, double(267) / 1000};
	static const Intensity selected{Tenth(6), Hundredth(6), double(533) / 1000};
	static const Intensity hovered{1, Hundredth(12), 1};
	if (state == "selected") return selected;
	if (state == "hovered") return hovered;
	return normal;
}

const std::map<std::string, Hue>& Palette(const std::string& name) {
	static const std::map<std::string, Hue> neu = {
		{"movement", {0, Hundredth(58), 1, 1, false}}, {"hostile", {1, Hundredth(16), Hundredth(12), 1, false}},
		{"construction", {1, Hundredth(82), 0, 1, false}}, {"logistics", {Tenth(6), Tenth(1), 1, Hundredth(67), true}},
		{"special", {Tenth(1), Tenth(9), Tenth(3), 1, false}}, {"ferry", {Tenth(6), Tenth(1), 1, Hundredth(67), true}},
		{"default", {Hundredth(82), Hundredth(84), Hundredth(88), 1, false}}};
	static const std::map<std::string, Hue> old = {
		{"movement", {Hundredth(45), Tenth(9), Tenth(4), 1, false}}, {"hostile", {1, Hundredth(35), Hundredth(25), 1, false}},
		{"construction", {Hundredth(92), Hundredth(86), Tenth(7), 1, false}},
		{"logistics", {Hundredth(95), Hundredth(85), Tenth(3), Hundredth(67), true}},
		{"special", {Hundredth(95), Hundredth(42), Hundredth(85), 1, false}},
		{"ferry", {1, Hundredth(95), Hundredth(62), Hundredth(67), true}},
		{"default", {Hundredth(82), Hundredth(84), Hundredth(88), 1, false}}};
	return name == "old" ? old : neu;
}

Poly PreviewPoints(double fx, double fz, double tx, double tz, const Poly* path) {
	if (path && path->size() >= 2) {
		const P3& e = path->back();
		if (Sq(e.x - tx) + Sq(e.z - tz) <= Sq(C().PATH_END_R)) {
			Poly pts{P3{fx, 0, fz}};
			for (size_t i = 1; i + 1 < path->size(); ++i) pts.push_back(P3{(*path)[i].x, 0, (*path)[i].z});
			pts.push_back(P3{tx, 0, tz});
			return Smooth(pts);
		}
	}
	return Poly{P3{fx, 0, fz}, P3{tx, 0, tz}};
}

std::vector<double> Eta(const std::vector<Poly>& polys, double speed, bool& known) {
	known = speed > 0;
	if (!known) return {};
	std::vector<double> out;
	double d = 0;
	for (const Poly& poly : polys) {
		for (size_t k = 1; k < poly.size(); ++k) d += std::sqrt(Sq(poly[k].x - poly[k - 1].x) + Sq(poly[k].z - poly[k - 1].z));
		out.push_back(d / speed);
	}
	return out;
}

const GameIds& CMD_IDS() { static const GameIds ids; return ids; }

KindsT Kinds(const CmdIds& C_) {
	const GameIds& I = CMD_IDS();
	KindsT K;
	// Lua's Fam walks its list with ipairs, which stops at the first nil: an absent engine id (0) ends that list
	auto Fam = [&](std::initializer_list<int> ids, const char* f) { for (int c : ids) { if (!c) break; K.FAMILY[c] = f; } };
	Fam({C_.ATTACK, C_.FIGHT, C_.AREA_ATTACK, I.amove, I.tactical, I.strategic}, "hostile");
	Fam({C_.MOVE, C_.PATROL}, "movement");
	Fam({C_.LOAD_UNITS, C_.UNLOAD_UNITS, C_.LOAD_ONTO, C_.UNLOAD_UNIT, I.ferry, I.teleport}, "logistics");
	Fam({C_.GUARD, C_.RECLAIM, C_.REPAIR, C_.CAPTURE, C_.RESTORE, C_.RESURRECT, I.dock}, "construction");
	Fam({C_.MANUALFIRE, I.sacrifice}, "special");
	auto Sh = [&](int c, int v) { if (c) K.SHAPE[c] = v; };
	Sh(C_.MOVE, 100); Sh(C_.FIGHT, 101); Sh(I.amove, 101); Sh(C_.ATTACK, 102); Sh(C_.AREA_ATTACK, 102); Sh(C_.MANUALFIRE, 102);
	Sh(I.tactical, 102); Sh(C_.PATROL, 103); Sh(C_.GUARD, 104); Sh(C_.REPAIR, 105); Sh(C_.RESTORE, 105); Sh(C_.RESURRECT, 105);
	Sh(I.dock, 105); Sh(C_.RECLAIM, 106); Sh(C_.CAPTURE, 107); Sh(I.strategic, 108); Sh(I.sacrifice, 109);
	Sh(C_.LOAD_UNITS, 110); Sh(C_.LOAD_ONTO, 110); Sh(C_.UNLOAD_UNITS, 111); Sh(C_.UNLOAD_UNIT, 111);
	Sh(I.ferry, 112); Sh(I.teleport, 113);
	if (C_.PATROL) K.ANIMATED[C_.PATROL] = true;
	if (C_.FIGHT) K.ANIMATED[C_.FIGHT] = true;
	K.ANIMATED[I.amove] = true;
	K.FERRY[I.ferry] = true;
	return K;
}

std::map<int, bool> NoDraw(const CmdIds& c) {
	std::map<int, bool> s;
	for (int id : {c.STOP, c.SELFD, c.WAIT, c.TIMEWAIT, c.DEATHWAIT, c.SQUADWAIT, c.GATHERWAIT, c.STOCKPILE}) if (id) s[id] = true;
	return s;
}

bool Kind(int id, const std::map<int, std::string>& families, const std::map<int, bool>& noDraw, std::string& fam, bool& isDefault) {
	isDefault = false;
	if (id < 0) { fam = "construction"; return true; }
	if (noDraw.count(id)) return false;
	auto it = families.find(id);
	if (it != families.end()) { fam = it->second; return true; }
	if (id >= C().SCRIPTED_MIN) return false;
	fam = "default"; isDefault = true;
	return true;
}

bool ExcludedTarget(int id, const DefInfo* def, int guardID) {
	if (!def) return false;
	if (id < 0) return def->isFactory || def->canStockpile;
	if (id == guardID) return def->name.find("_cmd_") != std::string::npos;
	return false;
}

std::string FanCell(double x, double z) {
	return IntStr(std::floor(x / C().FAN_R + double(1) / 2)) + ":" + IntStr(std::floor(z / C().FAN_R + double(1) / 2));
}
double FanLane(const std::map<std::string, std::map<int, bool>>& users, const std::string& cell, int gid) {
	auto it = users.find(cell);
	if (it == users.end() || it->second.size() < 2) return 0;
	int i = 0;   // std::map keeps the ids sorted (table.sort)
	const int n = int(it->second.size());
	for (const auto& kv : it->second) { if (kv.first == gid) return i - double(n - 1) / 2; ++i; }
	return 0;
}

Poly FanOffset(const Poly& pts, double off0, double off1) {
	if ((off0 == 0 && off1 == 0) || pts.size() < 2) return pts;
	double total = 0;
	std::vector<double> acc{0};
	for (size_t i = 1; i < pts.size(); ++i) {
		total += std::sqrt(Sq(pts[i].x - pts[i - 1].x) + Sq(pts[i].z - pts[i - 1].z));
		acc.push_back(total);
	}
	Poly out;
	for (size_t i = 0; i < pts.size(); ++i) {
		const P3& a = pts[i == 0 ? 0 : i - 1];
		const P3& b = pts[std::min(i + 1, pts.size() - 1)];
		const double dx = b.x - a.x, dz = b.z - a.z;
		const double d = std::sqrt(dx * dx + dz * dz);
		const double t = total > 0 ? acc[i] / total : 0;
		const double off = off0 + (off1 - off0) * t;
		if (d > double(1) / 1000000) out.push_back(P3{pts[i].x - dz / d * off, pts[i].y, pts[i].z + dx / d * off});
		else out.push_back(pts[i]);
	}
	return out;
}

bool EtaShown(const std::string& state, double epp) { return state != "normal" || epp < C().ETA_FAR_EPP; }
int LegsPerUnit(int nUnits, int max, int min) {
	if (nUnits <= 0) return max;
	return std::max(min, std::min(max, int(std::floor(double(C().LEG_BUDGET) / nUnits))));
}
Poly AttackPreviewPoints(double fx, double fz, double tx, double tz) { return Poly{P3{fx, 0, fz}, P3{tx, 0, tz}}; }

Follow4 AirFirstLeg(const Follow4& f, double air) {
	if (f.size() < 2) return f;
	const P4& a = f[0];
	return Follow4{P4{a.x, a.y - C().LIFT + air, a.z, a.u}, f.back()};
}

bool PatrolClosing(const std::vector<Leg>& legs, int patrolID, Leg& out) {
	const Leg* first = nullptr;
	int run = 0;
	for (int i = int(legs.size()) - 1; i >= 0; --i) {
		if (legs[i].id != patrolID || legs[i].closing) break;
		first = &legs[i]; ++run;
	}
	if (run < 2) return false;
	const Leg& last = legs.back();
	out = Leg{};
	out.id = last.id; out.fam = last.fam; out.anim = last.anim;
	out.x = first->x; out.y = first->y; out.hasY = first->hasY; out.z = first->z; out.shape = first->shape; out.closing = true;
	return true;
}

std::vector<Poly> FootprintSides(double x, double z, double hx, double hz) {
	const P3 a{x - hx, 0, z - hz}, b{x + hx, 0, z - hz}, c{x + hx, 0, z + hz}, d{x - hx, 0, z + hz};
	return {{a, b}, {b, c}, {c, d}, {d, a}};
}

std::vector<Poly> Chevron(double x, double z, double fx, double fz, double r) {
	const double px = -fz, pz = fx;
	const P3 tip{x + fx * r, 0, z + fz * r};
	const double bx = x - fx * r * Tenth(7), bz = z - fz * r * Tenth(7);
	return {{P3{bx + px * r, 0, bz + pz * r}, tip}, {tip, P3{bx - px * r, 0, bz - pz * r}}};
}

int PickWaypoint(const std::vector<Leg>& legs, double x, double z, double r, double* dist) {
	int bi = 0;
	double bd = 0;
	bool has = false;
	for (size_t i = 0; i < legs.size(); ++i) {
		const double d = std::sqrt(Sq(legs[i].x - x) + Sq(legs[i].z - z));
		if (d <= r && (!has || d < bd) && !legs[i].closing) { bi = int(i) + 1; bd = d; has = true; }
	}
	if (dist && has) *dist = bd;
	return bi;
}

double MarkerPickR(double markW, double epp, double lo, double hi) {
	double w = markW;
	if (epp > 0) w = std::max(lo * epp, std::min(hi * epp, w));
	return w;
}

bool ChainHovered(int leg, bool isMarker, int hoveredLeg) {
	if (hoveredLeg == 0 || leg < 0) return true;
	if (isMarker) return leg == hoveredLeg;
	return leg <= hoveredLeg;
}

std::map<int, bool> PreviewKinds(const CmdIds& c) {
	std::map<int, bool> s;
	for (int id : {c.FIGHT, c.PATROL, c.ATTACK, c.MANUALFIRE}) if (id) s[id] = true;
	return s;
}

std::map<int, std::string> CommandGlyphs(const CmdIds& c) {
	const GameIds& I = CMD_IDS();
	std::map<int, std::string> m = {{I.amove, "attack"}, {I.ferry, "ferry"}, {I.teleport, "teleport"},
	                                {I.sacrifice, "sacrifice"}, {I.tactical, "tactical"}, {I.strategic, "nuke"}};
	const std::pair<int, const char*> eng[] = {{c.MOVE, "move"}, {c.FIGHT, "attack"}, {c.ATTACK, "attack"},
		{c.AREA_ATTACK, "attack"}, {c.PATROL, "patrol"}, {c.GUARD, "guard"}, {c.REPAIR, "repair"}, {c.RESTORE, "repair"},
		{c.RESURRECT, "repair"}, {c.RECLAIM, "reclaim"}, {c.CAPTURE, "capture"}, {c.LOAD_UNITS, "load"},
		{c.LOAD_ONTO, "load"}, {c.UNLOAD_UNITS, "unload"}, {c.MANUALFIRE, "special"}};
	for (const auto& kv : eng) if (kv.first) m[kv.first] = kv.second;
	return m;
}

std::string AckGlyph(const std::map<int, std::string>& map, int id) {
	auto it = map.find(id);
	return it != map.end() ? it->second : "generic";
}

} // namespace KT1::Core::OrderGeom

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: the order lines widget's own rules (see OrderLines.h).

#include "Game/KT1/Core/OrderGeom/OrderLines.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace KT1::Core::OrderGeom {

namespace {
double Q(int n, int d) { return double(n) / d; }   // exact decimals (bare literals are floats in this build)
}

std::map<int, std::string> LinesFamily(const CmdIds& c) {
	std::map<int, std::string> f;
	auto put = [&f](int id, const char* fam) { if (id) f[id] = fam; };
	for (int id : {c.ATTACK, c.FIGHT, c.AREA_ATTACK, 39404}) put(id, "hostile");
	put(c.MANUALFIRE, "special");
	for (int id : {c.MOVE, c.PATROL}) put(id, "movement");
	for (int id : {c.LOAD_UNITS, c.UNLOAD_UNITS, c.LOAD_ONTO, c.UNLOAD_UNIT}) put(id, "logistics");
	for (int id : {c.GUARD, c.RECLAIM, c.REPAIR, c.CAPTURE, c.RESTORE, c.RESURRECT}) put(id, "construction");
	f[39402] = "logistics"; f[39260] = "logistics"; f[39520] = "special";
	f[39510] = "hostile"; f[39511] = "hostile"; f[39500] = "construction";
	return f;
}

bool Ringed(const std::string& k) {
	return k == "move" || k == "amove" || k == "patrol" || k == "guard" || k == "repair" || k == "ferry";
}

std::vector<Seg> MarkSegs(const AckMark& am, const std::string& kind, double r, const double* dir) {
	std::vector<Seg> s;
	auto L = [&s](double a, double b, double c, double d) { s.push_back({a, b, c, d}); };
	auto Square = [&L](double h) { L(-h, -h, h, -h); L(h, -h, h, h); L(h, h, -h, h); L(-h, h, -h, -h); };
	if (kind == "move" || kind == "amove") {
		if (dir) for (const auto& q : am.Chevron(dir[0], dir[1], r)) L(q[0], q[1], q[2], q[3]);
	} else if (kind == "attack" || kind == "attack_ground") {
		const double h = r, k = r * Q(45, 100);
		const int qs[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
		for (const auto& q : qs) {
			L(q[0] * h, q[1] * h, q[0] * (h - k), q[1] * h);
			L(q[0] * h, q[1] * h, q[0] * h, q[1] * (h - k));
		}
	} else if (kind == "repair") {
		L(-Q(5, 10) * r, 0, Q(5, 10) * r, 0); L(0, -Q(5, 10) * r, 0, Q(5, 10) * r);
	} else if (kind == "capture") {
		Square(r);
		L(0, Q(55, 100) * r, 0, -Q(55, 100) * r); L(0, -Q(55, 100) * r, -Q(3, 10) * r, -Q(2, 10) * r); L(0, -Q(55, 100) * r, Q(3, 10) * r, -Q(2, 10) * r);
	} else if (kind == "unload") {
		L(-Q(7, 10) * r, Q(5, 10) * r, Q(7, 10) * r, Q(5, 10) * r); L(-Q(7, 10) * r, Q(5, 10) * r, -Q(7, 10) * r, Q(15, 100) * r);
		L(Q(7, 10) * r, Q(5, 10) * r, Q(7, 10) * r, Q(15, 100) * r);
		L(0, Q(3, 10) * r, 0, -Q(6, 10) * r); L(0, -Q(6, 10) * r, -Q(3, 10) * r, -Q(25, 100) * r); L(0, -Q(6, 10) * r, Q(3, 10) * r, -Q(25, 100) * r);
	} else if (kind == "ferry") {
		const double pi = std::acos(double(-1));
		for (int i = 0; i < 4; ++i) {
			const double c = std::cos(i * pi / 2 + Q(785, 1000)), sn = std::sin(i * pi / 2 + Q(785, 1000));
			L(c * Q(12, 10) * r, sn * Q(12, 10) * r, c * Q(7, 10) * r, sn * Q(7, 10) * r);
		}
		L(-Q(9, 10) * r, 0, Q(9, 10) * r, 0);
	} else if (kind == "load") {
		for (double dz : {-Q(25, 100), Q(35, 100)}) {
			L(-Q(7, 10) * r, (dz - Q(25, 100)) * r, 0, (dz + Q(15, 100)) * r);
			L(0, (dz + Q(15, 100)) * r, Q(7, 10) * r, (dz - Q(25, 100)) * r);
		}
	}
	const double g = AckMark::GlyphScale(kind);
	if (g != 1) for (Seg& q : s) for (double& v : q) v *= g;
	return s;
}

bool MarkSize(const AckMark& am, const std::string& kind, double pxu, double scale, double vsy, double& px, double& r) {
	if (pxu < Q(5, 10)) return false;
	px = am.ClampPx(am.SizePx(kind, pxu) * scale) * (vsy / 1440);
	r = px / pxu * 8 * Q(5, 10);
	return true;
}

Decal DestinationDecal(const AckMark& am, int cmdID, double R) {
	Decal d;
	const std::string kind = am.Kind(cmdID, false);
	if (!kind.empty()) d.segs = MarkSegs(am, kind, R, nullptr);
	if (kind.empty() || (d.segs.empty() && !Ringed(kind))) { d.plain = true; d.segs.clear(); return d; }
	d.ring = Ringed(kind) || kind == "move" || kind == "amove";
	d.inner = kind == "patrol";
	return d;
}

bool UnwrapInsert(int stepID, int& cmdID, std::vector<double>& params) {
	if (params.size() < 2) return false;
	const int inner = int(params[1]);
	if (inner == stepID || params[0] != -1) return false;
	std::vector<double> ip(params.size() > 3 ? params.begin() + 3 : params.end(), params.end());
	cmdID = inner; params = ip;
	return true;
}

AckList::AckList(const CmdIds& cmd, AckValues v) : C(cmd), FAMILY(LinesFamily(cmd)), NODRAW(NoDraw(cmd)), AM(std::move(v)) {}

std::string AckList::Family(int id) const {
	std::string fam; bool def = false;
	return Kind(id, FAMILY, NODRAW, fam, def) ? fam : std::string();
}

bool AckList::OnCommand(int unit, int cmdID, std::vector<double> params, const Resolve& target, int team, double now,
                        const std::vector<double>& selXZ) {
	auto fu = formUnits.find(unit);
	if (fu != formUnits.end()) {
		if (now - fu->second < formWindow) {
			const std::string k = AM.Kind(cmdID, false);
			if (k == "move" || k == "amove") { formUnits.erase(fu); return false; }
		} else formUnits.erase(fu);
	}
	if (cmdID == 1 /* CMD.INSERT */ && !UnwrapInsert(39401, cmdID, params)) return false;
	if (C.RECLAIM && cmdID == C.RECLAIM) return false;   // owner 2026-11-14: no mark on a reclaim click
	const std::string fam = Family(cmdID);
	if (fam.empty()) return false;
	V3 p{};
	if (!target(params, p)) return false;
	for (const Ack& m : acks)
		if (std::fabs(m.x - p[0]) < 16 && std::fabs(m.z - p[2]) < 16 && now - m.t < Q(5, 100)) return false;
	Ack mk;
	mk.x = p[0]; mk.y = p[1]; mk.z = p[2]; mk.t = now; mk.family = fam; mk.cmd = cmdID; mk.team = team;
	mk.def = cmdID < 0 ? -cmdID : 0;
	mk.ground = params.size() >= 3;
	const std::string kind = mk.def ? "" : AM.Kind(cmdID, false);
	if (kind == "move" || kind == "amove") mk.hasDir = AM.Direction(selXZ.data(), int(selXZ.size() / 2), p[0], p[2], mk.dx, mk.dz);
	acks.push_back(mk);
	return true;
}

void AckList::Formation(int cmdID, double x, double y, double z, int team, const std::vector<int>& units, double now) {
	Ack mk;
	mk.x = x; mk.y = y; mk.z = z; mk.t = now; mk.cmd = cmdID; mk.team = team;
	mk.family = Family(cmdID);
	if (mk.family.empty()) mk.family = "movement";
	acks.push_back(mk);
	for (int u : units) formUnits[u] = now;
}

void AckList::Frame(double now, std::vector<AckDraw>& out) {
	out.clear();
	std::vector<size_t> erased;
	for (size_t i = acks.size(); i-- > 0;) {
		Ack& m = acks[i];
		if (!m.pinned && !m.firstDrawn) { m.t = now; m.firstDrawn = true; }
		const double age = m.pinned ? m.age : now - m.t;
		const std::string kind = m.def ? "" : AM.Kind(m.cmd, m.ground);
		const double life = !kind.empty() ? AM.Life(kind) : (m.def ? ackLife : AM.DefaultLife());
		if (age > life) { acks.erase(acks.begin() + i); erased.push_back(i); continue; }
		AckDraw d; d.index = i; d.kind = kind;
		if (!kind.empty()) {
			if (AM.Frame(kind, age, d.alpha, d.scale)) out.push_back(d);
		} else { d.k = age / life; out.push_back(d); }
	}
	// erasing at i moves only the marks after it, whose draws were taken already: renumber them
	for (AckDraw& d : out) { size_t n = 0; for (size_t e : erased) if (e < d.index) ++n; d.index -= n; }
}

int EtaRank(const std::string& s) { return s == "hovered" ? 1 : s == "selected" ? 2 : 3; }

std::string EtaText(double t) {
	char b[48];
	std::snprintf(b, sizeof(b), "%d:%02d", int(std::floor(t / 60)), int(std::floor(std::fmod(t, double(60)))));
	return b;
}

std::string Style(const std::string& o, const std::string& mod, const std::string& prof, bool ok) {
	const std::string s = !o.empty() ? o : !mod.empty() ? mod : !prof.empty() ? prof : "ribbon";
	if ((s == "ribbon" || s == "path") && ok) return s;
	return "classic";
}

} // namespace KT1::Core::OrderGeom

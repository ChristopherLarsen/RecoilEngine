/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderGeom: the acknowledgement mark, a port of game-build code/LuaUI/lib/ack_mark.lua (see AckMark.h).

#include "Game/KT1/Core/OrderGeom/AckMark.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::OrderGeom {

namespace {
double Hundredth(int k) { return double(k) / 100; }
AckKind K(double r, double g, double b, double mid, double gone) {
	AckKind k;
	k.rgb = {r, g, b}; k.hasRgb = true; k.mid = mid; k.gone = gone; k.hasGone = true;
	return k;
}
}

AckValues::AckValues() {
	life = Hundredth(65); defaultLife = Hundredth(70); endScale = Hundredth(80);
	move = K(70, 180, 205, 56, Hundredth(55));
	kinds = {{"attack", K(220, 90, 70, 54, Hundredth(55))}, {"patrol", K(80, 200, 215, 52, Hundredth(70))},
	         {"guard", K(175, 145, 70, 50, Hundredth(62))}, {"repair", K(205, 170, 60, 52, Hundredth(65))},
	         {"capture", K(165, 135, 60, 48, Hundredth(68))}, {"load", K(110, 95, 140, 44, Hundredth(68))},
	         {"unload", K(115, 100, 160, 45, Hundredth(52))}, {"ferry", K(185, 170, 230, 66, Hundredth(70))}};
	fog = Hundredth(70);
	chevronWidth = Hundredth(50);
}

void AckValues::ApplyOwnerOverrides() {
	move.rgb = {255, 255, 255}; move.hasRgb = true; move.gone = 1; move.hasGone = true;
	AckKind am;
	auto it = kinds.find("attack");
	am.rgb = (it != kinds.end() && it->second.hasRgb) ? it->second.rgb : std::array<double, 3>{220, 90, 70};
	am.hasRgb = true; am.mid = move.mid; am.gone = 1; am.hasGone = true;
	kinds["amove"] = am;
	linear = {{"move", true}, {"amove", true}};
	clampLo = 7; clampHi = 160;
	chevronWidth = Hundredth(50);
}

AckValues DesignAckValues() { AckValues v; v.ApplyOwnerOverrides(); return v; }

std::string AckMark::Kind(int cmdID, bool ground) const {
	if (cmdID == 20 && ground && V.kinds.count("attack_ground")) return "attack_ground";
	switch (cmdID) {
		case 10: return "move"; case 20: return "attack"; case 16: return "amove"; case 15: return "patrol";
		case 25: return "guard"; case 40: return "repair"; case 130: return "capture"; case 75: return "load";
		case 80: return "unload"; case 39402: return "ferry"; case 39404: return "amove";
		default: return "";
	}
}

double AckMark::Interp(double s) const {
	const double pts[3][2] = {{V.scaleFar, V.moveFar}, {V.scaleMid, V.move.mid}, {V.scaleNear, V.moveNear}};
	if (s <= pts[0][0]) return pts[0][1];
	if (s >= pts[2][0]) return pts[2][1];
	for (int i = 0; i < 2; ++i) {
		const double* a = pts[i];
		const double* b = pts[i + 1];
		if (s <= b[0]) {
			const double t = (std::log(s) - std::log(a[0])) / (std::log(b[0]) - std::log(a[0]));
			return a[1] + (b[1] - a[1]) * t;
		}
	}
	return pts[2][1];   // not reached (NaN s: the Lua returns nil)
}

double AckMark::SizePx(const std::string& kind, double s) const {
	const double move = Interp(s);
	auto it = V.kinds.find(kind);
	if (kind == "move" || it == V.kinds.end()) return move;
	return move * (it->second.mid / V.move.mid);
}

double AckMark::Life(const std::string& kind) const {
	if (kind == "move") return V.move.gone;
	auto it = V.kinds.find(kind);
	if (it != V.kinds.end() && it->second.hasGone) return it->second.gone;
	return V.defaultLife;
}

double AckMark::GlyphScale(const std::string& kind) { return 1 / GlyphHalf(kind); }
double AckMark::GlyphHalf(const std::string& kind) { return (kind == "load" || kind == "unload") ? double(7) / 10 : 1; }

std::array<double, 3> AckMark::Rgb(const std::string& kind) const {
	auto it = V.kinds.find(kind);
	const AckKind& k = it != V.kinds.end() ? it->second : V.move;
	return k.hasRgb ? k.rgb : std::array<double, 3>{185, 170, 230};
}

double AckMark::ClampPx(double px) const { return std::min(V.clampHi, std::max(V.clampLo, px)); }

bool AckMark::Frame(const std::string& kind, double age, double& alpha, double& scale) const {
	const double life = Life(kind);
	if (age < 0) age = 0;
	if (age >= life) return false;
	const double k = age / life;
	alpha = 1 - k;
	auto it = V.linear.find(kind);
	scale = (it != V.linear.end() && it->second) ? 1 : 1 - (1 - V.endScale) * k;
	return true;
}

bool AckMark::Direction(const double* xz, int n, double x, double z, double& dx, double& dz) const {
	double cx = 0, cz = 0;
	for (int i = 0; i < n; ++i) { cx += xz[2 * i]; cz += xz[2 * i + 1]; }
	if (n == 0) return false;
	dx = x - cx / n; dz = z - cz / n;
	const double len = std::sqrt(dx * dx + dz * dz);
	if (len < 1) return false;
	dx /= len; dz /= len;
	return true;
}

std::array<std::array<double, 4>, 2> AckMark::Chevron(double dx, double dz, double r) const {
	const double w = V.chevronWidth * r;
	const double tx = dx * Hundredth(35) * r, tz = dz * Hundredth(35) * r;
	const double bx = -dx * Hundredth(20) * r, bz = -dz * Hundredth(20) * r;
	const double px = -dz, pz = dx;
	return {{{bx + px * w, bz + pz * w, tx, tz}, {bx - px * w, bz - pz * w, tx, tz}}};
}

} // namespace KT1::Core::OrderGeom

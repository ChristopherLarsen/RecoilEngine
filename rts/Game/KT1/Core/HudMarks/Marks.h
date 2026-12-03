/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// World marks of the HUD, engine-free: the deposit markers' stages (gamedata/deposit_cells.lua), the adjacency links
// (gamedata/fx_unit_fx.lua AdjInfo, Links; gamedata/eco_adjacency.lua) and the combat cells (LuaUI/lib/zoomrates.lua).

#ifndef KT1_CORE_HUD_MARKS_H
#define KT1_CORE_HUD_MARKS_H

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace KT1::Core::HudMarks {

constexpr float HALF = 0.5f;              // DESIGN: halves

// ---- deposits
constexpr float BADGE_FROM = 900, BADGE_TO = 1300, PROP_FROM = 1700, PROP_TO = 2300;   // DESIGN: camera distances (elmos) of the fades
struct Stage { float badge = 0, prop = 0, icon = 0; };
inline float Ramp(float v, float a, float b) {
	if (v <= a) return 0.0f;
	if (v >= b) return 1.0f;
	const float t = (v - a) / (b - a);
	return t * t * (3.0f - 2.0f * t);     // DESIGN: smoothstep
}
inline Stage StageAt(float d) {           // the prop and the far icon cross-fade: their sum is 1
	const float icon = Ramp(d, PROP_FROM, PROP_TO);
	return {1.0f - Ramp(d, BADGE_FROM, BADGE_TO), 1.0f - icon, icon};
}
// the prop's heading of a deposit's cell, degrees; the Lua's own single-precision arithmetic
inline float Heading(float x, float z, float cell) {
	const float i = std::floor(x / cell), j = std::floor(z / cell);
	const float n = i * 7919.0f + j * 104729.0f + i * j * 31.0f;   // DESIGN: a hash of the cell
	constexpr float TURN = 360.0f;        // DESIGN: degrees
	return n - std::floor(n / TURN) * TURN;
}
// the minimap mark's half size: the deposit's cell, at least one minimap pixel across
inline float MinimapHalf(float cell, float mapX, float pixels) { return std::max(HALF, cell * HALF * pixels / mapX); }

// ---- adjacency
enum class LinkKind { Energy, Mass, Upkeep };   // in name order
struct Adjacent {                         // what a structure kind gives and takes
	bool any = false, makesEnergy = false, makesMass = false;
	float energy = 0, mass = 0, upkeep = 0, upkeepUsed = 0;
	float hx = HALF, hz = HALF;           // half the footprint, map units
	bool Gives() const { return energy > 0.0f || mass > 0.0f || upkeep > 0.0f; }
};
struct Structure { int id = 0, team = 0; float x = 0, z = 0; Adjacent info; };   // id below 0: the ghost; x, z in map units
struct Link { int from = 0, to = 0; LinkKind kind = LinkKind::Energy; };
inline bool Touching(const Structure& a, const Structure& b, float gap) {
	constexpr float EPS = 1e-6f;          // DESIGN: float slack
	const float dx = std::fabs(a.x - b.x) - (a.info.hx + b.info.hx), dz = std::fabs(a.z - b.z) - (a.info.hz + b.info.hz);
	return (dx >= -EPS && dx <= gap + EPS && dz < -EPS) || (dz >= -EPS && dz <= gap + EPS && dx < -EPS);
}
inline std::string LinkName(int id) { return id < 0 ? "ghost" : std::to_string(id); }
inline std::vector<Link> Links(const std::vector<Structure>& all, float gap) {
	std::vector<Link> out;
	for (const auto& g: all) {
		if (!g.info.Gives()) continue;
		for (const auto& r: all) {
			if (&g == &r || r.team != g.team || !Touching(g, r, gap)) continue;
			if (r.info.makesEnergy && g.info.energy > 0.0f) out.push_back({g.id, r.id, LinkKind::Energy});
			if (r.info.makesMass && g.info.mass > 0.0f) out.push_back({g.id, r.id, LinkKind::Mass});
			if (r.info.upkeepUsed > 0.0f && g.info.upkeep > 0.0f) out.push_back({g.id, r.id, LinkKind::Upkeep});
		}
	}
	std::sort(out.begin(), out.end(), [](const Link& p, const Link& q) {   // ids as text, as the Lua sorted them
		if (p.from != q.from) return LinkName(p.from) < LinkName(q.from);
		if (p.to != q.to) return LinkName(p.to) < LinkName(q.to);
		return p.kind < q.kind;
	});
	return out;
}

// ---- combat cells
struct Warm { float x = 0, z = 0, heat = 0; };
class CombatCells {
public:
	CombatCells(float cellElmos, float lifeFrames): size(cellElmos), life(lifeFrames) {}
	// a cell's heat rises by one hit, at most to 1 after `cap` hits within one life
	void Hit(float x, float z, float frame, float cap) {
		const std::pair key(static_cast<int>(std::floor(x / size)), static_cast<int>(std::floor(z / size)));
		auto [it, fresh] = cells.try_emplace(key, Cell{0.0f, frame});
		auto& c = it->second;
		const float decay = std::max(0.0f, 1.0f - (frame - c.last) / life);
		c.hits = std::min(1.0f, c.hits * decay + 1.0f / cap);
		c.last = frame;
	}
	// the warm cells; cold ones are dropped
	std::vector<Warm> Active(float frame) {
		std::vector<Warm> out;
		for (auto it = cells.begin(); it != cells.end();) {
			const float heat = it->second.hits * (1.0f - (frame - it->second.last) / life);
			if (heat <= 0.0f) {
				it = cells.erase(it);
				continue;
			}
			out.push_back({(static_cast<float>(it->first.first) + HALF) * size, (static_cast<float>(it->first.second) + HALF) * size, heat});
			++it;
		}
		return out;
	}
	bool Empty() const { return cells.empty(); }
	void Clear() { cells.clear(); }

private:
	struct Cell { float hits = 0, last = 0; };
	float size, life;
	std::map<std::pair<int, int>, Cell> cells;
};

} // namespace KT1::Core::HudMarks

#endif

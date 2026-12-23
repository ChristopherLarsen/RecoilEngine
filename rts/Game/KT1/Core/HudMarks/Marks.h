/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// World marks of the HUD, engine-free: the deposit markers' stages (gamedata/deposit_cells.lua), the adjacency links
// (gamedata/fx_unit_fx.lua AdjInfo, Links; gamedata/eco_adjacency.lua) and the combat cells (LuaUI/lib/zoomrates.lua).

#ifndef KT1_CORE_HUD_MARKS_H
#define KT1_CORE_HUD_MARKS_H

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/EconomyRules/Adjacency.h"

namespace KT1::Core::HudMarks {

constexpr float HALF = 0.5f;              // DESIGN: halves

// REQ UI-153 R17: the factory a factory selected alone assists, by the first guard order on one; -1: none. orders(unit): its
// orders; guarded(order): the unit it guards, -1 for any other order
template<class Selection, class Own, class Orders, class Guarded, class Factory>
int AssistTarget(const Selection& selection, Own&& ownFactory, Orders&& orders, Guarded&& guarded, Factory&& factory) {
	if (selection.size() != 1 || !ownFactory(selection[0])) return -1;
	for (const auto& order: orders(selection[0])) {
		const int other = guarded(order);
		if (other >= 0 && factory(other)) return other;
	}
	return -1;
}

// A camera turn can project the bracket's world X axis almost vertically.
inline float BracketWidth(float dx, float dy, float height, float least, float thickness, float arm) {
	constexpr float TALL = 1080.0f, SHARE = 0.25f, WIDEST = 12.0f;
	const float floor = least * std::max(1.0f, height / TALL);
	return std::min(WIDEST, std::max(floor, thickness * std::hypot(dx, dy) * arm * SHARE));
}
// the packs give the lift in the original's world units, one map unit each
inline float BracketLift(float mapUnits) {
	constexpr float ELMOS = 8.0f;         // REQ OUT-0001: elmos a map unit
	return mapUnits * ELMOS;
}

// ---- deposits
constexpr float BADGE_FROM = 900, BADGE_TO = 1300, PROP_FROM = 1700, PROP_TO = 2300;   // DESIGN: camera distances (elmos) of the fades
struct Stage { float badge = 0, prop = 0, icon = 0; };
inline float Ramp(float v, float a, float b) {
	if (v <= a) return 0.0f;
	if (v >= b) return 1.0f;
	const float t = (v - a) / (b - a);
	return t * t * (3.0f - 2.0f * t);     // DESIGN: smoothstep
}
inline Stage StageAt(float d, bool hydro = false) {           // the prop and the far icon cross-fade: their sum is 1
	const float icon = Ramp(d, PROP_FROM, PROP_TO);
	// Hydro has no 3D prop. Keep its badge until the strategic icon takes over.
	if (hydro) return {1.0f - icon, 0.0f, icon};
	return {1.0f - Ramp(d, BADGE_FROM, BADGE_TO), 1.0f - icon, icon};
}
inline float DepositScale(const std::string& text) {
	char* end = nullptr;
	const float scale = std::strtof(text.c_str(), &end);
	return end != text.c_str() && *end == '\0' && std::isfinite(scale) && scale >= 0.0f ? scale : 1.0f;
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
enum class LinkKind { Energy, Mass, Reload, Upkeep };   // in name order
using Adjacent = EconomyRules::Adjacency::DefInput;
struct Structure { int id = 0, team = 0; float x = 0, z = 0; Adjacent info; };   // id below 0: the ghost; x, z in map units
struct Link { int from = 0, to = 0; LinkKind kind = LinkKind::Energy; };
inline bool Touching(const Structure& a, const Structure& b, float gap) {
	return EconomyRules::Adjacency::SideContact(a.x - b.x, a.z - b.z,
		a.info.width * HALF, a.info.depth * HALF, b.info.width * HALF, b.info.depth * HALF, gap);
}
inline std::string LinkName(int id) { return id < 0 ? "ghost" : std::to_string(id); }
inline std::vector<Link> Links(const std::vector<Structure>& all, float gap, const Structure* ghost = nullptr) {
	std::vector<Link> out;
	const auto append = [&](const Structure& g, const Structure& r) {
		if (&g == &r || r.team != g.team || !Touching(g, r, gap)) return;
		const auto add = EconomyRules::Adjacency::Applicable(g.info.gives, r.info, EconomyRules::Adjacency::SizeClass(r.info));
		if (add.energy > 0 || add.buildEnergy > 0) out.push_back({g.id, r.id, LinkKind::Energy});
		if (add.mass > 0 || add.buildMass > 0) out.push_back({g.id, r.id, LinkKind::Mass});
		if (add.upkeep > 0) out.push_back({g.id, r.id, LinkKind::Upkeep});
		if (add.reload > 0) out.push_back({g.id, r.id, LinkKind::Reload});
	};
	if (ghost) {
		for (const auto& s: all) {
			append(*ghost, s);
			append(s, *ghost);
		}
	} else {
		for (const auto& g: all) {
			if (!g.info.gives.Any()) continue;
			for (const auto& r: all) append(g, r);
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

// ---- start marks (lua/ui/game/worldview.lua MarkStartPositions): the armies the viewer may see labelled at their start
constexpr float PLAQUE_PAD_ICON = 6.5f, PLAQUE_PAD = 4.5f, PLAQUE_PAD_H = 4.5f;   // DESIGN: the original 6, 4, 4
struct Spawn { float x = 0, y = 0, z = 0; };
struct Army { int team = 0; bool gaia = false; std::string name; float rgb[3] = {0, 0, 0}; bool hasIcon = false; };
struct StartMark { int team = 0; float x = 0, y = 0, z = 0; std::string name; float rgb[3] = {0, 0, 0}; bool hasIcon = false; };
struct Plaque { float w = 0, h = 0; };
struct Box { float x = 0, y = 0, w = 0, h = 0; };   // from its lower left, GL pixels
struct FurtherStart { Spawn at; std::string name; bool hasIcon = false; };   // a further player of a shared army
// PARITY:lua.nx2 lua/ui/game/worldview.lua:128-148: a plaque for each player's start, the merged armies' too, under the first's rule
inline std::vector<StartMark> FurtherMarks(const StartMark& first, const std::vector<FurtherStart>& further) {
	std::vector<StartMark> out;
	for (const auto& f : further) {
		StartMark mark = first;
		mark.x = f.at.x;
		mark.y = f.at.y;
		mark.z = f.at.z;
		if (!f.name.empty()) mark.name = f.name;
		mark.hasIcon = f.hasIcon;
		out.push_back(mark);
	}
	return out;
}
// no civilians and no army without a start; an observer (the focus army is none) sees all, else only enemies of myTeam
inline std::vector<StartMark> SelectStartMarks(const std::vector<Army>& armies, const std::map<int, Spawn>& spawnedByTeam, bool observer, int myTeam,
	const std::function<bool(int, int)>& allied) {
	std::vector<StartMark> out;
	for (const auto& army : armies) {
		if (army.gaia) continue;
		const auto at = spawnedByTeam.find(army.team);
		if (at == spawnedByTeam.end()) continue;
		if (!observer && (army.team == myTeam || (allied && allied(myTeam, army.team)))) continue;
		StartMark mark;
		mark.team = army.team;
		mark.x = at->second.x;
		mark.y = at->second.y;
		mark.z = at->second.z;
		mark.name = army.name;
		for (int i = 0; i < 3; ++i) mark.rgb[i] = army.rgb[i];
		mark.hasIcon = army.hasIcon;
		out.push_back(mark);
	}
	return out;
}
// the plaque's size round the name: the icon is a square as tall as the name
inline Plaque PlaqueBox(float nameW, float nameH, bool hasIcon) {
	return {nameW + (hasIcon ? nameH + PLAQUE_PAD_ICON : PLAQUE_PAD), nameH + PLAQUE_PAD_H};
}
// flush with an edge is inside; a point behind the camera is never inside
inline bool FullyInside(const Box& box, float viewW, float viewH, bool behind = false) {
	return !behind && box.x >= 0.0f && box.y >= 0.0f && box.x + box.w <= viewW && box.y + box.h <= viewH;
}

} // namespace KT1::Core::HudMarks

#endif

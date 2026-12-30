/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: unitfx.json's recipes resolved (LUA-FREE D03).

#include "Game/KT1/Draw/UnitFx/UnitFxBook.h"

#include <algorithm>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::UnitFx {
namespace {

constexpr const char* POOL_NAMES[] = {"smoke", "spark", "glow", "wreck", "sprite_smoke", "sprite_fire", "sprite_spark",
	"sprite_dust", "sprite_flash", "move_foam", "move_bow", "move_ripple", "move_bubble", "move_spray", "move_dust", "signal", "hover_glow"};
static_assert(std::size(POOL_NAMES) == static_cast<size_t>(Pool::Count));
constexpr const char* FACTION_NAMES[] = {"hum", "arachnid", "gry", "hadean"};
static_assert(std::size(FACTION_NAMES) == static_cast<size_t>(FACTIONS));

// the pool a part names; Count: none of the names
Pool PoolOf(const std::string& name) {
	for (int i = 0; i < static_cast<int>(Pool::Count); i++)
		if (name == POOL_NAMES[i]) return static_cast<Pool>(i);
	return Pool::Count;
}

Place PlaceOf(const std::string& at) {
	if (at == "top") return Place::Top;
	if (at == "ground") return Place::Ground;
	return at == "base" ? Place::Base : Place::Body;
}

Part PartOf(const EffectPart& p) {
	Part out;
	const Pool pool = PoolOf(p.pool);
	out.pool = pool == Pool::Count ? Pool::Smoke : pool;
	out.sprite = p.sprite.empty() ? Pool::Count : PoolOf("sprite_" + p.sprite);
	out.role = p.role.empty() ? int8_t(-1) : static_cast<int8_t>(KT1::FxDraw::RoleOf(p.role));
	std::copy(std::begin(p.rgb), std::end(p.rgb), std::begin(out.rgb));
	out.every = Core::Rate::Every(p.every_s);
	out.count = p.count;
	out.size0 = p.size0;
	out.size1 = p.size1;
	out.life = p.life;
	out.rise = p.rise;
	out.spread = p.spread;
	out.drag = p.drag;
	out.gravity = p.gravity;
	out.alpha = p.alpha;
	out.grey = p.grey;
	out.dark = p.dark;
	out.ring = p.ring;
	out.at = PlaceOf(p.at);
	out.onBody = p.on_body;
	out.secondary = p.secondary;
	out.smoky = p.smoky;
	out.noSmoke = p.no_smoke;
	out.crown = p.crown;
	out.dust = p.dust;
	return out;
}

// the recipe of `name`; `least`: the parts the effect needs
void Take(const UnitFxConfig& c, const std::string& name, Recipe& out, std::vector<std::string>& missing, size_t least = 1) {
	for (const RecipeRow& row : c.recipes) {
		if (row.name != name) continue;
		out.period = Core::Rate::Every(row.period_s);
		out.given = true;
		for (const EffectPart& p : row.parts) out.parts.push_back(PartOf(p));
		break;
	}
	if (out.parts.size() < least) {
		missing.push_back(name);
		out.parts.clear();
	}
}

} // namespace

const char* PoolName(Pool pool) { return pool < Pool::Count ? POOL_NAMES[static_cast<int>(pool)] : ""; }
const char* FactionName(int32_t faction) { return faction >= 0 && faction < FACTIONS ? FACTION_NAMES[faction] : ""; }

Book MakeBook(const UnitFxConfig& c) {
	Book book;
	auto& missing = book.missing;
	for (int32_t f = 0; f < FACTIONS; f++) {
		const std::string who = FACTION_NAMES[f];
		Take(c, "damage." + who + ".1", book.damage[f][0], missing);
		Take(c, "damage." + who + ".2", book.damage[f][1], missing);
		std::vector<std::string> optional;   // the third step may be empty
		Take(c, "damage." + who + ".3", book.damage[f][2], optional);
		Take(c, "hit_burst." + who, book.burst[f], missing);
	}
	Take(c, "damage.structure.1", book.structure[0], missing, 0);     // optional
	Take(c, "damage.structure.2", book.structure[1], missing, 0);
	Take(c, "dot_tick", book.dotTick, missing);
	Take(c, "crash_trail", book.crashTrail, missing);
	Take(c, "foot.dust", book.footDust, missing);
	Take(c, "foot.ring", book.footRing, missing);
	Take(c, "foot.spray", book.footSpray, missing);
	Take(c, "foot.silt", book.footSilt, missing);
	Take(c, "tree_fire", book.treeFire, missing);
	Take(c, "tree_smoulder", book.treeSmoulder, missing);
	Take(c, "trail.piece", book.pieceTrail, missing, 2);     // DESIGN: two parts, the smoke then the spark
	Take(c, "trail.wreck", book.wreckTrail, missing);
	Take(c, "trail.contrail", book.contrail, missing);
	Take(c, "trail.exhaust", book.exhaust, missing);
	Take(c, "teleport.arrive_spark", book.arriveSpark, missing);
	Take(c, "ambient.power", book.ambient[0], missing);
	Take(c, "ambient.extract", book.ambient[1], missing);
	Take(c, "ambient.jammer", book.ambient[2], missing);
	Take(c, "ambient.stealth", book.ambient[3], missing);
	Take(c, "damage.structure.3", book.structure[2], missing, 0);
	Take(c, "wreck_smoke", book.wreckSmoke, missing, 0);
	constexpr const char* TIER_NAMES[AMBIENT_TIERS] = {"t1", "t2", "t3", "hydro"};
	for (int32_t f = 0; f < FACTIONS; f++) {
		for (int32_t t = 0; t < AMBIENT_TIERS; t++) {     // optional: "ambient.power.gry.t2"
			const std::string who = std::string(FACTION_NAMES[f]) + "." + TIER_NAMES[t];
			Take(c, "ambient.power." + who, book.power[f][t], missing, 0);
			Take(c, "ambient.extract." + who, book.extract[f][t], missing, 0);
		}
	}
	return book;
}

} // namespace KT1::UnitFx

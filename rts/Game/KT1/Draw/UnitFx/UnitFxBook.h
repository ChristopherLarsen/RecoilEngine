/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the recipes of unitfx.json resolved once (names to pools and roles, seconds to steps), so emitting reads no
// string (LUA-FREE D03). Rebuild after a config reload. Engine-free.

#ifndef KT1_UNIT_FX_BOOK_H
#define KT1_UNIT_FX_BOOK_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Draw/UnitFx/UnitFxState.h"

namespace KT1::UnitFx {

constexpr int32_t FACTIONS = static_cast<int32_t>(Core::Fx::Faction::Count);
constexpr int32_t DAMAGE_STEPS = 3;       // PARITY: below 75, 50 and 25 % health
constexpr int32_t AMBIENT_TIERS = 4;      // tier 1 to 3, then the hydrocarbon plant (UnitDefFx::ambientTier - 1)
constexpr int32_t AMBIENT_KINDS = 4;      // DESIGN: power, extract, jammer, stealth field

enum class Place : uint8_t { Body, Top, Base, Ground };

struct Part {
	Pool pool = Pool::Smoke;
	Pool sprite = Pool::Count;        // Count: no textured pool
	int8_t role = -1;                 // a FxDraw::PaletteRole; -1: rgb
	float rgb[3] = {1.0f, 1.0f, 1.0f};
	int32_t every = 1;                // steps
	int32_t count = 1;
	float size0 = 0.0f, size1 = 0.0f, life = 0.0f, rise = 0.0f, spread = 0.0f, drag = 0.0f, gravity = 0.0f, alpha = 1.0f,
		grey = 0.0f, dark = 0.0f, ring = 0.0f;
	Place at = Place::Body;
	bool onBody = false, secondary = false, smoky = false, noSmoke = false, crown = false, dust = false;
};

struct Recipe {
	int32_t period = 1;               // steps; a pulsing recipe's
	bool given = false;               // the config has a row of this name, perhaps without parts
	std::vector<Part> parts;
};

struct Book {
	Recipe damage[FACTIONS][DAMAGE_STEPS];       // light, medium, heavy; each step adds to the ones above it
	Recipe burst[FACTIONS];
	Recipe structure[DAMAGE_STEPS];   // the buildings' own, each adding to the ones above it; all empty: the faction's
	Recipe wreckSmoke;                // a new unit wreck's; empty: the human light smoke
	Recipe dotTick, crashTrail, footDust, footRing, footSpray, footSilt, treeFire, treeSmoulder, pieceTrail, wreckTrail,
		contrail, exhaust, arriveSpark;
	Recipe ambient[AMBIENT_KINDS];    // by AmbientKind - 1
	Recipe power[FACTIONS][AMBIENT_TIERS], extract[FACTIONS][AMBIENT_TIERS];   // not given: ambient's
	std::vector<std::string> missing; // recipe names the config lacks or left without parts
};

const char* PoolName(Pool pool);                 // the name of unitfx.json's pools
const char* FactionName(int32_t faction);        // the faction part of a recipe name
Book MakeBook(const UnitFxConfig& c);            // after Core::Rate is set

} // namespace KT1::UnitFx

#endif

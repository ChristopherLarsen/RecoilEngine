/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: see AiConfigLua.h.

#include "AiConfigLua.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Data/LuaParams.h"
#include "Lua/LuaUtils.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1::AIRules {

namespace {
namespace CA = Core::AI;
using Data::Param;
using Data::ParamIs;
using Data::ParamNumber;

// a Lua table read with rawget; the value pushed by a step is popped when it ends
class Tab {
public:
	Tab(lua_State* l, int index) : L(l), at(index < 0 ? lua_gettop(l) + index + 1 : index), ok(lua_istable(l, index)) {}

	explicit operator bool() const { return ok; }
	float Num(const char* key, float fallback) const {
		Field(key);
		const float v = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : fallback;
		lua_pop(L, 1);
		return v;
	}
	float Num(int key, float fallback) const {
		Field(key);
		const float v = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : fallback;
		lua_pop(L, 1);
		return v;
	}
	std::string Str(const char* key) const {
		Field(key);
		const std::string v = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		return v;
	}
	std::string Str(int key) const {
		Field(key);
		const std::string v = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
		lua_pop(L, 1);
		return v;
	}
	bool Bool(const char* key) const {
		Field(key);
		const bool v = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return v;
	}
	template<class K, class F> void Sub(K key, F&& read) const {
		Field(key);
		if (lua_istable(L, -1)) read(Tab(L, -1));
		lua_pop(L, 1);
	}
	// every entry: (string key or "", number key or NONE, the value's stack index)
	template<class F> void Each(F&& read) const {
		if (!ok) return;
		lua_pushnil(L);
		while (lua_next(L, at) != 0) {
			const bool number = lua_type(L, -2) == LUA_TNUMBER;
			read(!number && lua_isstring(L, -2) ? std::string(lua_tostring(L, -2)) : std::string(), number ? lua_toint(L, -2) : CA::NONE, lua_gettop(L));
			lua_pop(L, 1);
		}
	}
	int Length() const { return ok ? static_cast<int>(lua_objlen(L, at)) : 0; }
	lua_State* State() const { return L; }

private:
	void Field(const char* key) const {
		if (!ok) {
			lua_pushnil(L);
			return;
		}
		lua_pushstring(L, key);
		lua_rawget(L, at);
	}
	void Field(int key) const {
		if (ok) lua_rawgeti(L, at, key);
		else lua_pushnil(L);
	}
	lua_State* L;
	int at;
	bool ok;
};

float NumberAt(lua_State* L, int index) { return static_cast<float>(lua_tonumber(L, index)); }

void ReadMix(const Tab& t, CA::Mix& out) {
	t.Each([&](const std::string& key, int, int v) { out[key] = NumberAt(t.State(), v); });
}

void ReadByTier(const Tab& t, const char* key, std::map<int, float>& out) {
	t.Sub(key, [&](const Tab& list) { list.Each([&](const std::string&, int tier, int v) { out[tier] = NumberAt(list.State(), v); }); });
}

void ReadGroup(const Tab& t, const char* key, std::set<std::string>& out) {
	t.Sub(key, [&](const Tab& set) {
		set.Each([&](const std::string& name, int, int v) {
			if (lua_toboolean(set.State(), v) != 0) out.insert(name);
		});
	});
}

void ReadLandJobs(const Tab& land, CA::JobValues& j) {
	land.Sub("t1", [&](const Tab& t) {
		j.land1 = {t.Num("assault", 0), t.Num("with_t2", 0), t.Num("with_t3", 0), t.Num("artillery", 0), t.Num("artillery_ratio", 0),
			t.Num("anti_air", 0), t.Num("anti_air_ratio", 0), t.Num("army_cap", 0)};
	});
	land.Sub("t2", [&](const Tab& t) {
		j.land2 = {t.Num("base", 0), t.Num("base_t3", 0), t.Num("artillery_ratio", 0), t.Num("shield_ratio", 0), t.Num("flak", 0),
			t.Num("flak_ratio", 0), t.Num("flak_air_over", 0), t.Num("army_cap", 0)};
	});
	land.Sub("t3", [&](const Tab& t) {
		j.land3 = {t.Num("base", 0), t.Num("artillery_ratio", 0), t.Num("surface_over", 0), t.Num("shield_ratio", 0)};
	});
}

void ReadAirJobs(const Tab& air, CA::JobValues& j) {
	j.air.t1 = air.Num("t1", 0);
	j.air.t2 = air.Num("t2", 0);
	j.air.t3 = air.Num("t3", 0);
	j.air.fighterFactories = air.Num("fighter_factories", 0);
	j.air.torpedoNavalOver = air.Num("torpedo_naval_over", 0);
	ReadByTier(air, "interceptor", j.air.interceptor);
	ReadByTier(air, "interceptor_cap", j.air.interceptorCap);
	air.Sub("enemy_air", [&](const Tab& list) {
		for (int i = 1; i <= list.Length(); ++i)
			list.Sub(i, [&](const Tab& e) { j.air.enemyAir.push_back({e.Num("over", 0), e.Num("cap", 0), e.Num("priority", 0)}); });
	});
	air.Sub("transport", [&](const Tab& t) { ReadByTier(t, "cap", j.air.transportCap); });
}

void ReadJobs(const Tab& v, CA::JobValues& j) {
	v.Sub("land", [&](const Tab& t) { ReadLandJobs(t, j); });
	v.Sub("air", [&](const Tab& t) { ReadAirJobs(t, j); });
	v.Sub("naval", [&](const Tab& t) {
		j.naval = {t.Num("first", 0), t.Num("first_subs", 0), t.Num("first_frigates", 0), t.Num("sub", 0), t.Num("sub_ratio", 0),
			t.Num("base_t1", 0), t.Num("t2", 0), t.Num("escort_cruisers_over", 0), t.Num("finder_second_over", 0), t.Num("support_max", 0),
			t.Num("t3", 0)};
	});
	v.Sub("mix", [&](const Tab& t) { j.t1FightersOnly = t.Bool("t1_fighters_only"); });
	v.Sub("response", [&](const Tab& t) {
		ReadByTier(t, "land", j.response.land);
		j.response.landFactories = t.Num("land_factories", 0);
		j.response.antiAir = t.Num("anti_air", 0);
		j.response.flakAirOver = t.Num("flak_air_over", 0);
	});
	v.Sub("economy", [&](const Tab& t) {
		t.Each([&](const std::string& key, int, int at) {
			const Tab g(t.State(), at);
			j.economy[key] = {g.Num(1, 0), g.Num(2, 0)};   // DESIGN: { mass, energy }
		});
	});
	v.Sub("groups", [&](const Tab& t) {
		ReadGroup(t, "level_low", j.low);
		ReadGroup(t, "level_standard", j.standard);
		ReadGroup(t, "styles", j.styles);
	});
}

void ReadWeighted(const Tab& list, std::vector<CA::Weighted>& out) {
	for (int i = 1; i <= list.Length(); ++i)
		list.Sub(i, [&](const Tab& e) { out.push_back({e.Str(1), e.Num(2, 0)}); });   // DESIGN: { code, weight }
}

void ReadNaval(const Tab& naval, const char* key, std::map<int, std::vector<CA::Weighted>>& out) {
	naval.Sub(key, [&](const Tab& tiers) {
		tiers.Each([&](const std::string&, int tier, int at) {
			Tab(tiers.State(), at).Sub("mix", [&](const Tab& list) { ReadWeighted(list, out[tier]); });
		});
	});
}

void ReadTemplate(const Tab& t, CA::Template& out) {
	t.Sub("economy", [&](const Tab& kinds) {
		kinds.Each([&](const std::string& kind, int, int at) {
			const Tab e(kinds.State(), at);
			if (!e) return;
			CA::Template::Economy& eco = out.economy[kind];
			if (const float n = e.Num("engineers", CA::NONE); n >= 0) eco.engineers = n;
			e.Sub("factories", [&](const Tab& f) {
				eco.hasFactories = true;
				eco.land = f.Num("land", 0);
				eco.air = f.Num("air", 0);
				eco.naval = f.Num("naval", 0);
			});
		});
	});
	t.Sub("army", [&](const Tab& kinds) {
		kinds.Each([&](const std::string& kind, int, int at) {
			const Tab tiers(kinds.State(), at);
			if (!tiers) return;
			auto& army = out.army[kind];
			tiers.Each([&](const std::string&, int tier, int list) { ReadWeighted(Tab(tiers.State(), list), army[tier]); });
		});
	});
	t.Sub("naval", [&](const Tab& naval) {
		out.hasNaval = true;
		ReadNaval(naval, "raid", out.raid);
		ReadNaval(naval, "escort", out.escort);
		naval.Sub("raid", [&](const Tab& raid) {
			raid.Sub(1, [&](const Tab& first) {
				if (const float n = first.Num("size", CA::NONE); n >= 0) out.raidSize = n;
			});
		});
	});
}

float Place(const UnitDef& ud, const char* key, int squares) { return ParamNumber(ud.customParams, key, static_cast<float>(squares * SQUARE_SIZE)); }

// tonumber(tier or eco_tier or techlevel) or 1
int TransportTier(const UnitDef& ud) {
	for (const char* key : {"tier", "eco_tier", "techlevel"})
		if (Param(ud.customParams, key) != nullptr) return static_cast<int>(ParamNumber(ud.customParams, key, 1));
	return 1;
}

void ReadDef(const UnitDef& ud, CA::Def& d) {
	const auto& cp = ud.customParams;
	const std::string* code = Param(cp, "eco_code");
	d.known = true;
	d.name = ud.name;
	d.hasCode = code != nullptr;
	d.code = code != nullptr ? *code : std::string();
	d.testOnly = ParamIs(cp, "test_only", "1");
	d.kind = d.testOnly ? CA::Kind::None : CA::KindOfCode(code, ParamIs(cp, "command_unit", "1"));
	d.tier = ParamNumber(cp, "tier", 1);
	d.size = std::max(Place(ud, "place_x", ud.xsize), Place(ud, "place_z", ud.zsize));
	d.place = Param(cp, "place_x") != nullptr;
	d.canMove = ud.canmove;
	d.canFly = ud.canfly;
	d.cantBeTransported = ud.cantBeTransported;
	d.metalCost = ud.cost.metal;
	d.buildTime = ud.buildTime;
	d.speed = ud.speed;
	d.makeMass = ParamNumber(cp, "eco_production_mass", 0) + ud.resourceMake.metal;
	d.makeEnergy = ParamNumber(cp, "eco_production_energy", 0) + ud.resourceMake.energy;
	d.transportTier = TransportTier(ud);
	if (!ud.canfly && ud.pathType != -1u) {
		if (const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud.pathType)) d.move = md->name;
	}
	const std::string* to = Param(cp, "eco_upgrade_to");
	if (to != nullptr && CA::IsFactory(d.kind)) {
		if (const UnitDef* t = unitDefHandler->GetUnitDefByName(*to)) d.upgradeTo = t->id;
	}
}

void ReadDefs(CA::Config& c) {
	const int n = unitDefHandler->NumUnitDefs();
	c.defs.assign(static_cast<size_t>(n) + 1, CA::Def{});
	c.byCode.clear();
	for (int id = 1; id <= n; ++id) {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud == nullptr) continue;
		CA::Def& d = c.defs[static_cast<size_t>(id)];
		ReadDef(*ud, d);
		if (d.hasCode && !d.testOnly) c.byCode.emplace(d.code, id);   // the lowest def id of a code
	}
}

void ReadClasses(const Tab& classes, CA::Config& c) {
	classes.Each([&](const std::string&, int id, int at) {
		if (id < 1 || static_cast<size_t>(id) >= c.defs.size()) return;
		const Tab t(classes.State(), at);
		CA::Def& d = c.defs[static_cast<size_t>(id)];
		d.classed = true;
		d.cls = t.Str("class");
		d.domain = t.Str("domain");
		d.clsTier = t.Num("tier", 0);
		const auto role = c.roles.find(d.cls);
		d.role = role != c.roles.end() && !(role->second == "builder" && d.domain == "air") ? role->second : std::string();
	});
}

void ReadOptions(const std::set<int>& restricted, CA::Config& c) {
	const auto& byName = unitDefHandler->GetUnitDefIDs();
	for (size_t id = 1; id < c.defs.size(); ++id) {
		CA::Def& d = c.defs[id];
		d.options.clear();
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
		if (ud == nullptr) continue;
		for (const auto& [i, name] : ud->buildOptions) {   // the engine's order, as UnitDefs[].buildOptions lists them
			const auto it = byName.find(name);
			if (it != byName.end() && restricted.count(it->second) == 0) d.options.push_back(it->second);
		}
	}
}

void ReadValues(const Tab& cfg, CA::Config& c) {
	c.values = {};
	c.baseMix.reset();
	cfg.Sub("values", [&](const Tab& t) {
		for (const char* name : CA::ValueNames()) *c.values.Find(name) = t.Num(name, 0);
		t.Sub("base_mix", [&](const Tab& mix) { ReadMix(mix, c.baseMix.emplace()); });
	});
	cfg.Sub("levels", [&](const Tab& levels) {
		levels.Each([&](const std::string& level, int, int at) {
			const Tab t(levels.State(), at);
			auto& list = c.levels[level];
			t.Each([&](const std::string& name, int, int v) {
				if (lua_isnumber(t.State(), v)) list.emplace_back(name, NumberAt(t.State(), v));
			});
			std::sort(list.begin(), list.end());
		});
	});
	cfg.Sub("settings", [&](const Tab& t) {
		t.Each([&](const std::string&, int team, int v) { c.settings[team] = lua_tostring(t.State(), v); });
	});
	cfg.Sub("cheats", [&](const Tab& t) {
		t.Each([&](const std::string&, int team, int v) {
			if (lua_toboolean(t.State(), v) != 0) c.cheats.insert(team);
		});
	});
}

void ReadRoles(const Tab& cfg, CA::Config& c) {
	cfg.Sub("roles", [&](const Tab& t) {
		t.Each([&](const std::string& cls, int, int v) { c.roles[cls] = lua_tostring(t.State(), v); });
	});
	cfg.Sub("army", [&](const Tab& t) {
		for (int i = 1; i <= t.Length(); ++i) c.army.push_back(t.Str(i));
	});
	cfg.Sub("base", [&](const Tab& t) { ReadMix(t, c.base); });
	cfg.Sub("counter", [&](const Tab& t) {
		t.Each([&](const std::string& kind, int, int at) { ReadMix(Tab(t.State(), at), c.counter[kind]); });
	});
}
} // namespace

void ReadConfig(lua_State* L, CA::Config& c) {
	c = {};
	const Tab cfg(L, 1);
	c.fps = static_cast<int>(cfg.Num("fps", GAME_SPEED));
	c.framesPerTick = std::max(1, static_cast<int>(cfg.Num("frames_per_tick", 1)));
	c.mapX = static_cast<float>(mapDims.mapx * SQUARE_SIZE);
	c.mapZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
	c.log = cfg.Bool("log");
	ReadValues(cfg, c);
	cfg.Sub("jobs", [&](const Tab& t) { ReadJobs(t, c.jobs); });
	ReadRoles(cfg, c);
	cfg.Sub("templates", [&](const Tab& t) {
		t.Each([&](const std::string& side, int, int at) { ReadTemplate(Tab(t.State(), at), c.templates[side]); });
	});
	ReadDefs(c);
	cfg.Sub("classes", [&](const Tab& t) { ReadClasses(t, c); });
	ReadOptions({}, c);
}

void ReadMatch(lua_State* L, int index, CA::Config& c) {
	const Tab cfg(L, index);
	c.points.clear();
	cfg.Sub("points", [&](const Tab& list) {
		for (int i = 1; i <= list.Length(); ++i) {
			list.Sub(i, [&](const Tab& p) {
				Core::Placement::Deposit d;
				d.x = p.Num(1, 0);
				d.z = p.Num(2, 0);   // DESIGN: the Lua's
				d.nx = static_cast<int>(p.Num(3, 0));   // DESIGN: { x, z, nx, nz }
				d.nz = static_cast<int>(p.Num(4, 0));   // DESIGN
				c.points.push_back(d);
			});
		}
	});
	c.pointCell = cfg.Num("cell", c.pointCell);
	c.strategicLaunch = static_cast<int>(cfg.Num("launch", 0));
	std::set<int> restricted;
	cfg.Sub("restricted", [&](const Tab& t) {
		t.Each([&](const std::string&, int id, int v) {
			if (lua_toboolean(t.State(), v) != 0) restricted.insert(id);
		});
	});
	ReadOptions(restricted, c);
}

} // namespace KT1::AIRules

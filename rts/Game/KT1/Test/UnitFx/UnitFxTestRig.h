/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx Core tests: a small config in the shape of game/data/kt1/unitfx.json with the looks of gfx_unit_fx.lua that
// the cases count, read through the data layer, and a scene to ask. The shipped file's values are compared with the Lua's
// by the game's case UFX-KT1-DATA (tools/test/cases/fx_unit_fx.lua).

#ifndef KT1_UNIT_FX_TEST_RIG_H
#define KT1_UNIT_FX_TEST_RIG_H

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"
#include "Game/KT1/Test/KT1Test.h"

namespace UnitFxTest {

using namespace KT1::UnitFx;
using KT1::Core::Fx::Faction;
namespace Fx = KT1::Core::Fx;

constexpr const char* CONFIG = R"({
"pools": [
 {"name": "smoke", "pool": {"max": 512, "look": "smoke"}},
 {"name": "spark", "pool": {"max": 512, "look": "spark"}},
 {"name": "glow", "pool": {"max": 512, "look": "glow"}},
 {"name": "sprite_fire", "pool": {"max": 512, "look": "glow", "texture": "f.png", "frames": 8}}],
"biome_dust": [{"biome": "meadow", "rgb": [0.52, 0.48, 0.36]}, {"biome": "tundra", "rgb": [0.86, 0.9, 0.95]}],
"craters": [
 {"blast_class": "tank_shell", "ignite_reach": 40},
 {"blast_class": "artillery", "size": 34, "life": 120, "ignite_reach": 90},
 {"blast_class": "building_death", "size": 56, "life": 180, "ignite_reach": 120}],
"recipes": [
 {"name": "damage.hum.1", "parts": [{"pool": "smoke", "role": "smoke", "every_s": 0.4, "size0": 5, "size1": 16, "life": 2.2, "rise": 22, "spread": 4, "drag": 0.4, "alpha": 0.28, "grey": 0.8}]},
 {"name": "damage.hum.2", "parts": [
  {"pool": "smoke", "role": "smoke", "every_s": 0.26666666666666666, "size0": 7, "size1": 24, "life": 2.8, "alpha": 0.38},
  {"pool": "glow", "role": "main", "sprite": "fire", "every_s": 0.06666666666666667, "size0": 6, "size1": 2, "life": 0.45, "alpha": 0.9},
  {"pool": "spark", "role": "spark", "every_s": 0.4, "size0": 1.6, "size1": 0.8, "life": 0.6, "gravity": -60, "secondary": true}]},
 {"name": "damage.arachnid.1", "parts": [{"pool": "smoke", "role": "ichor", "every_s": 0.3333333333333333, "size0": 2, "life": 0.9, "on_body": true}]},
 {"name": "damage.arachnid.2", "parts": [{"pool": "smoke", "role": "smoke", "every_s": 0.4, "size0": 6, "life": 2.4}]},
 {"name": "damage.gry.1", "parts": [{"pool": "glow", "role": "shock", "every_s": 0.6666666666666666, "size0": 3, "life": 0.6}]},
 {"name": "damage.gry.2", "parts": [{"pool": "glow", "role": "main", "every_s": 0.3333333333333333, "size0": 4, "life": 0.5}]},
 {"name": "damage.hadean.1", "parts": [{"pool": "glow", "role": "main", "every_s": 0.26666666666666666, "size0": 4, "life": 0.35}]},
 {"name": "damage.hadean.2", "parts": [{"pool": "glow", "role": "main", "every_s": 0.13333333333333333, "size0": 6, "life": 0.4}]},
 {"name": "hit_burst.hum", "parts": [{"pool": "spark", "role": "spark", "count": 6, "size0": 2, "life": 0.5}]},
 {"name": "hit_burst.arachnid", "parts": [{"pool": "smoke", "role": "ichor", "count": 4, "size0": 2.5, "life": 0.7}]},
 {"name": "hit_burst.gry", "parts": [{"pool": "glow", "role": "shock", "size0": 4, "life": 0.4}]},
 {"name": "hit_burst.hadean", "parts": [{"pool": "spark", "role": "core", "count": 6, "size0": 2.2, "life": 0.6}]},
 {"name": "dot_tick", "parts": [{"pool": "glow", "role": "main", "size0": 5, "life": 0.35},
  {"pool": "spark", "role": "spark", "count": 3, "size0": 1.4, "life": 0.5},
  {"pool": "smoke", "rgb": [0.18, 0.16, 0.15], "size0": 5, "life": 1.4}]},
 {"name": "crash_trail", "parts": [{"pool": "glow", "role": "main", "every_s": 0.06666666666666667, "size0": 9, "life": 0.45},
  {"pool": "smoke", "rgb": [0.1, 0.09, 0.09], "every_s": 0.06666666666666667, "size0": 7, "life": 2.2},
  {"pool": "spark", "role": "spark", "every_s": 0.2, "size0": 1.6, "life": 0.6, "secondary": true}]},
 {"name": "foot.dust", "parts": [{"pool": "smoke", "dust": true, "count": 2, "size0": 3, "size1": 9, "life": 0.9}]},
 {"name": "foot.ring", "parts": [{"pool": "smoke", "dust": true, "count": 4, "size0": 4, "size1": 12, "life": 1.1}]},
 {"name": "foot.spray", "parts": [{"pool": "spark", "rgb": [0.85, 0.92, 1], "count": 3, "size0": 1.4, "life": 0.5}]},
 {"name": "foot.silt", "parts": [{"pool": "smoke", "rgb": [0.5, 0.46, 0.38], "count": 2, "size0": 4, "life": 1.5}]},
 {"name": "tree_fire", "parts": [{"pool": "glow", "rgb": [1, 0.55, 0.15], "every_s": 0.06666666666666667, "size0": 6, "life": 0.5, "crown": true},
  {"pool": "smoke", "rgb": [0.2, 0.19, 0.18], "every_s": 0.2, "size0": 6, "life": 3, "crown": true}]},
 {"name": "tree_smoulder", "parts": [{"pool": "smoke", "rgb": [0.3, 0.29, 0.28], "every_s": 0.5, "size0": 3, "life": 2.5}]},
 {"name": "trail.piece", "parts": [{"pool": "smoke", "rgb": [0.16, 0.15, 0.14], "size0": 2.5, "life": 1.1}, {"pool": "spark", "role": "spark", "size0": 1.2, "life": 0.35}]},
 {"name": "trail.wreck", "parts": [{"pool": "smoke", "rgb": [0.3, 0.28, 0.26], "size0": 4, "life": 1.4}]},
 {"name": "trail.contrail", "parts": [{"pool": "smoke", "rgb": [0.92, 0.94, 0.96], "size0": 1.5, "life": 2.5}]},
 {"name": "trail.exhaust", "parts": [{"pool": "glow", "rgb": [1.0, 0.7, 0.35], "size0": 4, "life": 0.2}]},
 {"name": "teleport.arrive_spark", "parts": [{"pool": "spark", "size0": 2, "size1": 1, "life": 0.5, "spread": 120, "gravity": -200, "drag": 0.6}]},
 {"name": "ambient.power", "period_s": 1.3333333333333333, "parts": [
  {"pool": "glow", "role": "main", "size0": 14, "life": 1.1, "at": "top"},
  {"pool": "smoke", "rgb": [0.85, 0.86, 0.88], "count": 2, "size0": 8, "life": 2.6, "at": "top", "smoky": true},
  {"pool": "glow", "role": "main", "size0": 6, "life": 0.9, "rise": 40, "at": "base", "no_smoke": true}]},
 {"name": "ambient.extract", "period_s": 1.5, "parts": [{"pool": "smoke", "dust": true, "count": 3, "size0": 8, "life": 1.3, "at": "ground"},
  {"pool": "glow", "role": "core", "size0": 5, "life": 0.8, "at": "base"}]},
 {"name": "ambient.jammer", "period_s": 3, "parts": [{"pool": "glow", "role": "shock", "size0": 6, "life": 0.7, "at": "top"},
  {"pool": "glow", "role": "shock", "count": 16, "size0": 4, "life": 0.9, "ring": 60, "at": "base"}]},
 {"name": "ambient.stealth", "period_s": 1, "parts": [{"pool": "smoke", "sprite": "dust", "count": 10, "size0": 6, "life": 2.4, "ring": 160, "at": "base"}]}]
})";

constexpr const char* ROSTER = R"({"factions": [
 {"code": "hum", "main": [1, 0.6, 0.2], "core": [1, 0.945, 0.81], "spark": [1, 0.72, 0.32], "smoke": [0.36, 0.35, 0.34], "ichor": [1, 0.6, 0.2], "alt": [0.5, 0.83, 1], "energy_role": "alt"},
 {"code": "ara", "main": [0.62, 0.95, 0.2], "smoke": [0.3, 0.28, 0.14], "ichor": [0.5, 0.18, 0.1]},
 {"code": "gry", "main": [0.55, 0.5, 1], "shock": [0.55, 0.85, 1]},
 {"code": "had", "main": [1, 0.765, 0.478]}]})";

// a scene the logic asks about: units, a flat ground, and what is seen and admitted
struct Scene {
	std::map<int32_t, UnitNow> units;
	float groundY = 0.0f;
	bool sees = true, admits = true;
	int32_t asked = 0;
	std::vector<std::string> scars{"mainscar_1", "mainscar_2"};
};

struct Rig {
	UnitFxConfig config;
	KT1::FxDraw::RosterConfig roster;
	Book book;
	UnitFxState s;
	Counters counters;
	Scene scene;
	float scale = 1.0f;
	bool fullView = false;

	// after the case's rate is known; testCase fails when the config does not read
	Rig(KT1::Test::Case& testCase, int stepsPerSecond) {
		KT1::Core::Rate::SetStepsPerSecond(stepsPerSecond);
		const auto a = KT1::Data::ParseInto(CONFIG, KT1::Data::Strictness::Dev, config);
		const auto b = KT1::Data::ParseInto(ROSTER, KT1::Data::Strictness::Dev, roster);
		for (const auto& i : a.issues) testCase.Fail("config " + i.where + ": " + i.text);
		for (const auto& i : b.issues) testCase.Fail("roster " + i.where + ": " + i.text);
		book = MakeBook(config);
		for (const std::string& m : book.missing) testCase.Fail("missing recipe " + m);
		InitState(s, config, 256);
	}

	Frame At(int32_t step) const {
		Frame f{config, roster, {}, scale, fullView};
		f.time.step = step;
		f.time.simNow = f.time.now = TimeOfStep(step);
		return f;
	}

	Env Ask() {
		Env e;
		e.book = &book;
		e.counters = &counters;
		e.scars = scene.scars;
		e.allyTeam = 0;
		e.world.ctx = &scene;
		e.world.admit = [](void* c, Fx::Priority) { static_cast<Scene*>(c)->asked++; return static_cast<Scene*>(c)->admits; };
		e.world.unit = [](void* c, int32_t id, UnitNow& out) {
			const auto& units = static_cast<Scene*>(c)->units;
			const auto it = units.find(id);
			if (it == units.end()) return false;
			out = it->second;
			return true;
		};
		e.world.seen = [](void* c, const Vec3&) { return static_cast<Scene*>(c)->sees; };
		e.world.ground = [](void* c, float, float) { return static_cast<Scene*>(c)->groundY; };
		return e;
	}

	const KT1::FxDraw::ParticlePool& P(Pool pool) const { return s.pools[static_cast<int>(pool)]; }
	uint32_t Added(Pool pool) const { return P(pool).added; }
	uint32_t Total() const {
		uint32_t n = 0;
		for (const auto& p : s.pools) n += p.added;
		return n;
	}
};

inline bool Near(float a, float b, float within = 1e-3f) { return std::fabs(a - b) <= within; }
inline bool Coloured(const KT1::FxDraw::ParticleInstance& p, float r, float g, float b) {
	return Near(p.color[0], r) && Near(p.color[1], g) && Near(p.color[2], b);
}

// a unit of the damage poll with its sample and def kept alive
struct Seen {
	Fx::UnitFxSample sample;
	Fx::UnitDefFx def;
	SeenUnit view;
	Seen(int32_t id, float health, float dist = 100.0f, Faction faction = Faction::Human) {
		sample.health = health;
		sample.maxHealth = 100.0f;
		sample.build = 1.0f;
		sample.flags = Fx::UnitFlag::Active;
		def.faction = faction;
		def.radius = 18.0f;
		def.height = 20.0f;
		def.speed = 2.0f;
		view.unit = id;
		view.pos = {float(id) * 100.0f, 10.0f, 50.0f};
		view.dist = dist;
		view.visible = true;
	}
	const SeenUnit& Get() {
		view.sample = &sample;
		view.def = &def;
		return view;
	}
};

inline std::vector<SeenUnit> Views(std::vector<Seen>& units) {
	std::vector<SeenUnit> out;
	for (Seen& u : units) out.push_back(u.Get());
	return out;
}

inline UnitNow Now(const Seen& u) {
	UnitNow n;
	n.pos = u.view.pos;
	n.faction = u.def.faction;
	n.radius = u.def.radius;
	n.height = u.def.height;
	n.dist = u.view.dist;
	n.visible = u.view.visible;
	n.icon = u.view.icon;
	return n;
}

} // namespace UnitFxTest

#endif

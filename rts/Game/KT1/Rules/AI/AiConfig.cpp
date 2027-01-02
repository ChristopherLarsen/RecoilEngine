/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: see AiConfig.h.

#include "AiConfig.h"

#include <algorithm>
#include <cstdlib>

#include "Game/KT1/Core/AI/AiCodes.h"
#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/Rules/Common/MatchFacts.h"
#include "Game/KT1/Rules/MatchOptions/MatchOptionsApi.h"
#include "Game/KT1/Rules/Placement/PlacementApi.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Exceptions.h"

namespace KT1::AIRules {

namespace {
namespace CA = Core::AI;
namespace MF = MatchFacts;
using Data::Node;
using Kind = Data::Node::Kind;
using Data::Param;
using Data::ParamIs;
using Data::ParamNumber;

// a data table as the Lua that read it saw it: a list's keys are 1 to n, a key of digits alone is a number
class Tab {
public:
	explicit Tab(const Node* node) : n(node) {}

	explicit operator bool() const { return n != nullptr && (n->kind == Kind::Object || n->kind == Kind::List); }
	template<class K> float Num(K key, float fallback) const { return MF::Number(Field(key), fallback); }
	template<class K> std::string Str(K key) const { return Tab(Field(key)).Text(); }
	bool Bool(const char* key) const { return Tab(Field(key)).True(); }
	template<class K, class F> void Sub(K key, F&& read) const {
		if (const Tab t(Field(key)); t) read(t);
	}
	// every entry: (string key or "", number key or NONE, the value)
	template<class F> void Each(F&& read) const {
		if (!*this) return;
		for (size_t i = 0; i < n->items.size(); ++i) {
			const bool list = n->kind == Kind::List;
			const std::string key = list ? std::string() : n->keys[i];
			const bool number = list || (!key.empty() && std::all_of(key.begin(), key.end(), [](unsigned char c) { return c >= '0' && c <= '9'; }));
			read(number ? std::string() : key, list ? static_cast<int>(i) + 1 : number ? std::atoi(key.c_str()) : CA::NONE, Tab(&n->items[i]));
		}
	}
	int Length() const { return n != nullptr && n->kind == Kind::List ? static_cast<int>(n->items.size()) : 0; }
	// itself as a value
	bool IsNumber() const { return n != nullptr && n->kind == Kind::Number; }
	float Number() const { return MF::Number(n, 0); }
	std::string Text() const { return n != nullptr && n->kind == Kind::String ? n->text : std::string(); }
	bool True() const { return n != nullptr && n->kind != Kind::Null && (n->kind != Kind::Bool || n->boolean); }
	const Node* Field(const char* key) const { return n != nullptr && n->kind == Kind::Object ? n->Find(key) : nullptr; }
	const Node* Field(int key) const {
		if (n == nullptr) return nullptr;
		if (n->kind == Kind::List) return key >= 1 && key <= static_cast<int>(n->items.size()) ? &n->items[static_cast<size_t>(key) - 1] : nullptr;
		return Field(std::to_string(key).c_str());
	}

private:
	const Node* n;
};

void ReadMix(const Tab& t, CA::Mix& out) {
	t.Each([&](const std::string& key, int, const Tab& v) { out[key] = v.Number(); });
}

void ReadByTier(const Tab& t, const char* key, std::map<int, float>& out) {
	t.Sub(key, [&](const Tab& list) { list.Each([&](const std::string&, int tier, const Tab& v) { out[tier] = v.Number(); }); });
}

void ReadGroup(const Tab& t, const char* key, std::set<std::string>& out) {
	t.Sub(key, [&](const Tab& set) {
		set.Each([&](const std::string& name, int, const Tab& v) {
			if (v.True()) out.insert(name);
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
		t.Each([&](const std::string& key, int, const Tab& g) {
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
		tiers.Each([&](const std::string&, int tier, const Tab& at) {
			at.Sub("mix", [&](const Tab& list) { ReadWeighted(list, out[tier]); });
		});
	});
}

void ReadTemplate(const Tab& t, CA::Template& out) {
	t.Sub("economy", [&](const Tab& kinds) {
		kinds.Each([&](const std::string& kind, int, const Tab& e) {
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
		kinds.Each([&](const std::string& kind, int, const Tab& tiers) {
			if (!tiers) return;
			auto& army = out.army[kind];
			tiers.Each([&](const std::string&, int tier, const Tab& list) { ReadWeighted(list, army[tier]); });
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
	d.ident = ud.ident;
	const std::string* kind = Param(cp, "ai_kind");
	if (d.testOnly) d.kind = CA::Kind::None;
	else if (ParamIs(cp, "command_unit", "1")) d.kind = CA::Kind::Cu;
	else if (kind != nullptr) d.kind = CA::KindNamed(*kind);
	else d.kind = code != nullptr ? CA::Kind::Other : CA::Kind::None;   // a unit of a check
	if (d.kind == CA::Kind::Count) throw content_error("unit " + ud.name + " has an unknown ai_kind: " + *kind);
	d.tier = ParamNumber(cp, "tier", 1);
	const std::string* mode = Param(cp, "ai_start_mode");
	const std::string* surface = Param(cp, "ai_surface_to_attack");
	d.fields = CA::UnitFields::Read(mode ? mode->c_str() : "", surface ? surface->c_str() : "",
		ParamNumber(cp, "ai_attack_angle", 0), ParamIs(cp, "supcom_submarine", "1"));
	d.fields.divesInFleet = CA::UnitFields::DivesInFleet(ud.ident, ParamIs(cp, "supcom_submarine", "1"));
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
	d.armed = ud.HasWeapons();
	if (d.Generates()) d.kind = CA::Kind::Other;   // it parks: neither one of the base's generators nor of the army
	d.transportTier = TransportTier(ud);
	if (!ud.canfly && ud.pathType != -1u) {
		if (const MoveDef* md = moveDefHandler.GetMoveDefByPathType(ud.pathType)) d.move = md->name;
	}
	const std::string* to = Param(cp, "eco_upgrade_to");
	if (to != nullptr && (CA::IsFactory(d.kind) || d.kind == CA::Kind::Mex)) {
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

// gamedata/ai_classes: the roster's table, or the design table by domain and role
void ReadClasses(CA::Config& c) {
	const auto roster = MF::Design() ? std::nullopt : MF::Table("gamedata/ai_classes_roster");
	const auto design = roster ? std::nullopt : MF::Table("design/ai/classes");
	if (!roster && !design) throw content_error("the AI has no unit classes: data/tables/design/ai/classes.json is missing");
	const Tab t(roster ? &*roster : &*design);
	for (CA::Def& d : c.defs) {
		if (!d.known || !d.hasCode) continue;
		Tab e(nullptr);
		float tier = 0;
		if (roster) {
			const std::string alias = Tab(t.Field("alias")).Str(d.code.c_str());
			e = Tab(Tab(t.Field("unit")).Field((alias.empty() ? d.code : alias).c_str()));
			if (!e) continue;
			d.cls = e.Str("class");
			d.domain = e.Str("domain");
			tier = e.Num("tier", 0);
		} else {
			constexpr int DOMAIN_AT = 1, CLASS_AT = 2, TIER_AT = 3;   // DESIGN: the table's places
			e = Tab(Tab(t.Field("exceptions")).Field(d.code.c_str()));
			if (e) tier = e.Num(TIER_AT, 0);
			else if (d.ident.Listed()) {
				e = Tab(Tab(t.Field("kinds")).Field(Core::Ident::RoleText(d.ident).c_str()));
				tier = static_cast<float>(d.ident.tier);
			}
			if (!e) continue;
			d.domain = e.Str(DOMAIN_AT);
			d.cls = e.Str(CLASS_AT);
		}
		d.classed = true;
		d.clsTier = tier;
		const auto role = c.roles.find(d.cls);
		d.role = role != c.roles.end() && !(role->second == "builder" && d.domain == "air") ? role->second : std::string();
	}
}

void ReadOptions(const std::set<int>& restricted, CA::Config& c) {
	const auto& byName = unitDefHandler->GetUnitDefIDs();
	for (size_t id = 1; id < c.defs.size(); ++id) {
		CA::Def& d = c.defs[id];
		d.options.clear();
		if (restricted.contains(d.upgradeTo)) d.upgradeTo = CA::NONE;
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
		if (ud == nullptr) continue;
		for (const auto& [i, name] : ud->buildOptions) {   // the engine's order, as UnitDefs[].buildOptions lists them
			const auto it = byName.find(name);
			if (it != byName.end() && restricted.count(it->second) == 0) d.options.push_back(it->second);
		}
		d.mobileFactory = !d.testOnly && !d.options.empty() && d.canMove && !ud->IsFactoryUnit()
			&& (ParamIs(ud->customParams, "spc_unit_builder", "1") || ParamIs(ud->customParams, "spc_unit_builder", "true"));
	}
	CA::MarkGiantFactories(c);
}

void SetValues(const Tab& t, CA::Config& c, bool all) {
	for (const char* name : CA::ValueNames()) {
		const Node* v = t.Field(name);
		if (v != nullptr || all) *c.values.Find(name) = MF::Number(v, 0);
	}
	t.Sub("base_mix", [&](const Tab& mix) { ReadMix(mix, c.baseMix.emplace()); });
}

void ReadValues(CA::Config& c) {
	const auto file = MF::Table("gamedata/ai_values");
	if (!file) throw content_error("the AI has no values: data/tables/sets/<set>/gamedata/ai_values.json is missing");
	const Tab root(&*file), values(root.Field("ai"));
	const Tab fixture(Tab(Tab(root.Field("fixtures")).Field(MF::Option("ai_fixture").c_str())).Field("ai"));
	c.values = {};
	c.baseMix.reset();
	SetValues(values, c, true);
	SetValues(fixture, c, false);
	if (const auto v = MF::ToNumber(MF::Option("ai_reinforce"))) c.values.reinforce_min = *v;   // reinforcements of a wave at the enemy, for tests
	for (const auto& [key, text] : CA::OptionPairs(MF::Option("ai_values"), '=', CA::NUMBER_TEXT)) {   // tests only
		float* v = values.Field(key.c_str()) != nullptr || fixture.Field(key.c_str()) != nullptr ? c.values.Find(key) : nullptr;
		if (v != nullptr) *v = MF::ToNumber(text).value_or(0);
	}
	if (const auto v = MF::ToNumber(MF::Option("ai_path_queries"))) c.values.path_queries = *v;
	const Tab levels(root.Field("levels"));
	levels.Each([&](const std::string& level, int, const Tab& t) {
		auto& list = c.levels[level];
		t.Each([&](const std::string& name, int, const Tab& v) {
			if (v.IsNumber()) list.emplace_back(name, v.Number());
		});
		std::sort(list.begin(), list.end());
	});
	// AI-009 (Q66): one setting per army, "<team>:<setting>,..."; unknown or missing: level_standard
	for (const auto& [team, name] : CA::OptionPairs(MF::Option("ai_levels"), ':', CA::WORD_TEXT)) {
		if (c.levels.contains(name) || name == "level_adaptive" || name == "level_random") c.settings[std::atoi(team.c_str())] = name;
		else c.settings.erase(std::atoi(team.c_str()));
	}
	for (const int t : CA::OptionNumbers(MF::Option("ai_cheat_teams"))) c.cheats.insert(t);
	c.lobby = CA::ReadLobby([](const char* k) {   // 15-038: the lobby passes these on as opt_<key>
		const std::string v = MF::Option(k);
		return v.empty() ? MF::Option(std::string("opt_") + k) : v;
	});
	c.values.cheat_income = c.lobby.cheatMult;   // PARITY:CheatMult a cheating army's production multiplier is the lobby's
}

// the design values; outside data=design the development roster's sections in their place
void ReadAllJobs(CA::Config& c) {
	const auto own = MF::Table("gamedata/ai_jobs");
	if (!own) throw content_error("the AI has no production jobs: data/tables/gamedata/ai_jobs.json is missing");
	const auto roster = MF::Design() ? std::nullopt : MF::Table("gamedata/ai_jobs_roster");
	Node merged;
	merged.kind = Kind::Object;
	const auto Add = [&merged](const Node& from, const Node* over) {
		for (size_t i = 0; i < from.items.size(); ++i) {
			const Node* better = over != nullptr ? over->Find(from.keys[i]) : nullptr;
			merged.keys.push_back(from.keys[i]);
			merged.items.push_back(better != nullptr ? *better : from.items[i]);
		}
	};
	Add(*own, roster ? &*roster : nullptr);
	ReadJobs(Tab(&merged), c.jobs);
}

// Q150: build orders and army templates of the design layer; any other data has none (docs/design/AI-TEMPLATES.md)
void ReadTemplates(CA::Config& c) {
	static constexpr std::pair<const char*, const char*> SIDES[] = {{"Human", "a"}, {"Arachnid", "x"}, {"The Grey", "y"}, {"Hadean", "z"}};   // DESIGN: design/factions.lua, the active ones
	if (!MF::Design() || !MF::Table("design/ai/common")) return;
	for (const auto& [side, folder] : SIDES) {
		const auto t = MF::Table(std::string("design/ai/") + folder);
		if (!t) throw content_error(std::string("data/tables/design/ai/") + folder + ".json is missing");
		ReadTemplate(Tab(&*t), c.templates[CA::SideKey(side)]);
	}
}
} // namespace

void ReadConfig(const ConfigData& data, CA::Config& c) {
	c = {};
	data.Apply(c);
	c.fps = GAME_SPEED;
	c.framesPerTick = MF::FramesPerTick();
	c.mapX = static_cast<float>(mapDims.mapx * SQUARE_SIZE);
	c.mapZ = static_cast<float>(mapDims.mapy * SQUARE_SIZE);
	c.log = MF::Option("ai_log") == "1";
	ReadValues(c);
	ReadAllJobs(c);
	ReadTemplates(c);
	ReadDefs(c);
	ReadClasses(c);
	ReadOptions({}, c);
}

void ReadMatch(CA::Config& c) {
	constexpr int STRATEGIC_LAUNCH = 39511;   // DESIGN: the silo's order (SPC-002)
	Placement::GetPoints(c.points, c.pointCell);
	c.strategicLaunch = STRATEGIC_LAUNCH;
	ReadOptions(MatchOptionsApi::Restricted(), c);
}

} // namespace KT1::AIRules

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Plants (version 1). The contact search of the two plant gadgets: which moving ground unit touches which knockable
// plant (feature def customParams prop_class knockable_single or knockable_cluster). The gadgets keep what a contact does.
//
// Replaces:   the per-unit search of LuaRules/Gadgets/mov_trees.lua (MV-5: a tree knocked over) and LuaRules/Gadgets/map_plants.lua
//             (MAP-002 v5: a plant falls, a cluster breaks); both stay and pull Events() when this is on
// Switch:     mod option kt1_plants (default off)
// Config:     gamedata/kt1/plants.lua or, with kt1_jsonconfig, data/kt1/plants.json (PlantsConfig.h)
//               trees_every       frames between the checks of one unit (units spread by id)       (DESIGN 3)
//               trees_reach       share of the footprint half-width at which a tree is reached     (DESIGN 0.6)
//               trees_min_speed   speed (elmos per frame) above which a unit knocks trees          (DESIGN 0.01)
//               plants_every      frames between the checks of one unit                            (DESIGN 3)
//               plants_margin     elmos added to the footprint half-width for contact              (PLACEHOLDER 4)
//               plants_min_speed  horizontal speed above which a unit touches plants               (DESIGN 0.05)
// Unit data:  none: footprint, speed and kind from the unit def, as in the Lua
// Timer:      KT1::Plants
// Lua:        Spring.KT1.Plants.Events(kind) -> { unitID, featureID, ... }  the contacts of one probe since its last pull (kind 1:
//                                         the tree probe, mov_trees; 2: the plant probe, map_plants), then cleared (synced only)
//             Spring.KT1.Plants.Config() -> the numbers in use
// Rule, each frame f, over unit ids in ascending order:
//   trees:  a unit whose def is not a flyer and has speed > 0, id % trees_every == f % trees_every, speed above trees_min_speed,
//           finished (build progress 1), at or above the ground - 1: each knockable feature within max(xsize, zsize) * 4 * trees_reach
//   plants: a unit whose def can move, is not a flyer and not a building, id % plants_every == f % plants_every, horizontal speed at
//           least plants_min_speed: each knockable feature within max(xsize, zsize) * 4 + plants_margin
//   The features of one unit in ascending feature id (the Lua took the quad field order).
//   Units in ascending id (the Lua walked its own list, in swap-remove order): two units reaching one tree in the same check
//   frame: the lower id knocks it over.
// Determinism: ids ascending, features sorted by id, float maths on synced state in one fixed order; no thread, clock or hash order.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/Plants/PlantsState.h: the two probes' unpulled contacts. Rebuilt, not
//             saved: the config, the per-def tables (Start, from the feature and unit defs), the scratch lists (each frame).
// Doc:        game-build docs/engine/rules/plants.md

#include <algorithm>
#include <memory>
#include <vector>

#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Data/Check.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Plants/PlantsState.h"
#include "Game/KT1/Core/PlantFall/PlantFallState.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/PlantFall/ClusterStems.h"
#include "Game/KT1/Rules/Plants/PlantsApi.h"
#include "Game/KT1/Rules/Plants/PlantsConfig.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Game/KT1/KT1Config.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {
namespace {

class Plants : public Rule {
public:
	// saves its state in a saved game (LUA-FREE H06)
	Plants() : Rule({"Plants", 1, true, "LuaRules/Gadgets/mov_trees.lua, map_plants.lua (contact search)", false, false, false,
		Core::Registry::Persist::Saved}) {}

	uint32_t SaveVersion() const override { return Core::Plants::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version == Core::Plants::SAVE_VERSION && state.Load(in, unitHandler.MaxUnits(), MAX_FEATURES);
	}

	void LoadConfig(const LuaTable& t) override {
		treesEvery = KT1::ConfigFrames(t, "trees_every_s", "trees_every", 3);   // DESIGN: the default of the old key, frames at 30 Hz, which KT1::ConfigFrames converts
		treesReach = t.GetFloat("trees_reach", 0.6f);
		treesMin = KT1::ConfigPerFrame30(t, "trees_min_speed", 0.01f);   // DESIGN: fallback in elmos per frame at 30 Hz (KT1::ConfigPerFrame30 converts)
		plantsEvery = KT1::ConfigFrames(t, "plants_every_s", "plants_every", 3);   // DESIGN: the default of the old key, frames at 30 Hz, which KT1::ConfigFrames converts
		plantsMargin = t.GetFloat("plants_margin", 4.0f);
		plantsMin = KT1::ConfigPerFrame30(t, "plants_min_speed", 0.05f);   // DESIGN: fallback in elmos per frame at 30 Hz (KT1::ConfigPerFrame30 converts)
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("trees_every", treesEvery);
		v.Add("trees_reach", treesReach);
		v.Add("trees_min_speed", treesMin);
		v.Add("plants_every", plantsEvery);
		v.Add("plants_margin", plantsMargin);
		v.Add("plants_min_speed", plantsMin);
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		const Data::Report report = Data::ParseInto(text, strictness, cfg);
		const float sps = static_cast<float>(Core::Rate::StepsPerSecond());
		treesEvery = Core::Rate::Every(cfg.treesEveryS);
		treesReach = cfg.treesReach;
		treesMin = cfg.treesMinSpeedPerS / sps;
		plantsEvery = Core::Rate::Every(cfg.plantsEveryS);
		plantsMargin = cfg.plantsMargin;
		plantsMin = cfg.plantsMinSpeedPerS / sps;
		return report;
	}

	void Start() override {
		const int nf = (int)featureDefHandler->NumFeatureDefs();
		knock.assign(nf + 1, 0);
		for (int d = 1; d <= nf; ++d) {
			const FeatureDef* fd = featureDefHandler->GetFeatureDefByID(d);
			if (fd == nullptr) continue;
			const auto it = fd->customParams.find("prop_class");
			if (it != fd->customParams.end() && it->second == "knockable_single") knock[d] = SINGLE;
			if (it != fd->customParams.end() && it->second == "knockable_cluster") knock[d] = CLUSTER;
		}
		const int n = unitDefHandler->NumUnitDefs();
		treeR.assign(n + 1, -1.0f);
		plantR.assign(n + 1, -1.0f);
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			if (ud == nullptr) continue;
			const float half = float(std::max(ud->xsize, ud->zsize)) * 4.0f;   // DESIGN: footprints count 8-elmo map squares; half a square, in elmos
			if (!ud->canfly && ud->speed > 0.0f) treeR[d] = half * treesReach;
			if (ud->canmove && !ud->canfly && !ud->IsBuildingUnit()) plantR[d] = half + plantsMargin;
		}
	}

	void GameFrame(int frame) override {
		const int ts = frame % treesEvery, ps = frame % plantsEvery;
		// this frame's slot of the live probed units, in ascending id (the active list is in synced order, not id order)
		ids.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			const int d = u->unitDef->id, id = u->id;
			if (d < 0 || d >= (int)treeR.size() || (treeR[d] < 0.0f && plantR[d] < 0.0f)) continue;
			if (id % treesEvery == ts || id % plantsEvery == ps) ids.push_back(id);
		}
		std::sort(ids.begin(), ids.end());
		for (const int id : ids) {
			const bool tSlot = id % treesEvery == ts, pSlot = id % plantsEvery == ps;
			const CUnit* u = unitHandler.GetUnit(id);
			const int d = u->unitDef->id;
			if (tSlot && treeR[d] >= 0.0f && u->speed.w > treesMin && u->buildProgress >= 1.0f
				&& u->pos.y >= CGround::GetHeightReal(u->pos.x, u->pos.z, true) - 1.0f)
				Probe(u, treeR[d], 1);
			if (pSlot && plantR[d] >= 0.0f && u->speed.x * u->speed.x + u->speed.z * u->speed.z >= plantsMin * plantsMin)
				Probe(u, plantR[d], 2);   // DESIGN: event kind code (1 tree, 2 plant)
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Events", LEvents);
		LuaPushRawNamedCFunc(L, "Config", LConfig);
	}

private:
	// a cluster is as wide as its trees stand: its end is touched too, not only its middle
	static bool StemTouched(const CFeature& cluster, const CUnit& u, float r) {
		std::vector<Core::PlantFall::Stem> stems;
		for (const ClusterStems::Child& c : ClusterStems::Of(cluster)) stems.push_back({c.pos.x, c.pos.z});
		return Core::PlantFall::AnyStemWithin(stems, u.pos.x, u.pos.z, r);
	}
	void Probe(const CUnit* u, float r, int kind) {
		QuadFieldQuery q;
		q.threadOwner = 0;
		quadField.GetFeaturesExact(q, float3(u->pos.x, 0.0f, u->pos.z), r, false);
		hits.clear();
		for (const CFeature* f : *q.features) {
			const int fd = f->def->id;
			if (fd > 0 && fd < (int)knock.size() && knock[fd] &&
				(Core::PlantFall::StemWithin(f->pos.x - u->pos.x, f->pos.z - u->pos.z, r) || (knock[fd] == CLUSTER && StemTouched(*f, *u, r))))
				hits.push_back(f->id);
		}
		std::sort(hits.begin(), hits.end());
		for (int fid : hits)
			if (!state.Push(kind, u->id, fid)) return;   // the queue is full: the rest wait for the unit's next check
	}

public:
	static std::vector<int32_t> TakeTrees() {
		std::vector<int32_t> out;
		if (Plants* r = Self(); r != nullptr && r->Enabled()) out.swap(r->state.events[0]);
		return out;
	}
	static std::vector<int32_t> TakePlants() {
		std::vector<int32_t> out;
		if (Plants* r = Self(); r != nullptr && r->Enabled()) out.swap(r->state.events[1]);
		return out;
	}
	static bool Runs() { const Plants* r = Self(); return r != nullptr && r->SwitchMode() == Mode::On; }

private:
	static Plants* Self() { return static_cast<Plants*>(Registry::Get().Find("Plants")); }

	static int LEvents(lua_State* L) {
		Plants* r = Self();
		const int kind = luaL_checkint(L, 1);
		if (r == nullptr || !r->Enabled() || !CLuaHandle::GetHandleSynced(L) || kind < 1 || kind > 2) return 0;   // DESIGN: event kind codes 1 tree, 2 plant
		std::vector<int32_t>& ev = r->state.events[kind - 1];
		lua_createtable(L, (int)ev.size(), 0);
		for (size_t i = 0; i < ev.size(); ++i) { lua_pushnumber(L, ev[i]); lua_rawseti(L, -2, (int)i + 1); }
		ev.clear();
		return 1;
	}
	static int LConfig(lua_State* L) {
		const Plants* r = Self();
		if (r == nullptr) return 0;
		lua_newtable(L);
		LuaPushNamedNumber(L, "trees_every", r->treesEvery);
		LuaPushNamedNumber(L, "trees_reach", r->treesReach);
		LuaPushNamedNumber(L, "trees_min_speed", r->treesMin);
		LuaPushNamedNumber(L, "plants_every", r->plantsEvery);
		LuaPushNamedNumber(L, "plants_margin", r->plantsMargin);
		LuaPushNamedNumber(L, "plants_min_speed", r->plantsMin);
		return 1;
	}

	PlantsConfig cfg;
	int treesEvery = 3, plantsEvery = 3;   // DESIGN: fallbacks of gamedata/kt1/plants.lua, frame counts (SIM-10HZ stage 0)
	float treesReach = 0.6f, treesMin = 0.01f, plantsMargin = 4.0f, plantsMin = 0.05f;   // DESIGN: fallbacks of gamedata/kt1/plants.lua, except plantsMargin: PLACEHOLDER there (MAP-002 v5)
	enum Knock : char { NONE = 0, SINGLE = 1, CLUSTER = 2 };   // DESIGN: codes
	std::vector<char> knock;              // a Knock per feature def id
	std::vector<float> treeR, plantR;     // per unit def id: probe radius, -1 = not probed
	std::vector<int> hits, ids;           // scratch (not state: cleared before each use)
	Core::Plants::State state;            // per probe: (unit, feature) pairs since the last pull (saved)
};

} // namespace

bool PlantsApi::Active() { return Plants::Runs(); }
std::vector<int32_t> PlantsApi::TakeTrees() { return Plants::TakeTrees(); }
std::vector<int32_t> PlantsApi::TakePlants() { return Plants::TakePlants(); }

KT1_REGISTER_SYSTEM(Plants, 500, Plants)

} // namespace KT1

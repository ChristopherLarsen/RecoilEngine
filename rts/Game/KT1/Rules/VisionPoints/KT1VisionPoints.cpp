/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: VisionPoints (version 1). Port leaves 12-060 (death vision) and 12-061 (vision markers); the point that remote
// viewing (12-049..051) places.
//
// A point is a marker unit (def spc_vision_point: no model, cloaked, radar and sonar stealth, neutral, blocks and stops
// nothing) of the army's team, with sight (and optionally omni) of the point's radius, removed at its end.
// Unit data:  customParams kt1_visionpoints_death_r (map units) and kt1_visionpoints_death_s (seconds; 0 or none: forever)
// Switch:     mod option kt1_visionpoints (default on; nothing happens until a def or a call asks for a point)
// Config:     data/kt1/visionpoints.json: elmos_per_mu
// Lua (synced): Spring.KT1.VisionPoints.Add(team, x, z, radius, seconds [, omni]) -> point id (the marker's unit id) or nil
//               Spring.KT1.VisionPoints.Move(id, x, z)   Spring.KT1.VisionPoints.Remove(id)
// A death point is made at the next step (a unit is not created inside a death call-in).
// Determinism: points in id order; synced reads only.
// Saved game: Persist::Saved, Core/VisionPoints/VisionPoints.h (the markers are units, saved by the engine).
// ORDER: 4004, before IntelCoverage (4005).

#include <vector>

#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {
namespace {

namespace VP = Core::VisionPoints;
namespace IC = Core::IntelCoverage;
constexpr const char* NAME = "VisionPoints";
constexpr const char* MARKER = "spc_vision_point";

class VisionPoints : public Rule {
public:
	VisionPoints() : Rule({NAME, 1, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		const int n = unitDefHandler->NumUnitDefs();
		deathR.assign(n + 1, 0);
		deathS.assign(n + 1, 0);
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			deathR[d] = DefNum(ud, "visionpoints", "death_r", 0);
			deathS[d] = DefNum(ud, "visionpoints", "death_s", 0);
		}
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) {
			const int d = u->unitDef->id;
			if (d < (int)deathR.size() && deathR[d] > 0) deaths.push_back({u->team, u->pos.x, u->pos.z, deathR[d], deathS[d]});
		});
	}

	void GameFrame(int f) override {
		for (const Pending& p : deaths) Add(p.team, p.x, p.z, p.r, p.s, false, f);
		deaths.clear();
		for (const int32_t id : state.Expire(f)) Drop(id);
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Add", LAdd);
		LuaPushRawNamedCFunc(L, "Move", LMove);
		LuaPushRawNamedCFunc(L, "Remove", LRemove);
	}

	uint32_t SaveVersion() const override { return VP::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override { return version == VP::SAVE_VERSION && state.Load(in); }

	// a point for team at x, z; its marker's id, else -1
	int32_t Add(int32_t team, float x, float z, float r, float seconds, bool omni, int f) {
		const UnitDef* def = unitDefHandler->GetUnitDefByName(MARKER);
		if (def == nullptr || r <= 0) return -1;
		CUnit* m = Doors::Create(def, x, 0, z, 0, team);
		if (m == nullptr) return -1;
		m->engineDrawMask = 0;                                           // KT1 lint: allow direct-write never drawn. Draw state
		m->noMinimap = true;                                             // KT1 lint: allow direct-write not on the minimap. Draw state
		m->SetNeutral(true);                                             // KT1 lint: allow direct-write nothing targets it
		m->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);   // KT1 lint: allow direct-write blocks nothing
		m->UnBlock();                                                    // KT1 lint: allow direct-write blocks nothing
		m->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);   // KT1 lint: allow direct-write stops no shot
		m->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);   // KT1 lint: allow direct-write never picked
		Doors::Param(*m, "int_cloak", 1.0f, Doors::ALLIED);
		m->realLosRadius = static_cast<int>(r * config.elmos_per_mu);
		m->realAirLosRadius = m->realLosRadius;
		m->ChangeLos(m->realLosRadius, m->realAirLosRadius);
		if (IntelCoverage* cov = IntelCoverage::Find()) {
			cov->SetRadius(m->id, IC::VISION, r);
			if (omni) cov->SetRadius(m->id, IC::OMNI, r);
		}
		state.Add(m->id, f, seconds, GAME_SPEED);
		return m->id;
	}

private:
	struct Pending { int32_t team; float x, z, r, s; };

	static void Drop(int32_t id) {
		if (CUnit* m = Doors::Unit(id)) Doors::Kill(*m, false, true);   // reclaimed: no wreck, no death effects
	}

	static VisionPoints* SyncedSelf(lua_State* L) {
		VisionPoints* r = static_cast<VisionPoints*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static int LAdd(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = r->Add(luaL_checkint(L, 1), luaL_checkfloat(L, 2), luaL_checkfloat(L, 3), luaL_checkfloat(L, 4),
			luaL_optfloat(L, 5, 0), luaL_optboolean(L, 6, false), gs->frameNum);
		if (id < 0) return 0;
		lua_pushnumber(L, id);
		return 1;
	}
	static int LMove(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = luaL_checkint(L, 1);
		CUnit* m = r->state.points.count(id) ? Doors::Unit(id) : nullptr;
		if (m != nullptr) Doors::Place(*m, luaL_checkfloat(L, 2), luaL_checkfloat(L, 3));
		return 0;
	}
	static int LRemove(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = luaL_checkint(L, 1);
		if (r->state.Remove(id)) Drop(id);
		return 0;
	}

	VP::Config config;
	VP::State state;
	std::vector<float> deathR, deathS;   // per def id
	std::vector<Pending> deaths;         // made at the next step (not saved: a save falls between steps)
};

} // namespace

KT1_REGISTER_SYSTEM(VisionPoints, 4004, VisionPoints)

} // namespace KT1

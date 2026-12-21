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
// Remote viewing (12-049..051): a def with kt1_visionpoints_rv_r gets the map-target order CMD_REMOTE_VIEW. Given while idle and
//   ready it asks the charge (kt1_visionpoints_rv_charge energy, once); granted in full it holds a point of rv_r at the target,
//   paying kt1_visionpoints_rv_upkeep energy per second. The toggle off or upkeep not met in full removes it and the viewer
//   waits kt1_visionpoints_rv_cooldown seconds. The order given while up moves the point.
// A death point is made at the next step (a unit is not created inside a death call-in).
// Determinism: points in id order; synced reads only.
// Saved game: Persist::Saved, Core/VisionPoints/VisionPoints.h (the markers are units, saved by the engine).
// ORDER: 4004, before IntelCoverage (4005).

#include <vector>

#include "Game/KT1/Core/VisionPoints/VisionPoints.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/CommandHooks.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Economy/EconomySystem.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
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
constexpr int32_t CMD_REMOTE_VIEW = 39570;   // DESIGN: our own order id
constexpr int FALLBACK_ORDER = 4004;         // DESIGN: the rule's own place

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
		rv.assign(n + 1, {});
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			deathR[d] = DefNum(ud, "visionpoints", "death_r", 0);
			deathS[d] = DefNum(ud, "visionpoints", "death_s", 0);
			rv[d] = {DefNum(ud, "visionpoints", "rv_r", 0), DefNum(ud, "visionpoints", "rv_charge", 0),
				DefNum(ud, "visionpoints", "rv_upkeep", 0), DefNum(ud, "visionpoints", "rv_cooldown", 0)};
			anyViewer = anyViewer || rv[d].r > 0;
		}
		CommandHooks::AddFallback(NAME, FALLBACK_ORDER, [this](const CUnit* u, const Command& c, Faked) { return Order(u, c); });
		// A transfer can happen between the order and its payment. Cancel the old
		// owner's request even if the structure is switched on again immediately.
		SimHooks::AddUnitGiven(NAME, 0, [this](const CUnit* u, int oldTeam, int newTeam) {
			const auto it = state.viewers.find(u->id);
			if (oldTeam != newTeam && it != state.viewers.end() && it->second.phase == VP::Phase::Charging)
				it->second.phase = VP::Phase::Idle;
		});
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) {
			if (u->unitDef->name == MARKER) {
				state.Destroyed(u->id);
				return;
			}
			const int d = u->unitDef->id;
			if (d < (int)deathR.size() && deathR[d] > 0) deaths.push_back({u->team, u->pos.x, u->pos.z, deathR[d], deathS[d]});
		});
	}

	void GameFrame(int f) override {
		for (const Pending& p : deaths) Add(p.team, p.x, p.z, p.r, p.s, false, f);
		deaths.clear();
		for (const int32_t id : state.Expire(f)) Drop(id);
		if (anyViewer) {
			// VisionPoints starts at 4004, before the economy exists (4620).
			// Register on the first frame, before exposing any viewer commands.
			if (consumer == 0 && Economy::Active()) consumer = Economy::AddConsumer(NAME, this, &VisionPoints::Granted);
			Viewers(f);
		}
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "Add", LAdd);
		LuaPushRawNamedCFunc(L, "Move", LMove);
		LuaPushRawNamedCFunc(L, "Remove", LRemove);
	}

	uint32_t SaveVersion() const override { return VP::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != VP::SAVE_VERSION || !state.Load(in)) return false;
		for (const int32_t id : state.Markers())   // DS-000206: the units are loaded by now, their draw state is not saved
			if (CUnit* m = Marker(id)) Hide(*m);
		return true;
	}

	// a point for team at x, z; its marker's id, else -1
	int32_t Add(int32_t team, float x, float z, float r, float seconds, bool omni, int f) {
		const UnitDef* def = unitDefHandler->GetUnitDefByName(MARKER);
		if (def == nullptr || r <= 0) return -1;
		CUnit* m = Doors::Create(def, x, 0, z, 0, team);
		if (m == nullptr) return -1;
		Hide(*m);
		m->SetNeutral(true);                                             // KT1 lint: allow direct-write nothing targets it
		m->ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);   // KT1 lint: allow direct-write blocks nothing
		m->UnBlock();                                                    // KT1 lint: allow direct-write blocks nothing
		m->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_PROJECTILES, false);   // KT1 lint: allow direct-write stops no shot
		m->UpdateCollidableStateBit(CSolidObject::CSTATE_BIT_QUADMAPRAYS, false);   // KT1 lint: allow direct-write never picked
		Doors::Param(*m, "int_vision_live", r * config.elmos_per_mu, Doors::ALLIED);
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
	struct Rv { float r = 0, charge = 0, upkeep = 0, cooldown = 0; };

	const Rv& RvOf(const CUnit& u) const { return rv[u.unitDef->id]; }

	// new viewers get the order; gone ones lose their point; each one up pays its upkeep or stops
	void Viewers(int f) {
		for (const CUnit* cu : unitHandler.GetActiveUnits()) {
			if (cu->beingBuilt || RvOf(*cu).r <= 0 || state.viewers.count(cu->id) != 0) continue;
			CUnit& u = *unitHandler.GetUnit(cu->id);
			SCommandDescription c;
			c.id = CMD_REMOTE_VIEW;
			c.type = CMDTYPE_ICON_MAP;
			c.name = "Remote view";
			c.action = "remoteview";
			c.tooltip = "See a point of the map while energy lasts";
			Doors::InsertDesc(u, c);
			state.viewers[u.id] = {};
		}
		const SimContext ctx = Doors::Now();
		for (auto it = state.viewers.begin(); it != state.viewers.end();) {
			VP::Viewer& v = it->second;
			const CUnit* u = Doors::Living(it->first);
			if (u == nullptr) {
				if (v.phase == VP::Phase::Up && state.Remove(v.point)) Drop(v.point);
				it = state.viewers.erase(it);
				continue;
			}
			if (v.phase == VP::Phase::Up) {
				if (!LivePoint(*u, v)) Stop(it->first, v, f);
				else if (consumer != 0) Economy::Request(ctx, u->team, {0, RvOf(*u).upkeep / GAME_SPEED}, consumer, -1, static_cast<uint32_t>(it->first) * 2 + 1);
			}
			++it;
		}
	}

	bool LivePoint(const CUnit& u, const VP::Viewer& v) const {
		const CUnit* m = state.points.contains(v.point) ? Marker(v.point) : nullptr;
		return u.activated && m != nullptr && m->team == u.team;
	}

	void Stop(int32_t id, VP::Viewer& v, int f) {
		if (v.phase == VP::Phase::Up && state.Remove(v.point)) Drop(v.point);
		const CUnit* u = Doors::Unit(id);
		v.phase = VP::Phase::Idle;
		v.point = -1;
		v.readyAt = f + static_cast<int32_t>((u != nullptr ? RvOf(*u).cooldown : 0) * GAME_SPEED);
	}

	Fallback Order(const CUnit* u, const Command& c) {
		if (c.GetID() != CMD_REMOTE_VIEW) return Fallback::Pass;
		const auto it = state.viewers.find(u->id);
		if (it == state.viewers.end() || c.GetNumParams() < 3) return Fallback::Done;
		if (!float3(c.GetParam(0), 0, c.GetParam(2)).IsInBounds()) return Fallback::Done;
		VP::Viewer& v = it->second;
		v.x = c.GetParam(0);
		v.z = c.GetParam(2);
		const int f = gs->frameNum;
		if (v.phase == VP::Phase::Up) {
			if (LivePoint(*u, v)) Doors::Place(*Marker(v.point), v.x, v.z);
		} else if (v.phase == VP::Phase::Idle && f >= v.readyAt && u->activated) {
			v.phase = VP::Phase::Charging;
			if (consumer != 0) Economy::Request(Doors::Now(), u->team, {0, RvOf(*u).charge}, consumer, -1, static_cast<uint32_t>(u->id) * 2);
			else Up(u->id, v, f);
		}
		return Fallback::Done;
	}

	void Up(int32_t id, VP::Viewer& v, int f) {
		const CUnit* u = Doors::Living(id);
		if (u == nullptr || !u->activated) { v.phase = VP::Phase::Idle; return; }
		v.point = Add(u->team, v.x, v.z, RvOf(*u).r, 0, false, f);
		v.phase = v.point >= 0 ? VP::Phase::Up : VP::Phase::Idle;
	}

	static void Granted(void* self, const SimContext&, int, uint32_t tag, float share) {
		VisionPoints* r = static_cast<VisionPoints*>(self);
		const int32_t id = static_cast<int32_t>(tag / 2);
		const auto it = r->state.viewers.find(id);
		// Only accept a complete charge for an active point. Rejecting the
		// grant returns the exact amount drawn by this settlement.
		if (it != r->state.viewers.end()) {
			VP::Viewer& v = it->second;
			if (tag % 2 == 0 && v.phase == VP::Phase::Charging) {
				if (share >= 1.0f) r->Up(id, v, gs->frameNum);
				else v.phase = VP::Phase::Idle;
				if (v.phase == VP::Phase::Up) return;
			} else if (tag % 2 == 1 && v.phase == VP::Phase::Up) {
				const CUnit* u = Doors::Living(id);
				if (share >= 1.0f && u != nullptr && r->LivePoint(*u, v)) return;
				r->Stop(id, v, gs->frameNum);
			}
		}
		Economy::Running()->Done(false);
	}

	static void Hide(CUnit& m) {
		m.engineDrawMask = 0;   // KT1 lint: allow direct-write never drawn. Draw state
		m.noMinimap = true;     // KT1 lint: allow direct-write not on the minimap. Draw state
	}

	static CUnit* Marker(int32_t id) {
		CUnit* m = id >= 0 ? Doors::Living(id) : nullptr;
		return m != nullptr && m->unitDef->name == MARKER ? m : nullptr;
	}

	static void Drop(int32_t id) {
		if (CUnit* m = Marker(id)) Doors::Kill(*m, false, true);   // reclaimed: no wreck, no death effects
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
		CUnit* m = r->state.points.count(id) ? Marker(id) : nullptr;
		if (m != nullptr) Doors::Place(*m, luaL_checkfloat(L, 2), luaL_checkfloat(L, 3));
		return 0;
	}
	static int LRemove(lua_State* L) {
		VisionPoints* r = SyncedSelf(L);
		if (r == nullptr) return 0;
		const int32_t id = luaL_checkint(L, 1);
		if (r->state.Destroyed(id)) Drop(id);
		return 0;
	}

	VP::Config config;
	VP::State state;
	std::vector<float> deathR, deathS;   // per def id
	std::vector<Pending> deaths;         // made at the next step (not saved: a save falls between steps)
	std::vector<Rv> rv;                  // per def id: remote viewing
	bool anyViewer = false;
	Economy::ConsumerId consumer = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(VisionPoints, 4004, VisionPoints)

} // namespace KT1

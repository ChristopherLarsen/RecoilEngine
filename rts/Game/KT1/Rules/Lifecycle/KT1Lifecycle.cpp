/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Lifecycle (version 1). Small things that happen over a unit's life.
//
// Switch:     mod option kt1_lifecycle = 1 (default) / 0 / check
// Config:     data/kt1/lifecycle.json (LifecycleConfig.h)
// Events:     UnitCreated, UnitFinished
// Hooks:      UnitDestroyed (who was repairing it, asked while the orders still stand)
// Allow:      AllowCommand: an activating unit takes no order from a player
// State:      rebuild orders due next step; the step each activating unit is released (both saved)
// Rule:       02-069 a new weapon structure is built facing the greatest threat it knows of in reach, else the map
//             centre, in quarter turns (the owner 2027-01-01: square to the grid; the original turns guns freely); long
//             artillery faces the centre; an oblong one only turns half round.
//             02-070 builders repairing a finished structure when it dies are told to build it again on the same spot.
//             02-098 a ground unit on a listed terrain type gains or loses health; 05-036 reads the terrain type's
//             Core row first (a fraction of max health), with the name list as the fallback.
//             02-120 a listed structure on land or the seabed leans with its site from creation.
//             02-099 a unit counts its kills (rules param kills).
//             02-116 a listed unit cannot be selected or ordered for some seconds after it is finished.
// Determinism: units in active-list or id order; std::map by id.
// Doc:        game-build docs/engine/rules/lifecycle.md

#include "Game/KT1/Core/Ident/UnitIdent.h"
#include "Game/KT1/Data/Check.h"
#include "LifecycleConfig.h"
#include "Game/KT1/Core/Lifecycle/BuildWatch.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaRules.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Lifecycle/Lifecycle.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Game/KT1/Rules/Intel/IntelMemoryApi.h"
#include "Game/KT1/Rules/Wrecks/WrecksApi.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Lua/LuaRulesParams.h"
#include "Map/Ground.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "System/SpringMath.h"

#include <algorithm>
#include <map>
#include <span>
#include <vector>

namespace KT1 {
namespace {

using Core::SimHost::Event;
using Core::SimHost::EventType;
using Core::SimHost::MaskOf;
using Core::SimHost::Phase;
namespace LC = Core::Lifecycle;

constexpr const char* NAME = "Lifecycle";
constexpr int QUARTER_TURN = 16384;   // DESIGN: engine heading units
constexpr int HALF_TURN = 32768;      // DESIGN: engine heading units
constexpr float MIDDLE = 0.5f;        // DESIGN: halfway across the map
constexpr uint32_t SAVE_VERSION = 2;   // DESIGN: bump when the saved fields change

std::string CodeOf(const UnitDef& def) {
	const auto it = def.customParams.find("eco_code");
	return it != def.customParams.end() ? it->second : def.name;
}

// PARITY: StructureUnit.lua:196: an anti-air gun looks for everything of the air, air factories too; the others for the rest.
bool OfInterest(const UnitDef& def, bool air) {
	return air ? def.canfly || DefParams::Num(def, "kt1_air_place").value_or(0.0f) > 0.0f : !def.canfly;
}

class Lifecycle : public Rule {
public:
	Lifecycle() : Rule({NAME, 1, true, "", true, true, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("aim_min_radius", config.aim_min_radius);
		v.Add("aim_range_factor", config.aim_range_factor);
		v.Add("terrain_period_s", config.terrain_period_s);
	}

	void Start() override {
		kinds.assign(unitDefHandler->NumUnitDefs() + 1, {});
		for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {
			if (def.id <= 0) continue;
			const std::string code = CodeOf(def);
			const auto in = [&def, &code](const std::vector<std::string>& list) { return Core::Ident::Listed(list, def.ident, code); };
			kinds[def.id] = {in(config.aim_kinds), in(config.air_kinds), in(config.centre_kinds), in(config.slope_kinds), LC::ValueOf(code, config.activation)};
		}
		watches.clear();
		rebuilds.clear();
		locked.clear();
		terrainEvery = config.terrain_period_s > 0 ? Core::Rate::Every(config.terrain_period_s) : 0;
		Phases::Add(NAME, Phase::FrameStart, 0, MaskOf(EventType::UnitCreated) | MaskOf(EventType::UnitFinished), [this](const SimContext& c) { Step(c); });
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit* by, int) {
			Count(u, by);
			if (u != nullptr) {
				locked.erase(u->id);
				for (auto& [_, w] : watches) w.Gone(u->id);
			}
			if (config.rebuild) Died(u);
		});
		if (!config.activation.empty()) {
			AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const Command&, int, bool fromSynced, bool, Faked) {
				return fromSynced || locked.count(u->id) == 0;
			});
		}
	}

	uint32_t MinLoadVersion() const override { return 1; }
	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		out.U32(static_cast<uint32_t>(rebuilds.size()));
		for (const Rebuild& r : rebuilds) {
			out.I32(r.builder);
			out.I32(r.def);
			out.F32(r.pos.x);
			out.F32(r.pos.y);
			out.F32(r.pos.z);
			out.I32(r.facing);
			out.I32(r.guard);
			out.I32(r.source);
		}
		out.U32(static_cast<uint32_t>(locked.size()));
		for (const auto& [unit, until] : locked) {
			out.I32(unit);
			out.I32(until);
		}
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version < MinLoadVersion() || version > SAVE_VERSION) return false;
		watches.clear();
		rebuilds.clear();
		locked.clear();
		for (uint32_t n = in.U32(); n > 0 && in.Ok(); --n) {
			Rebuild r;
			r.builder = in.I32();
			r.def = in.I32();
			r.pos.x = in.F32();
			r.pos.y = in.F32();
			r.pos.z = in.F32();
			r.facing = in.I32();
			if (version >= 2) {
				r.guard = in.I32();
				r.source = in.I32();
			}
			rebuilds.push_back(r);
		}
		for (uint32_t n = in.U32(); n > 0 && in.Ok(); --n) {
			const int unit = in.I32();
			locked[unit] = in.I32();
		}
		if (!in.Ok()) return false;
		LC::Relock(locked, [](int id) { return unitHandler.GetUnit(id); });
		return true;
	}

	// 02-084. Synced scenarios subscribe for the lifetime of their LuaRules VM.
	// OnUnitBuiltPercentage(team, defID or -1, healthFraction, callback) -> token
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "OnUnitBuiltPercentage", RegisterWatch);
		LuaPushRawNamedCFunc(L, "CancelBuiltPercentage", CancelWatch);
	}

private:
	static constexpr const char* WATCHES = "KT1.Lifecycle.buildCallbacks";
	std::map<int, LC::BuildWatch> watches;
	int nextToken = 0;

	static Lifecycle* WatchOwner(lua_State* L) {
		if (!luaRules || CLuaHandle::GetHandle(L) != &luaRules->syncedLuaHandle) return nullptr;
		auto* r = static_cast<Lifecycle*>(Registry::Get().Find(NAME));
		return r && r->Enabled() ? r : nullptr;
	}

	static int RegisterWatch(lua_State* L) {
		auto* r = WatchOwner(L);
		if (!r) return 0;
		const int team = luaL_checkint(L, 1);
		const int def = luaL_checkint(L, 2);
		const float fraction = luaL_checknumber(L, 3);
		luaL_argcheck(L, teamHandler.IsValidTeam(team), 1, "invalid team");
		luaL_argcheck(L, def == -1 || unitDefHandler->IsValidUnitDefID(def), 2, "invalid definition");
		luaL_argcheck(L, fraction >= 0 && fraction <= 1, 3, "expected fraction in [0,1]");
		luaL_checktype(L, 4, LUA_TFUNCTION);
		lua_getfield(L, LUA_REGISTRYINDEX, WATCHES);
		if (!lua_istable(L, -1)) {
			r->watches.clear();
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, LUA_REGISTRYINDEX, WATCHES);
		}
		const int token = ++r->nextToken;
		r->watches.emplace(token, LC::BuildWatch{team, def, fraction, {}});
		lua_pushvalue(L, 4);
		lua_rawseti(L, -2, token);
		lua_pushinteger(L, token);
		return 1;
	}

	static int CancelWatch(lua_State* L) {
		auto* r = WatchOwner(L);
		if (!r) return 0;
		const int token = luaL_checkint(L, 1);
		lua_getfield(L, LUA_REGISTRYINDEX, WATCHES);
		const bool removed = lua_istable(L, -1) && r->watches.erase(token);
		if (removed) {
			lua_pushnil(L);
			lua_rawseti(L, -2, token);
		}
		lua_pushboolean(L, removed);
		return 1;
	}

	void NotifyBuilds(int frame) {
		const int period = Core::Rate::Every(1.0f);
		std::vector<std::pair<int, int>> ready;
		for (auto& [token, watch] : watches) {
			const int unit = watch.Ready(frame, period, [](int id, int team) {
				const auto* u = unitHandler.GetUnit(id);
				return u && !u->isDead && u->team == team && u->maxHealth > 0 ? u->health / u->maxHealth : -1.0f;
			});
			if (unit >= 0) ready.emplace_back(token, unit);
		}
		if (ready.empty()) return;
		lua_State* L = luaRules ? luaRules->syncedLuaHandle.GetLuaState() : nullptr;
		if (!L) { watches.clear(); return; }
		const int top = lua_gettop(L);
		lua_getfield(L, LUA_REGISTRYINDEX, WATCHES);
		if (!lua_istable(L, -1)) { watches.clear(); lua_settop(L, top); return; }
		// Consume before invoking. A handler may cancel a later entry or register another.
		for (const auto& [token, unit] : ready) {
			if (!watches.erase(token)) continue;
			lua_rawgeti(L, -1, token);
			lua_pushnil(L);
			lua_rawseti(L, -3, token);
			lua_pushinteger(L, unit);
			if (lua_pcall(L, 1, 0, 0) != 0) {
				const char* error = lua_tostring(L, -1);
				LOG_L(L_ERROR, "[KT1] OnUnitBuiltPercentage(%d): %s", unit, error ? error : "callback failed");
				lua_pop(L, 1);
			}
		}
		lua_settop(L, top);
	}

	struct Rebuild {
		int builder;
		int def;
		float3 pos;
		int facing;
		int source = -1;  // the KT1 wreck belongs to this destroyed structure
		int guard = -1;   // port 02-070 #4: >= 0: an assister that cannot build it guards this rebuilder instead
	};

	void Step(const SimContext& c) {
		std::vector<Rebuild> waiting;
		for (const Rebuild& r : rebuilds) {
			const CUnit* builder = unitHandler.GetUnit(r.builder);
			if (!builder || builder->isDead) continue;
			float3 pos = r.pos;
			if (r.source >= 0) {
				// PARITY:02-070 a delayed wreck may still be cancelled, capped or fail placement.
				int feature = -1;
				const auto made = Wrecks::MadeOf(c, r.source, feature);
				if (made == Wrecks::Made::Unknown && Wrecks::PendingFor(r.source)) {
					waiting.push_back(r);
					continue;
				}
				if (made != Wrecks::Made::Placed) continue;
				const CFeature* wreck = featureHandler.GetFeature(feature);
				if (!wreck) continue;
				pos = wreck->pos;
			}
			if (r.guard >= 0) {
				Command g(CMD_INSERT, ALT_KEY);   // at the front
				g.PushParam(0);
				g.PushParam(CMD_GUARD);
				g.PushParam(0);
				g.PushParam(r.guard);
				c.Order(r.builder, g);
				continue;
			}
			Command cmd(CMD_INSERT, ALT_KEY);   // at the front
			cmd.PushParam(0);
			cmd.PushParam(-r.def);
			cmd.PushParam(0);
			cmd.PushPos(pos);
			cmd.PushParam(r.facing);
			c.Order(r.builder, cmd);
		}
		rebuilds.swap(waiting);
		c.events.ForEachRaised([this, &c](const Event& e) {
			CUnit* u = unitHandler.GetUnit(e.id);
			if (u == nullptr || u->isDead) return;
			if (e.type == EventType::UnitCreated && e.flags && u->unitDef->id == e.def && u->team == e.team) {
				for (auto& [_, w] : watches) w.Created(e.id, e.team, e.def, c.frame);
			}
			if (e.type == EventType::UnitCreated) Face(c, *u);   // PARITY: StructureUnit.lua:139-142 once, as building starts; it never turns later
			Tilt(c, *u);
			if (e.type != EventType::UnitFinished) return;
			Lock(c, *u);
		});
		Release(c);
		if (terrainEvery > 0 && c.frame % terrainEvery == 0) Terrain(c);
		if (!watches.empty()) c.Write([this, &c]() { NotifyBuilds(c.frame); });
	}

	void Face(const SimContext& c, CUnit& u) {
		const UnitDef& def = *u.unitDef;
		if (!def.IsImmobileUnit()) return;
		const DefKind& kind = kinds[def.id];
		const bool centre = kind.centre;
		if (!centre && !kind.aims) return;

		float3 at(mapDims.mapx * SQUARE_SIZE * MIDDLE, u.pos.y, mapDims.mapy * SQUARE_SIZE * MIDDLE);
		if (!centre) {
			const bool air = kind.air;
			const float radius = std::max(config.aim_min_radius, u.maxRange * config.aim_range_factor);
			LC::FacePick pick;
			const auto consider = [&](const float3& p, const UnitDef& known, LC::Knowledge knowledge) {
				if (p.SqDistance2D(u.pos) > radius * radius) return;
				if (pick.Take(LC::ThreatOf(knowledge, DefParams::Num(known, "kt1_surface_threat")))) at = p;
			};
			// A remembered building stays where it was seen, even if it has since
			// disappeared in fog. Never consult its live owner, position or health.
			if (const auto* memory = IntelMemoryApi::Records(u.allyteam); memory) {
				for (const auto& [_, record] : *memory) {
					if (!record.snapshot || !teamHandler.IsValidTeam(record.team) ||
						record.team == teamHandler.GaiaTeamID() || teamHandler.AlliedTeams(u.team, record.team)) continue;
					const UnitDef* known = unitDefHandler->GetUnitDefByID(record.def);
					if (known && known->IsImmobileUnit() && OfInterest(*known, air))
						consider(float3(record.x, u.pos.y, record.z), *known, LC::Knowledge::Identified);
				}
			}
			for (const CUnit* e : unitHandler.GetActiveUnits()) {
				if (e->isDead || !OfInterest(*e->unitDef, air) || teamHandler.Ally(u.allyteam, e->allyteam)) continue;
				if (e->team == teamHandler.GaiaTeamID()) continue;
				const auto seen = e->losStatus[u.allyteam];
				const auto knowledge = LC::KnownToOwner(seen & LOS_INLOS, seen & LOS_INRADAR, seen & LOS_PREVLOS, seen & LOS_CONTRADAR);
				if (knowledge == LC::Knowledge::Hidden) continue;
				consider(e->pos + e->GetErrorVector(u.allyteam), *e->unitDef, knowledge);
			}
		}
		const int step = def.xsize != def.zsize ? HALF_TURN : QUARTER_TURN;   // the owner 2027-01-01: every building stands square to the grid
		const short heading = LC::SnapHeading(u.heading, GetHeadingFromVector(at.x - u.pos.x, at.z - u.pos.z), step);
		c.Write([&u, heading]() { u.SetHeading(heading, !u.upright, false, 0.0f); });   // KT1 lint: allow direct-write inside c.Write
	}

	// 02-120: apply the footprint slope after facing, including during
	// construction. A submerged extractor rests on the seabed. The event comes after creation, so a levelled skirt is
	// already in the heights it reads.
	void Tilt(const SimContext& c, CUnit& u) {
		if (!u.unitDef->IsImmobileUnit()) return;
		if (u.unitDef->customParams.contains("drop_clips")) return;   // the commander's dropship flies: its own rule leans it
		const auto horizontal = u.unitDef->customParams.find("horizontal_skirt");   // PARITY:FLATTEN-3, set by eco_unitdef.lua
		const bool level = horizontal != u.unitDef->customParams.end() && (horizontal->second == "1" || horizontal->second == "true");
		if (!LC::TiltsToSlope(u.unitDef->levelGround, level, kinds[u.unitDef->id].slope)) return;
		const std::string_view layer = SupComLayer::StaticName(u);
		if (layer != "land" && layer != "seabed") return;
		const auto angles = LC::SiteSlope(u.xsize, u.zsize, SQUARE_SIZE,
			[&u](float dx, float dz) { return CGround::GetHeightReal(u.pos.x + dx, u.pos.z + dz, true); },
			[](float dy, float run) { return math::atan2(dy, run); });
		const float cr = math::cos(angles.roll);
		const float3 normal(-math::sin(angles.roll), cr * math::cos(angles.pitch), cr * math::sin(angles.pitch));
		c.Write([&u, normal]() {
			u.upright = false;                      // KT1 lint: allow direct-write inside c.Write
			u.UpdateDirVectors(normal);
			u.UpdateMidAndAimPos();
			u.CondUpdatePrevTransform();
		});
	}

	// 02-099: each unit keeps its own kill count
	void Count(const CUnit* dead, const CUnit* by) {
		if (dead == nullptr || dead->beingBuilt) return;
		CUnit* u = nullptr;
		if (by != nullptr) {
			u = unitHandler.GetUnit(by->id);
		} else {
			// Impact cleanup has no attacker. Use the same lethal hit as team statistics.
			Core::Damage::CrashKill k;
			if (!Damage::CrashKillOf(dead->id, k)) return;
			u = unitHandler.GetUnit(k.attacker);
			if (u == nullptr || !LC::SameCrashAttacker(u->team, u->creationFrame, k.team, k.step)) return;
		}
		if (u == nullptr || teamHandler.Ally(u->allyteam, dead->allyteam)) return;
		LuaRulesParams::Param& p = u->modParams["kills"];
		p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_INLOS;
		const float* had = std::get_if<float>(&p.value);
		p.value.emplace<float>((had != nullptr ? *had : 0.0f) + 1.0f);
	}

	void Died(const CUnit* dead) {
		if (dead == nullptr || dead->beingBuilt || !dead->unitDef->IsImmobileUnit()) return;
		// KT1 suppresses native corpses. In that mode only the Wrecks result decides eligibility.
		const int source = Wrecks::Active() ? dead->id : -1;
		if (source < 0 && !Core::Lifecycle::LeavesWreck(!dead->unitDef->wreckName.empty(), dead->health, dead->maxHealth, config.rebuild_overkill)) return;
		std::vector<int> assisters;
		const size_t first = rebuilds.size();
		for (const CUnit* b : unitHandler.GetActiveUnits()) {
			if (b == dead || b->isDead || !b->unitDef->builder || !teamHandler.Ally(b->allyteam, dead->allyteam)) continue;
			const auto& queue = b->commandAI->commandQue;
			if (queue.empty()) continue;
			const Command& cmd = queue.front();
			if (cmd.GetID() != CMD_REPAIR || cmd.GetNumParams() < 1 || static_cast<int>(cmd.GetParam(0)) != dead->id) continue;
			const CBuilder* bd = dynamic_cast<const CBuilder*>(b);
			if (bd == nullptr || bd->curBuild != dead) continue;   // only a builder actually repairing it, not one walking to it
			// An explicit repair can have a later queued guard. Only ignore a guard's own assist.
			if (cmd.IsInternalOrder() && queue.size() > 1 && queue[1].GetID() == CMD_GUARD &&
				!b->unitDef->ident.Deputy()) continue;
			const auto& options = b->unitDef->buildOptions;
			const bool can = std::any_of(options.begin(), options.end(), [dead](const auto& o) { return o.second == dead->unitDef->name; });
			if (can) rebuilds.push_back({b->id, dead->unitDef->id, dead->pos, dead->buildFacing, source});
			else assisters.push_back(b->id);
		}
		if (rebuilds.size() == first) return;   // no rebuilder: nobody stays
		for (const int a : assisters) rebuilds.push_back({a, dead->unitDef->id, dead->pos, dead->buildFacing, source, rebuilds[first].builder});
	}

	void Lock(const SimContext& c, CUnit& u) {
		if (config.activation.empty()) return;
		const float seconds = kinds[u.unitDef->id].activation;
		if (seconds <= 0.0f) return;
		if (!c.Write([&u]() { u.noSelect = true; })) return;   // KT1 lint: allow direct-write inside c.Write
		locked[u.id] = c.frame + Core::Rate::Every(seconds);
	}

	void Release(const SimContext& c) {
		for (auto it = locked.begin(); it != locked.end();) {
			CUnit* u = unitHandler.GetUnit(it->first);
			if (u != nullptr && !u->isDead && c.frame < it->second) {
				++it;
				continue;
			}
			if (u != nullptr) c.Write([u]() { u->noSelect = false; });   // KT1 lint: allow direct-write inside c.Write
			it = locked.erase(it);
		}
	}

	void Terrain(const SimContext& c) {
		// Per-second effects must use the elapsed ticks after rounding the configured period.
		const float seconds = Core::Rate::Seconds(terrainEvery);
		const uint8_t* types = readMap->GetTypeMapSynced();
		const std::span<const uint8_t> grid(types, static_cast<size_t>(mapDims.hmapx) * static_cast<size_t>(mapDims.hmapy));
		const Core::TerrainTypes::Table& table = Core::TerrainTypes::SharedTable();
		for (CUnit* u : unitHandler.GetActiveUnits()) {
			if (u->isDead || u->beingBuilt || !u->IsOnGround()) continue;
			const uint8_t code = Core::TerrainTypes::FootprintType(grid, mapDims.hmapx, mapDims.hmapy,
				u->pos.x, u->pos.z, u->xsize, u->zsize, SQUARE_SIZE);
			float amount = Core::TerrainTypes::HealthDelta(Core::TerrainTypes::RowAt(table, code), u->maxHealth, seconds);
			if (amount == 0.0f) {   // the Core row says nothing: the name list is the fallback (health per second)
				amount = LC::ValueOf(mapInfo->terrainTypes[code].name, config.terrain_health) * seconds;
			}
			if (amount == 0.0f) continue;
			c.Write([u, amount]() {
				if (amount < 0.0f && gs->noDamage) return;
				u->health = Core::TerrainTypes::HealthAfter(u->health, u->maxHealth, amount);   // KT1 lint: allow direct-write inside c.Write
				if (u->health <= 0.0f) u->KillUnit(nullptr, false, false, -CSolidObject::DAMAGE_EXTSOURCE_WATER);   // KT1 lint: allow direct-write inside c.Write
			});
		}
	}

	LifecycleConfig config;
	struct DefKind { bool aims = false, air = false, centre = false, slope = false; float activation = 0.0f; };   // the config's lists, read once
	std::vector<DefKind> kinds;   // by def id
	std::vector<Rebuild> rebuilds;
	std::map<int, int> locked;   // unit -> release step
	int terrainEvery = 0;
};

} // namespace

KT1_REGISTER_SYSTEM(Lifecycle, 4852, Lifecycle)

} // namespace KT1

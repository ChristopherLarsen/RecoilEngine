/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Projectiles (version 1). Guided flight, high-arc shells, lead and the direct-fire pass corridor (REQ CMB-005 v3,
// CMB-014 v4, CMB-016 v2 R1, CMB-021 v1, CMB-022 v2 R8, R9). Ported from cmb_projectiles.lua as the Lua has it (LUA-FREE S22).
//
// Replaces:   the rules of LuaRules/Gadgets/cmb_projectiles.lua, which hands its call-ins over (same call-in, same
//             layer 0) and keeps GG.CmbProjectiles as a bridge
// Switch:     mod option kt1_projectiles = 0 / 1; on by the archive marker; family combat. No check mode: it feeds back into what it reads
// Config:     gamedata/kt1/projectiles.lua
// Unit data:  customParams eco_code (walls); per weapon scan_interval, steer, arc, underwater, beam_interval, lead_target,
//             zigzag, zigzag_interval, zigzag_terminal_fraction, zigzag_terminal_multiplier, turn_rate, speed,
//             turn_rate_random (deg/s), accel_random (mu/s^2): each shot's own, evenly drawn to either side; shot_variance (a share),
//             stage_accel_random (mu/s^2, to the acceleration `stages` sets), loft_random (a share of a lofted shot's height),
//             flight_{launch_ticks,launch_turn,height_factor,min_height,boost_angle} and each with _range (ScriptClimb.h: 0.1 s, deg/s, -, mu, deg),
//             firing_randomness, fixed_spread_radius (high shells: elmos), shot_speed_random, shot_speed_reduce_distance (high shells: degrees, mu/s, mu;
//             CCannon reads the last too, for both arcs, and the speed for all but arc "high"),
//             steer_from, aims_at, ground_point_spread, ground_point_margin, ground_point_fuzziness, ground_point_offset
//             (the aliases over the old names), collide_surface, collide_entity, destroy_on_water (07-042, default on),
//             lost_target_life (s), lost_target_stop (s), lost_target_speed_max (mu/s), lost_target_accel (mu/s^2, below 0
//             slows), self_destruct_time (s from its creation), stages (PR::ParseStages)
// Phases:     none: the gadget's call-ins drive it
// State:      Core/Projectiles/ProjectileState.h
// Saved game: Persist::Saved, Core/Projectiles/ProjectileSave.h
// Writes:     projectile velocity and gravity (as Spring.SetProjectileVelocity, SetProjectileGravity); a passed unit's
//             projectile collision bit (as Spring.SetUnitBlocking)
// Lua (synced handles only), called by cmb_projectiles.lua and cmb_impact_patterns.lua:
//   ProjectileCreated(pro, owner, wd) -> v, R, x0, y0, z0, aimX, aimZ of a high-arc shell (nothing otherwise)
//   ProjectileDestroyed(pro) -> peak, backFrame, bx, bz of a high-arc shell; GameFrame(f); Watched() -> the weapon defs
//   SetAim(pro, unit | nil, x, y, z), SetWeave(pro, zig, every) -> whether it has a flight (a split torpedo's own)
//   ChangeMaxZigZag(pro, mu), ChangeZigZagFrequency(pro, seconds) -> whether it has a flight; GetMaxZigZag(pro) -> mu,
//   GetZigZagFrequency(pro) -> seconds (a flight's override, else its weapon def's)
//   Flight(pro) -> what the tests read of it, as a table; Flights() -> the ids in flight, ascending
//   SetRules(waterClearance, groundClearance, margin, spreadUnit, spreadGround, zeroTurn, gravity): a dev fixture's values, in
//   the config's units (an older game's eighth value, the retired fixed high-arc angle, is ignored)
// Determinism: flights ascending projectile id; the synced random draws in the Lua's order; the engine's own trig.
// Doc:        game-build docs/engine/rules/projectiles.md

#include "Game/KT1/Data/Check.h"
#include "ProjectilesWorld.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Projectiles/ProjectileSave.h"
#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Defence/TorpedoDefence.h"
#include "Game/KT1/Rules/Projectiles/ProjectilesApi.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/SpringMath.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

namespace PR = Core::Projectiles;
using Data::Param;
using Data::ParamIs;
using Data::ParamNumber;

constexpr const char* NAME = "Projectiles";
constexpr int32_t NONE = PR::NONE;
constexpr float TICK_S = 0.1f;         // PARITY: the original's tick (units_helpers.lua REF_TICK)
constexpr float DEFAULT_SPEED = 20;   // DESIGN: the gadget's speed (map units a second) of a weapon that gives none

float EngSin(float a) { return math::sin(a); }
float EngCos(float a) { return math::cos(a); }
float EngAcos(float a) { return math::acos(a); }
float EngAtan(float a) { return math::atan(a); }
float EngPow(float a, float b) { return math::pow(a, b); }
float EngLog(float a) { return math::log(a); }
float Rad(float degrees) { return degrees * math::DEG_TO_RAD; }   // Lua: math.rad

class ProjectilesRule : public Rule {
public:
	ProjectilesRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_projectiles.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	void LoadConfig(const LuaTable& cfg) override {
		PR::Values& v = state.values;
		v.elmosPerMu = cfg.GetFloat("elmos_per_mu", 0);
		v.stepsPerSecond = Core::Rate::StepsPerSecond();
		v.stepsPerTick = Core::Rate::Every(TICK_S);   // not the data's steps_per_tick, a count of the rate it was baked at
		v.sweepSteps = Core::Rate::Every(cfg.GetFloat("sweep_s", 1));
		shotVariance = cfg.GetFloat("shot_variance", 0);   // PARITY:engine: a shot whose data names no spread has none
		SetRules({cfg.GetFloat("water_clearance_mu", 0), cfg.GetFloat("ground_clearance_mu", 0), cfg.GetFloat("ground_point_margin_mu", 0),
			cfg.GetFloat("ground_point_spread_unit", 0.83f), cfg.GetFloat("ground_point_spread_ground", 0),
			cfg.GetFloat("zero_turn_rate_steer_tick", 0), cfg.GetFloat("shell_gravity", 0)});
		v.hasTorpDrop = cfg.KeyExists("entry_stop_ticks");
		v.entryStopTicks = cfg.GetFloat("entry_stop_ticks", 0);
		v.sinkDepth = cfg.GetFloat("sink_depth_mu", 0);
		v.runDepth = cfg.GetFloat("run_depth_mu", 0);
		const LuaTable ramp = cfg.SubTable("ramp");
		for (int i = 1; i <= ramp.GetLength(); ++i) {
			const LuaTable p = ramp.SubTable(i);
			v.ramp.emplace_back(p.GetFloat("ticks", 0), p.GetFloat("speed", 0));
		}
		state.trig = {EngSin, EngCos, EngAcos, EngAtan, EngPow, math::PI, EngLog};
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("water_level", state.values.waterLevel);
		v.Add("ground_clearance", state.values.groundClearance);
		v.Add("shell_gravity", state.values.shellGravity);
		v.Add("zero_turn", state.values.zeroTurn);
	}

	void Start() override { ReadDefs(); }
	void LuaPasses(std::vector<LuaPass>& out) const override {
		LuaPass p{"Combat projectiles", 0, {"GameFrame", "ProjectileCreated", "ProjectileDestroyed", "UnitDestroyed"}, {}, {}};
		for (size_t id = 0; id < state.specs.size(); ++id) {
			const PR::Spec& s = state.specs[id];
			if (s.flight || s.low || s.straight || s.direct) p.shots.push_back(static_cast<int32_t>(id));
		}
		out.push_back(std::move(p));
	}
	void RunPass(const std::string&, int frame) override { state.GameFrame(frame, world); }
	bool PassShot(const std::string&, bool made, int projectile, int owner, int weapon) override {
		if (made) state.Created(projectile, owner, weapon, gs->frameNum, world);
		else state.Destroyed(projectile, world);
		return true;
	}
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		state.UnitGone(gone.unit);
		return true;
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		if (callin == "UnitDestroyed") {
			state.UnitGone(luaL_checkint(L, first));
			return 0;
		}
		return PassDoors::Answer(L, first, callin, {{"ProjectileCreated", LProjectileCreated, {0, 1, 2}}, {"ProjectileDestroyed", LProjectileDestroyed, {0}}});   // DESIGN: the call-ins' arguments
	}

	uint32_t SaveVersion() const override { return PR::SAVE_VERSION; }
	uint32_t MinLoadVersion() const override { return PR::MIN_SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { PR::SaveProjectiles(state, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version >= PR::MIN_SAVE_VERSION && version <= PR::SAVE_VERSION && SwitchMode() == Mode::On && PR::LoadProjectiles(state, in, version);
	}

	PR::Flight* FlightAt(int32_t projectile) {   // ProjectilesApi.h
		const auto it = state.flights.find(projectile);
		return it == state.flights.end() ? nullptr : &it->second;
	}
	bool Follow(int32_t projectile, int32_t unit) {   // ProjectilesApi.h
		PR::Flight* f = FlightAt(projectile);
		if (f != nullptr) state.Follow(projectile, *f, unit);
		return f != nullptr;
	}
	bool Slowing(int32_t projectile) const { return state.Slowing(projectile); }   // ProjectilesApi.h
	bool Steers(int32_t projectile) const { return state.Steers(projectile); }     // ProjectilesApi.h
	bool Release(int32_t projectile) { return state.flights.erase(projectile) > 0; }

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "ProjectileCreated", LProjectileCreated);
		LuaPushRawNamedCFunc(L, "ProjectileDestroyed", LProjectileDestroyed);
		LuaPushRawNamedCFunc(L, "GameFrame", LGameFrame);
		LuaPushRawNamedCFunc(L, "Watched", LWatched);
		LuaPushRawNamedCFunc(L, "SetAim", LSetAim);
		LuaPushRawNamedCFunc(L, "SetWeave", LSetWeave);
		LuaPushRawNamedCFunc(L, "ChangeMaxZigZag", LChangeMaxZigZag);
		LuaPushRawNamedCFunc(L, "ChangeZigZagFrequency", LChangeZigZagFrequency);
		LuaPushRawNamedCFunc(L, "GetMaxZigZag", LGetMaxZigZag);
		LuaPushRawNamedCFunc(L, "GetZigZagFrequency", LGetZigZagFrequency);
		LuaPushRawNamedCFunc(L, "Flight", LFlight);
		LuaPushRawNamedCFunc(L, "Flights", LFlights);
		LuaPushRawNamedCFunc(L, "SetRules", LSetRules);
	}

private:
	// the values a dev fixture changes, in the config's units
	struct Rules { float water, ground, margin, spreadUnit, spreadGround, zeroTurn, gravity; };
	void SetRules(const Rules& c) {
		PR::Values& v = state.values;
		const float rate = static_cast<float>(Core::Rate::StepsPerSecond());
		v.waterLevel = -c.water * v.elmosPerMu;
		v.groundClearance = c.ground * v.elmosPerMu;
		v.groundPointMargin = c.margin;
		v.groundPointSpreadUnit = c.spreadUnit;
		v.groundPointSpreadGround = c.spreadGround;
		v.zeroTurn = Rad(c.zeroTurn) / static_cast<float>(v.stepsPerTick);
		v.shellGravity = c.gravity * v.elmosPerMu / (rate * rate);
	}

	// the gadget's WD, LOW, STRAIGHT and DIRECT
	void ReadDefs() {
		const float mu = state.values.elmosPerMu, rate = static_cast<float>(state.values.stepsPerSecond);
		const int nw = static_cast<int>(weaponDefHandler->NumWeaponDefs());
		state.specs.assign(nw + 1, PR::Spec{});
		for (int id = 0; id < nw; ++id) {
			const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
			if (wd == nullptr) continue;
			const auto& cp = wd->customParams;
			PR::Spec& s = state.specs[id];
			// the surface gates (07-042): true unless the def turns one off, as today
			s.collideSurface = !ParamIs(cp, "collide_surface", "0") && !ParamIs(cp, "collide_surface", "false");
			s.collideEntity = !ParamIs(cp, "collide_entity", "0") && !ParamIs(cp, "collide_entity", "false");
			s.destroyOnWater = !ParamIs(cp, "destroy_on_water", "0") && !ParamIs(cp, "destroy_on_water", "false");
			if (Param(cp, "scan_interval") == nullptr) continue;
			if (KT1::Rules::Defence::LaunchesInterceptor(*wd)) continue;   // the Defence rule flies these
			const std::string* arc = Param(cp, "arc");
			const bool beam = Param(cp, "beam_interval") != nullptr;
			s.steer = ParamIs(cp, "steer", "1");
			s.high = arc != nullptr && *arc == "high";
			s.loft = s.steer && ParamIs(cp, "loft", "1");
			// PARITY: a gun with a pitch and no play (lua.nx2 lua/sim/Weapon.lua GetTurretPitchMinMax, XAS0306 TurretPitch 65,
			// TurretPitchRange 0) launches along its muzzle; the missile turns from there at the distance-based rate
			s.keepLaunch = s.loft && Param(cp, "pitch_center") != nullptr && ParamNumber(cp, "pitch_range", 90) <= 0;
			s.burst = ParamIs(cp, "detonate", "target_height");
			s.flight = s.steer || s.high || s.burst || ParamNumber(cp, "self_destruct_time", 0) > 0;
			s.under = ParamIs(cp, "underwater", "1");
			s.lead = !ParamIs(cp, "lead_target", "0");
			s.guidedLead = !ParamIs(cp, "guided_lead", "0");   // DS-000165: absent = leads, the original's default
			s.water = ParamIs(cp, "steer_from", "water_entry");
			s.ground = ParamIs(cp, "aims_at", "ground_point");
			// PARITY: OnLostTarget gives a shot without a target 0.5 s unless its projectile names its own time. Ground aims never lose
			// theirs. A split torpedo's children ask the weapon that dropped it; one with its own self-destruct keeps that.
			s.lostInWater = ParamIs(cp, "impact_pattern", "split_on_water");
			// PARITY: a few torpedoes and depth charges slow to a stop instead and wait for their own countdown (map units, seconds)
			if (s.steer && !s.ground) s.lostStop = PR::StepsOf(ParamNumber(cp, "lost_target_stop", 0), rate);
			s.lostTop = ParamNumber(cp, "lost_target_speed_max", 0) * mu / rate;
			s.lostAccel = -ParamNumber(cp, "lost_target_accel", 0) * mu / (rate * rate);
			s.selfDestruct = PR::StepsOf(ParamNumber(cp, "self_destruct_time", 0), rate);
			// PARITY: a bomber's dropped torpedo has no such end either: without a target it runs on
			PR::LostRule lost;
			lost.tracks = s.steer && !s.ground;
			lost.stops = s.lostStop > 0;
			lost.ownCountdown = Param(cp, "split_child_self_destruct") != nullptr;
			lost.waterDrop = s.water && arc != nullptr && *arc == "drop";
			lost.splits = s.lostInWater;
			lost.named = ParamNumber(cp, "lost_target_life", -1);
			s.lostLife = PR::LostLifeSteps(lost, rate);
			s.zig = ParamNumber(cp, "zigzag", 0) * mu;
			const float zigInterval = ParamNumber(cp, "zigzag_interval", 1);
			s.zigEvery = PR::ZigIntervalSteps(zigInterval, state.values.stepsPerSecond);
			s.termMult = ParamNumber(cp, "zigzag_terminal_multiplier", 0.27f);
			s.turn = Rad(ParamNumber(cp, "turn_rate", 0)) / rate;
			s.turnRandom = Rad(ParamNumber(cp, "turn_rate_random", 0)) / rate;                 // PARITY: torpedoes: each shot its own turn rate
			s.accelRandom = ParamNumber(cp, "accel_random", 0) * mu / (rate * rate);          // ... and its own gain in speed
			s.stageAccelRandom = ParamNumber(cp, "stage_accel_random", 0) * mu / (rate * rate);
			s.loftRandom = ParamNumber(cp, "loft_random", 0);
			// PARITY:faf TacticalMissileComponent.lua: the missile's own flight script, with its spreads
			if (s.steer && !s.water && Param(cp, "flight_launch_ticks") != nullptr) {
				const auto drawn = [&cp](const char* key, const char* range, float scale) { return PR::Drawn{ParamNumber(cp, key, 0) * scale, ParamNumber(cp, range, 0) * scale}; };
				s.climb.on = true;
				s.climb.ticks = drawn("flight_launch_ticks", "flight_launch_ticks_range", 1);
				s.climb.turn = drawn("flight_launch_turn", "flight_launch_turn_range", Rad(1) / rate);
				s.climb.ratio = drawn("flight_height_factor", "flight_height_factor_range", 1);
				s.climb.least = drawn("flight_min_height", "flight_min_height_range", mu);
				s.climb.angle = drawn("flight_boost_angle", "flight_boost_angle_range", Rad(1));
				s.climb.endTop = ParamNumber(cp, "flight_terminal_speed", 0) * mu / rate;
				s.climb.endRun = ParamNumber(cp, "flight_terminal_distance", 0) * mu;
			}
			s.randomness = ParamNumber(cp, "firing_randomness", 0);
			s.fixedSpread = ParamNumber(cp, "fixed_spread_radius", 0);   // elmos, as CCannon reads it for the other arcs
			s.speed = ParamNumber(cp, "speed", DEFAULT_SPEED) * mu / rate;
			s.speedRandom = ParamNumber(cp, "shot_speed_random", 0) * mu / rate;
			s.reduceDist = ParamNumber(cp, "shot_speed_reduce_distance", 0) * mu;
			s.groundSpread = ParamNumber(cp, "ground_point_fuzziness", ParamNumber(cp, "ground_point_spread", NONE));
			s.groundMargin = ParamNumber(cp, "ground_point_offset", ParamNumber(cp, "ground_point_margin", NONE));
			s.gravity = wd->myGravity;
			if (s.steer && !s.water && wd->weaponacceleration > 0 && s.speed <= wd->projectilespeed) {   // port 07-036; at top speed too: a turn costs it speed
				s.top = wd->projectilespeed;
				s.accel = wd->weaponacceleration;
				s.range = wd->range;   // DS-000039
			}
			if (s.steer && !s.water) s.vary = ParamNumber(cp, "shot_variance", shotVariance);   // not torpedoes
			const std::string* stages = Param(cp, "stages");
			PR::ParseStages(s.steer && !s.water && stages != nullptr ? stages->c_str() : nullptr, mu, static_cast<int32_t>(rate), s);
			if (!s.steer && !s.water && !s.high && wd->type == "Cannon" && wd->weaponacceleration > 0 && s.speed < wd->projectilespeed) {
				s.push = s.flight = true;
				s.top = wd->projectilespeed;
				s.accel = wd->weaponacceleration;
				s.range = wd->range;
			}
			s.low = s.lead && arc != nullptr && *arc == "low";
			s.straight = s.lead && !s.low && (arc == nullptr || *arc == "none") && !s.steer && !s.under && !beam && wd->type == "Cannon";
			s.direct = !s.steer && !s.high && !s.under && !beam;
			s.waterFace = !wd->waterweapon && !s.water && !s.under && s.collideSurface && s.destroyOnWater;
		}
		const int nu = unitDefHandler->NumUnitDefs();
		world.passable.assign(nu + 1, false);
		for (int id = 1; id <= nu; ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			if (ud == nullptr) continue;
			const std::string* code = Param(ud->customParams, "eco_code");
			const bool wall = code != nullptr && code->find("WALL") != std::string::npos;
			world.passable[id] = ud->canmove && ud->speed > 0 && !wall;
		}
	}

	static ProjectilesRule* Self(lua_State* L) {
		ProjectilesRule* r = static_cast<ProjectilesRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}
	static PR::Flight* FlightOf(lua_State* L) {
		ProjectilesRule* r = Self(L);
		if (r == nullptr || !lua_isnumber(L, 1)) return nullptr;
		const auto it = r->state.flights.find(lua_toint(L, 1));
		return it == r->state.flights.end() ? nullptr : &it->second;
	}

	static int LProjectileCreated(lua_State* L) {
		ProjectilesRule* r = Self(L);
		if (r == nullptr) return 0;
		const int32_t owner = lua_isnumber(L, 2) ? lua_toint(L, 2) : NONE;
		const PR::ShellLog l = r->state.Created(luaL_checkint(L, 1), owner, luaL_checkint(L, 3), gs->frameNum, r->world);
		if (!l.made) return 0;
		int n = 0;
		for (const float v : {l.v, l.R, l.from.x, l.from.y, l.from.z, l.aimX, l.aimZ}) { lua_pushnumber(L, v); ++n; }
		return n;
	}

	static int LProjectileDestroyed(lua_State* L) {
		ProjectilesRule* r = Self(L);
		if (r == nullptr) return 0;
		const PR::Flight* f = FlightOf(L);
		int n = 0;
		if (f != nullptr && r->state.specs[f->def].high) {
			if (f->peak) lua_pushnumber(L, *f->peak); else lua_pushnil(L);
			++n;
			if (f->backFrame)
				for (const float v : {static_cast<float>(*f->backFrame), f->bx, f->bz}) { lua_pushnumber(L, v); ++n; }
		}
		r->state.Destroyed(luaL_checkint(L, 1), r->world);
		return n;
	}

	static int LGameFrame(lua_State* L) {
		ProjectilesRule* r = Self(L);
		if (r == nullptr) return 0;
		const ScopedTimer timer(hashString(r->TimerName().c_str()));
		r->state.GameFrame(luaL_checkint(L, 1), r->world);
		return 0;
	}

	static int LWatched(lua_State* L) {
		ProjectilesRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		int at = 0;
		for (size_t id = 0; id < r->state.specs.size(); ++id) {
			const PR::Spec& s = r->state.specs[id];
			if (!s.flight && !s.low && !s.straight && !s.direct) continue;
			lua_pushnumber(L, static_cast<float>(id));
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	static int LSetAim(lua_State* L) {
		PR::Flight* f = FlightOf(L);
		if (f != nullptr && lua_isnumber(L, 2)) {
			Self(L)->state.Follow(lua_toint(L, 1), *f, lua_toint(L, 2));
		} else if (f != nullptr) {
			const PR::V3 pos{luaL_checkfloat(L, 3), luaL_checkfloat(L, 4), luaL_checkfloat(L, 5)};
			PR::ReplaceTarget(*f, {NONE, pos});
		}
		lua_pushboolean(L, f != nullptr);
		return 1;
	}

	static int LSetWeave(lua_State* L) {
		PR::Flight* f = FlightOf(L);
		if (f != nullptr) {
			const float amplitude = luaL_checkfloat(L, 2);
			const float steps = luaL_checkfloat(L, 3);
			luaL_argcheck(L, steps >= 0 && steps < static_cast<float>(INT32_MAX), 3, "invalid interval");
			f->zig = amplitude;
			f->zigEvery = static_cast<int32_t>(std::ceil(steps));   // first whole step at or after
		}
		lua_pushboolean(L, f != nullptr);
		return 1;
	}

	static int LChangeMaxZigZag(lua_State* L) {
		PR::Flight* f = FlightOf(L);
		if (f != nullptr) f->zig = luaL_checkfloat(L, 2) * Self(L)->state.values.elmosPerMu;
		lua_pushboolean(L, f != nullptr);
		return 1;
	}

	static int LChangeZigZagFrequency(lua_State* L) {
		PR::Flight* f = FlightOf(L);
		if (f != nullptr) {
			f->zigEvery = PR::ZigIntervalSteps(luaL_checkfloat(L, 2), Self(L)->state.values.stepsPerSecond);
		}
		lua_pushboolean(L, f != nullptr);
		return 1;
	}

	static int LGetMaxZigZag(lua_State* L) {
		ProjectilesRule* r = Self(L);
		const PR::Flight* f = FlightOf(L);
		if (r == nullptr || f == nullptr) return 0;
		const float fallback = (f->def >= 0 && static_cast<size_t>(f->def) < r->state.specs.size()) ? r->state.specs[f->def].zig : 0;
		lua_pushnumber(L, f->zig.value_or(fallback) / r->state.values.elmosPerMu);
		return 1;
	}

	static int LGetZigZagFrequency(lua_State* L) {
		ProjectilesRule* r = Self(L);
		const PR::Flight* f = FlightOf(L);
		if (r == nullptr || f == nullptr) return 0;
		const int32_t fallback = (f->def >= 0 && static_cast<size_t>(f->def) < r->state.specs.size()) ? r->state.specs[f->def].zigEvery : 0;
		lua_pushnumber(L, static_cast<float>(f->zigEvery.value_or(fallback)) / static_cast<float>(r->state.values.stepsPerSecond));
		return 1;
	}

	static void Field(lua_State* L, const char* key, float v) {
		lua_pushnumber(L, v);
		lua_setfield(L, -2, key);
	}
	static void FieldV(lua_State* L, const char* key, const PR::V3& v, float scale) {
		lua_newtable(L);
		int at = 0;
		for (const float c : {v.x, v.y, v.z}) {
			lua_pushnumber(L, c / scale);
			lua_rawseti(L, -2, ++at);
		}
		lua_setfield(L, -2, key);
	}

	static int LFlight(lua_State* L) {
		const PR::Flight* f = FlightOf(L);
		if (f == nullptr) return 0;
		lua_newtable(L);
		Field(L, "created", static_cast<float>(f->created));
		Field(L, "offsets", static_cast<float>(f->offsets));
		if (f->unit >= 0) Field(L, "unit", static_cast<float>(f->unit));
		if (f->aim) { Field(L, "gx", f->aim->x); Field(L, "gy", f->aim->y); Field(L, "gz", f->aim->z); }
		if (f->point) FieldV(L, "point", *f->point, Self(L)->state.values.elmosPerMu);
		if (f->lastAim) { FieldV(L, "aim", *f->lastAim, 1); FieldV(L, "aimOffset", f->lastOff, 1); }
		if (f->minClear) Field(L, "minClear", *f->minClear);
		if (f->maxDepth) Field(L, "maxDepth", *f->maxDepth);
		if (f->peak) Field(L, "peak", *f->peak);
		if (f->backFrame) Field(L, "backFrame", static_cast<float>(*f->backFrame));
		lua_pushboolean(L, f->lost);
		lua_setfield(L, -2, "lost");
		return 1;
	}

	static int LFlights(lua_State* L) {
		const ProjectilesRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		int at = 0;
		for (const auto& [pro, flight] : r->state.flights) {
			lua_pushnumber(L, static_cast<float>(pro));
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	static int LSetRules(lua_State* L) {
		ProjectilesRule* r = Self(L);
		if (r == nullptr) return 0;
		float v[7];   // KT1 lint: allow number-label the seven values of Rules
		int at = 0;
		for (float& x : v) x = luaL_checkfloat(L, ++at);
		r->SetRules({v[0], v[1], v[2], v[3], v[4], v[5], v[6]});
		return 0;
	}

	PR::ProjectileState state;
	float shotVariance = 0;
	ProjectilesSide::EngineWorld world;
};

} // namespace

namespace ProjectilesApi {
namespace {
ProjectilesRule* Rule() {
	ProjectilesRule* r = static_cast<ProjectilesRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->Enabled() ? r : nullptr;
}
PR::Flight* Of(int32_t projectile) {
	ProjectilesRule* r = Rule();
	return r != nullptr ? r->FlightAt(projectile) : nullptr;
}
} // namespace
bool SetAim(int32_t projectile, int32_t unit) {
	ProjectilesRule* r = Rule();
	return r != nullptr && r->Follow(projectile, unit);
}
bool SetAimAt(int32_t projectile, const float (&pos)[3]) {
	PR::Flight* f = Of(projectile);
	if (f == nullptr) return false;
	PR::ReplaceTarget(*f, {NONE, PR::V3{pos[0], pos[1], pos[2]}});
	return true;
}
bool AimPoint(int32_t projectile, float (&pos)[3]) {
	const PR::Flight* f = Of(projectile);
	if (f == nullptr) return false;
	if (f->unit >= 0) {
		const CUnit* u = unitHandler.GetUnit(f->unit);
		if (u == nullptr) return false;
		pos[0] = u->pos.x; pos[1] = u->pos.y; pos[2] = u->pos.z;
		return true;
	}
	if (!f->aim) return false;
	pos[0] = f->aim->x; pos[1] = f->aim->y; pos[2] = f->aim->z;
	return true;
}
bool SetWeave(int32_t projectile, float amplitude, int32_t everySteps) {
	PR::Flight* f = Of(projectile);
	if (f == nullptr) return false;
	f->zig = amplitude;
	f->zigEvery = everySteps;
	return true;
}
bool SetZigZagAmplitude(int32_t projectile, float amplitude) {
	PR::Flight* f = Of(projectile);
	if (f == nullptr) return false;
	f->zig = amplitude;
	return true;
}
bool SetZigZagInterval(int32_t projectile, int32_t everySteps) {
	PR::Flight* f = Of(projectile);
	if (f == nullptr) return false;
	f->zigEvery = everySteps;
	return true;
}
bool SetTurn(int32_t projectile, float radiansPerStep) {
	PR::Flight* f = Of(projectile);
	if (f == nullptr) return false;
	f->turn = radiansPerStep;
	f->leg = PR::Leg::None;   // its script would set the turn again
	f->apex.reset();
	return true;
}
bool Release(int32_t projectile) {
	ProjectilesRule* r = static_cast<ProjectilesRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->Enabled() && r->Release(projectile);
}
bool Slowing(int32_t projectile) {
	const ProjectilesRule* r = static_cast<const ProjectilesRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->Enabled() && r->Slowing(projectile);
}
bool Steers(int32_t projectile) {
	const ProjectilesRule* r = static_cast<const ProjectilesRule*>(Registry::Get().Find(NAME));
	return r != nullptr && r->Enabled() && r->Steers(projectile);
}
} // namespace ProjectilesApi

KT1_REGISTER_SYSTEM(Projectiles, 4720, ProjectilesRule)

} // namespace KT1

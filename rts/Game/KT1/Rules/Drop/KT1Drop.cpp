/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Drop (version 1). A dropped bomb's fall is set at release so that it lands on its target (REQ CMB-014 v3 R6 to R8,
// CMB-019 v3 R7). Ported from cmb_drop.lua as the Lua has it (LUA-FREE S22).
//
// Replaces:   the rules of LuaRules/Gadgets/cmb_drop.lua, which hands its call-ins over (same call-in, same layer 1) and
//             keeps GG.CmbDrop as a bridge
// Switch:     mod option kt1_drop = 0 / 1; on by the archive marker; family combat. No check mode: it feeds back into what it reads
// Config:     gamedata/kt1/drop.lua
// Unit data:  customParams drop_offsets; per weapon arc "drop", AircraftBomb, drop_fit "1", salvo_delay, drop_carpet "1"
// Phases:     none: the gadget's call-ins drive it
// State:      Core/Drop/DropState.h: the salvo per (carrier, weapon def), the falls to set again
// Saved game: Persist::Saved, Core/Drop/DropState.h
// Writes:     projectile gravity (as Spring.SetProjectileGravity)
// Lua (synced handles only), called by cmb_drop.lua:
//   ProjectileCreated(pro, owner, wd) -> GG.CmbDrop.last's entry | nothing; GameFrame(); UnitDestroyed(u);
//   Watched() -> the weapon defs
// Determinism: releases in the call-ins' order.
// Doc:        game-build docs/engine/rules/drop.md

#include <algorithm>
#include <string>
#include <vector>

#include "Game/KT1/Data/Check.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Drop/DropState.h"
#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/Host/PassDoors.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaUtils.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"

namespace KT1 {
namespace {

namespace DR = Core::Drop;
using Data::Param;
using Data::ParamIs;
using Data::ParamNumber;

constexpr const char* NAME = "Drop";

CUnit* UnitOf(int32_t id) { return id >= 0 ? unitHandler.GetUnit(id) : nullptr; }

class EngineWorld final : public DR::World {
public:
	std::vector<std::vector<float>> offsets;   // by unit def id

	bool ShotPosition(int32_t pro, float (&p)[3]) override {
		const CProjectile* s = projectileHandler.GetProjectileBySyncedID(pro);
		if (s == nullptr) return false;
		p[0] = s->pos.x; p[1] = s->pos.y; p[2] = s->pos.z;
		return true;
	}
	bool ShotVelocity(int32_t pro, float& vx, float& vz) override {
		const CProjectile* s = projectileHandler.GetProjectileBySyncedID(pro);
		if (s == nullptr) return false;
		vx = s->speed.x;
		vz = s->speed.z;
		return true;
	}
	bool UnitVelocity(int32_t unit, float& vx, float& vz) override {
		const CUnit* u = UnitOf(unit);
		if (u == nullptr) return false;
		vx = u->speed.x;
		vz = u->speed.z;
		return true;
	}
	// the gadget's TargetOf
	bool TargetOf(int32_t owner, int32_t weapon, DR::Target& out) override {
		const CUnit* u = UnitOf(owner);
		if (u == nullptr) return false;
		size_t i = 0;
		for (const UnitDefWeapon& w : u->unitDef->weapons) {
			if (w.def == nullptr) return false;   // the Lua's UnitDefs list ends there
			if (w.def->id == weapon) return WeaponTarget(u, i, out);
			++i;
		}
		return false;
	}
	float Ground(float x, float z) override { return CGround::GetHeightReal(x, z, true); }
	std::vector<float> Offsets(int32_t owner) override {
		const CUnit* u = UnitOf(owner);
		return u != nullptr ? offsets[u->unitDef->id] : std::vector<float>();
	}
	void SetShotGravity(int32_t pro, float g) override {
		CProjectile* s = projectileHandler.GetProjectileBySyncedID(pro);
		if (s != nullptr) s->mygravity = g;
	}

private:
	static void OfUnit(const CUnit* t, DR::Target& out) { out = {t->pos.x, t->pos.z, t->speed.x, t->speed.z, true}; }
	static bool WeaponTarget(const CUnit* u, size_t i, DR::Target& out) {
		if (i < u->weapons.size()) {
			const SWeaponTarget& t = u->weapons[i]->GetCurrentTarget();
			if (t.type == Target_Unit && t.unit != nullptr && UnitOf(t.unit->id) != nullptr) { OfUnit(t.unit, out); return true; }
			if (t.type == Target_Pos) { out = {t.groundPos.x, t.groundPos.z, 0, 0, false}; return true; }
		}
		// between the bombs of a salvo the weapon may have let its target go: the attack order's unit, while it lives
		const CFactoryCAI* factory = dynamic_cast<const CFactoryCAI*>(u->commandAI);
		const CCommandQueue& q = factory == nullptr ? u->commandAI->commandQue : factory->newUnitCommands;
		if (q.empty() || q.front().GetID() != CMD_ATTACK || q.front().GetNumParams() != 1) return false;
		const CUnit* t = UnitOf(static_cast<int32_t>(q.front().GetParam(0)));
		if (t == nullptr || t->isDead) return false;
		OfUnit(t, out);
		return true;
	}
};

// "a,b,c" -> its numbers
std::vector<float> Numbers(const std::string& text) {
	std::vector<float> out;
	size_t at = 0;
	while (at < text.size()) {
		const size_t end = std::min(text.find(',', at), text.size());
		float v = 0;
		if (end > at && Data::LuaNumber(text.substr(at, end - at), v)) out.push_back(v);
		at = end + 1;
	}
	return out;
}

class DropRule : public Rule {
public:
	DropRule() : Rule({NAME, 1, true, "LuaRules/Gadgets/cmb_drop.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	void LoadConfig(const LuaTable& cfg) override {
		state.values.elmosPerMu = cfg.GetFloat("elmos_per_mu", 0);
		state.values.stepsPerSecond = Core::Rate::StepsPerSecond();
		state.values.factor = cfg.GetFloat("salvo_time_step_factor", 0);
		active = cfg.KeyExists("default_accel");   // the gadget does nothing without it
		state.values.defaultAccel = cfg.GetFloat("default_accel", 0);
		ownFactor = state.values.factor, ownAccel = state.values.defaultAccel, ownActive = active;
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("salvo_time_step_factor", state.values.factor);
		v.Add("default_accel", state.values.defaultAccel);
	}

	void Start() override { ReadDefs(); }
	void LuaPasses(std::vector<LuaPass>& out) const override {
		LuaPass p{"Combat drops", 1, {"GameFrame", "ProjectileCreated", "UnitDestroyed"}, {}, {}};
		for (size_t id = 0; id < state.bombs.size(); ++id)
			if (state.bombs[id].known) p.shots.push_back(static_cast<int32_t>(id));
		out.push_back(std::move(p));
	}
	void RunPass(const std::string&, int) override { state.GameFrame(world); }
	bool PassShot(const std::string&, bool made, int projectile, int owner, int weapon) override {
		if (made && active) state.Created(projectile, owner, weapon, gs->frameNum, world);
		return true;
	}
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		state.UnitDestroyed(gone.unit);
		return true;
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		return PassDoors::Answer(L, first, callin, {{"ProjectileCreated", LProjectileCreated, {0, 1, 2}}, {"UnitDestroyed", LUnitDestroyed, {0}}});   // DESIGN: the call-ins' arguments
	}

	uint32_t SaveVersion() const override { return DR::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { DR::SaveDrop(state, out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		return version == DR::SAVE_VERSION && SwitchMode() == Mode::On && DR::LoadDrop(state, in);
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "ProjectileCreated", LProjectileCreated);
		LuaPushRawNamedCFunc(L, "GameFrame", LGameFrame);
		LuaPushRawNamedCFunc(L, "UnitDestroyed", LUnitDestroyed);
		LuaPushRawNamedCFunc(L, "Watched", LWatched);
		LuaPushRawNamedCFunc(L, "SetRules", LSetRules);
	}

private:
	void ReadDefs() {
		const int nw = static_cast<int>(weaponDefHandler->NumWeaponDefs());
		state.bombs.assign(nw + 1, DR::BombDef{});
		for (int id = 0; id < nw; ++id) {
			const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
			if (wd == nullptr) continue;
			const auto& cp = wd->customParams;
			if (!ParamIs(cp, "arc", "drop") || wd->type != "AircraftBomb" || !ParamIs(cp, "drop_fit", "1")) continue;
			state.bombs[id] = {true, std::max(1, wd->salvosize), ParamNumber(cp, "salvo_delay", wd->salvodelay), ParamIs(cp, "drop_carpet", "1")};
		}
		const int nu = unitDefHandler->NumUnitDefs();
		world.offsets.assign(nu + 1, {});
		for (int id = 1; id <= nu; ++id) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
			const std::string* text = ud != nullptr ? Param(ud->customParams, "drop_offsets") : nullptr;
			if (text != nullptr) world.offsets[id] = Numbers(*text);
		}
	}

	static DropRule* Self(lua_State* L) {
		DropRule* r = static_cast<DropRule*>(Registry::Get().Find(NAME));
		return (r != nullptr && r->Enabled() && CLuaHandle::GetHandleSynced(L)) ? r : nullptr;
	}

	static void Field(lua_State* L, const char* key, float v) {
		lua_pushnumber(L, v);
		lua_setfield(L, -2, key);
	}

	static int LProjectileCreated(lua_State* L) {
		DropRule* r = Self(L);
		if (r == nullptr || !r->active) return 0;
		const int32_t pro = luaL_checkint(L, 1);
		const int32_t owner = lua_isnumber(L, 2) ? lua_toint(L, 2) : -1;
		const DR::DropRecord d = r->state.Created(pro, owner, luaL_checkint(L, 3), gs->frameNum, r->world);
		if (!d.made) return 0;
		lua_newtable(L);
		Field(L, "pid", static_cast<float>(pro));
		Field(L, "frame", static_cast<float>(gs->frameNum));
		Field(L, "k", static_cast<float>(d.k));
		Field(L, "n", static_cast<float>(d.n));
		Field(L, "accel", d.fit.accel);
		Field(L, "t", d.fit.t);
		Field(L, "rx", d.rx);
		Field(L, "rz", d.rz);
		if (d.fit.landing) { Field(L, "x", d.fit.lx); Field(L, "z", d.fit.lz); }
		if (d.hasTarget) { Field(L, "tx", d.target.x); Field(L, "tz", d.target.z); }
		if (d.hasTarget && d.target.moving) { Field(L, "tvx", d.target.vx); Field(L, "tvz", d.target.vz); }
		return 1;
	}

	static int LGameFrame(lua_State* L) {
		if (DropRule* r = Self(L)) r->state.GameFrame(r->world);
		return 0;
	}

	static int LUnitDestroyed(lua_State* L) {
		if (DropRule* r = Self(L)) r->state.UnitDestroyed(luaL_checkint(L, 1));
		return 0;
	}

	static int LWatched(lua_State* L) {
		DropRule* r = Self(L);
		if (r == nullptr) return 0;
		lua_newtable(L);
		int at = 0;
		for (size_t id = 0; id < r->state.bombs.size(); ++id) {
			if (!r->state.bombs[id].known) continue;
			lua_pushnumber(L, static_cast<float>(id));
			lua_rawseti(L, -2, ++at);
		}
		return 1;
	}

	// a dev fixture's values: salvo time step factor, default acceleration (nil: the rule does nothing)
	static int LSetRules(lua_State* L) {
		DropRule* r = Self(L);
		if (r == nullptr) return 0;
		if (lua_isnoneornil(L, 1)) {   // the config's own again (tests)
			r->state.values.factor = r->ownFactor;
			r->state.values.defaultAccel = r->ownAccel;
			r->active = r->ownActive;
			return 0;
		}
		r->state.values.factor = luaL_checkfloat(L, 1);
		r->active = lua_isnumber(L, 2);
		r->state.values.defaultAccel = r->active ? lua_tofloat(L, 2) : 0.0f;
		return 0;
	}

	bool active = false, ownActive = false;
	float ownFactor = 0, ownAccel = 0;   // the config's (SetRules)
	DR::DropState state;
	EngineWorld world;
};

} // namespace

KT1_REGISTER_SYSTEM(Drop, 4740, DropRule)

} // namespace KT1

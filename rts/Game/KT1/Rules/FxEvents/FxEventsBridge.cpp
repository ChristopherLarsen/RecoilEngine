/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: Spring.KT1.Fx (FxEventsBridge.h lists the calls). The silo relay's records: FxEventsSilo.cpp.

#include "Game/KT1/Rules/FxEvents/FxEventsBridge.h"

#include <string_view>
#include <utility>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Host/Fakes.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"
#include "System/float3.h"

namespace KT1::Fx {
namespace {

constexpr size_t NAME_BUFFER = 128;   // DESIGN: the longest library name Name() builds

// a call that writes: synced Lua only (the API itself answers neutrally while the system is not live)
bool Synced(lua_State* L) { return CLuaHandle::GetHandleSynced(L); }

int Bool(lua_State* L, bool value) {
	lua_pushboolean(L, value);
	return 1;
}

std::string_view Text(lua_State* L, int i) {
	if (lua_type(L, i) != LUA_TSTRING) return {};
	size_t length = 0;
	const char* s = lua_tolstring(L, i, &length);
	return std::string_view(s, length);
}

// three numbers from i
float3 Pos(lua_State* L, int i) { return float3(luaL_optfloat(L, i, 0.0f), luaL_optfloat(L, i + 1, 0.0f), luaL_optfloat(L, i + 1 + 1, 0.0f)); }

// ---------------------------------------------------------------- effects: `a` is the first argument

// name, x, y, z [, dx, dy, dz, priority, length]
int SpawnAt(lua_State* L, int a) {
	enum { NAME_AT, X, Y, Z, DX, DY, DZ, PRIORITY, LENGTH };
	const std::string_view name = Text(L, a + NAME_AT);
	if (!Synced(L) || name.empty() || !lua_isnumber(L, a + X)) return Bool(L, false);
	const float3 dir(luaL_optfloat(L, a + DX, 0.0f), luaL_optfloat(L, a + DY, 1.0f), luaL_optfloat(L, a + DZ, 0.0f));
	const std::string_view priority = Text(L, a + PRIORITY);
	return Bool(L, KT1::Fx::Spawn(name, Pos(L, a + X), dir, Core::Fx::ParsePriority(priority),
		luaL_optfloat(L, a + LENGTH, 0.0f)));
}

// moveKind, size, x, y, z
int MoveAt(lua_State* L, int a) {
	enum { KIND, SIZE, X };
	Core::Fx::MoveKind kind = Core::Fx::MoveKind::Dust;
	Core::Fx::SizeBucket size = Core::Fx::SizeBucket::M;
	if (!Synced(L) || !Core::Fx::ParseMoveKind(Text(L, a + KIND), kind) || !lua_isnumber(L, a + X)) return Bool(L, false);
	if (!lua_isnoneornil(L, a + SIZE) && !Core::Fx::ParseSize(Text(L, a + SIZE), size)) return Bool(L, false);
	System* s = Live();
	return Bool(L, s != nullptr && s->MoveEffect(kind, size, ToVec(Pos(L, a + X))));
}

// x, y, z [, fromX, fromY, fromZ]
int InterceptAt(lua_State* L, int a) {
	enum { X, Y, Z, FX, FY, FZ };
	if (!Synced(L) || !lua_isnumber(L, a + X)) return Bool(L, false);
	const float3 at = Pos(L, a + X);
	if (!lua_isnumber(L, a + FX)) return Bool(L, Intercept(at, nullptr));
	const float3 from(luaL_checkfloat(L, a + FX), luaL_optfloat(L, a + FY, at.y), luaL_optfloat(L, a + FZ, at.z));
	return Bool(L, Intercept(at, &from));
}

// ---------------------------------------------------------------- abilities

// kind, unitID [, x0, z0, x1, z1, value]
int TeleportAt(lua_State* L, int a) {
	enum { KIND, UNIT, X0, Z0, X1, Z1, VALUE };
	Core::Fx::TeleportKind kind = Core::Fx::TeleportKind::Start;
	if (!Synced(L) || !Core::Fx::ParseTeleportKind(Text(L, a + KIND), kind)) return Bool(L, false);
	return Bool(L, Teleport(kind, luaL_checkint(L, a + UNIT), luaL_optfloat(L, a + X0, 0.0f), luaL_optfloat(L, a + Z0, 0.0f),
		luaL_optfloat(L, a + X1, 0.0f), luaL_optfloat(L, a + Z1, 0.0f), luaL_optfloat(L, a + VALUE, 0.0f)));
}

// kind, unitID, allyTeam, factionIndex, x0, z0, x1, z1, radius, charge
int TeleportPadAt(lua_State* L, int a) {
	enum { KIND, UNIT, ALLY, FACTION, X0, Z0, X1, Z1, RADIUS, CHARGE };
	Core::Fx::TeleportPadKind kind = Core::Fx::TeleportPadKind::Charge;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	if (!Synced(L) || !Core::Fx::ParseTeleportPadKind(Text(L, a + KIND), kind)) return Bool(L, false);
	if (!Core::Fx::ParseFaction(luaL_optint(L, a + FACTION, 1), faction)) return Bool(L, false);
	return Bool(L, TeleportPad(kind, luaL_checkint(L, a + UNIT), luaL_optint(L, a + ALLY, -1), faction,
		float3(luaL_optfloat(L, a + X0, 0.0f), 0.0f, luaL_optfloat(L, a + Z0, 0.0f)),
		float3(luaL_optfloat(L, a + X1, 0.0f), 0.0f, luaL_optfloat(L, a + Z1, 0.0f)),
		luaL_optfloat(L, a + RADIUS, 0.0f), luaL_optfloat(L, a + CHARGE, 0.0f)));
}

int CrashAt(lua_State* L, int a) { return Bool(L, Synced(L) && Crash(luaL_checkint(L, a))); }

// unitID, x, y, z
int RemnantAt(lua_State* L, int a) {
	return Bool(L, Synced(L) && Remnant(luaL_checkint(L, a), Pos(L, a + 1)));
}

// engineerID, siteID, x, y, z, buildBefore, buildAfter
int SacrificeAt(lua_State* L, int a) {
	enum { ENGINEER, SITE, X, Y, Z, BEFORE, AFTER };
	return Bool(L, Synced(L) && Sacrifice(luaL_checkint(L, a + ENGINEER), luaL_checkint(L, a + SITE), Pos(L, a + X),
		luaL_optfloat(L, a + BEFORE, 0.0f), luaL_optfloat(L, a + AFTER, 0.0f)));
}

// class, family, factionIndex, x, y, z [, weaponDefID]
int BlastAt(lua_State* L, int a) {
	enum { CLASS, FAMILY, FACTION, X, Y, Z, WEAPON };
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	if (!Synced(L) || !Core::Fx::ParseFaction(luaL_optint(L, a + FACTION, 1), faction)) return Bool(L, false);
	return Bool(L, ForwardBlast(Core::Fx::ParseBlastClass(Text(L, a + CLASS)),
		Core::Fx::ParseBlastFamily(Text(L, a + FAMILY)), faction, Pos(L, a + X), luaL_optint(L, a + WEAPON, -1)));
}

// weaponDefID, x, y, z: a scripted mark
int ScorchAt(lua_State* L, int a) {
	System* s = Live();
	if (!Synced(L) || s == nullptr) return Bool(L, false);
	Core::Fx::Scorch e;
	e.weaponDef = luaL_checkint(L, a);
	e.pos = ToVec(Pos(L, a + 1));
	e.source = Core::Fx::ScorchSource::Death;
	s->Run([&](const Core::Fx::FxEnv& env) { env.out.Raise(e); });
	return Bool(L, true);
}

struct EmitKind { const char* name; int (*fn)(lua_State*, int); };
constexpr EmitKind KINDS[] = {{"spawn", SpawnAt}, {"move", MoveAt}, {"intercept", InterceptAt}, {"teleport", TeleportAt},
	{"crash", CrashAt}, {"remnant", RemnantAt}, {"sacrifice", SacrificeAt}, {"blast", BlastAt}, {"scorch", ScorchAt}};

int LEmit(lua_State* L) {
	const std::string_view kind = luaL_checkstring(L, 1);
	for (const EmitKind& k: KINDS)
		if (kind == k.name) return k.fn(L, 1 + 1);
	return luaL_error(L, "Spring.KT1.Fx.Emit: unknown kind");
}

template<int (*Fn)(lua_State*, int)> int Direct(lua_State* L) { return Fn(L, 1); }

// ---------------------------------------------------------------- reads

int LActive(lua_State* L) { return Bool(L, Active()); }

int LName(lua_State* L) {
	enum { FACTION = 1, CLASS, SCALE, PART };
	char name[NAME_BUFFER];
	if (!Name(luaL_checkstring(L, FACTION), luaL_checkstring(L, CLASS), luaL_checkstring(L, SCALE),
		luaL_checkstring(L, PART), name, sizeof(name))) return 0;
	lua_pushstring(L, name);
	return 1;
}

int LClassOf(lua_State* L) {
	const char* name = Core::Fx::ClassName(ClassOf(luaL_checkint(L, 1)));
	if (name == nullptr) return 0;
	lua_pushstring(L, name);
	return 1;
}

int LFamilyOf(lua_State* L) {
	const char* name = Core::Fx::FamilyName(FamilyOf(luaL_checkint(L, 1)));
	if (name == nullptr) return 0;
	lua_pushstring(L, name);
	return 1;
}

int LScale(lua_State* L) {
	lua_pushnumber(L, Scale());
	return 1;
}

int LCounts(lua_State* L) {
	lua_pushstring(L, Core::Fx::CountsText(Stats()).c_str());
	return 1;
}

template<class A> void PushList(lua_State* L, const char* key, const A& values) {
	lua_createtable(L, static_cast<int>(values.size()), 0);
	int n = 0;
	for (const auto v: values) {
		lua_pushnumber(L, static_cast<float>(v));
		lua_rawseti(L, -2, ++n);
	}
	lua_setfield(L, -2, key);
}

int LStats(lua_State* L) {
	const Core::Fx::BudgetStats stats = Stats();
	lua_newtable(L);
	PushList(L, "requested", stats.requested);
	PushList(L, "spawned", stats.spawned);
	PushList(L, "dropped", stats.dropped);
	return 1;
}

int LIntercepts(lua_State* L) {
	lua_pushnumber(L, static_cast<float>(Intercepts()));
	return 1;
}

void SetCount(lua_State* L, const char* key, uint32_t n) {
	lua_pushnumber(L, static_cast<float>(n));
	lua_setfield(L, -2, key);
}

// blasts, cores and experimental are fx_blasts' own counts: the Core keeps none, they read 0
int LCombatStats(lua_State* L) {
	const System* s = Live();
	lua_newtable(L);
	SetCount(L, "blasts", 0);
	SetCount(L, "cores", 0);
	SetCount(L, "forwarded", (s != nullptr) ? s->forwarded : 0);
	SetCount(L, "capped", (s != nullptr) ? s->capped : 0);
	SetCount(L, "experimental", 0);
	return 1;
}

// ---------------------------------------------------------------- wrecks (the Lua's per frame units)

float PerStep(float perLuaFrame) { return Core::Fx::StepOfLuaFrame(perLuaFrame, Core::Rate::StepsPerSecond()); }

int LWreckPlaced(lua_State* L) {
	if (Synced(L)) WreckPlaced(luaL_checkint(L, 1));
	return 0;
}

int LWreckMoving(lua_State* L) { return Bool(L, WreckMoving(luaL_checkint(L, 1))); }

// featureID, vx, vz, up, spin
int LWreckPush(lua_State* L) {
	enum { FEATURE = 1, VX, VZ, UP, SPIN };
	System* s = Live();
	if (!Synced(L) || s == nullptr) return Bool(L, false);
	return Bool(L, Core::Fx::PushWreck(s->state.wrecks, s->config.wreck, luaL_checkint(L, FEATURE),
		PerStep(luaL_checkfloat(L, VX)), PerStep(luaL_checkfloat(L, VZ)), PerStep(luaL_optfloat(L, UP, 0.0f)),
		PerStep(luaL_optfloat(L, SPIN, 0.0f))));
}

// featureID [, rx, ry, rz]
int LWreckPose(lua_State* L) {
	enum { FEATURE = 1, RX, RY, RZ };
	if (!Synced(L)) return 0;
	const int feature = luaL_checkint(L, FEATURE);
	if (!lua_isnumber(L, RX)) ClearWreckPose(feature);
	else SetWreckPose(feature, luaL_checkfloat(L, RX), luaL_optfloat(L, RY, 0.0f), luaL_optfloat(L, RZ, 0.0f));
	return 0;
}

// seq, vx, vy, vz, rx, ry, rz, air: a wreck at rest gives its number only
int LWreckInfo(lua_State* L) {
	const System* s = Live();
	if (s == nullptr) return 0;
	const Core::Fx::WreckState& w = s->state.wrecks;
	const int feature = luaL_checkint(L, 1);
	const Core::DenseIndex::Slot placed = w.placed.SlotOf(feature);
	const Core::DenseIndex::Slot i = w.moving.SlotOf(feature);
	const bool numbered = placed != Core::DenseIndex::NONE && w.seq[placed] != 0;
	if (!numbered && i == Core::DenseIndex::NONE) return 0;
	const int top = lua_gettop(L);
	lua_pushnumber(L, numbered ? static_cast<float>(w.seq[placed]) : 0.0f);
	if (i == Core::DenseIndex::NONE) return 1;
	const int32_t sps = Core::Rate::StepsPerSecond();
	for (const float v: {w.vel[i].x, w.vel[i].y, w.vel[i].z}) lua_pushnumber(L, Core::Fx::LuaFrameOfStep(v, sps));
	for (const float v: {w.rot[i].x, w.rot[i].y, w.rot[i].z}) lua_pushnumber(L, v);
	lua_pushboolean(L, w.air[i] != 0);
	return lua_gettop(L) - top;
}

int LWreckList(lua_State* L) {
	const System* s = Live();
	lua_newtable(L);
	if (s == nullptr) return 1;
	const Core::DenseIndex& moving = s->state.wrecks.moving;
	for (Core::DenseIndex::Slot i = 0; i < moving.Size(); ++i) {
		lua_pushnumber(L, moving.IdOf(i));
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

int LWreckWeapon(lua_State* L) {
	const System* s = Live();
	const Core::Fx::SynWeapon* w = (s != nullptr) ? s->Weapon(luaL_checkint(L, 1)) : nullptr;
	if (w == nullptr || !w->push.moves) return 0;
	lua_pushnumber(L, w->push.damage);
	lua_pushnumber(L, w->push.radius);
	lua_pushboolean(L, w->push.tumbles);
	return 1 + 1 + 1;
}

// ---------------------------------------------------------------- the driven parts (on and check)

int LDrive(lua_State* L) {
	System* s = Held();
	const std::string_view part = Text(L, 1);
	if (s != nullptr && Synced(L) && !s->Drive(part)) luaL_error(L, "Spring.KT1.Fx.Drive: no part %s", lua_tostring(L, 1));
	return 0;
}

int LRun(lua_State* L) {
	System* s = Held();
	return Bool(L, s != nullptr && Synced(L) && s->RunPart(Text(L, 1)));
}

int LDied(lua_State* L) {
	System* s = Held();
	if (s == nullptr || !Synced(L)) return 0;
	const CUnit* u = unitHandler.GetUnit(luaL_checkint(L, 1));
	if (u != nullptr && !Fakes::Is(u)) s->Died(*u);
	return 0;
}

} // namespace

void PushFxBridge(lua_State* L) {
	lua_pushliteral(L, "Fx");
	lua_newtable(L);
	const std::pair<const char*, lua_CFunction> calls[] = {
		{"Active", LActive}, {"Emit", LEmit}, {"Spawn", Direct<SpawnAt>}, {"Move", Direct<MoveAt>},
		{"Intercept", Direct<InterceptAt>}, {"Name", LName}, {"Teleport", Direct<TeleportAt>}, {"TeleportPad", Direct<TeleportPadAt>}, {"Crash", Direct<CrashAt>},
		{"Remnant", Direct<RemnantAt>}, {"Sacrifice", Direct<SacrificeAt>}, {"ForwardBlast", Direct<BlastAt>},
		{"ClassOf", LClassOf}, {"FamilyOf", LFamilyOf}, {"Scale", LScale}, {"Counts", LCounts}, {"Stats", LStats},
		{"Intercepts", LIntercepts}, {"CombatStats", LCombatStats}, {"WreckPlaced", LWreckPlaced},
		{"WreckMoving", LWreckMoving}, {"WreckPush", LWreckPush}, {"WreckPose", LWreckPose}, {"WreckInfo", LWreckInfo},
		{"WreckList", LWreckList}, {"WreckWeapon", LWreckWeapon}, {"Drive", LDrive},
		{"Run", LRun}, {"Died", LDied}};
	for (const auto& [name, fn]: calls) LuaPushRawNamedCFunc(L, name, fn);
	// the registry has this rule's table below the pushed pair and the KT1 table below its name (FxEventsBridge.h)
	lua_rawset(L, -5);
}

} // namespace KT1::Fx

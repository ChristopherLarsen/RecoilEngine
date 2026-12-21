/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ShotFollower: the API of the shot follower and Spring.KT1.ShotFollower (LUA-FREE D05; ShotFollowerApi.h lists
// the calls).

#include "Game/KT1/Draw/ShotFollower/ShotFollowerApi.h"

#include "Game/KT1/Draw/ShotFollower/ShotSystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "System/TimeProfiler.h"

namespace KT1::ShotFollower {
namespace {

void Flag(lua_State* L, const char* name, bool value) {
	lua_pushstring(L, name);
	lua_pushboolean(L, value);
	lua_rawset(L, -3);   // DESIGN: the table under the key and value
}

int LGlows(lua_State* L) {
	const System* s = System::Running();
	lua_newtable(L);
	if (s == nullptr) return 1;
	int at = 0;
	for (const Glow& g : s->State().glows)
		for (const float v : {g.x, g.y, g.z, g.radius, g.amount, g.r, g.g, g.b}) {
			lua_pushnumber(L, v);
			lua_rawseti(L, -2, ++at);   // DESIGN: the list under the value
		}
	return 1;
}

int LReload(lua_State* L) {
	System* s = System::Running();
	const char* why = luaL_optstring(L, 1, "Lua");
	lua_pushboolean(L, s != nullptr && s->Reload(why));
	return 1;
}

int LMode(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const Plan::Mode m = s->ModeNow();
	lua_newtable(L);
	Flag(L, "ribbons", m.ribbons);
	Flag(L, "keep", m.keep);
	Flag(L, "missilesOnly", m.missilesOnly);
	Flag(L, "puffs", m.puffs);
	Flag(L, "pulse", m.pulse);
	Flag(L, "flak", m.flak);
	LuaPushNamedNumber(L, "lifeMul", m.lifeMul);
	if (m.lifeMaxS >= 0.0f) LuaPushNamedNumber(L, "lifeMax", m.lifeMaxS);
	lua_pushnumber(L, static_cast<int>(s->Setting()));
	lua_pushboolean(L, s->Limiting());
	return 3;     // DESIGN: the mode, the setting, whether the guard limits
}

int LStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const FollowerStats& c = s->State().stats;
	const struct { const char* name; uint32_t value; } rows[] = {
		{"shots", c.shots}, {"ribbons", c.ribbons}, {"capped", c.capped}, {"segments", c.segments}, {"puffs", c.puffs},
		{"bodies", c.bodies}, {"prims", c.prims}, {"primsDrawn", c.primsDrawn}, {"puffsCapped", c.puffsCapped}, {"enemy", c.enemy}, {"fogged", c.fogged},
		{"collapsed", c.collapsed}, {"enemySeen", c.enemySeen}, {"wake", c.wake}, {"arcs", c.arcs}, {"waves", c.waves},
		{"implode", c.implode}, {"impacts", c.impacts}, {"stains", static_cast<uint32_t>(s->State().stains.size())},
		{"pfx", c.pfxMuzzle + c.pfxLand + c.pfxUnit + c.pfxWater + c.pfxUnderwater + c.pfxAir + c.pfxFrag}, {"pfxMuzzle", c.pfxMuzzle}, {"pfxLand", c.pfxLand},
		{"pfxUnit", c.pfxUnit}, {"pfxWater", c.pfxWater},
		{"pfxUnderwater", c.pfxUnderwater}, {"pfxAir", c.pfxAir}, {"pfxFrag", c.pfxFrag}, {"pfxTrail", c.pfxTrail}};
	lua_newtable(L);
	for (const auto& row : rows) LuaPushNamedNumber(L, row.name, row.value);
	return 1;
}

int LCost(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const Costs& c = s->Cost();
	lua_newtable(L);
	LuaPushNamedNumber(L, "plan", c.planMs);
	LuaPushNamedNumber(L, "draw", c.drawMs);
	LuaPushNamedNumber(L, "draws", c.draws);
	LuaPushNamedNumber(L, "frames", c.steps);
	// the gadget's finer split, which the engine's one timer does not make
	for (const char* name : {"scan", "ids", "band", "follow", "bodies", "fetch", "impact", "kb"}) LuaPushNamedNumber(L, name, 0);
	return 1;
}

int LResetCost(lua_State*) {
	if (System* s = System::Running()) s->ResetCost();
	return 0;
}

int LHeavyStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	lua_newtable(L);
	LuaPushNamedNumber(L, "frames", s->Heavy().frames);
	LuaPushNamedNumber(L, "heavy", s->Heavy().heavy);
	LuaPushNamedNumber(L, "maxShots", s->Heavy().maxShots);
	return 1;
}

int LReady(lua_State* L) {
	const System* s = System::Running();
	const bool ready = s != nullptr && s->Ready();
	lua_pushboolean(L, ready);
	if (!ready) return 1;
	lua_pushnumber(L, s->MappingGeneration());
	return 2;
}

int LDidDraw(lua_State* L) {
	lua_pushboolean(L, DidDraw());
	return 1;
}

void PushCoverage(lua_State* L, const RecipeCoverage& parts) {
	lua_newtable(L);
	Flag(L, "ribbon", parts.ribbon);
	Flag(L, "dash", parts.dash);
	Flag(L, "thread", parts.thread);
	Flag(L, "puffs", parts.puffs);
	if (parts.extraPuffs != 0) LuaPushNamedNumber(L, "extraPuffs", parts.extraPuffs);
	if (parts.enterWater != 0) LuaPushNamedNumber(L, "enterWater", parts.enterWater);
	Flag(L, "body", parts.body);
	Flag(L, "prim", parts.prim);
	Flag(L, "wake", parts.wake);
	Flag(L, "arc", parts.arc);
	Flag(L, "waves", parts.waves);
	Flag(L, "implode", parts.implode);
	Flag(L, "core", parts.core);
	Flag(L, "glow", parts.glow);
	if (parts.pfx.Any()) {
		lua_pushliteral(L, "pfx");
		lua_newtable(L);
		if (parts.pfx.muzzle != 0) LuaPushNamedNumber(L, "muzzle", parts.pfx.muzzle);
		if (parts.pfx.land != 0) LuaPushNamedNumber(L, "land", parts.pfx.land);
		if (parts.pfx.unit != 0) LuaPushNamedNumber(L, "unit", parts.pfx.unit);
		if (parts.pfx.frag != 0) LuaPushNamedNumber(L, "frag", parts.pfx.frag);
		if (parts.pfx.extraPuffs != 0) LuaPushNamedNumber(L, "extraPuffs", parts.pfx.extraPuffs);
		Flag(L, "trail", parts.pfx.trail);
		lua_rawset(L, -3);
	}
	if (!parts.impact.Any()) return;
	lua_pushliteral(L, "impact");
	lua_newtable(L);
	Flag(L, "implode", parts.impact.implode);
	Flag(L, "shrink", parts.impact.shrink);
	Flag(L, "release", parts.impact.release);
	Flag(L, "waves", parts.impact.waves);
	Flag(L, "stain", parts.impact.stain);
	lua_rawset(L, -3);
}

int LCoversWeapon(lua_State* L) {
	const int weaponDefId = luaL_checkint(L, 1);
	const System* s = System::Running();
	const ShotRecipe* recipe = s != nullptr ? s->RecipeForWeapon(weaponDefId) : nullptr;
	lua_pushboolean(L, recipe != nullptr);
	if (recipe == nullptr) return 1;
	lua_pushlstring(L, recipe->name.data(), recipe->name.size());
	PushCoverage(L, s->Coverage(*recipe));
	return 3;
}

// the gadget draws the world pass itself, by Draw in its DrawWorld; the world phase then draws nothing
int LSetHosted(lua_State* L) {
	if (System* s = System::Installed()) s->SetHosted(lua_toboolean(L, 1));
	return 0;
}

int LDraw(lua_State* L) {
	bool drawn = false;
	System* s = System::Installed();
	if (s != nullptr && LuaOpenGL::IsWorldDrawingEnabled(L)) {
		SCOPED_TIMER("KT1::ShotFollower");
		drawn = s->DrawHosted();
	}
	lua_pushboolean(L, drawn);
	return 1;
}

} // namespace

bool Active() { return System::Running() != nullptr; }

bool DeferStandaloneRibbons() {
	const System* s = System::Installed();
	// Genesis has run: wait for the actual draw, even if a switch now changes during this frame.
	return s != nullptr && (s->Settled() || s->DidDraw());
}

bool DidDraw() {
	const System* s = System::Installed();
	return s != nullptr && s->DidDraw();
}

std::span<const Glow> Glows() {
	const System* s = System::Running();
	return s != nullptr ? std::span<const Glow>(s->State().glows) : std::span<const Glow>();
}

bool Reload(const char* why) {
	System* s = System::Running();
	return s != nullptr && s->Reload(why);
}

void PushShotFollowerBridge(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
	LuaPushRawNamedCFunc(L, "Ready", LReady);
	LuaPushRawNamedCFunc(L, "DidDraw", LDidDraw);
	LuaPushRawNamedCFunc(L, "CoversWeapon", LCoversWeapon);
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "Draw", LDraw);
	LuaPushRawNamedCFunc(L, "Glows", LGlows);
	LuaPushRawNamedCFunc(L, "Reload", LReload);
	LuaPushRawNamedCFunc(L, "Mode", LMode);
	LuaPushRawNamedCFunc(L, "Stats", LStats);
	LuaPushRawNamedCFunc(L, "Cost", LCost);
	LuaPushRawNamedCFunc(L, "ResetCost", LResetCost);
	LuaPushRawNamedCFunc(L, "HeavyStats", LHeavyStats);
}

// Rule::PushLua of the system
void System::PushLua(lua_State* L) { PushShotFollowerBridge(L); }

} // namespace KT1::ShotFollower

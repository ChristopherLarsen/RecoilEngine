/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: Spring.KT1.FxFields (FxFieldsApi.h), what the dev scenes read.

#include "Game/KT1/Draw/FxFields/FxFieldsApi.h"

#include "Game/KT1/Draw/FxFields/FxFieldsSystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1::FxFields {
namespace {

void Set(lua_State* L, const char* key, uint32_t n) { LuaPushNamedNumber(L, key, static_cast<float>(n)); }

int LShieldStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const ShieldStats& st = s->shields.stats;
	lua_newtable(L);
	Set(L, "drawn", st.drawn);
	Set(L, "draws", st.draws);
	Set(L, "ripples", st.ripples);
	Set(L, "skipped", st.skipped);
	Set(L, "thinned", st.thinned);
	Set(L, "collapses", st.collapses);
	Set(L, "fades", st.fades);
	Set(L, "breaker", st.breaker);
	Set(L, "cpu", 0);
	return 1;
}

int LShieldsDrawn(lua_State* L) {
	const System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? static_cast<float>(s->shields.stats.drawn) : 0.0f);
	return 1;
}

int LShieldCount(lua_State* L) {
	const System* s = System::Running();
	lua_pushnumber(L, s != nullptr ? static_cast<float>(s->shields.units.Size()) : 0.0f);
	return 1;
}

int LSetShieldsHidden(lua_State* L) {
	if (System* s = System::Running()) s->shields.hidden = lua_toboolean(L, 1);
	return 0;
}

int LShield(lua_State* L) {
	const System* s = System::Running();
	const Core::DenseIndex::Slot at = s != nullptr ? s->shields.units.SlotOf(luaL_checkint(L, 1)) : Core::DenseIndex::NONE;
	if (at == Core::DenseIndex::NONE) return 0;
	const Shield& sh = s->shields.shields[at];
	int ripples = 0;
	for (const ShieldHitMark& h: sh.hits) ripples += h.ripples;
	lua_newtable(L);
	LuaPushNamedBool(L, "up", sh.up);
	LuaPushNamedNumber(L, "frac", sh.fraction);
	LuaPushNamedNumber(L, "radius", sh.radius);
	LuaPushNamedNumber(L, "downKind", static_cast<float>(sh.down));
	LuaPushNamedNumber(L, "ripples", static_cast<float>(ripples));
	return 1;
}

int LCloakStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const CloakStats& st = s->cloaks.stats;
	lua_newtable(L);
	Set(L, "drawn", st.drawn);
	Set(L, "haze", st.haze);
	Set(L, "outline", st.outline);
	Set(L, "flashes", st.flashes);
	Set(L, "skipped", st.skipped);
	Set(L, "refract", st.refract);
	return 1;
}

int LBlastStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const BlastStats& st = s->blasts.stats;
	lua_newtable(L);
	Set(L, "blasts", st.blasts);
	Set(L, "smoke", st.smoke);
	Set(L, "debris", st.debris);
	Set(L, "bubbles", st.bubbles);
	lua_newtable(L);
	Set(L, "guard", st.skipGuard);
	Set(L, "switch", st.skipSwitch);
	Set(L, "effects off", st.skipOff);
	Set(L, "far", st.skipFar);
	Set(L, "view", st.skipView);
	Set(L, "cap", st.skipCap);
	lua_setfield(L, -2, "skipped");   // DESIGN: under the value
	return 1;
}

int LDepthStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const DepthStats& st = s->depth.stats;
	lua_newtable(L);
	Set(L, "hits", st.hits);
	Set(L, "launches", st.launches);
	Set(L, "entries", st.entries);
	Set(L, "intercepts", st.intercepts);
	Set(L, "particles", st.particles);
	Set(L, "smokeUnder", st.smokeUnder);
	Set(L, "skipped", st.skipped);
	return 1;
}

} // namespace

bool Active() { return System::Running() != nullptr; }

// the rule's table is on top
void PushFxFieldsBridge(lua_State* L) {
	LuaPushRawNamedCFunc(L, "ShieldStats", LShieldStats);
	LuaPushRawNamedCFunc(L, "ShieldsDrawn", LShieldsDrawn);
	LuaPushRawNamedCFunc(L, "ShieldCount", LShieldCount);
	LuaPushRawNamedCFunc(L, "Shield", LShield);
	LuaPushRawNamedCFunc(L, "SetShieldsHidden", LSetShieldsHidden);
	LuaPushRawNamedCFunc(L, "CloakStats", LCloakStats);
	LuaPushRawNamedCFunc(L, "BlastStats", LBlastStats);
	LuaPushRawNamedCFunc(L, "DepthStats", LDepthStats);
}

} // namespace KT1::FxFields

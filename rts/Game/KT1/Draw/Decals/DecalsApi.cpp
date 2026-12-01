/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the API of the decal system and Spring.KT1.FxDecals (LUA-FREE D16; DecalsApi.h lists the calls).

#include "Game/KT1/Draw/Decals/DecalsApi.h"

#include "Game/KT1/Draw/Decals/DecalSystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1::FxDecals {
namespace {

int LScorchStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const ScorchState& c = s->Scorch();
	lua_newtable(L);
	LuaPushNamedNumber(L, "created", c.stats.created);
	LuaPushNamedNumber(L, "merged", c.stats.merged);
	LuaPushNamedNumber(L, "dropped", c.stats.dropped);
	LuaPushNamedNumber(L, "alive", static_cast<float>(c.marks.size()));
	LuaPushNamedNumber(L, "scale", c.scale);
	LuaPushNamedString(L, "biome", s->Biome().empty() ? "meadow" : s->Biome());
	return 1;
}

int LScorchDeath(lua_State* L) {
	System* s = System::Running();
	const float x = luaL_checkfloat(L, 1), z = luaL_checkfloat(L, 2);
	const float size = luaL_checkfloat(L, 3), life = luaL_checkfloat(L, 4);     // DESIGN: argument places
	const float alpha = luaL_optfloat(L, 5, -1.0f);     // below 0: the mark's own
	lua_pushboolean(L, s != nullptr && s->ScorchDeath(x, z, size, life, alpha));
	return 1;
}

int LTrackStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const TrackState& t = s->Tracks();
	const struct { const char* name; float value; } rows[] = {
		{"created", static_cast<float>(t.stats.created)}, {"dropped", static_cast<float>(t.stats.dropped)},
		{"capped", static_cast<float>(t.stats.capped)}, {"prints", static_cast<float>(t.stats.prints)},
		{"scuffs", static_cast<float>(t.stats.scuffs)}, {"washes", static_cast<float>(t.stats.washes)},
		{"luaMs", t.stats.costMs}, {"frames", static_cast<float>(t.stats.frames)},
		{"tracksOn", static_cast<float>(t.stats.tracksOn)},
		{"alive", static_cast<float>(t.prints.size() + t.shortMarks.size())}, {"scale", t.scale},
		{"walkers", static_cast<float>(s->Walkers(TrackKind::Prints))},
		{"hovers", static_cast<float>(s->Walkers(TrackKind::Scuff))},
		{"rotors", static_cast<float>(s->Walkers(TrackKind::Downwash))},
		{"treaders", static_cast<float>(s->Walkers(TrackKind::Treads))},
		{"cap", static_cast<float>(t.budget.cap)}, {"perFrame", static_cast<float>(t.budget.perStep)},
		{"fadeFar", s->FadeFar()}};
	lua_newtable(L);
	for (const auto& row : rows) LuaPushNamedNumber(L, row.name, row.value);
	LuaPushNamedBool(L, "fade", true);
	LuaPushNamedBool(L, "allIcons", s->EveryUnitIsAnIcon());
	return 1;
}

int LSteps(lua_State* L) {
	const System* s = System::Running();
	const int unit = luaL_checkint(L, 1);
	if (s == nullptr) return 0;
	const TrackState& t = s->Tracks();
	const auto slot = t.units.SlotOf(unit);
	if (slot == Core::DenseIndex::NONE || t.kind[slot] != static_cast<uint8_t>(TrackKind::Prints)) return 0;
	lua_newtable(L);
	const int legs = s->Legs(t.defId[slot]);     // one per leg, as the gadget; past the published feet a shared count
	for (int k = 0; k < legs; ++k) {
		lua_pushnumber(L, t.steps[k % Core::Fx::TRACK_FEET][slot]);
		lua_rawseti(L, -2, k + 1);     // DESIGN: legs from 1
	}
	return 1;
}

// Feet(): the foot contacts since the last call that the engine's unit effects did not take, flat:
// unit, x, y, z, size ("s", "m", "l" or "x"), legs, the leg's contact count; as GG.UnitFx.Foot takes them
int LFeet(lua_State* L) {
	System* s = System::Running();
	if (s == nullptr) return 0;
	std::vector<Contact>& feet = s->FeetForLua();
	if (feet.empty()) return 0;
	constexpr const char* SIZES[] = {"s", "m", "l", "x"};     // DESIGN: in the order of the size rows
	lua_newtable(L);
	int n = 0;
	const auto number = [L, &n](float v) {
		lua_pushnumber(L, v);
		lua_rawseti(L, -2, ++n);     // DESIGN: a flat list from 1
	};
	for (const Contact& c : feet) {
		number(static_cast<float>(c.unit));
		number(c.x);
		number(c.y);
		number(c.z);
		lua_pushstring(L, SIZES[std::min<int>(c.size, 3)]);     // DESIGN: the largest row's letter past it
		lua_rawseti(L, -2, ++n);     // DESIGN
		number(static_cast<float>(c.legs));
		number(static_cast<float>(c.step));
	}
	feet.clear();
	return 1;
}

int LTerrainStats(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const DressingState& d = s->Dressing();
	constexpr const char* TYPES[] = {"dirt", "gravel", "erosion", "shore", "outcrop", "tracks"};   // DESIGN: in the order of DressingType
	lua_newtable(L);
	LuaPushNamedNumber(L, "created", d.created);
	LuaPushNamedNumber(L, "dropped", d.dropped);
	lua_pushstring(L, "byType");
	lua_newtable(L);
	for (int i = 0; i < static_cast<int>(DressingType::Count); ++i) LuaPushNamedNumber(L, TYPES[i], d.byType[i]);
	lua_rawset(L, -3);     // DESIGN: the table under the key and value
	LuaPushNamedString(L, "biome", s->Biome().empty() ? "meadow" : s->Biome());
	LuaPushNamedBool(L, "done", d.done);
	return 1;
}

} // namespace

bool Active() { return System::Running() != nullptr; }

bool CanSubmitTextures(std::span<const std::string_view> textures) {
	const System* s = System::Running();
	return s != nullptr && s->CanSubmitTextures(textures);
}

uint32_t Submit(const DecalRequest& request) {
	System* s = System::Running();
	return s != nullptr ? s->Submit(request) : 0;
}

bool ScorchDeath(float x, float z, float size, float lifeS, float alpha) {
	System* s = System::Running();
	return s != nullptr && s->ScorchDeath(x, z, size, lifeS, alpha);
}

void PushFxDecalsBridge(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
	LuaPushRawNamedCFunc(L, "ScorchStats", LScorchStats);
	LuaPushRawNamedCFunc(L, "ScorchDeath", LScorchDeath);
	LuaPushRawNamedCFunc(L, "TrackStats", LTrackStats);
	LuaPushRawNamedCFunc(L, "Steps", LSteps);
	LuaPushRawNamedCFunc(L, "Feet", LFeet);
	LuaPushRawNamedCFunc(L, "TerrainStats", LTerrainStats);
}

// Rule::PushLua of the system
void System::PushLua(lua_State* L) { PushFxDecalsBridge(L); }

} // namespace KT1::FxDecals

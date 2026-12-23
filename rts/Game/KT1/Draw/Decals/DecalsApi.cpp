/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the API of the decal system and Spring.KT1.FxDecals (LUA-FREE D16; DecalsApi.h lists the calls).

#include "Game/KT1/Draw/Decals/DecalsApi.h"

#include "Game/KT1/Draw/Decals/DecalSystem.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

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

// TestDecal(x, z, size, cutoff, texture [, normalMap, nearCutoff]) -> handle | nil   (dev scenes: TER-008 decal cases)
int LTestDecal(lua_State* L) {
	System* s = System::Running();
	if (s == nullptr) return 0;
	DecalRequest r;
	r.x = luaL_checknumber(L, 1);
	r.z = luaL_checknumber(L, 2);
	r.halfX = r.halfZ = luaL_checknumber(L, 3) * 0.5f;
	r.cutoff = luaL_checknumber(L, 4);
	std::snprintf(r.texture, sizeof(r.texture), "%s", luaL_checkstring(L, 5));
	r.normalMap = luaL_optboolean(L, 6, false) ? 1 : 0;
	r.nearCutoff = luaL_optfloat(L, 7, 0);
	r.alpha = 1.0f;
	const uint32_t handle = s->TestDecal(r);
	if (handle == 0) return 0;
	lua_pushnumber(L, handle);
	return 1;
}

// Drawn(handle) -> bool | nil (false: hidden by its cut-off), zoom elmos of the last cut-off pass (-1 before the first)
int LDrawn(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const auto drawn = CutDecalDrawn(s->Dressing(), static_cast<uint32_t>(luaL_checknumber(L, 1)));
	if (drawn) lua_pushboolean(L, *drawn); else lua_pushnil(L);
	lua_pushnumber(L, s->LastZoom());
	return 2;
}

constexpr float ELMOS_PER_MU = 8.0f;     // REQ CAM-001 v5 Units (map units x 8 = elmos)

const char* KindName(MarkKind kind) {
	switch (kind) {
		case MarkKind::Scorch: return "scorch";
		case MarkKind::Death: return "death";
		case MarkKind::Weapon: return "weapon";
		case MarkKind::Print: return "print";
		case MarkKind::Scuff: return "scuff";
		case MarkKind::Wash: return "wash";
		case MarkKind::Dressing: return "dressing";
		case MarkKind::Crater: return "crater";
	}
	return "other";
}

void PushInfo(lua_State* L, uint32_t handle, const DecalInfo& d) {
	lua_newtable(L);
	LuaPushNamedNumber(L, "handle", static_cast<float>(handle));
	LuaPushNamedString(L, "kind", KindName(d.kind));
	LuaPushNamedNumber(L, "x", d.x);
	LuaPushNamedNumber(L, "z", d.z);
	LuaPushNamedNumber(L, "size", d.size);
	LuaPushNamedNumber(L, "cutoff", d.cutoff);
	LuaPushNamedNumber(L, "cutoffMu", d.cutoff / ELMOS_PER_MU);
	LuaPushNamedNumber(L, "life", d.lifeS);
}

float Dist2(const DecalInfo& d, float x, float z) { return (d.x - x) * (d.x - x) + (d.z - z) * (d.z - z); }

// Group(name) -> live map decal handles in authored order, or nil for an unknown group.
int LGroup(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const auto& groups = s->Dressing().groups;
	const auto at = groups.find(luaL_checkstring(L, 1));
	if (at == groups.end()) return 0;
	lua_newtable(L);
	int n = 0;
	for (const uint32_t handle : at->second) {
		if (!s->Decals().Infos().contains(handle)) continue;
		lua_pushnumber(L, handle);
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}

// Info(handle) or Info(x, z) -> { handle, kind, x, z, size, cutoff, cutoffMu, life } | nil   (RND-006 R3 to R4a reads; the
// nearest decal to x, z when two numbers are given; size and cutoff in elmos, cutoffMu in map units, life in seconds)
int LInfo(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const auto& infos = s->Decals().Infos();
	if (lua_gettop(L) >= 2) {     // DESIGN: x, z
		const float x = luaL_checkfloat(L, 1), z = luaL_checkfloat(L, 2);
		const std::pair<const uint32_t, DecalInfo>* best = nullptr;
		for (const auto& entry : infos)
			if (!entry.second.concealed && (best == nullptr || Dist2(entry.second, x, z) < Dist2(best->second, x, z))) best = &entry;
		if (best == nullptr) return 0;
		PushInfo(L, best->first, best->second);
		return 1;
	}
	const auto at = infos.find(static_cast<uint32_t>(luaL_checknumber(L, 1)));
	if (at == infos.end() || at->second.concealed) return 0;
	PushInfo(L, at->first, at->second);
	return 1;
}

// Near(x, z, r) -> { info, ... } nearest first: every live decal whose middle lies within r elmos
int LNear(lua_State* L) {
	const System* s = System::Running();
	if (s == nullptr) return 0;
	const float x = luaL_checkfloat(L, 1), z = luaL_checkfloat(L, 2), r = luaL_checkfloat(L, 3);
	std::vector<std::pair<float, const std::pair<const uint32_t, DecalInfo>*>> found;
	for (const auto& entry : s->Decals().Infos()) {
		if (entry.second.concealed) continue;
		const float d2 = Dist2(entry.second, x, z);
		if (d2 <= r * r) found.emplace_back(d2, &entry);
	}
	std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
		return a.first != b.first ? a.first < b.first : a.second->first < b.second->first;
	});
	lua_createtable(L, static_cast<int>(found.size()), 0);
	for (size_t i = 0; i < found.size(); ++i) {
		PushInfo(L, found[i].second->first, found[i].second->second);
		lua_rawseti(L, -2, static_cast<int>(i) + 1);     // DESIGN: a list from 1
	}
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

bool Lay(const Core::Fx::Scorch& mark) {
	System* s = System::Running();
	return s != nullptr && s->Lay(mark);
}

void PushFxDecalsBridge(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;     // draw state: nothing for synced code
	LuaPushRawNamedCFunc(L, "ScorchStats", LScorchStats);
	LuaPushRawNamedCFunc(L, "ScorchDeath", LScorchDeath);
	LuaPushRawNamedCFunc(L, "TrackStats", LTrackStats);
	LuaPushRawNamedCFunc(L, "Steps", LSteps);
	LuaPushRawNamedCFunc(L, "Feet", LFeet);
	LuaPushRawNamedCFunc(L, "TerrainStats", LTerrainStats);
	LuaPushRawNamedCFunc(L, "TestDecal", LTestDecal);
	LuaPushRawNamedCFunc(L, "Drawn", LDrawn);
	LuaPushRawNamedCFunc(L, "Group", LGroup);
	LuaPushRawNamedCFunc(L, "Info", LInfo);
	LuaPushRawNamedCFunc(L, "Near", LNear);
}

// Rule::PushLua of the system
void System::PushLua(lua_State* L) { PushFxDecalsBridge(L); }

} // namespace KT1::FxDecals

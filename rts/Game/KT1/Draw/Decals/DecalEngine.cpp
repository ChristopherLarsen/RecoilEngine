/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the engine's ground decals and what else the decal system asks of the engine (LUA-FREE D16;
// DecalSystem.h). Each call does what the Spring call of the same name does (Lua/LuaUnsyncedCtrl.cpp, LuaSyncedRead.cpp).

#include "Game/KT1/Draw/Decals/DecalSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Game/Camera.h"
#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/HudData.h"
#include "Lua/LuaParser.h"
#include "Map/MapParser.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/Decals/GroundDecal.h"
#include "Rendering/Env/IGroundDecalDrawer.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Sim/Misc/GlobalSynced.h"   // KT1 lint: allow draw-sim-include the step number, read only
#include "Sim/Misc/TeamHandler.h"    // KT1 lint: allow draw-sim-include validate the local viewing army
#include "Sim/Units/UnitHandler.h"     // KT1 lint: allow draw-sim-include the tread switch takes the unit itself
#include "Map/Ground.h"
#include "ScorchBox.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/VFSHandler.h"

namespace KT1::FxDecals {
namespace {

// DESIGN: Creg saves both user vectors. Reserve this tag in vector 1 only for marks
// that PlaceTerrain regenerates (also read by GroundDecalsVertProg.glsl).
constexpr float MAP_DRESSING_TAG = -20009.0f;
// DESIGN: the same field of a mark that passes, with the step it is gone by in y: our handles are not saved, so after a
// load nobody else knows its life. One that stays for good has no tag.
constexpr float PASSING_TAG = -20010.0f;

float StepNow() { return static_cast<float>(std::max(gs->frameNum, 0)); }
float GoneBy(float lifeS) { return StepNow() + lifeS * static_cast<float>(Core::Rate::StepsPerSecond()); }

// Spring.SetGroundDecalPosAndDims: the corners round the middle, and the projection height
void Place(GroundDecal& d, float x, float z, float halfX, float halfZ) {
	const float2 mid(x, z);
	d.posTL = mid + float2(-halfX, -halfZ);
	d.posTR = mid + float2(halfX, -halfZ);
	d.posBR = mid + float2(halfX, halfZ);
	d.posBL = mid + float2(-halfX, halfZ);
	d.height = std::sqrt(halfX * halfX + halfZ * halfZ);
}

template<class Drawer> void Fade(Drawer* drawer, float nearDist, float farDist) {
	if constexpr (requires { drawer->SetDistanceFade(nearDist, farDist, true); })
		drawer->SetDistanceFade(nearDist, farDist, true);
}

} // namespace

bool EngineDecals::Apply(const DecalRequest& r) {
	if (groundDecals == nullptr) return false;
	if (r.op == DecalOp::Create) {
		const uint32_t id = groundDecals->CreateLuaDecal();
		if (id == 0) return false;
		const std::string name = r.texture;
		if (!groundDecals->SetDecalTexture(id, name, true)) {
			groundDecals->DeleteLuaDecal(id);
			return false;
		}
		const TerrainDecalType terrainType = static_cast<TerrainDecalType>(r.terrainType);
		const bool normalLane = terrainType == TerrainDecalType::Normals || terrainType == TerrainDecalType::WaterNormals
			|| terrainType == TerrainDecalType::AlphaNormals;     // TER-008: the types made for a normal image
		if (r.normalTexture[0] != 0)
			groundDecals->SetDecalTexture(id, std::string(r.normalTexture), false);     // explicit beats <texture>_normal
		else if (r.normalMap != 0 || normalLane)
			groundDecals->SetDecalTexture(id, name + "_normal", false);
		GroundDecal* d = groundDecals->GetDecalById(id);
		if (d == nullptr) return false;
		Place(*d, r.x, r.z, r.halfX, r.halfZ);
		if (const auto height = BlastBoxHeight(r, [](float x, float z) { return CGround::GetHeightReal(x, z, false); })) {
			d->height = *height;
			d->forcedNormal = float3(0.0f, 1.0f, 0.0f);
		}
		if (r.mapDressing)
			d->userDefined[1] = float4(MAP_DRESSING_TAG, WaterOnly(terrainType) ? 1.0f : 0.0f, r.minAlpha, TerrainMaskThreshold(terrainType));
		else if (r.lifeS > 0.0f && r.alphaFalloff <= 0.0f)
			d->userDefined[1] = float4(PASSING_TAG, GoneBy(r.lifeS), 0.0f, 0.0f);
		d->rot = r.rotation;
		d->alpha = r.alpha;
		d->alphaFalloff = r.alphaFalloff / GAME_SPEED;     // KT1 lint: allow frame-literal the engine stores a loss per frame, as its Lua call does
		d->tintColor = SColor{float4(r.tint[0], r.tint[1], r.tint[2], r.tint[3])};
		if (r.zoomFade != 0) d->userDefined[0].x = 1.0f;     // DESIGN: gfx_tracks.lua's fade flag, user data 0 x
		if (terrainType == TerrainDecalType::Glow)
			d->glow = r.glow > 0.0f ? r.glow : 1.0f;     // TER-008: Glow takes the main image, independent of normal alpha
		if (r.cutoff > 0.0f) {     // RND-006 R3: its own cut-off (user data 0 y), against the camera zoom (0 z; SupComDecalCut.h)
			d->userDefined[0].y = r.cutoff;
			d->userDefined[0].z = 1.0f;     // DESIGN: the flag's value
			d->userDefined[0].w = r.fadeFraction;     // TER-008: its fade's start; 0: the shader's global
		}
		ids[r.handle] = id;
		infos[r.handle] = {r.kind, r.x, r.z, 2.0f * std::max(r.halfX, r.halfZ), r.cutoff, r.lifeS};     // DESIGN: half sides
		return true;
	}
	const auto at = ids.find(r.handle);
	if (at == ids.end()) return false;
	if (r.op == DecalOp::Remove) {
		groundDecals->DeleteLuaDecal(at->second);
		ids.erase(at);
		infos.erase(r.handle);
		return true;
	}
	GroundDecal* d = groundDecals->GetDecalById(at->second);
	if (d == nullptr) return false;
	d->alpha = r.alpha;
	if (r.lifeS > 0.0f && d->userDefined[1].x == PASSING_TAG) d->userDefined[1].y = GoneBy(r.lifeS);
	if (r.kind == MarkKind::Scorch) infos[r.handle].concealed = r.alpha <= 0.0f;
	return true;
}

void EngineDecals::Run(DecalOutput& out) {
	for (const DecalRequest& r : out.requests) Apply(r);
	out.requests.clear();
}

void EngineDecals::RemoveAll() {
	if (groundDecals != nullptr)
		for (const auto& [handle, id] : ids) groundDecals->DeleteLuaDecal(id);     // draw only: the order does not show
	ids.clear();
	infos.clear();
}

namespace Engine {

void DropRestoredTerrain() {
	if (groundDecals == nullptr) return;
	// Creg restores the instances, but not our handles. DeleteLuaDecal marks them invalid in place.
	// Keep saved tracks, scorch marks and script decals, which are not generated by PlaceTerrain.
	for (const GroundDecal& d : groundDecals->GetAllDecals()) {
		if (d.info.type == static_cast<uint8_t>(GroundDecal::Type::DECAL_LUA) && d.userDefined[1].x == MAP_DRESSING_TAG)
			groundDecals->DeleteLuaDecal(d.info.id);
	}
}

// the marks of a loaded match pale evenly to the step they would have been gone by; those past it go now
void FadeRestoredMarks() {
	if (groundDecals == nullptr) return;
	const float now = StepNow();
	for (const GroundDecal& d : groundDecals->GetAllDecals()) {
		if (d.info.type != static_cast<uint8_t>(GroundDecal::Type::DECAL_LUA) || d.userDefined[1].x != PASSING_TAG) continue;
		const float left = d.userDefined[1].y - now;
		const float alpha = d.alpha - (now - d.createFrameMax) * d.alphaFalloff;     // a second load: it was fading already
		if (left <= 0.0f || alpha <= 0.0f) {
			groundDecals->DeleteLuaDecal(d.info.id);
			continue;
		}
		GroundDecal* mark = groundDecals->GetDecalById(d.info.id);
		if (mark == nullptr) continue;
		mark->alpha = alpha;
		mark->alphaFalloff = alpha / left;
		mark->createFrameMin = mark->createFrameMax = now;
	}
}

std::vector<std::string> KnownTextures() {
	return groundDecals != nullptr ? groundDecals->GetDecalTextures(true) : std::vector<std::string>();
}

std::string MapBiome(const std::string& fallback) {
	std::vector<std::uint8_t> bytes;
	const int loaded = vfsHandler != nullptr && gameSetup != nullptr
		? vfsHandler->LoadFileInArchiveOf("mapconfig/map_meta.json", gameSetup->MapFileName(), bytes, CVFSHandler::Section::Map)
		: -1;
	if (loaded >= 0) {
		if (loaded == 0 || bytes.empty()) return fallback;
		const auto text = std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
		std::string error;
		Data::Node root;
		if (!Data::ReadObject(text, root, error)
				|| std::count(root.keys.begin(), root.keys.end(), "biome") != 1) return fallback;
		const Data::Node* biome = root.Find("biome");
		return biome != nullptr && biome->kind == Data::Node::Kind::String ? biome->text : fallback;
	}
	return fallback;
}

std::vector<RateRow> GameRates(float fallback) {
	const Data::Node* root = HudData::Table("gamedata/render_values");
	const Data::Node* classList = root == nullptr ? nullptr : root->Find("SIZE_CLASSES");
	const Data::Node* rates = root == nullptr ? nullptr : root->Find("DECAL_RATE");
	if (classList == nullptr) return {};
	std::vector<int> classes;
	std::vector<RateRow> given;
	for (const Data::Node& item : classList->items) {
		float size = 0.0f, rate = fallback;
		if (Data::ReadNumber(item.text, size) != Data::NumberError::Ok) continue;
		classes.push_back(static_cast<int>(size));
		const Data::Node* row = rates == nullptr ? nullptr : rates->Find(item.text);
		if (row != nullptr && Data::ReadNumber(row->text, rate) == Data::NumberError::Ok) given.push_back({classes.back(), rate});
	}
	return RateRows(classes, given, fallback);
}

bool MapNumber(const std::string& key, float& value) {
	MapParser parser(gameSetup->MapFileName());     // as the engine reads the map's info, the map options with it
	if (!parser.IsValid()) return false;
	const LuaTable root = parser.GetRoot();
	if (!root.KeyExists(key)) return false;
	value = root.GetFloat(key, value);
	return true;
}

int Observer() {
	if (gu == nullptr) return -2;
	if (gu->spectatingFullView) return -1;
	return teamHandler.IsValidAllyTeam(gu->myAllyTeam) ? gu->myAllyTeam : -2;
}

bool SpotSeen(float x, float y, float z) {
	const int observer = Observer();
	return observer == -1 || (observer >= 0 && DrawSight::PosSeenBy(observer, float3(x, y, z)));
}

bool DecalsOn() { return configHandler == nullptr || !configHandler->IsSet("GroundDecals") || configHandler->GetInt("GroundDecals") != 0; }

void SetTreads(int32_t unit, bool on) {
	CUnit* u = unitHandler.GetUnit(unit);
	if (u != nullptr && groundDecals != nullptr) groundDecals->SetUnitLeaveTracks(u, on);
}

void SetFade(float nearDist, float farDist) {
	if (groundDecals != nullptr) Fade(groundDecals, nearDist, farDist);
}

static const CMapInfo::TerrainType* TerrainAt(float x, float z) {
	if (mapInfo == nullptr || readMap == nullptr || mapDims.hmapx <= 0 || mapDims.hmapy <= 0) return nullptr;
	// A type map cell spans two squares. Clamp each axis before flattening the index.
	const int ix = std::min(mapDims.hmapx - 1, static_cast<int>(std::clamp(x, 0.0f, float3::maxxpos) / (SQUARE_SIZE * 2)));
	const int iz = std::min(mapDims.hmapy - 1, static_cast<int>(std::clamp(z, 0.0f, float3::maxzpos) / (SQUARE_SIZE * 2)));
	return &mapInfo->terrainTypes[readMap->GetTypeMapSynced()[mapDims.hmapx * iz + ix]];
}

std::string_view TerrainName(float x, float z) {
	const auto* type = TerrainAt(x, z);
	return type != nullptr ? std::string_view(type->name) : std::string_view{};
}

bool TakesTracks(float x, float z) {
	const auto* type = TerrainAt(x, z);
	return type != nullptr && type->receiveTracks;
}

bool InView(float x, float y, float z, float radius) { return camera != nullptr && camera->InView(float3(x, y, z), radius); }

bool ConfigNumber(const std::string& key, float& value) {
	if (configHandler == nullptr || !configHandler->IsSet(key)) return false;
	const std::string text = configHandler->GetString(key);
	char* end = nullptr;
	const float read = std::strtof(text.c_str(), &end);
	if (end == text.c_str()) return false;
	value = read;
	return true;
}

bool AllIconsTold() {
	float told = 0.0f;
	return ConfigNumber("KT1AllIcons", told) && told != 0.0f;
}

bool ModNumber(const std::string& key, float& value) {
	const auto& options = CGameSetup::GetModOptions();
	const auto at = options.find(key);
	if (at == options.end() || at->second.empty()) return false;
	char* end = nullptr;
	const float read = std::strtof(at->second.c_str(), &end);
	if (end == at->second.c_str()) return false;
	value = read;
	return true;
}

} // namespace Engine

} // namespace KT1::FxDecals

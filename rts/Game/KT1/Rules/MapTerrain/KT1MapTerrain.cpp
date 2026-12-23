/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: MapTerrain (version 1). The game's changes to the ground of a map.
//
// Switch:     mod option kt1_mapterrain = 1 (default) / 0 / check
// Config:     data/kt1/map_terrain.json (Rules/Common/MapOverlay.h), one row per map
// Allow:      AllowCommand: a player's build, move, patrol, fight or attack order outside the playable rectangle;
//             a move, patrol, fight or attack order onto a blocking terrain type (05-036)
// State:      the playable rectangle (saved; it can change in play). Start wrecks are features: the engine saves them
//             and a loaded game places none again.
// Lua:        Spring.KT1.MapTerrain.SetPlayable(x0, z0, x1, z1) (synced), GetPlayable(), GetTerrainOffset(x, z)
// Rule:       05-014/05-027 orders stay inside the playable rectangle, which a script may change; it is published as
//             game params playX0, playZ0, playX1, playZ1 (the camera reads them).
//             05-031/05-035/05-036 zones paint their own terrain type, with a speed factor (0 blocks) and a name that
//             other rules read (Lifecycle terrain_health, the ground effects).
//             Start wrecks: the row's "wrecks" are made once, on the first sim frame, as reclaimable features at
//             full value (the original's scenario WRECKAGE group).
// Determinism: zones and start wrecks in file order.
// Doc:        game-build docs/decisions/PORT05-2026-12-11.md

#include "Game/KT1/Core/Move/CrowdCache.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/TerrainTypes/StartWrecks.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Phases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/MapOverlay.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Sim/Objects/SolidObject.h"
#include "Sim/Path/IPathManager.h"
#include "Map/Ground.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "Sim/Units/BuildInfo.h"
#include "Sim/Units/CommandAI/Command.h"

#include <algorithm>
#include <span>
#include <vector>

namespace KT1 {
namespace {

using Core::SimHost::Phase;

constexpr const char* NAME = "MapTerrain";
constexpr uint32_t SAVE_VERSION = 1;          // DESIGN: bump when the saved fields change
constexpr int FIRST_TYPE = 200;               // DESIGN: maps use the low indices; zones take these
constexpr int TYPE_CELL = SQUARE_SIZE * 2;    // DESIGN: the type map is at half resolution
constexpr float MIDDLE = 0.5f;                // DESIGN: the centre of a cell
constexpr int RECT = 4;                       // DESIGN: x0, z0, x1, z1
static_assert(Core::TerrainTypes::CMD_MOVE == CMD_MOVE);       // the Core gate's ids are the engine's
static_assert(Core::TerrainTypes::CMD_PATROL == CMD_PATROL);
static_assert(Core::TerrainTypes::CMD_FIGHT == CMD_FIGHT);
static_assert(Core::TerrainTypes::CMD_ATTACK == CMD_ATTACK);

class MapTerrain : public Rule {
public:
	MapTerrain() : Rule({NAME, 1, true, "", true, true, false, Core::Registry::Persist::Saved}) {}

	~MapTerrain() override { Core::TerrainTypes::PathBounds() = {}; }

	void Start() override {
		FillCoreTable();   // outside the Write gate (see FillCoreTable)
		const MapOverlay::Row& row = MapOverlay::Current();
		std::fill_n(play, RECT, 0.0f);
		changed = false;
		SetLimits(row.playable);
		UpdatePathBounds();
		painted = false;
		published = false;
		wrecksPlaced = false;
		Phases::Add(NAME, Phase::FrameStart, 0, 0, [this](const SimContext& c) {
			if (!painted) {
				painted = true;
				FillCoreTable();   // before the Write: in check mode Write is skipped, this fill is not
				c.Write([this]() { Paint(); });
			}
			if (!published) {
				published = true;
				Publish();
			}
			if (!wrecksPlaced) {
				wrecksPlaced = true;
				c.Write([]() { PlaceWrecks(); });
			}
		});
		AllowChain::AddCommand(NAME, 0, [this](const CUnit*, const Command& c, int player, bool fromSynced, bool fromLua, Faked) {
			// a player's order reaches the unit as synced too: told apart by its player, and by not coming from a script
			if (player >= 0 && !fromLua) return PlayerAllowed(c);
			return fromSynced || Allowed(c);
		});
	}

	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		for (float v : play) out.F32(v);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != SAVE_VERSION) return false;
		float restored[RECT];
		for (float& v : restored) v = in.F32();
		if (!in.Ok() || !in.AtEnd()) return false;
		// If the saved script cleared the map's initial limit, republish the full area for the camera.
		const bool wasBounded = Bounded();
		if (!SetLimits(restored)) return false;
		changed = changed || wasBounded;
		UpdatePathBounds();
		FillCoreTable();   // rebuilt on load, as the painted type map is (neither is saved)
		painted = false;   // the type table is not in a saved game
		published = false;
		wrecksPlaced = true;   // the saved game holds them (or what is left of them) as features
		return in.Ok();
	}

	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "SetPlayable", LSetPlayable);
		LuaPushRawNamedCFunc(L, "GetPlayable", LGetPlayable);
		LuaPushRawNamedCFunc(L, "GetTerrainOffset", LGetTerrainOffset);
	}

private:
	bool SetLimits(const float (&v)[RECT]) {
		return Core::TerrainTypes::SetLimits(play, v, mapDims.mapx * SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE);
	}

	void UpdatePathBounds() const {
		Core::TerrainTypes::PathBounds() = {SwitchMode() == Mode::On && Bounded(), play[0], play[1], play[2], play[3]};
	}

	bool Bounded() const { return play[2] > play[0] && play[3] > play[1]; }

	bool PlayerAllowed(const Command& c) const {
		if (!Bounded()) return true;
		std::vector<float> params;
		for (int i = 0; i < c.GetNumParams(); ++i) params.push_back(c.GetParam(i));
		return Core::TerrainTypes::PlayerOrderInside({true, play[0], play[1], play[2], play[3]}, c.GetID(), params);
	}

	// the gate decision itself is Core::TerrainTypes::OrderAllowed (tested engine-free); this only hands it the
	// command's id and position (params are x, y, z, read only when there are 3) and the playable rectangle
	bool Allowed(const Command& c) const {
		const int numParams = c.GetNumParams();
		float x = 0, z = 0;
		if (numParams >= 3) {
			x = c.GetParam(0);
			z = c.GetParam(2);
		}
		const Core::TerrainTypes::PlayableRect playable{Bounded(), play[0], play[1], play[2], play[3]};
		if (playable.bounded && c.GetID() < 0 && numParams >= 3) {
			const BuildInfo site(c);
			if (site.def == nullptr || !playable.FitsSite(x, z, site.GetXSize() * SQUARE_SIZE * MIDDLE,
				site.GetZSize() * SQUARE_SIZE * MIDDLE)) return false;
		}
		return Core::TerrainTypes::OrderAllowed(Core::TerrainTypes::SharedTable(), TypeGrid(), mapDims.hmapx,
			mapDims.hmapy, TYPE_CELL, c.GetID(), numParams, x, z, playable);
	}

	// the synced type map as a span, empty before a map is read
	std::span<const uint8_t> TypeGrid() const {
		if (readMap == nullptr) return {};
		const uint8_t* types = readMap->GetTypeMapSynced();
		if (types == nullptr) return {};
		return {types, static_cast<size_t>(mapDims.hmapx) * static_cast<size_t>(mapDims.hmapy)};
	}

	float TerrainOffsetAt(float x, float z) const {
		return Core::TerrainTypes::OffsetAt(Core::TerrainTypes::SharedTable(), TypeGrid(), mapDims.hmapx, mapDims.hmapy,
			Core::TerrainTypes::PointCell(x, TYPE_CELL), Core::TerrainTypes::PointCell(z, TYPE_CELL));
	}

	void Publish() const {
		if (!Bounded() && !changed) return;   // a map with no rectangle publishes nothing
		const float w = mapDims.mapx * SQUARE_SIZE, h = mapDims.mapy * SQUARE_SIZE;
		Doors::GameParam("playX0", Bounded() ? play[0] : 0.0f);
		Doors::GameParam("playZ0", Bounded() ? play[1] : 0.0f);
		Doors::GameParam("playX1", Bounded() ? play[2] : w);
		Doors::GameParam("playZ1", Bounded() ? play[3] : h);
	}

	// The Core terrain type table: reset, then one row per zone at the index Paint gives it (FIRST_TYPE, in file
	// order). Called unconditionally from Start, Load and the FrameStart callback before the Write — never from
	// inside c.Write: in check mode Write is skipped (SimContext.h), but this shadow state is what the check-mode
	// readers (this rule's own compared AllowCommand, Lifecycle's terrain health, Wrecks' ground, GetTerrainOffset)
	// depend on, so it must be modelled outside the Write gate. Only the engine writes stay in Paint's Write.
	static void FillCoreTable() {
		Core::TerrainTypes::ResetSharedTable();
		const MapOverlay::Row& row = MapOverlay::Current();
		int index = FIRST_TYPE;
		for (const MapOverlay::Zone& zone : row.zones) {
			if (index >= CMapInfo::NUM_TERRAIN_TYPES) break;
			Core::TerrainTypes::SharedTable()[index] = {zone.type, static_cast<uint8_t>(index), Core::TerrainTypes::Blocks(zone.blocking, zone.speed),
				zone.height_offset, zone.health_per_second};
			++index;
		}
	}

	// engine writes only (the type map cells, the painted terrain types and their speed mod): runs inside c.Write,
	// so in check mode none of it happens — the Core table above is filled regardless
	static void Paint() {
		const MapOverlay::Row& row = MapOverlay::Current();
		uint8_t* types = readMap->GetTypeMapSynced();
		++Core::Move::terrainVersion; // a gap test remembered before this is dropped
		int index = FIRST_TYPE;
		for (const MapOverlay::Zone& zone : row.zones) {
			if (index >= CMapInfo::NUM_TERRAIN_TYPES) break;
			auto& type = const_cast<CMapInfo::TerrainType&>(mapInfo->terrainTypes[index]);   // KT1 lint: allow direct-write inside c.Write
			type.name = zone.type;
			const bool blocked = Core::TerrainTypes::SharedTable()[index].blocking;
			type.tankSpeed = type.kbotSpeed = type.hoverSpeed = blocked ? 0.0f : zone.speed;
			type.shipSpeed = blocked ? 0.0f : 1.0f;
			type.receiveTracks = true;
			const int x0 = std::max(0, static_cast<int>((zone.x - zone.radius) / TYPE_CELL));
			const int z0 = std::max(0, static_cast<int>((zone.z - zone.radius) / TYPE_CELL));
			const int x1 = std::min(mapDims.hmapx - 1, static_cast<int>((zone.x + zone.radius) / TYPE_CELL));
			const int z1 = std::min(mapDims.hmapy - 1, static_cast<int>((zone.z + zone.radius) / TYPE_CELL));
			for (int z = z0; z <= z1; ++z) {
				for (int x = x0; x <= x1; ++x) {
					const float dx = (x + MIDDLE) * TYPE_CELL - zone.x, dz = (z + MIDDLE) * TYPE_CELL - zone.z;
					if (dx * dx + dz * dz <= zone.radius * zone.radius) types[z * mapDims.hmapx + x] = static_cast<uint8_t>(index);
				}
			}
			// Invalidate the painted rectangle once, including on maps with terrain deformation disabled.
			if (x0 <= x1 && z0 <= z1)
				pathManager->TerrainChange(2 * x0, 2 * z0, 2 * x1 + 1, 2 * z1 + 1, TERRAINCHANGE_TYPEMAP_SPEED_VALUES);
			++index;
		}
	}

	// engine writes only, inside c.Write: the row's start wrecks as features with no team, at full value
	static void PlaceWrecks() {
		int refused = 0;
		const std::vector<Core::TerrainTypes::WreckPlacement> plan = Core::TerrainTypes::PlanStartWrecks(
			MapOverlay::Current().wrecks, mapDims.mapx * SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE, &refused);
		for (const Core::TerrainTypes::WreckPlacement& w : plan) {
			const FeatureDef* def = featureDefHandler->GetFeatureDef(w.feature, false);
			if (def == nullptr) {
				++refused;
				continue;
			}
			FeatureLoadParams params;
			params.parentObj = nullptr;
			params.unitDef = nullptr;
			params.featureDef = def;
			params.pos = float3(w.x, CGround::GetHeightReal(w.x, w.z), w.z);
			params.speed = ZeroVector;
			params.featureID = -1;
			params.teamID = -1;
			params.allyTeamID = -1;
			params.heading = static_cast<short>(w.heading);
			params.facing = GetFacingFromHeading(params.heading);
			params.wreckLevels = 0;
			params.smokeTime = 0;
			CFeature* f = featureHandler.LoadFeature(params);   // KT1 lint: allow direct-write inside c.Write
			if (f == nullptr) {
				++refused;
				continue;
			}
			f->defResources.metal = f->resources.metal = w.metal;      // KT1 lint: allow direct-write inside c.Write
			f->defResources.energy = f->resources.energy = w.energy;   // KT1 lint: allow direct-write inside c.Write
			f->reclaimLeft = 1.0f;                                     // KT1 lint: allow direct-write inside c.Write
			if (w.health > 0) f->maxHealth = f->health = w.health;    // KT1 lint: allow direct-write inside c.Write
		}
		if (refused > 0) LOG_L(L_WARNING, "[KT1 MapTerrain] %d start wreck(s) not placed", refused);
	}

	static MapTerrain* Self(lua_State* L) {
		Rule* r = Registry::Get().Find(NAME);
		return r != nullptr && r->Enabled() ? static_cast<MapTerrain*>(r) : nullptr;
	}
	static int LSetPlayable(lua_State* L) {
		MapTerrain* self = Self(L);
		if (self == nullptr || !CLuaHandle::GetHandleSynced(L)) return 0;
		float next[RECT];
		for (int i = 0; i < RECT; ++i) next[i] = luaL_checkfloat(L, i + 1);
		if (!self->SetLimits(next)) return 0;
		self->UpdatePathBounds();
		self->changed = true;
		self->published = false;
		return 0;
	}
	static int LGetPlayable(lua_State* L) {
		const MapTerrain* self = Self(L);
		if (self == nullptr || !self->Bounded()) return 0;
		for (float v : self->play) lua_pushnumber(L, v);
		return RECT;
	}
	static int LGetTerrainOffset(lua_State* L) {
		const MapTerrain* self = Self(L);
		const float x = luaL_checkfloat(L, 1), z = luaL_checkfloat(L, 2);   // DESIGN: world x, z, truncated to a cell
		lua_pushnumber(L, self != nullptr ? self->TerrainOffsetAt(x, z) : 0.0f);
		return 1;
	}

	float play[RECT] = {0, 0, 0, 0};
	bool painted = false;
	bool published = false;
	bool changed = false;
	bool wrecksPlaced = false;
};

} // namespace

KT1_REGISTER_SYSTEM(MapTerrain, 4855, MapTerrain)

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: FxDecals (version 1). Scorch marks from explosions, the decals laid on the terrain at game start with
// their zoom cut-offs, and what units leave on the ground: footprints, hover scuffs, downwash rings and the engine's
// tread tracks (LUA-FREE D16).
//
// Replaces:   LuaRules/Gadgets/gfx_scorch.lua (unsynced half), gfx_terrain_decals.lua and gfx_tracks.lua
// Switch:     mod option kt1_fxdecals (empty: the family's, kt1_fam_effects), default off. Unsynced: ground decals only.
// Config:     data/kt1/fxdecals.json (DecalSystem.h FxDecalsConfig; absent: its values); data/kt1/fxroster.json is not read
// Reads:      DrawView, FrameFacts, the EFFECTS family's snapshots (Core/FxEvents/FxSamples.h: the fxevents system must
//             be on) and its Scorch events
// Draws:      nothing itself: Genesis makes, changes and removes engine ground decals
// Lua:        Spring.KT1.FxDecals (DecalsApi.h)
// Timer:      KT1::FxDecals
// Doc:        game-build docs/engine/rules/fxdecals.md

#include "Game/KT1/Draw/Decals/DecalSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Host/ViewDoor/ViewDoor.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/MapOverlay.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/Decals/SupComDecalCut.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace FxDecals {
namespace {

constexpr const char* NAME = "FxDecals";
constexpr int DRAW_ORDER = 6300;          // DESIGN: the system's run order is also its place among the draw systems
constexpr size_t EVENTS_MAX = 1024;       // DESIGN: scorch events kept while no frame is drawn; later ones are dropped
constexpr float SAMPLES_DUE_S = 5.0f;     // DESIGN: no samples this long into a game is reported once
constexpr float CATCH_UP_S = 1.0f;        // DESIGN: steps older than this are not made up after a long frame (as UnitFx)
constexpr size_t UNSEEN_MAX = 512;        // DESIGN: marks waiting for sight; the oldest goes first
constexpr const char* BIOMES[] = {"meadow", "tundra", "dunes", "badlands", "ember", "lunar"};   // DESIGN: our biomes, in gfx_terrain_decals.lua's order
constexpr int SCORCH_BIOMES = 5;          // DESIGN: gfx_scorch.lua's biomes (lunar has none: it takes the first's)
constexpr int SCARS_PER_BIOME = 4;        // DESIGN: ScorchConfig::texture_format

int BiomeNumber(const std::string& name) {     // 1 meadow .. 6 lunar; 0: not one of them
	for (int i = 0; i < static_cast<int>(std::size(BIOMES)); ++i)
		if (name == BIOMES[i]) return i + 1;
	return 0;
}

} // namespace

System::System() : Rule({NAME, 1, false, "LuaRules/Gadgets/gfx_scorch.lua", false, false}) {}

Data::Report System::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return Data::ParseInto(text, strictness, config);
}

void System::Start() {
	events.reserve(EVENTS_MAX);
	DrawPhases::Add(this);
	DisplaySink::Listen<Core::Fx::Scorch>([this](const Core::Fx::Scorch& m) {
		if (Enabled() && events.size() < EVENTS_MAX) events.push_back(m);
	});
}

void System::ConfigReloaded() { Kill(); }     // the next Prepare lays everything again from the new values

const char* System::Name() const { return NAME; }
unsigned System::Phases() const { return PhaseBit(DrawPhase::Genesis); }
int System::Order() const { return DRAW_ORDER; }

void System::Resumed() { Kill(); }            // the marks made before the pause are of that time

void System::Draw(const DrawContext& ctx) {
	if (ctx.phase == DrawPhase::Genesis) Genesis(ctx);
}

// the gadgets' shutdown: every mark goes, and units get their tread tracks back
void System::Kill() {
	if (icons.allIcons && fadeFar >= 0.0f) {     // the engine's own marks and tread tracks show again
		icons.allIcons = false;
		ApplyFade(false);
	}
	feetForLua.clear();     // contacts of before a pause or a reload are not handed on
	engine.RemoveAll();
	SupComDecalCut::trackCut.clear();     // the engine's tracks take their own values again
	SupComDecalCut::trackLife.clear();
	DropUnits();
	scorch = {};
	dressing = {};
	tracks = {};
	out = {};
	events.clear();
	unseen.clear();
	unseenDeaths.clear();
	mapPairs.clear();     // goneMapDecals stays: a re-lay leaves out the decals whose features went
	prepared = false;
	lastStep = -1;
	fadeFar = -1.0f;
	sentFar = -1.0f;
}

System* System::Running() {
	System* s = static_cast<System*>(Registry::Get().Find(NAME));
	return (s != nullptr && s->Enabled()) ? s : nullptr;
}

float System::Now(int32_t step) const { return static_cast<float>(step) * Core::Rate::StepSeconds(); }

float System::GroundOf(void*, float x, float z) { return CGround::GetHeightReal(x, z, false); }     // as DrawView::GroundHeight

void System::NormalOf(void*, float x, float z, float (&normal)[3]) {
	const float3 n = CGround::GetSmoothNormal(x, z, false);     // unsynced, smoothed: Spring.GetGroundNormal's default
	normal[0] = n.x;     // DESIGN: x, y, z
	normal[1] = n.y;
	normal[2] = n.z;
}

MarkWorld System::World() {
	return {this, &System::GroundOf, static_cast<float>(mapDims.mapx * SQUARE_SIZE), static_cast<float>(mapDims.mapy * SQUARE_SIZE)};
}

// the weapons' scorch tiers and the units' track descriptors; the def tables are committed once, at the start
void System::ReadDefs(const DrawContext& ctx) {
	const auto* weapons = ctx.view.Snapshots<Core::Fx::WeaponFx>();
	scorch.tiers.assign(static_cast<size_t>(weapons->Capacity()), {});
	scorch.parityWeapon.assign(scorch.tiers.size(), 0);
	for (const int id : weapons->Ids())
		if (const Core::Fx::WeaponFx* w = weapons->Current(id))
			scorch.tiers[id] = TierOf(config.scorch, *w, (w->flags & Core::Fx::WeaponFlag::DeathWeapon) != 0);
	const auto* defs = ctx.view.Snapshots<Core::Fx::UnitDefFx>();
	unitDefs.assign(static_cast<size_t>(defs->Capacity()), {});
	for (const int id : defs->Ids()) {
		const Core::Fx::UnitDefFx* def = defs->Current(id);
		if (def == nullptr) continue;
		Core::Fx::UnitDefFx& d = unitDefs[id] = *def;
		if (d.descW <= 0.0f) d.descW = 8.0f;     // DESIGN: gamedata/track_classes.lua: a missing width or length
		if (d.descL <= 0.0f) d.descL = 8.0f;     // DESIGN: gamedata/track_classes.lua
		if (d.descStride <= 0.0f) d.descStride = std::max(config.tracks.stride_min, d.descVmax * d.descGait);
	}
}

// RND-006 R4: the engine's tread tracks take their cut-off and life by the unit's tier (GroundDecalHandler AddTrack)
void System::PublishTreadCuts() {
	SupComDecalCut::trackCut.clear();
	SupComDecalCut::trackLife.clear();
	for (const ViewDoor::UnitDefFacts& d : ViewDoor::UnitDefs()) {
		if (d.defId < 0) continue;
		if (d.defId >= static_cast<int>(SupComDecalCut::trackCut.size())) {
			SupComDecalCut::trackCut.resize(d.defId + 1, 0.0f);
			SupComDecalCut::trackLife.resize(d.defId + 1, 0.0f);
		}
		TreadCut(config.tracks, d.tier, SupComDecalCut::trackCut[d.defId], SupComDecalCut::trackLife[d.defId]);
	}
}

constexpr float NEVER_CUT = 1.0e9f;     // DESIGN (2026-12-11): a zoom distance no camera reaches
constexpr float PAIR_REACH = 32.0f;     // DESIGN: elmos from a named pair spot, when the row gives no pair_radius

static bool FeatureThere(void*, int32_t feature, float x, float z) { return Engine::FeatureAt(feature, x, z); }

void System::PlaceTerrain() {
	Engine::DropRestoredTerrain();
	mapPairs.clear();
	const MapOverlay::Row& row = MapOverlay::Current();
	DressingIn in;
	in.mapNameLength = static_cast<int32_t>(gameSetup != nullptr ? gameSetup->mapName.size() : 0);
	in.biome = BiomeNumber(biome);     // a map without a biome file counts as the first, as the gadget does
	if (biome.empty()) in.biome = 1;
	float scale = 1.0f;
	if (!Engine::ConfigNumber(config.scorch.setting, scale)) Engine::ConfigNumber(config.scorch.setting_alias, scale);
	// laid once per match: a slow start has the frame rate guard hold the scale at 0, so take the player's own
	// value it publishes while it holds (FxGuard Overlay, PLAYER_SUFFIX); no wait, no pop-in
	float player = -1.0f;
	if (Engine::ConfigNumber(config.scorch.setting + "Player", player) && player >= 0.0f) scale = player;
	in.scale = scale;
	const std::vector<std::string> known = Engine::KnownTextures();
	in.known = &known;
	in.kinds = &row.scatter_kinds;     // empty: every kind, as before
	in.alpha = config.dressing.alpha;
	Engine::MapNumber("decalAlpha", in.alpha);     // the map's own, under the dev option's
	Engine::ModNumber("terlook_decalalpha", in.alpha);
	dressingAlpha = in.alpha;
	const MarkWorld m = World();
	const DressingWorld world{this, &System::GroundOf, &System::NormalOf, m.mapSizeX, m.mapSizeZ};
	DressingConfig laid = config.dressing;
	if (laid.rates.empty()) laid.rates = Engine::GameRates(laid.rate_default);     // the config's rows, else the game's
	PlaceDressing(dressing, laid, in, world, out);
	// 05-004: the decals the map's author placed (data/kt1/map_terrain.json), over the scattered ones
	{
		const std::vector<MapOverlay::Decal>& mapDecals = row.decals;
		std::vector<FeatureSpot> features;
		bool pairing = row.pair_radius > 0.0f;
		for (const MapOverlay::Decal& d : mapDecals) pairing = pairing || !d.pair_feature.empty();
		if (pairing) features = Engine::Features();     // read only when the row pairs anything
		struct Layer { const MapOverlay::Decal* decal; TerrainDecalType type; };
		std::vector<Layer> layers;
		std::vector<float> areas;
		layers.reserve(mapDecals.size());
		areas.reserve(mapDecals.size());
		bool skipWarned = false;
		for (const MapOverlay::Decal& d : mapDecals) {
			const TerrainDecalType type = LookupTerrainDecalType(d.type);
			if (type == TerrainDecalType::Undefined || type == TerrainDecalType::WaterMask) {
				if (!skipWarned) {
					skipWarned = true;
					LOG_L(L_WARNING, "[KT1] FxDecals: a terrain decal of type Undefined or Water Mask is skipped");
				}
				continue;
			}
			if (d.width <= 0.0f || d.length <= 0.0f) continue;
			layers.push_back({&d, type});
			areas.push_back((2.0f * d.width) * (2.0f * d.length));
		}
		std::stable_sort(layers.begin(), layers.end(), [](const Layer& a, const Layer& b) {
			return TerrainPass(a.type) < TerrainPass(b.type);
		});
		const std::array<float, 10> thresholds = LodThresholds(areas);
		const int fidelityIndex = std::clamp(laid.fidelity_index, 0, 9);
		for (const auto& [decal, type] : layers) {
			const MapOverlay::Decal& d = *decal;
			if (d.fidelity != 0 && (2.0f * d.width) * (2.0f * d.length) < thresholds[static_cast<size_t>(fidelityIndex)]) continue;
			const uint32_t index = static_cast<uint32_t>(decal - mapDecals.data());     // its place in the row
			if (!MapDecalKept(index, in.scale, d.scaled)) continue;     // the player's decal scale, as the dressing
			if (std::find(goneMapDecals.begin(), goneMapDecals.end(), index) != goneMapDecals.end()) continue;
			int32_t paired = -1;
			if (pairing) {
				DecalPairQuery q;
				q.x = d.x;
				q.z = d.z;
				q.width = d.width;
				q.length = d.length;
				q.rotation = d.rotation;
				q.pairGiven = !d.pair_feature.empty();
				q.pairName = d.pair_feature == "*" ? std::string() : d.pair_feature;
				q.pairX = d.pair_x;
				q.pairZ = d.pair_z;
				q.radius = row.pair_radius > 0.0f ? row.pair_radius : (q.pairGiven ? PAIR_REACH : 0.0f);
				paired = PairFeature(q, features);
				if (q.pairGiven && paired < 0) {     // its stand-in feature is already gone: so is the decal
					goneMapDecals.push_back(index);
					continue;
				}
			}
			DecalRequest r;
			std::snprintf(r.texture, sizeof(r.texture), "%s", d.texture.c_str());
			r.mapDressing = true;
			r.terrainType = static_cast<uint8_t>(type);
			if (!d.normal.empty()) {
				std::snprintf(r.normalTexture, sizeof(r.normalTexture), "%s", d.normal.c_str());     // explicit beats <texture>_normal
				r.normalMap = 1;
			} else if (type == TerrainDecalType::Normals || type == TerrainDecalType::WaterNormals
					|| type == TerrainDecalType::AlphaNormals)
				r.normalMap = 1;     // the normal image is <texture>_normal
			r.glow = type == TerrainDecalType::Glow ? 1.0f : 0.0f;
			r.fadeFraction = laid.fade_fraction;
			r.minAlpha = laid.min_alpha;
			r.x = d.x;
			r.z = d.z;
			r.halfX = d.width;
			r.halfZ = d.length;
			r.rotation = d.rotation;
			r.alpha = in.alpha * d.alpha;     // alpha 1 (absent): the map alpha alone
			const float cutoff = d.cutoff > 0.0f ? d.cutoff
				: TerrainCutoffLOD(type, TerrainDiagonal(d.width, d.length, d.rotation), 0.0f, laid);
			r.cutoff = cutoff > 0.0f ? cutoff : NEVER_CUT;
			r.nearCutoff = d.near_cutoff;
			const uint32_t handle = AddCutDecal(dressing, r, out, d.group, d.alpha != 1.0f ? r.alpha : -1.0f);
			if (std::find(known.begin(), known.end(), d.texture) != known.end()) ++dressing.byTexture[d.texture];
			else ++dressing.missingTextures[d.texture];
			if (paired >= 0) {
				const auto at = std::find_if(features.begin(), features.end(), [&](const FeatureSpot& f) { return f.id == paired; });
				mapPairs.push_back({paired, at->x, at->z, handle, index});
			}
		}
	}
	if (dressing.missing) LOG_L(L_WARNING, "[KT1] FxDecals: a decal kind has no texture: terrain decals are off");
	LOG("[KT1] FxDecals: terrain decals %u of %u on %s (scale %.2f)", dressing.created, dressing.wanted,
		biome.empty() ? BIOMES[0] : biome.c_str(), in.scale);
	if (Engine::DecalDiagOn()) {     // dev only: which map decal textures were laid
		for (const std::string& line : DecalTallyLines(dressing)) LOG("%s", line.c_str());
		LOG("[KT1DECAL] paired %u", static_cast<unsigned>(mapPairs.size()));
	}
}

void System::ReadTextures() {
	availableTextures = Engine::KnownTextures();
	scorch.textures.clear();
	const int number = BiomeNumber(biome);
	const int first = (number >= 1 && number <= SCORCH_BIOMES) ? number - 1 : 0;
	for (int k = 1; k <= SCARS_PER_BIOME; ++k) {
		const std::string name = "mainscar_" + std::to_string(first * SCARS_PER_BIOME + k);
		if (std::find(availableTextures.begin(), availableTextures.end(), name) != availableTextures.end())
			scorch.textures.push_back(name);
	}
}

bool System::Prepare(const DrawContext& ctx) {
	if (prepared) return true;
	if (!Core::Rate::IsSet()) return false;
	const auto* weapons = ctx.view.Snapshots<Core::Fx::WeaponFx>();
	const auto* defs = ctx.view.Snapshots<Core::Fx::UnitDefFx>();
	const auto* units = ctx.view.Snapshots<Core::Fx::UnitFxSample>();
	if (weapons == nullptr || defs == nullptr || units == nullptr || !weapons->Ready() || !defs->Ready() || !units->Ready()) {
		if (!warned && ctx.facts.Step() > Core::Rate::Every(SAMPLES_DUE_S)) {
			warned = true;
			LOG_L(L_WARNING, "[KT1] FxDecals: no effect samples are published (the fxevents system): no decals");
		}
		return false;
	}
	ReadDefs(ctx);
	PublishTreadCuts();
	biome = Engine::MapBiome();
	ReadTextures();
	InitTracks(tracks, config.tracks, units->Capacity());
	followed.assign(static_cast<size_t>(units->Capacity()), -1);
	decalsOn = Engine::DecalsOn();
	nextOptions = 0.0f;
	prepared = true;
	if (decalsOn) PlaceTerrain();
	LOG("[KT1] FxDecals: %d weapons, %d unit defs, %d scorch textures", static_cast<int>(weapons->Ids().size()),
		static_cast<int>(defs->Ids().size()), static_cast<int>(scorch.textures.size()));
	return true;
}

// the options, the engine's decal switch and the fade distance, every state_every_s
void System::ReadOptions(float now) {
	if (now < nextOptions) return;
	nextOptions = now + config.tracks.state_every_s;
	float value = 1.0f;
	if (!Engine::ModNumber("decal_scale", value) && !Engine::ConfigNumber(config.scorch.setting, value))
		Engine::ConfigNumber(config.scorch.setting_alias, value);
	scorch.scale = value;
	float track = 1.0f;
	if (!Engine::ModNumber(config.tracks.mod_option, track)) Engine::ConfigNumber(config.tracks.setting, track);
	tracks.scale = track;
	tracks.budget = BudgetOf(config.tracks, track);
	const bool on = Engine::DecalsOn();
	if (on != decalsOn) {
		decalsOn = on;
		engine.Forget();     // the engine's handler starts its ids again: an old handle must not name a new decal
		ForgetMarks(tracks);
		ClearScorch(scorch, out);
		dressing = {};
		mapPairs.clear();
		nextZoomMs = 0.0;
		if (on) {
			ReadTextures();
			PlaceTerrain();
		} else {
			scorch.textures.clear();
		}
		sentFar = -1.0f;
	}
	icons = IconView{};
	float asIcons = 0.0f;
	Engine::ConfigNumber("UnitIconsAsUI", asIcons);
	Engine::ConfigNumber("UnitIconFadeStart", icons.fadeStart);
	Engine::ConfigNumber("UnitIconDist", icons.iconDist);
	icons.screenIcons = asIcons != 0.0f;
	fadeFar = MarkFadeFar(config.tracks, icons);
	ApplyFade();
}

// looked at every drawn frame, also while paused: the marks go in the frame the icons come
void System::ApplyFade(bool ask) {
	if (fadeFar < 0.0f) return;     // the options have not been read yet
	if (ask) icons.allIcons = Engine::AllIconsTold();
	float nearDist = 0.0f, farDist = 0.0f;
	MarkFadeRange(config.tracks, icons, nearDist, farDist);
	if (nearDist == sentNear && farDist == sentFar) return;
	sentNear = nearDist;
	sentFar = farDist;
	Engine::SetFade(nearDist, farDist);
}

// as decal_cutoff.lua ZoomElmos: the camera's distance to the ground at the view's centre
bool System::ZoomElmos(const DrawContext& ctx, float& elmos) {
	const CameraFacts& camera = ctx.facts.Camera();
	const RayHit hit = ctx.view.Trace(camera.viewW / 2, camera.viewH / 2);     // DESIGN: the view's centre
	if (!hit.hasGround) return false;
	elmos = hit.ground.distance(camera.pos);
	return true;
}

// KT1 hot
void System::Genesis(const DrawContext& ctx) {
	if (!Prepare(ctx)) {
		events.clear();
		return;
	}
	ApplyFade();
	// the zoom cut-offs follow the camera, also while the game is paused
	const double ms = spring_gettime().toMilliSecsf();
	float zoom = 0.0f;
	// RND-006 R3: the camera zoom distance (ViewSettings) when known, as the shader's fade; else the ray to the view's centre
	const bool zoomKnown = SupComDecalCut::zoom >= 0.0f;
	if (zoomKnown) zoom = SupComDecalCut::zoom;
	if ((!dressing.cuts.empty() || !dressing.nearCuts.empty()) && ms >= nextZoomMs && (zoomKnown || ZoomElmos(ctx, zoom))) {
		nextZoomMs = ms + 1000.0 * config.dressing.zoom_every_s;   // DESIGN: milliseconds
		lastZoom = zoom;
		ApplyZoom(dressing, zoom, dressingAlpha, out, config.dressing);
	}
	const int32_t step = ctx.facts.Step();
	const int observer = Engine::Observer();
	const bool focusChanged = scorch.observer != observer;
	if (focusChanged) {
		// Footprints and scuffs are transient. They carry no intel history for the new observer.
		ExpireTracks(tracks, std::numeric_limits<float>::infinity(), out);
		feetForLua.clear();
	}
	if (focusChanged || step != lastStep) {
		FocusScorch(scorch, observer, [](float x, float z) {
			return Engine::SpotSeen(x, GroundOf(nullptr, x, z), z);
		}, out);
	}
	if (step != lastStep) {
		// every sim step since the last drawn frame, as the gadgets' GameFrame ran in each
		const int32_t most = std::max(1, Core::Rate::Every(CATCH_UP_S));
		const int32_t from = (lastStep < 0 || lastStep > step) ? step : std::max(lastStep + 1, step - most + 1);
		lastStep = step;
		scorch.span = step - from + 1;
		const float now = Now(step);
		ReadOptions(now);
		if (!mapPairs.empty()) {     // a reclaimed or destroyed stand-in feature takes its painted decal with it
			const std::vector<uint32_t> gone = DropUnpaired(dressing, mapPairs, &FeatureThere, nullptr, out);
			goneMapDecals.insert(goneMapDecals.end(), gone.begin(), gone.end());
		}
		MarkWorld world = World();
		// 20-008: a mark shows only where the viewer can see; the rest wait until the spot comes into sight
		for (const Core::Fx::Scorch& e : events)
			unseen.push_back({e, now});
		events.clear();
		std::erase_if(unseen, [&](const HeldScorch& held) {
			const auto& e = held.event;
			world.hiddenSeconds = std::max(0.0f, now - held.born);
			if (e.lifeS > 0.0f && world.hiddenSeconds >= e.lifeS) return true;
			if (!Core::Fx::Sees(e.seen, observer, observer == -1) && !Engine::SpotSeen(e.pos.x, e.pos.y, e.pos.z)) return false;
			OnScorch(scorch, config.scorch, e, config.criteria_deaths, step, now, world, out);
			return true;
		});
		if (unseen.size() > UNSEEN_MAX) unseen.erase(unseen.begin(), unseen.end() - UNSEEN_MAX);
		std::erase_if(unseenDeaths, [&](const HeldDeath& d) {
			world.hiddenSeconds = std::max(0.0f, now - d.born);
			if (d.lifeS > 0.0f && world.hiddenSeconds >= d.lifeS) return true;
			if (!Engine::SpotSeen(d.x, GroundOf(nullptr, d.x, d.z), d.z)) return false;
			DeathMark(scorch, config.scorch, d.x, d.z, d.size, d.lifeS, d.alpha, now, world, out);
			return true;
		});
		if (unseenDeaths.size() > UNSEEN_MAX) unseenDeaths.erase(unseenDeaths.begin(), unseenDeaths.end() - UNSEEN_MAX);
		ExpireScorch(scorch, config.scorch, now, out);
		FeedUnits(ctx);
		const spring_time started = spring_gettime();
		const int32_t every = Core::Rate::Every(config.tracks.state_every_s);
		if (every > 0 && step / every != (from - 1) / every) SwitchEngineTracks(ctx);     // one of the steps was due
		ExpireTracks(tracks, now, out);
		if (tracks.scale > 0.0f && decalsOn) FeedTracks(ctx, from, step);
		tracks.stats.costMs += (spring_gettime() - started).toMilliSecsf();
	}
	engine.Run(out);
}

bool System::CanSubmitTextures(std::span<const std::string_view> textures) const {
	if (!prepared || !Engine::DecalsOn()) return false;
	return std::all_of(textures.begin(), textures.end(), [this](std::string_view texture) {
		return std::any_of(availableTextures.begin(), availableTextures.end(),
			[texture](const std::string& name) { return std::string_view(name) == texture; });
	});
}

uint32_t System::Submit(const DecalRequest& request) {
	if (!prepared) return 0;
	DecalRequest r = request;
	if (r.op == DecalOp::Create) r.handle = out.nextHandle++;
	return engine.Apply(r) ? r.handle : 0;
}

uint32_t System::TestDecal(const DecalRequest& request) {
	if (!prepared) return 0;
	const uint32_t handle = AddCutDecal(dressing, request, out);
	engine.Run(out);
	return handle;
}

bool System::ScorchDeath(float x, float z, float size, float lifeS, float alpha) {
	if (!prepared) return false;
	if (scorch.observer != Engine::Observer() || !Engine::SpotSeen(x, GroundOf(nullptr, x, z), z)) {
		unseenDeaths.push_back({x, z, size, lifeS, alpha, Now(std::max(0, lastStep))});
		return true;     // taken: it shows when the spot is seen
	}
	const bool made = DeathMark(scorch, config.scorch, x, z, size, lifeS, alpha, Now(lastStep), World(), out);
	engine.Run(out);
	return made;
}

} // namespace FxDecals

KT1_REGISTER_SYSTEM(FxDecals, 6300, FxDecals::System)   // DESIGN: run order, docs/engine/families/EFFECTS.spec.json

} // namespace KT1

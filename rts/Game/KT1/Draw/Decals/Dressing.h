/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the decals placed on the terrain at game start and their cut-off distances (replaces
// LuaRules/Gadgets/gfx_terrain_decals.lua and gamedata/decal_cutoff.lua; TER-008). The same map gives the same decals
// (a Wichmann-Hill generator seeded by the map). Engine-free.

#ifndef KT1_DECAL_DRESSING_H
#define KT1_DECAL_DRESSING_H

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <optional>
#include <vector>

#include "Game/KT1/Draw/Decals/DecalRequest.h"

namespace KT1::FxDecals {

enum class DressingType : uint8_t { Dirt, Gravel, Erosion, Shore, Outcrop, Tracks, Count };

// The types a map's terrain decals carry (TER-008), in the original order 0..9. Their names are "Undefined", "Albedo",
// "Normals", "Water Mask", "Water Albedo", "Water Normals", "Glow", "Alpha Normals", "Glow Mask" and "AlbedoXP".
enum class TerrainDecalType : uint8_t {
	Undefined = 0,
	Albedo = 1,
	Normals = 2,
	WaterMask = 3,
	WaterAlbedo = 4,
	WaterNormals = 5,
	Glow = 6,
	AlphaNormals = 7,
	GlowMask = 8,
	AlbedoXP = 9,
};

// Masks are laid before albedo. The glowing colour pass goes over both albedo passes.
constexpr int TerrainPass(TerrainDecalType type) {
	switch (type) {
		case TerrainDecalType::GlowMask: return 0;
		case TerrainDecalType::AlbedoXP: return 2;
		case TerrainDecalType::Glow: return 3;
		default: return 1;
	}
}

// 20-073: the mask is a lit cutout before albedo, not the emissive pass.
constexpr float TerrainMaskThreshold(TerrainDecalType type) {
	return type == TerrainDecalType::GlowMask ? 0.90f : 0.0f;
}

constexpr bool WaterOnly(TerrainDecalType type) {
	return type == TerrainDecalType::WaterAlbedo || type == TerrainDecalType::WaterNormals;
}

// The type of a name: "" is Albedo; the names above are matched exactly; any other text is Undefined.
TerrainDecalType LookupTerrainDecalType(const std::string& name);

struct DressingTypeRow {
	std::string name;                 // DESIGN
	float weight = 0.0f;              // DESIGN
	float min_height = 3.0f;          // DESIGN: ground at least this high
	float max_height = 0.0f;          // DESIGN: and under this; 0: no upper end
	float slope_min = 0.0f;           // DESIGN: 1 minus the normal's upward part above this
	float slope_max = 1.0f;           // DESIGN: and under this
	float width[2] = {0.0f, 0.0f};    // DESIGN: least, most, elmos
	float length[2] = {0.0f, 0.0f};   // DESIGN: least, most; both 0: the width times 0.8 to 1.2
	template<class S> void Describe(S& s) {
		s.Field("name", name);
		s.Field("weight", weight);
		s.Field("min_height", min_height);
		s.Field("max_height", max_height);
		s.Field("slope_min", slope_min);
		s.Field("slope_max", slope_max);
		s.Field("width", width);
		s.Field("length", length);
	}
};

struct RateRow {
	int size_units = 0;               // DATA: map side, map units (gamedata/render_values.lua)
	float per_million = 0.0f;         // DATA: decals per million square map units
	template<class S> void Describe(S& s) {
		s.Field("size_units", size_units);
		s.Field("per_million", per_million);
	}
};

struct QuantileRow {
	float quantile = 0.0f;            // DATA: a position's share, 0 .. 1
	float cutoff = 0.0f;              // DATA: camera zoom distance at that share, map units
	template<class S> void Describe(S& s) {
		s.Field("quantile", quantile);
		s.Field("cutoff", cutoff);
	}
};

struct DressingConfig {
	std::vector<RateRow> rates;       // DATA: empty: rate_default
	float rate_default = 2197.0f;     // DESIGN: pack design_rate, coordinator 2026-11-19
	float map_unit = 8.0f;            // DESIGN: elmos per map unit
	int tries = 40;                   // DESIGN: spots tried per decal and kind
	int rounds = 3;                   // DESIGN: a kind without a spot is replaced by a new pick
	float margin = 96.0f;             // DESIGN: elmos from the map edge
	float alpha = 0.9f;               // DESIGN: mod option terlook_decalalpha and mapinfo decalAlpha override
	float scale_max = 1.5f;           // DESIGN: cap of the decal option
	bool cutoff_on = true;            // DESIGN
	float zoom_every_s = 0.2f;        // DESIGN: between zoom looks
	float water_probe = -1.0f;        // DESIGN: ground under this is water
	int water_grid = 32;              // DESIGN: probes a side that tell whether a map has water
	float shore_reach = 110.0f;       // DESIGN: water this near makes a shore spot
	float shore_step = 20.0f;         // DESIGN: the decal is walked back from the water in these steps
	float shore_back = 160.0f;        // DESIGN: at most this far
	float shore_dry = 0.5f;           // DESIGN: all round it at least this high
	float erosion_turn = 0.25f;       // DESIGN: radians of random turn on a runnel
	int first_texture = 20;           // DESIGN: mainscar index before the first dressing texture
	int per_biome = 12;               // DESIGN: textures per biome, 2 per type
	int lunar_biome = 6;              // DESIGN: its place after the five scorch biomes
	std::string texture_format = "mainscar_%d";   // DESIGN
	float albedo_factor = 15.8f;      // DESIGN (TER-008): a computed cut-off is this times the decal's diagonal, for Albedo, Water Albedo and Glow Mask
	float normal_factor = 6.3f;       // DESIGN (TER-008): and this times it for every other type, Glow included
	float fade_fraction = 0.52f;      // DESIGN (TER-008): share of the cut-off (and of a near cut-off) where the fade starts
	float min_alpha = 0.0041f;        // DESIGN (TER-008): a terrain decal under this alpha is not drawn
	int fidelity_index = 0;           // DESIGN (TER-008): decile 0..9 of LodThresholds a map decal's fidelity is held to
	float flat_tolerance = 0.052f;    // DESIGN (TER-008): deferred with the splat batching it belongs to
	int splat_cap = 2600;             // DESIGN (TER-008): deferred with the splat budget it belongs to
	std::vector<DressingTypeRow> types = {   // DESIGN
		{"dirt", 24.0f, 3.0f, 0.0f, 0.0f, 0.10f, {80.0f, 180.0f}, {80.0f, 180.0f}},
		{"gravel", 17.0f, 3.0f, 0.0f, 0.0f, 0.18f, {60.0f, 140.0f}, {0.0f, 0.0f}},
		{"erosion", 14.0f, 3.0f, 0.0f, 0.03f, 0.40f, {90.0f, 160.0f}, {110.0f, 200.0f}},
		{"shore", 13.0f, 0.0f, 12.0f, 0.0f, 0.35f, {90.0f, 150.0f}, {80.0f, 130.0f}},
		{"outcrop", 16.0f, 3.0f, 0.0f, 0.04f, 1.0f, {50.0f, 110.0f}, {0.0f, 0.0f}},
		{"tracks", 16.0f, 3.0f, 0.0f, 0.0f, 0.15f, {40.0f, 60.0f}, {110.0f, 160.0f}},
	};
	std::vector<QuantileRow> cutoffs = {{0.0f, 60.0f}, {0.1f, 120.0f}, {0.5f, 300.0f}, {0.9f, 900.0f}, {1.0f, 1800.0f}};   // DESIGN
	template<class S> void Describe(S& s) {
		s.List("rates", rates, [](auto& o, RateRow& r) { r.Describe(o); });
		s.Field("rate_default", rate_default);
		s.Field("map_unit", map_unit);
		s.Field("tries", tries);
		s.Field("rounds", rounds);
		s.Field("margin", margin);
		s.Field("alpha", alpha);
		s.Field("scale_max", scale_max);
		s.Field("cutoff_on", cutoff_on);
		s.Field("zoom_every_s", zoom_every_s);
		s.Field("water_probe", water_probe);
		s.Field("water_grid", water_grid);
		s.Field("shore_reach", shore_reach);
		s.Field("shore_step", shore_step);
		s.Field("shore_back", shore_back);
		s.Field("shore_dry", shore_dry);
		s.Field("erosion_turn", erosion_turn);
		s.Field("first_texture", first_texture);
		s.Field("per_biome", per_biome);
		s.Field("lunar_biome", lunar_biome);
		s.Field("texture_format", texture_format);
		s.Field("albedo_factor", albedo_factor);
		s.Field("normal_factor", normal_factor);
		s.Field("fade_fraction", fade_fraction);
		s.Field("min_alpha", min_alpha);
		s.Field("fidelity_index", fidelity_index);
		s.Field("flat_tolerance", flat_tolerance);
		s.Field("splat_cap", splat_cap);
		s.List("types", types, [](auto& o, DressingTypeRow& r) { r.Describe(o); });
		s.List("cutoffs", cutoffs, [](auto& o, QuantileRow& r) { r.Describe(o); });
	}
};

struct WichmannHill {
	int32_t s1 = 1, s2 = 1, s3 = 1;
};

struct CutDecal { float cutoff = 0.0f; uint32_t handle = 0; float alpha = -1.0f; };   // alpha below 0: the zoom's alpha
struct NearDecal { float cutoff, alpha, current; uint32_t handle; };

struct DressingState {
	std::vector<CutDecal> cuts;       // sorted by cut-off after placement
	std::vector<NearDecal> nearCuts;  // map-authored fade-in instead of the shader's fade-out
	std::map<std::string, std::vector<uint32_t>> groups;   // handles in map order
	float zoom = -1.0f;
	int32_t hidden = 0;               // cuts[0 .. hidden) are not drawn
	uint32_t created = 0, dropped = 0, wanted = 0;
	uint32_t byType[static_cast<int>(DressingType::Count)] = {};
	bool done = false;
	bool missing = false;             // a kind has no texture: nothing was laid
	std::map<std::string, uint32_t> byTexture;         // map decals laid, by texture (dev diagnostic)
	std::map<std::string, uint32_t> missingTextures;   // map decals whose texture the engine does not know
};

struct DressingWorld {                // asked of the caller
	void* ctx = nullptr;
	float (*groundHeight)(void* ctx, float x, float z) = nullptr;
	void (*groundNormal)(void* ctx, float x, float z, float (&normal)[3]) = nullptr;
	float mapSizeX = 0.0f, mapSizeZ = 0.0f;
};

struct DressingIn {
	int32_t mapNameLength = 0;
	int32_t biome = 0;                // 1 meadow .. 5 ember, 6 lunar; 0: no dressing textures
	float scale = 1.0f;               // the decal option
	float alpha = 0.9f;
	const std::vector<std::string>* known = nullptr;     // the engine's decal textures; nullptr: not asked
	const std::vector<std::string>* kinds = nullptr;     // the map row's scatter_kinds; nullptr or empty: every kind
};

void SeedDressing(WichmannHill& rng, const DressingIn& in, const DressingWorld& world);
float NextUnit(WichmannHill& rng);                              // [0, 1)
float CutoffElmos(const DressingConfig& c, float quantile);     // geometric interpolation between the rows
float CutoffQuantile(float x, float z, float cell);             // a hash of the position's cell (a square of `cell` elmos)
// TER-008: the diagonal of a terrain decal's rotated bounding box: sides are twice the half sizes, turned by `rotation`.
float TerrainDiagonal(float halfW, float halfL, float rotation);
// TER-008: a terrain decal's cut-off distance: `explicitCutoff` over 0 wins for every type; else the diagonal times the
// type's factor (albedo_factor for Albedo, Water Albedo and Glow Mask; normal_factor for all the others).
float TerrainCutoffLOD(TerrainDecalType type, float diag, float explicitCutoff, const DressingConfig& cfg);
// TER-008: a terrain decal's alpha at camera distance `dist`, from one lane alone: when `nearCutoff` is over 0, 0 until
// fade_fraction of it then linear to 1 at it; else 1 until fade_fraction of the cut-off then linear to 0 at the cut-off. Clamped 0..1.
float TerrainLodAlpha(float dist, float cutoff, float nearCutoff, const DressingConfig& cfg);
// TER-008: whether TerrainLodAlpha's alpha reaches the config's min_alpha.
bool TerrainDecalDrawn(float dist, float cutoff, float nearCutoff, const DressingConfig& cfg);
// TER-008: the fidelity thresholds of a set of decal areas: slot 0 is 0, and slot i (1..9) is the element at
// floor(count x i x 0.1) of the distinct areas in increasing order, where count is their number.
std::array<float, 10> LodThresholds(const std::vector<float>& areas);

struct TerrainDecalGroup {
	std::string name;
	std::vector<int> members;         // indices into the names, in file order
};
struct TerrainDecalGroups {
	std::vector<TerrainDecalGroup> groups;   // in first-seen order
	std::vector<int> ungrouped;              // the indices whose name is ""
};
// TER-008: the groups of a map's decals by their group names, as the map saved them: first-seen order, file-order
// members, "" ungrouped.
TerrainDecalGroups TerrainGroups(const std::vector<std::string>& names);
int32_t DressingCount(const DressingConfig& c, const DressingWorld& world, float scale);
// The rate rows of a game's drawing values (gamedata/render_values.lua SIZE_CLASSES, DECAL_RATE): one per size class
// in the classes' order, with the class's own rate where `given` has one, else `fallback` (gfx_terrain_decals.lua
// DecalRate: the nearest class, then its rate). No class: no row.
std::vector<RateRow> RateRows(const std::vector<int>& classes, const std::vector<RateRow>& given, float fallback);
void PlaceDressing(DressingState& s, const DressingConfig& c, const DressingIn& in, const DressingWorld& world,
	DecalOutput& out);
// hides the decals whose cut-off the camera zoom has reached and shows the others again
void ApplyZoom(DressingState& s, float zoomElmos, float alpha, DecalOutput& out, const DressingConfig& cfg = {});
// dev scenes (TER-008 G, I, K, L, P, Q): one decal of the caller's own cut-off, kept in the cut list like a laid one; hidden at
// once when the zoom already passed its cut-off. Returns its handle.
// ownAlpha >= 0: the alpha a zoom shows it again at (a map decal's own opacity); below 0: ApplyZoom's alpha.
uint32_t AddCutDecal(DressingState& s, const DecalRequest& create, DecalOutput& out, const std::string& group = {},
	float ownAlpha = -1.0f);
// removes a laid decal (cut list, near list, groups) and asks the engine to delete it; false: no such handle
bool RemoveCutDecal(DressingState& s, uint32_t handle, DecalOutput& out);

// --- map decal options (map_terrain.json rows; absent fields keep the old behaviour) ---
// DESIGN: a map decal's place in its row as a share in [0, 1), from an integer hash (no generator)
float MapDecalShare(uint32_t index);
// whether a map decal is laid at the player's decal scale: not `scaled`: always; else none at scale <= 0, every one at
// scale >= 1, and between, those whose share is under the scale (DressingCount's min(scale, 1) thinning)
bool MapDecalKept(uint32_t index, float scale, bool scaled);
// the share of the dressing weight a scatter_kinds list keeps; 1 for nullptr or an empty list
float KindsShare(const DressingConfig& c, const std::vector<std::string>* kinds);

// paired removal: a map decal painted under a reclaimable feature goes when that feature goes
struct FeatureSpot { int32_t id = -1; std::string name; float x = 0.0f, z = 0.0f; bool reclaimable = false; };
struct DecalPairQuery {
	float x = 0.0f, z = 0.0f, width = 0.0f, length = 0.0f, rotation = 0.0f;
	std::string pairName;             // explicit pair: the feature def's name ("" with pairGiven: any feature)
	float pairX = 0.0f, pairZ = 0.0f;
	bool pairGiven = false;           // the row names a pair feature
	float radius = 0.0f;              // explicit: from (pairX, pairZ); auto: from the decal centre; 0 and not given: none
};
// whether (x, z) lies on the decal's rotated rectangle
bool OverDecal(const DecalPairQuery& q, float x, float z);
// the feature a decal is paired with; -1: none. Explicit: the nearest feature of that name within radius of the given
// spot. Auto (none given, radius > 0): the nearest reclaimable feature within radius of the decal centre whose centre
// lies on the decal. Ties go to the lower id.
int32_t PairFeature(const DecalPairQuery& q, const std::vector<FeatureSpot>& features);
struct DecalPair { int32_t feature = -1; float x = 0.0f, z = 0.0f; uint32_t handle = 0; uint32_t index = 0; };
// removes the decal of every pair whose feature is gone (stillThere false) and drops the pair; returns the row indices
std::vector<uint32_t> DropUnpaired(DressingState& s, std::vector<DecalPair>& pairs,
	bool (*stillThere)(void* ctx, int32_t feature, float x, float z), void* ctx, DecalOutput& out);
// the dev diagnostic: "[KT1DECAL] laid <texture> <count>" per texture in name order, then "[KT1DECAL] missing <texture> <count>"
std::vector<std::string> DecalTallyLines(const DressingState& s);
// false: hidden by its cut-off; nullopt: not in the cut list
std::optional<bool> CutDecalDrawn(const DressingState& s, uint32_t handle);

} // namespace KT1::FxDecals

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxDecals: the requests the decal logic makes to the engine's ground decal system, and the scorch marks (replaces
// LuaRules/Gadgets/gfx_scorch.lua). Spec column requests: scorch, track and dressing. The logic names a mark by its own
// handle; the system keeps the engine decal of each handle. Tracks: TrackMarks.h. Dressing: Dressing.h. Engine-free.
// Folder Draw/Decals; the namespace and the system are "FxDecals" because Draw/Rnd005 already registers "Decals".

#ifndef KT1_DECAL_REQUEST_H
#define KT1_DECAL_REQUEST_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"

namespace KT1::FxDecals {

// PARITY (RND-006 R3): a mark is full up to fadeShare x its cut-off, then fades evenly to nothing at it, as the shader's CutRamp
// (GroundDecalsVertProg.glsl)
inline float MarkRamp(float cutoff, float fadeShare, float dist) {
	constexpr float LEAST = 0.001f;     // DESIGN: no division by 0 at a share of 1
	return std::clamp((cutoff - dist) / std::max(cutoff * (1.0f - fadeShare), LEAST), 0.0f, 1.0f);
}

enum class MarkKind : uint8_t { Scorch, Death, Weapon, Print, Scuff, Wash, Dressing, Crater };
enum class DecalOp : uint8_t { Create, Alpha, Remove };

constexpr int32_t TEXTURE_NAME = 48;  // DESIGN: longest decal texture name, with its end

struct DecalRequest {
	DecalOp op = DecalOp::Create;
	MarkKind kind = MarkKind::Scorch;
	uint32_t handle = 0;              // the logic's name for the mark
	char texture[TEXTURE_NAME] = {0}; // Create
	uint8_t normalMap = 0;            // Create: also <texture>_normal
	char normalTexture[TEXTURE_NAME] = {0}; // Create: an explicit normal image; beats <texture>_normal when set (TER-008)
	uint8_t terrainType = 0;          // Create: a TerrainDecalType value (Dressing.h); 0: not a terrain decal
	float x = 0.0f, z = 0.0f;
	float halfX = 0.0f, halfZ = 0.0f; // the engine's decal size values
	float rotation = 0.0f;            // radians
	float alpha = 1.0f;               // Create, Alpha
	float alphaFalloff = 0.0f;        // Create: alpha lost per second by the engine; 0: none
	float tint[4] = {0.5f, 0.5f, 0.5f, 0.5f};
	uint8_t zoomFade = 0;             // fades at strategic zoom (decal user data)
	float cutoff = 0.0f;              // camera zoom distance, elmos, at which it is no longer drawn; 0: none. It fades from
	                                  // farview.decal_fade x this (SupComDecalCut::fade) against the camera zoom (RND-006 R3)
	float fadeFraction = 0.0f;        // Create: share of the cut-off where its fade starts; 0: the engine global (TER-008)
	float nearCutoff = 0.0f;          // positive selects the near fade instead of the far fade
	float glow = 0.0f;                // Create: emission for Glow decals. Glow Mask is a separate pass.
	float lifeS = 0.0f;               // Create: its lifetime, seconds, for the reads (Spring.KT1.FxDecals.Info) and a load; 0: until removed. Alpha: above 0, its life from now
	float minAlpha = 0.0f;            // Create: terrain LOD visibility threshold
	bool mapDressing = false;         // Create: regenerated from the map on load
};

struct DecalOutput {
	std::vector<DecalRequest> requests;   // spec column requests, in the order made
	uint32_t nextHandle = 1;
};

// ---------------------------------------------------------------- scorch

struct ScorchTierRow {
	float area_squares = 0.0f;        // DESIGN: tier when area / 16 reaches this; 0: not by area
	float damage = 0.0f;              // DESIGN: or the damage reaches this
	float size_min = 0.0f;            // DESIGN: diameter at least this, elmos
	template<class S> void Describe(S& s) {
		s.Field("area_squares", area_squares);
		s.Field("damage", damage);
		s.Field("size_min", size_min);
	}
};

struct ScorchConfig {
	std::vector<ScorchTierRow> tiers = {{2.0f, 300.0f, 48.0f}, {0.0f, 60.0f, 30.0f}, {0.0f, 0.0f, 18.0f}};   // KT1 lint: allow frame-literal DESIGN: a mark size in elmos; DESIGN: largest first
	float area_unit = 16.0f;          // DESIGN: elmos of area of effect per area_squares
	float size_per_area = 1.3f;       // DESIGN
	float death_factor = 1.5f;        // DESIGN: a death blast's mark is wider
	float size_max = 150.0f;          // DESIGN
	float weapon_size = 0.7f;         // DESIGN: a weapon hit's mark: share of the tier's size
	float weapon_alpha = 1.0f;        // PARITY: the original lays a scripted decal at full alpha (CWldTerrainDecal starts at 1, no alpha argument)
	float alpha = 0.92f;              // DESIGN
	float life_s = 140.0f;            // DESIGN
	float life_spread = 0.2f;         // DESIGN: plus or minus
	float death_life_s = 200.0f;      // DESIGN: a death mark: this
	float death_life_random_s = 150.0f;   // DESIGN: plus up to this
	float death_cut_base = 300.0f;        // PARITY:SCORCH-DEATH-CUT a death mark's cut-off, map units: this
	float death_cut_rand = 300.0f;        // PARITY:SCORCH-DEATH-CUT plus up to this
	float fade_s = 25.0f;             // DESIGN
	float alpha_step = 0.04f;         // DESIGN: the alpha is written when it moved this much
	int cap = 400;                    // DESIGN: marks at scale 1
	float per_step = 4.0f;            // DESIGN: new marks per step at scale 1
	float cell = 48.0f;               // DESIGN: merge grid, elmos
	float merge_share = 0.5f;         // DESIGN: a hit within this share of a mark's size renews it
	float min_ground = 3.0f;          // DESIGN: no mark lower than this above the water
	float air_share = 0.45f;          // DESIGN: higher above the ground than size x this + air_add is an air burst
	float air_add = 14.0f;            // DESIGN
	float edge = 32.0f;               // DESIGN: no mark this near the map edge
	// RND-006 R3, the generic scorch of a weapon impact (pack G0-DRAWZOOM-v4 [impact_scorch], case RND-006-E):
	// a = min(1, damage / damage_full) x radius, u uniform [0, 1); size = a (size_base + size_u u); cut-off = cut_base +
	// cut_a a (1 + u); life = life_base + life_a a (1 + u). Radius, size and cut-off in map units (x elmos_per_mu = elmos).
	float impact_damage_full = 100.0f;    // PARITY:G0-DRAWZOOM-v4 impact_scorch (a = min(1, damage / 100) * damage_radius)
	float impact_size_base = 0.75f;       // PARITY:G0-DRAWZOOM-v4 impact_scorch.size_formula
	float impact_size_u = 0.2f;           // PARITY:G0-DRAWZOOM-v4 impact_scorch.size_formula
	float impact_cut_base = 10.0f;        // PARITY:G0-DRAWZOOM-v4 impact_scorch.cutoff_formula
	float impact_cut_a = 30.0f;           // PARITY:G0-DRAWZOOM-v4 impact_scorch.cutoff_formula
	float impact_life_base = 8.0f;        // PARITY:G0-DRAWZOOM-v4 impact_scorch.lifetime_formula_s
	float impact_life_a = 8.0f;           // PARITY:G0-DRAWZOOM-v4 impact_scorch.lifetime_formula_s
	float impact_draw = 0.1f;             // PARITY:G0-DRAWZOOM-v4 impact_scorch.made_when (a one-in-ten draw)
	float elmos_per_mu = 8.0f;            // REQ CAM-001 v5 Units (map units x 8 = elmos)
	float parity_size_min = 1.0f;     // DESIGN: a look's own mark; the original's smallest is 4 (a beam 1 map unit wide)
	float parity_alpha = 1.0f;        // PARITY: as weapon_alpha, full
	int scan_max = 600;               // DESIGN: marks looked at per expiry pass
	float expire_every_s = 1.0f;      // DESIGN
	std::string death_prefix = "sp_death";     // DESIGN: weapons whose blast is a death's
	std::string texture_format = "mainscar_%d";   // DESIGN: the biome's four, ScorchTextures.h
	std::string setting = "KardashevDecalScale";  // DESIGN
	std::string setting_alias = "SplinterDecalScale";   // DESIGN
	template<class S> void Describe(S& s) {
		s.List("tiers", tiers, [](auto& o, ScorchTierRow& r) { r.Describe(o); });
		s.Field("area_unit", area_unit);
		s.Field("size_per_area", size_per_area);
		s.Field("death_factor", death_factor);
		s.Field("size_max", size_max);
		s.Field("weapon_size", weapon_size);
		s.Field("weapon_alpha", weapon_alpha);
		s.Field("alpha", alpha);
		s.Field("life_s", life_s);
		s.Field("life_spread", life_spread);
		s.Field("death_life_s", death_life_s);
		s.Field("death_life_random_s", death_life_random_s);
		s.Field("death_cut_base", death_cut_base);
		s.Field("death_cut_rand", death_cut_rand);
		s.Field("fade_s", fade_s);
		s.Field("alpha_step", alpha_step);
		s.Field("cap", cap);
		s.Field("per_step", per_step);
		s.Field("cell", cell);
		s.Field("merge_share", merge_share);
		s.Field("min_ground", min_ground);
		s.Field("air_share", air_share);
		s.Field("air_add", air_add);
		s.Field("edge", edge);
		s.Field("impact_damage_full", impact_damage_full);
		s.Field("impact_size_base", impact_size_base);
		s.Field("impact_size_u", impact_size_u);
		s.Field("impact_cut_base", impact_cut_base);
		s.Field("impact_cut_a", impact_cut_a);
		s.Field("impact_life_base", impact_life_base);
		s.Field("impact_life_a", impact_life_a);
		s.Field("impact_draw", impact_draw);
		s.Field("elmos_per_mu", elmos_per_mu);
		s.Field("parity_size_min", parity_size_min);
		s.Field("parity_alpha", parity_alpha);
		s.Field("scan_max", scan_max);
		s.Field("expire_every_s", expire_every_s);
		s.Field("death_prefix", death_prefix);
		s.Field("texture_format", texture_format);
		s.Field("setting", setting);
		s.Field("setting_alias", setting_alias);
	}
};

// size: a death tier's diameter, elmos; damage and radiusMu (the weapon's damage radius, map units): the generic scorch
struct ScorchTier { float size = 0.0f; bool death = false; float damage = 0.0f, radiusMu = 0.0f; };

struct ScorchMark {
	uint32_t handle = 0;
	float x = 0.0f, z = 0.0f, size = 0.0f, alpha = 0.0f, alpha0 = 0.0f, born = 0.0f, life = 0.0f;
	float cutoff = 0.0f;  // elmos of camera zoom
	int64_t cell = 0;
	bool live = true;     // false: gone, but still holding its place under the cap until the oldest passes it
	Core::Fx::SeenMask seen = 0;  // discovery persists separately for each observer
	bool concealed = false;
};
struct CellMark { int64_t cell = 0; uint32_t handle = 0; };

struct ScorchStats { uint32_t created = 0, merged = 0, dropped = 0, alive = 0; };

struct ScorchState {
	std::vector<ScorchTier> tiers;            // by weapon def id
	std::vector<uint8_t> parityWeapon;        // by weapon def id: its mark comes as a Parity scorch
	// in creation order, with the places of marks that went early; the first `keeps` of them stay for good, under a cap of their own
	std::vector<ScorchMark> marks;
	uint32_t keeps = 0;
	std::vector<CellMark> grid;               // sorted by cell
	std::vector<std::string> textures;        // of the map's biome
	std::vector<std::string> craters;         // the same, each with its relief; empty: a crater takes one of `textures`
	KT1::FxDraw::Random random;
	int32_t step = -1, made = 0;
	int32_t span = 1;                         // sim steps this call covers: each has its own share of new marks
	float scale = 1.0f, nextExpire = 0.0f;
	float lastX = 0.0f, lastZ = 0.0f;         // RND-006 R3 last_effects_position: one for all projectiles, elmos
	bool hasLast = false;
	int32_t observer = -1;   // -1: full view
	bool concealed = false;  // some live marks still await this observer's first sight
	uint32_t scan = 0;
	ScorchStats stats;
};

struct MarkWorld {                            // asked of the caller
	void* ctx = nullptr;
	float (*groundHeight)(void* ctx, float x, float z) = nullptr;
	float mapSizeX = 0.0f, mapSizeZ = 0.0f;
	float hiddenSeconds = 0.0f;      // age when first revealed
};

ScorchTier TierOf(const ScorchConfig& c, const Core::Fx::WeaponFx& weapon, bool death);
// criteriaDeaths: a unit's death mark is the criteria effects' (Draw/FxBuild asks for it), so a death tier is skipped
void OnScorch(ScorchState& s, const ScorchConfig& c, const Core::Fx::Scorch& e, bool criteriaDeaths, int32_t step, float now,
	const MarkWorld& world, DecalOutput& out);
// a death mark of a given diameter, life and alpha (GG.Scorch.Death), also in the shallows: who asks knows the layer; false: marks are off
bool DeathMark(ScorchState& s, const ScorchConfig& c, float x, float z, float size, float lifeS, float alpha, float now,
	const MarkWorld& world, DecalOutput& out);
void ExpireScorch(ScorchState& s, const ScorchConfig& c, float now, DecalOutput& out);
void FocusScorch(ScorchState& s, int observer, bool (*seen)(float x, float z), DecalOutput& out);
void ClearScorch(ScorchState& s, DecalOutput& out);

} // namespace KT1::FxDecals

#endif

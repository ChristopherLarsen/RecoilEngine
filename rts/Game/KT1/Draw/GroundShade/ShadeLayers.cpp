/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 GroundShade: the layers' rules, as LuaUI/Widgets/gfx_ground_shade.lua has them (LUA-FREE D08). The caller owns the
// level gate (nothing is queued below level 2), the sight test and the clock.

#include "Game/KT1/Draw/GroundShade/ShadeLayers.h"
#include "Game/KT1/Draw/GroundShade/ShadeTrig.h"

#include <algorithm>

namespace KT1::GroundShade {

namespace {
constexpr float LUA_PI = 3.14159265358979323846f;   // DESIGN: the script's math.pi (its numbers are floats)
constexpr float TURN_HALVES = 2.0f;            // DESIGN: half turns in a turn
constexpr int CHANNELS = 3;                    // DESIGN: red, green, blue
constexpr int32_t FULL_LEVEL = 2;              // DESIGN: the level with scorch and glow
constexpr float WET_BAND_FLOOR = 0.001f;       // DESIGN: the shader divides its smoothstep by the band: never zero
constexpr float DEFAULT_UNIT_RADIUS = 16.0f;   // DESIGN: a unit without a radius
constexpr int32_t DEFAULT_FOOTPRINT = 4;       // DESIGN: a def without a footprint side
}

int32_t EffectiveLevel(const ShadeState& s) { return (s.limited && s.level > 1) ? 1 : s.level; }

const BiomeShade& BiomeOf(const ShadeConfig& c, const std::string& biome) {
	static const BiomeShade none;
	const BiomeShade* fallback = &none;
	for (const BiomeShade& b: c.biomes) {
		if (b.biome == biome) return b;
		if (b.biome == "default") fallback = &b;
	}
	return *fallback;
}

bool QueueBlast(ShadeState& s, const ShadeConfig& c, float x, float z, float areaOfEffect) {
	// "more than", so the queue holds one blob past blobs_max (as the Lua)
	if (areaOfEffect < c.min_area || static_cast<int64_t>(s.blobs.size()) > c.blobs_max) return false;
	const float radius = std::min(areaOfEffect * c.blast_radius_share, c.blast_radius_max);
	const float strength = c.scorch_per_blob * std::min(1.0f, areaOfEffect / c.blast_area_ref + c.blast_strength_base);
	s.blobs.push_back({x, z, radius, strength});
	return true;
}

// a death is queued however full the queue is (as the Lua)
bool QueueDeath(ShadeState& s, const ShadeConfig& c, float x, float z, float unitRadius, bool building) {
	float r = (unitRadius > 0.0f) ? unitRadius : DEFAULT_UNIT_RADIUS;
	if (building) r *= c.death_building_radius;
	const float radius = std::min(r * c.death_radius_share + c.death_radius_add, c.death_radius_max);
	const float strength = c.scorch_per_blob * (building ? c.death_building_strength : c.death_unit_strength);
	s.blobs.push_back({x, z, radius, strength});
	return true;
}

bool AddBlob(ShadeState& s, const ShadeConfig&, const Blob& blob) {
	s.blobs.push_back(blob);
	return true;
}

GlowDisc BuildingGlow(const ShadeConfig& c, float x, float z, int32_t xsize, int32_t zsize, const float (&teamRgb)[3]) {
	const int32_t side = std::max(xsize > 0 ? xsize : DEFAULT_FOOTPRINT, zsize > 0 ? zsize : DEFAULT_FOOTPRINT);
	GlowDisc g;
	g.x = x;
	g.z = z;
	g.radius = static_cast<float>(side) * c.glow_footprint + c.glow_add;
	for (int i = 0; i < CHANNELS; ++i) g.rgb[i] = teamRgb[i] * c.glow_peak;
	return g;
}

bool DecayDue(const ShadeState& s, const ShadeConfig& c, float now) { return now - s.lastDecay >= c.decay_every_s; }

// the period alone decides; glowDirty is not read (the Lua sets its flag and never reads it)
bool GlowDue(const ShadeState& s, const ShadeConfig& c, float now) { return now - s.lastGlow >= c.glow_every_s; }

// One strip per band of the profile, 2 * (disc_segments + 1) vertices each, inner edge first; draw each run as its own
// strip. All in float and in the Lua's order of operations (its numbers are floats), so the vertices are the Lua's.
void DiscVertices(const ShadeConfig& c, float x, float z, float radius, float peak, const std::vector<ProfileStop>& profile,
	const float (&rgb)[3], std::vector<DiscVertex>& out) {
	const int32_t segments = c.disc_segments;
	if (segments < 1) return;
	const auto vertex = [&](float c1, float s1, float r, float v) {
		out.push_back({x + c1 * r, z + s1 * r, {rgb[0] * v, rgb[1] * v, rgb[2] * v, v}});
	};
	for (size_t k = 0; k + 1 < profile.size(); ++k) {
		const float innerR = profile[k].radius * radius, innerV = profile[k].value * peak;
		const float outerR = profile[k + 1].radius * radius, outerV = profile[k + 1].value * peak;
		for (int32_t q = 0; q <= segments; ++q) {
			const float angle = static_cast<float>(q) / static_cast<float>(segments) * TURN_HALVES * LUA_PI;
			const float cosine = DiscCos(angle), sine = DiscSin(angle);
			vertex(cosine, sine, innerR, innerV);
			vertex(cosine, sine, outerR, outerV);
		}
	}
}

// debug: the scorch texture's overlay (ground_shade_debug 1); for the glow overlay (2) the caller passes level 2
ShadeUniforms UniformsOf(const ShadeConfig& c, const BiomeShade& biome, int32_t level, bool debug, const float (&eye)[3]) {
	ShadeUniforms u;
	for (int i = 0; i < CHANNELS; ++i) {
		u.eye[i] = eye[i];
		u.wetTint[i] = c.wet_tint[i];
		u.detailLight[i] = biome.light[i];
	}
	u.level = static_cast<float>(debug ? FULL_LEVEL : level);
	u.waterLevel = c.water_level;
	u.wetBand = c.wet_band * biome.wet + WET_BAND_FLOOR;
	u.detailAmp = biome.amp;
	u.detailScale = biome.cell;
	u.detailFade = biome.fade;
	u.scorchAmp = debug ? c.scorch_amp_debug : c.scorch_amp;
	return u;
}

} // namespace KT1::GroundShade

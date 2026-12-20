/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxDecals: the terrain dressing (LUA-FREE D16; LuaRules/Gadgets/gfx_terrain_decals.lua and gamedata/decal_cutoff.lua).
// The arithmetic is in float, as the Lua's number is in this engine: the same map gives the same decals as the gadget,
// including where a large number loses digits.

#include "Game/KT1/Draw/Decals/Dressing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace KT1::FxDecals {
namespace {
constexpr float PI = 3.14159265358979323846f;      // DESIGN: half a turn
constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn
constexpr int RING = 8;                            // DESIGN (gfx_terrain_decals.lua): points round a spot
constexpr int SEED_SKIP = 20;                      // DESIGN: draws thrown away after seeding
constexpr float MILLION = 1e6f;                    // DESIGN: the rate is per million square map units

// Lua's modulo of floats
float Mod(float a, float b) { return a - std::floor(a / b) * b; }

float Between(WichmannHill& rng, float lo, float hi) { return lo + (hi - lo) * NextUnit(rng); }

struct Spot { float x = 0.0f, z = 0.0f, width = 0.0f, length = 0.0f, rotation = 0.0f; };

float Height(const DressingWorld& w, float x, float z) {
	return w.groundHeight != nullptr ? w.groundHeight(w.ctx, x, z) : 0.0f;
}

void Normal(const DressingWorld& w, float x, float z, float (&n)[3]) {
	n[0] = 0.0f;
	n[1] = 1.0f;
	n[2] = 0.0f;
	if (w.groundNormal != nullptr) w.groundNormal(w.ctx, x, z, n);
}

// the direction of water within `reach`, as an angle; false: none
bool WaterNear(const DressingConfig& c, const DressingWorld& w, float x, float z, float& angle) {
	for (int i = 0; i < RING; ++i) {
		const float a = static_cast<float>(i) * PI / 4.0f;     // DESIGN: eighths of a turn
		if (Height(w, x + c.shore_reach * std::cos(a), z + c.shore_reach * std::sin(a)) < c.water_probe) {
			angle = a;
			return true;
		}
	}
	return false;
}

bool Dry(const DressingConfig& c, const DressingWorld& w, float x, float z, float radius) {
	for (int i = 0; i < RING; ++i) {
		const float b = static_cast<float>(i) * PI / 4.0f;     // DESIGN: eighths of a turn
		if (Height(w, x + radius * std::cos(b), z + radius * std::sin(b)) < c.shore_dry) return false;
	}
	return true;
}

// width, then length: its own range, or the width times 0.8 to 1.2
void Sides(WichmannHill& rng, const DressingTypeRow& row, Spot& spot) {
	spot.width = Between(rng, row.width[0], row.width[1]);
	spot.length = row.length[1] > 0.0f ? Between(rng, row.length[0], row.length[1])
		: spot.width * Between(rng, 0.8f, 1.2f);     // DESIGN (gfx_terrain_decals.lua Rule)
}

// the crescent opens toward the water but lies wholly on dry ground: walked back from the water until its ring is dry
bool Shore(WichmannHill& rng, const DressingConfig& c, const DressingTypeRow& row, const DressingWorld& w, Spot& spot) {
	float angle = 0.0f;
	if (!WaterNear(c, w, spot.x, spot.z, angle)) return false;
	Sides(rng, row, spot);
	const float radius = 0.5f * std::max(spot.width, spot.length);     // DESIGN: half the longer side
	const float ca = std::cos(angle), sa = std::sin(angle);
	for (float d = 0.0f; d <= c.shore_back && c.shore_step > 0.0f; d += c.shore_step) {
		const float x = spot.x - ca * d, z = spot.z - sa * d;
		if (!Dry(c, w, x, z, radius)) continue;
		spot.x = x;
		spot.z = z;
		spot.rotation = angle + PI / 2.0f;     // DESIGN: across the way to the water
		return true;
	}
	return false;
}

// whether the spot suits the kind; if so, its size and rotation
bool Rule(WichmannHill& rng, const DressingConfig& c, DressingType kind, const DressingWorld& w, Spot& spot) {
	const DressingTypeRow& row = c.types[static_cast<size_t>(kind)];
	const float height = Height(w, spot.x, spot.z);
	float n[3];
	Normal(w, spot.x, spot.z, n);
	const float slope = 1.0f - n[1];
	const bool shore = kind == DressingType::Shore;
	const bool high = shore ? height > row.min_height : height >= row.min_height;
	if (!high || (row.max_height > 0.0f && height >= row.max_height)) return false;
	if (row.slope_min > 0.0f && slope <= row.slope_min) return false;
	if (row.slope_max < 1.0f && slope >= row.slope_max) return false;
	if (shore) return Shore(rng, c, row, w, spot);
	Sides(rng, row, spot);
	if (kind == DressingType::Erosion)     // runnels run down the slope
		spot.rotation = std::atan2(n[0], n[2]) + Between(rng, -c.erosion_turn, c.erosion_turn);
	else
		spot.rotation = NextUnit(rng) * TAU;
	return true;
}

size_t PickType(WichmannHill& rng, const DressingConfig& c) {
	float total = 0.0f;
	for (const DressingTypeRow& t : c.types) total += t.weight;
	float r = NextUnit(rng) * total;
	for (size_t i = 0; i < c.types.size(); ++i) {
		r -= c.types[i].weight;
		if (r <= 0.0f) return i;
	}
	return 0;
}

using KindMask = std::array<bool, static_cast<size_t>(DressingType::Count)>;

// the kinds a scatter_kinds list keeps; false: no list (every kind, the old path)
bool KeptKinds(const DressingConfig& c, const std::vector<std::string>* kinds, KindMask& kept) {
	kept.fill(true);
	if (kinds == nullptr || kinds->empty()) return false;
	for (size_t i = 0; i < kept.size(); ++i)
		kept[i] = i < c.types.size() && std::find(kinds->begin(), kinds->end(), c.types[i].name) != kinds->end();
	return true;
}

// PickType over the kept kinds only (a filtered row has weight 0 and is never picked)
size_t PickKept(WichmannHill& rng, const DressingConfig& c, const KindMask& kept) {
	float total = 0.0f;
	size_t last = 0;
	for (size_t i = 0; i < kept.size(); ++i)
		if (kept[i]) { total += c.types[i].weight; last = i; }
	float r = NextUnit(rng) * total;
	for (size_t i = 0; i < kept.size(); ++i) {
		if (!kept[i] || c.types[i].weight <= 0.0f) continue;
		r -= c.types[i].weight;
		if (r <= 0.0f) return i;
	}
	return last;
}

using KindTextures = std::array<std::array<int, 2>, static_cast<size_t>(DressingType::Count)>;     // DESIGN: two per kind

// 12 textures per biome (6 kinds, 2 each), after the scorch marks. A kind of which the engine knows one texture takes it
// twice; false: it knows none of a kind's.
bool TexturesOf(const DressingConfig& c, const DressingIn& in, const KindMask& kept, KindTextures& numbers) {
	for (size_t kind = 0; kind < numbers.size(); ++kind) {
		const int first = c.first_texture + (in.biome - 1) * c.per_biome + static_cast<int>(kind) * 2 + 1;     // DESIGN
		std::array<int, 2>& pair = numbers[kind];     // DESIGN
		pair = {first, first + 1};
		if (in.known == nullptr || !kept[kind]) continue;     // a kind not scattered needs no texture
		bool has[2] = {};     // DESIGN
		for (size_t i = 0; i < pair.size(); ++i) {
			char name[TEXTURE_NAME];
			std::snprintf(name, sizeof(name), c.texture_format.c_str(), pair[i]);
			has[i] = std::find(in.known->begin(), in.known->end(), name) != in.known->end();
		}
		if (!has[0] && !has[1]) return false;
		if (!has[0]) pair[0] = pair[1];
		if (!has[1]) pair[1] = pair[0];
	}
	return true;
}

void Lay(DressingState& s, const DressingConfig& c, const DressingIn& in, WichmannHill& rng, size_t kind, int number,
	const Spot& spot, DecalOutput& out) {
	DecalRequest r;
	r.kind = MarkKind::Dressing;
	r.mapDressing = true;
	r.fadeFraction = c.fade_fraction;
	r.minAlpha = c.min_alpha;
	r.handle = out.nextHandle++;
	std::snprintf(r.texture, sizeof(r.texture), c.texture_format.c_str(), number);
	r.x = spot.x;
	r.z = spot.z;
	r.halfX = spot.width;
	r.halfZ = spot.length;
	r.rotation = spot.rotation;
	r.alpha = in.alpha;
	if (c.cutoff_on) {
		r.cutoff = CutoffElmos(c, CutoffQuantile(spot.x, spot.z, c.map_unit));
		s.cuts.push_back({r.cutoff, r.handle});
	}
	out.requests.push_back(r);
	++s.created;
	++s.byType[kind];
}

float RateOf(const DressingConfig& c, float side) {
	float best = -1.0f, rate = c.rate_default;
	for (const RateRow& row : c.rates) {
		const float distance = std::fabs(std::log(side / static_cast<float>(row.size_units)));
		if (row.size_units > 0 && (best < 0.0f || distance < best)) {
			best = distance;
			rate = row.per_million;
		}
	}
	return rate;
}
} // namespace

void SeedDressing(WichmannHill& rng, const DressingIn& in, const DressingWorld& world) {
	const float biome = static_cast<float>(in.biome > 0 ? in.biome : 1);
	// DESIGN (gfx_terrain_decals.lua Place): the map's size, name length and biome
	const float h = world.mapSizeX * 7919.0f + world.mapSizeZ * 104729.0f + static_cast<float>(in.mapNameLength) * 31.0f
		+ biome * 977.0f;     // DESIGN
	rng.s1 = static_cast<int32_t>(Mod(h, 30000.0f) + 1.0f);              // DESIGN
	rng.s2 = static_cast<int32_t>(Mod(h * 7.0f, 30000.0f) + 1.0f);       // DESIGN
	rng.s3 = static_cast<int32_t>(Mod(h * 13.0f, 30000.0f) + 1.0f);      // DESIGN
	for (int i = 0; i < SEED_SKIP; ++i) NextUnit(rng);
}

// Wichmann-Hill: three small multiplicative generators
float NextUnit(WichmannHill& rng) {
	rng.s1 = (171 * rng.s1) % 30269;     // DESIGN: the published constants
	rng.s2 = (172 * rng.s2) % 30307;     // DESIGN
	rng.s3 = (170 * rng.s3) % 30323;     // DESIGN
	return Mod(static_cast<float>(rng.s1) / 30269.0f + static_cast<float>(rng.s2) / 30307.0f     // DESIGN
		+ static_cast<float>(rng.s3) / 30323.0f, 1.0f);                                          // DESIGN
}

float CutoffElmos(const DressingConfig& c, float quantile) {
	if (c.cutoffs.empty()) return 0.0f;
	const float u = std::clamp(quantile, 0.0f, 1.0f);
	for (size_t i = 1; i < c.cutoffs.size(); ++i) {
		const QuantileRow& a = c.cutoffs[i - 1];
		const QuantileRow& b = c.cutoffs[i];
		if (u > b.quantile) continue;
		const float t = (u - a.quantile) / (b.quantile - a.quantile);
		return a.cutoff * std::pow(b.cutoff / a.cutoff, t) * c.map_unit;
	}
	return c.cutoffs.back().cutoff * c.map_unit;
}

float CutoffQuantile(float x, float z, float cell) {
	const float ix = std::floor(x / cell), iz = std::floor(z / cell);
	return Mod(ix * 73856093.0f + iz * 19349663.0f, 1000003.0f) / 1000003.0f;   // DESIGN: a position hash
}

TerrainDecalType LookupTerrainDecalType(const std::string& name) {
	if (name.empty() || name == "Albedo") return TerrainDecalType::Albedo;
	if (name == "Undefined") return TerrainDecalType::Undefined;
	if (name == "Normals") return TerrainDecalType::Normals;
	if (name == "Water Mask") return TerrainDecalType::WaterMask;
	if (name == "Water Albedo") return TerrainDecalType::WaterAlbedo;
	if (name == "Water Normals") return TerrainDecalType::WaterNormals;
	if (name == "Glow") return TerrainDecalType::Glow;
	if (name == "Alpha Normals") return TerrainDecalType::AlphaNormals;
	if (name == "Glow Mask") return TerrainDecalType::GlowMask;
	if (name == "AlbedoXP") return TerrainDecalType::AlbedoXP;
	return TerrainDecalType::Undefined;
}

float TerrainDiagonal(float halfW, float halfL, float rotation) {
	const float sideW = std::fabs(2.0f * halfW), sideL = std::fabs(2.0f * halfL);     // the full sides
	const float ca = std::fabs(std::cos(rotation)), sa = std::fabs(std::sin(rotation));
	const float boxW = sideW * ca + sideL * sa, boxL = sideW * sa + sideL * ca;     // the rotated bounding box
	return std::sqrt(boxW * boxW + boxL * boxL);
}

float TerrainCutoffLOD(TerrainDecalType type, float diag, float explicitCutoff, const DressingConfig& cfg) {
	if (explicitCutoff > 0.0f) return explicitCutoff;
	if (diag <= 0.0f) return 0.0f;
	const bool albedo = type == TerrainDecalType::Albedo || type == TerrainDecalType::WaterAlbedo
		|| type == TerrainDecalType::GlowMask;     // DESIGN (TER-008): the long-faded types
	return diag * (albedo ? cfg.albedo_factor : cfg.normal_factor);
}

float TerrainLodAlpha(float dist, float cutoff, float nearCutoff, const DressingConfig& cfg) {
	const float d = std::max(dist, 0.0f);
	const float fade = std::clamp(cfg.fade_fraction, 0.0f, 1.0f);     // DESIGN (TER-008): where a fade starts, as a share
	float alpha = 1.0f;
	if (nearCutoff > 0.0f) {     // TER-008: a near cut-off's lane alone, as CWldTerrainDecal::GetLODAlpha has it
		const float nearStart = fade * nearCutoff;
		if (nearCutoff <= nearStart) alpha = d >= nearCutoff ? 1.0f : 0.0f;     // a fade of 1 or more: a step at the near cut-off
		else if (d <= nearStart) alpha = 0.0f;
		else if (d < nearCutoff) alpha = (d - nearStart) / (nearCutoff - nearStart);
	} else if (cutoff > 0.0f) {     // else the far lane alone
		const float farStart = fade * cutoff;
		if (d >= cutoff) alpha = 0.0f;
		else if (d > farStart && cutoff > farStart) alpha = (cutoff - d) / (cutoff - farStart);
	}
	return std::clamp(alpha, 0.0f, 1.0f);
}

bool TerrainDecalDrawn(float dist, float cutoff, float nearCutoff, const DressingConfig& cfg) {
	return TerrainLodAlpha(dist, cutoff, nearCutoff, cfg) >= cfg.min_alpha;
}

std::array<float, 10> LodThresholds(const std::vector<float>& areas) {
	std::array<float, 10> thresholds{};     // slot 0 stays 0: every decal clears it
	if (areas.empty()) return thresholds;
	std::vector<float> distinct = areas;
	std::sort(distinct.begin(), distinct.end());
	distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
	const size_t count = distinct.size();
	for (size_t i = 1; i < thresholds.size(); ++i) {
		size_t index = count * i / 10;     // floor(count x i x 0.1)
		if (index >= count) index = count - 1;
		thresholds[i] = distinct[index];
	}
	return thresholds;
}

TerrainDecalGroups TerrainGroups(const std::vector<std::string>& names) {
	TerrainDecalGroups result;
	for (size_t i = 0; i < names.size(); ++i) {
		if (names[i].empty()) {
			result.ungrouped.push_back(static_cast<int>(i));
			continue;
		}
		TerrainDecalGroup* group = nullptr;
		for (TerrainDecalGroup& g : result.groups)
			if (g.name == names[i]) { group = &g; break; }
		if (group == nullptr) {
			result.groups.push_back({names[i], {}});
			group = &result.groups.back();
		}
		group->members.push_back(static_cast<int>(i));
	}
	return result;
}

std::vector<RateRow> RateRows(const std::vector<int>& classes, const std::vector<RateRow>& given, float fallback) {
	std::vector<RateRow> rows;
	rows.reserve(classes.size());
	for (const int size : classes) {
		RateRow row{size, fallback};
		for (const RateRow& g : given)
			if (g.size_units == size) row.per_million = g.per_million;
		rows.push_back(row);
	}
	return rows;
}

int32_t DressingCount(const DressingConfig& c, const DressingWorld& world, float scale) {
	const float ux = world.mapSizeX / c.map_unit, uz = world.mapSizeZ / c.map_unit;
	const float rate = RateOf(c, std::sqrt(ux * uz));
	return static_cast<int32_t>(std::floor(rate * ux * uz / MILLION * std::min(scale, 1.0f) + 0.5f));     // DESIGN: rounded
}

void PlaceDressing(DressingState& s, const DressingConfig& c, const DressingIn& in, const DressingWorld& world,
	DecalOutput& out) {
	const float scale = std::min(c.scale_max, in.scale);
	s.done = true;
	if (scale <= 0.0f || in.biome <= 0 || c.types.size() < static_cast<size_t>(DressingType::Count)) return;
	KindMask kept{};
	const bool filtered = KeptKinds(c, in.kinds, kept);
	int32_t want = DressingCount(c, world, scale);
	if (filtered)     // the kept kinds keep their old share of the count
		want = static_cast<int32_t>(std::floor(static_cast<float>(want) * KindsShare(c, in.kinds) + 0.5f));     // DESIGN: rounded
	s.wanted = static_cast<uint32_t>(std::max(want, 0));
	KindTextures textures{};
	if (!TexturesOf(c, in, kept, textures)) {
		s.missing = true;
		return;
	}
	s.cuts.reserve(s.wanted);
	WichmannHill rng;
	SeedDressing(rng, in, world);
	for (int32_t n = 0; n < want; ++n) {
		bool placed = false;
		for (int round = 0; round < c.rounds && !placed; ++round) {     // a kind without a spot is replaced by a new pick
			const size_t kind = std::min(filtered ? PickKept(rng, c, kept) : PickType(rng, c),
				static_cast<size_t>(DressingType::Count) - 1);
			for (int tried = 0; tried < c.tries; ++tried) {
				Spot spot;
				spot.x = Between(rng, c.margin, world.mapSizeX - c.margin);
				spot.z = Between(rng, c.margin, world.mapSizeZ - c.margin);
				if (!Rule(rng, c, static_cast<DressingType>(kind), world, spot)) continue;
				const size_t which = NextUnit(rng) < 0.5f ? 0 : 1;     // DESIGN: one of the two, as floor(draw x 2)
				Lay(s, c, in, rng, kind, textures[kind][which], spot, out);
				placed = true;
				break;
			}
		}
		if (!placed) ++s.dropped;
	}
	std::sort(s.cuts.begin(), s.cuts.end(), [](const CutDecal& a, const CutDecal& b) {
		return a.cutoff != b.cutoff ? a.cutoff < b.cutoff : a.handle < b.handle;
	});
	s.hidden = 0;
}

void ApplyZoom(DressingState& s, float zoomElmos, float alpha, DecalOutput& out, const DressingConfig& cfg) {
	s.zoom = zoomElmos;
	for (NearDecal& near : s.nearCuts) {
		const float fraction = TerrainLodAlpha(zoomElmos, 0.0f, near.cutoff, cfg);
		const float next = fraction < cfg.min_alpha ? 0.0f : near.alpha * fraction;
		if (next == near.current) continue;
		near.current = next;
		DecalRequest r;
		r.op = DecalOp::Alpha;
		r.kind = MarkKind::Dressing;
		r.handle = near.handle;
		r.alpha = next;
		out.requests.push_back(r);
	}
	const auto first = std::upper_bound(s.cuts.begin(), s.cuts.end(), zoomElmos,
		[](float zoom, const CutDecal& d) { return zoom < d.cutoff; });     // drawn: the cut-off lies beyond the zoom
	const int32_t hidden = static_cast<int32_t>(first - s.cuts.begin());
	const auto set = [&](int32_t from, int32_t to, float a) {
		for (int32_t i = from; i < to; ++i) {
			DecalRequest r;
			r.op = DecalOp::Alpha;
			r.kind = MarkKind::Dressing;
			const CutDecal& cut = s.cuts[static_cast<size_t>(i)];
			r.handle = cut.handle;
			r.alpha = (a > 0.0f && cut.alpha >= 0.0f) ? cut.alpha : a;     // a map decal shows again at its own alpha
			out.requests.push_back(r);
		}
	};
	if (hidden > s.hidden) set(s.hidden, hidden, 0.0f);
	else set(hidden, s.hidden, alpha);
	s.hidden = hidden;
}

uint32_t AddCutDecal(DressingState& s, const DecalRequest& create, DecalOutput& out, const std::string& group,
	float ownAlpha) {
	DecalRequest r = create;
	r.op = DecalOp::Create;
	r.kind = MarkKind::Dressing;
	r.handle = out.nextHandle++;
	if (!group.empty()) s.groups[group].push_back(r.handle);
	if (r.nearCutoff > 0.0f) {
		s.nearCuts.push_back({r.nearCutoff, r.alpha, 0.0f, r.handle});
		r.cutoff = 0.0f;   // no simultaneous far fade in the shader
		r.alpha = 0.0f;
		out.requests.push_back(r);
		return r.handle;
	}
	out.requests.push_back(r);
	const CutDecal cut{r.cutoff, r.handle, ownAlpha};
	const auto at = std::upper_bound(s.cuts.begin(), s.cuts.end(), cut, [](const CutDecal& a, const CutDecal& b) {
		return a.cutoff != b.cutoff ? a.cutoff < b.cutoff : a.handle < b.handle;
	});
	s.cuts.insert(at, cut);
	if (s.zoom >= r.cutoff) {     // includes insertion exactly at the hidden prefix boundary
		++s.hidden;
		DecalRequest a;
		a.op = DecalOp::Alpha;
		a.kind = MarkKind::Dressing;
		a.handle = r.handle;
		a.alpha = 0.0f;
		out.requests.push_back(a);
	}
	return r.handle;
}

std::optional<bool> CutDecalDrawn(const DressingState& s, uint32_t handle) {
	for (const NearDecal& near : s.nearCuts)
		if (near.handle == handle) return near.current > 0.0f;
	for (size_t i = 0; i < s.cuts.size(); ++i)
		if (s.cuts[i].handle == handle) return static_cast<int32_t>(i) >= s.hidden;
	return std::nullopt;
}

bool RemoveCutDecal(DressingState& s, uint32_t handle, DecalOutput& out) {
	bool found = false;
	for (size_t i = 0; i < s.cuts.size(); ++i) {
		if (s.cuts[i].handle != handle) continue;
		if (static_cast<int32_t>(i) < s.hidden) --s.hidden;     // the hidden prefix keeps its other members
		s.cuts.erase(s.cuts.begin() + static_cast<std::ptrdiff_t>(i));
		found = true;
		break;
	}
	const auto near = std::find_if(s.nearCuts.begin(), s.nearCuts.end(), [&](const NearDecal& n) { return n.handle == handle; });
	if (near != s.nearCuts.end()) {
		s.nearCuts.erase(near);
		found = true;
	}
	for (auto& entry : s.groups) std::erase(entry.second, handle);
	if (!found) return false;
	DecalRequest r;
	r.op = DecalOp::Remove;
	r.kind = MarkKind::Dressing;
	r.handle = handle;
	out.requests.push_back(r);
	return true;
}

float MapDecalShare(uint32_t index) {
	uint32_t h = index * 2654435761u + 0x9E3779B9u;     // DESIGN: Knuth's multiplier, then a 32-bit finaliser
	h ^= h >> 16;
	h *= 0x85EBCA6Bu;
	h ^= h >> 13;
	h *= 0xC2B2AE35u;
	h ^= h >> 16;
	return static_cast<float>(h >> 8) / 16777216.0f;     // DESIGN: 24 bits, exact in a float, so below 1
}

bool MapDecalKept(uint32_t index, float scale, bool scaled) {
	if (!scaled) return true;
	if (scale <= 0.0f) return false;
	if (scale >= 1.0f) return true;
	return MapDecalShare(index) < scale;
}

float KindsShare(const DressingConfig& c, const std::vector<std::string>* kinds) {
	if (kinds == nullptr || kinds->empty()) return 1.0f;
	float all = 0.0f, kept = 0.0f;
	for (const DressingTypeRow& t : c.types) {
		all += t.weight;
		if (std::find(kinds->begin(), kinds->end(), t.name) != kinds->end()) kept += t.weight;
	}
	return all > 0.0f ? kept / all : 0.0f;
}

bool OverDecal(const DecalPairQuery& q, float x, float z) {
	const float dx = x - q.x, dz = z - q.z;
	const float ca = std::cos(q.rotation), sa = std::sin(q.rotation);
	const float lx = dx * ca + dz * sa, lz = -dx * sa + dz * ca;     // into the decal's own axes
	return std::fabs(lx) <= q.width && std::fabs(lz) <= q.length;
}

int32_t PairFeature(const DecalPairQuery& q, const std::vector<FeatureSpot>& features) {
	if (!q.pairGiven && q.radius <= 0.0f) return -1;
	const float cx = q.pairGiven ? q.pairX : q.x, cz = q.pairGiven ? q.pairZ : q.z;
	int32_t best = -1;
	float bestD = 0.0f;
	for (const FeatureSpot& f : features) {
		if (q.pairGiven) {
			if (!q.pairName.empty() && f.name != q.pairName) continue;
		} else if (!f.reclaimable || !OverDecal(q, f.x, f.z)) {
			continue;
		}
		const float d = (f.x - cx) * (f.x - cx) + (f.z - cz) * (f.z - cz);
		if (d > q.radius * q.radius) continue;
		if (best < 0 || d < bestD || (d == bestD && f.id < best)) {
			best = f.id;
			bestD = d;
		}
	}
	return best;
}

std::vector<uint32_t> DropUnpaired(DressingState& s, std::vector<DecalPair>& pairs,
	bool (*stillThere)(void* ctx, int32_t feature, float x, float z), void* ctx, DecalOutput& out) {
	std::vector<uint32_t> gone;
	if (stillThere == nullptr) return gone;
	std::erase_if(pairs, [&](const DecalPair& p) {
		if (stillThere(ctx, p.feature, p.x, p.z)) return false;
		RemoveCutDecal(s, p.handle, out);
		gone.push_back(p.index);
		return true;
	});
	return gone;
}

std::vector<std::string> DecalTallyLines(const DressingState& s) {
	std::vector<std::string> lines;
	char line[TEXTURE_NAME + 48];     // DESIGN: the prefix, the word and a count
	for (const auto& [texture, count] : s.byTexture) {
		std::snprintf(line, sizeof(line), "[KT1DECAL] laid %s %u", texture.c_str(), count);
		lines.emplace_back(line);
	}
	for (const auto& [texture, count] : s.missingTextures) {
		std::snprintf(line, sizeof(line), "[KT1DECAL] missing %s %u", texture.c_str(), count);
		lines.emplace_back(line);
	}
	return lines;
}

} // namespace KT1::FxDecals

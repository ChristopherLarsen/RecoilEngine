/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the per step choices of the draw samples (FxSamplePlan.h): gfx_reclaim_particles' moving builder,
// gfx_build_fx's source, aim and weld points, gfx_tracks' foot pieces and the charge glows' weapons. No engine include.

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"

#include <iterator>
#include <algorithm>
#include <charconv>

namespace KT1::Core::Fx {

namespace {

constexpr float MOVING_ELMOS_PER_S = 1.5f;   // DESIGN: gfx_reclaim_particles.lua: 0.05 elmos a frame at the Lua's rate
constexpr float TOP_SHARE = 0.75f;           // DESIGN: gfx_build_fx.lua Source: this share of the height
constexpr float FEATURE_AIM_LIFT = 6.0f;     // DESIGN: gfx_build_fx.lua Target: elmos above a feature's base

// `name` is `part` followed by the number `k` and nothing else
bool Named(std::string_view name, std::string_view part, int32_t k) {
	if (name.size() <= part.size() || name.substr(0, part.size()) != part) return false;
	char digits[12];   // DESIGN: any int32
	const std::to_chars_result end = std::to_chars(digits, digits + sizeof(digits), k);
	return name.substr(part.size()) == std::string_view(digits, static_cast<size_t>(end.ptr - digits));
}

int32_t PieceNamed(std::span<const std::string_view> pieces, std::string_view part, int32_t k) {
	for (size_t i = pieces.size(); i > 0; --i)
		if (Named(pieces[i - 1], part, k)) return static_cast<int32_t>(i - 1);
	return -1;
}

} // namespace

bool BuilderMoving(float velX, float velZ, float stepSeconds) {
	const float limit = MOVING_ELMOS_PER_S * stepSeconds;
	return velX * velX + velZ * velZ > limit * limit;
}

Vec3 BuilderTop(const Vec3& pos, float height) { return {pos.x, pos.y + height * TOP_SHARE, pos.z}; }

Vec3 FeatureAim(const Vec3& pos) { return {pos.x, pos.y + FEATURE_AIM_LIFT, pos.z}; }

bool WantsTargetPieces(BuildWork kind, bool targetIsFeature) {
	return !targetIsFeature && (kind == BuildWork::Build || kind == BuildWork::Repair);
}

int32_t SpreadPieces(int32_t pieces, int32_t step, std::array<int32_t, BUILD_POINTS>& out) {
	if (pieces <= 0) return 0;
	const int32_t used = std::min(pieces, BUILD_POINTS);
	const int32_t gap = (pieces + BUILD_POINTS - 1) / BUILD_POINTS;   // the widest space between two picks
	const int32_t shift = std::max(step, 0) % gap;
	for (int32_t i = 0; i < used; ++i)
		out[i] = static_cast<int32_t>((static_cast<int64_t>(i) * pieces / used + shift) % pieces);
	return used;
}

int32_t FootPieces(std::span<const std::string_view> pieces, int32_t legs, std::array<int32_t, TRACK_FEET>& out) {
	out.fill(-1);
	const int32_t count = std::clamp(legs, 0, TRACK_FEET);
	int32_t leading = 0;
	for (int32_t i = 0; i < count; ++i) {
		for (const std::string_view part : {std::string_view("sole"), std::string_view("foot"), std::string_view("leg")}) {
			out[i] = PieceNamed(pieces, part, i + 1);
			if (out[i] >= 0) break;
		}
		if (out[i] >= 0 && leading == i) ++leading;
	}
	return leading;
}

int32_t ContrailPieces(std::span<const std::string_view> pieces, std::array<int32_t, CONTRAIL_POINTS>& out) {
	out.fill(-1);
	constexpr std::string_view PART = "contrail";
	int32_t n = 0;
	for (size_t i = 0; i < pieces.size() && n < CONTRAIL_POINTS; ++i) {
		const std::string_view name = pieces[i];
		if (name.size() < PART.size()) continue;
		bool match = true;
		for (size_t c = 0; c < PART.size() && match; ++c)
			match = (name[c] | 0x20) == PART[c];   // ASCII lower case
		if (match) out[n++] = static_cast<int32_t>(i);
	}
	return n;
}

bool FighterWingPair(const UnitDefFx& def, std::span<const std::string_view> pieces, std::array<int32_t, CONTRAIL_POINTS>& out) {
	constexpr auto required = UnitDefFlag::CanFly | UnitDefFlag::Contrail;
	// PARITY: UEA0102, UAA0101, UAA0102, UAA0303, UAA0304, XAA0202 and XSA0102 each list a left and a right contrail bone.
	// Only models with a wingtip socket pair and no contrail pieces of their own are named here.
	constexpr std::string_view PAIRED[] = {"t1_air_fight_a", "t1_air_scout_y", "t1_air_fight_y", "t2_air_fight_y",
		"t3_air_fight_y", "t3_air_hbomb_y", "t1_air_fight_z"};
	if (out[0] >= 0 || (def.flags & required) != required) return false;
	if (std::find(std::begin(PAIRED), std::end(PAIRED), std::string_view(def.name)) == std::end(PAIRED)) return false;
	int32_t left = -1, right = -1;
	for (size_t i = 0; i < pieces.size(); ++i) {
		if (pieces[i] == "socket_wingtip_l") {
			if (left >= 0) return false;
			left = static_cast<int32_t>(i);
		}
		if (pieces[i] == "socket_wingtip_r") {
			if (right >= 0) return false;
			right = static_cast<int32_t>(i);
		}
	}
	if (left < 0 || right < 0) return false;
	out[0] = left;
	out[1] = right;
	return true;
}

bool AddMuzzle(MuzzleSample& sample, int32_t index, const Vec3& muzzle) {
	if (sample.count >= CHARGE_WEAPONS || index < 0 || index >= UINT8_MAX) return false;
	sample.weapon[sample.count] = static_cast<uint8_t>(index + 1);
	sample.muzzle[sample.count] = muzzle;
	++sample.count;
	return true;
}

} // namespace KT1::Core::Fx

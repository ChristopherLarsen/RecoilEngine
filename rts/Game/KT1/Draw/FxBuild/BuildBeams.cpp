/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: the beams, welding arcs, sparks and construction bands (LUA-FREE D15; gfx_build_fx.lua Draw and the drawn
// half of gamedata/fx_build_logic.lua). The work itself (who builds what, within reach) comes from the sim's samples.

#include "Game/KT1/Draw/FxBuild/BuildBeamsLogic.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/UnitMaterial/BuildLook.h"
#include "Game/KT1/Draw/FxBuild/RaceWork.h"

namespace KT1::FxBuild {
namespace {

namespace Shape = BeamShape;
using KT1::FxDraw::Random;
using KT1::FxDraw::Rgba;
using Core::Fx::BuildSample;
using Core::Fx::BuildWork;

float RadiusOf(const BuildSample& w) { return w.targetRadius > 0.0f ? w.targetRadius : Shape::TARGET_RADIUS; }

Rgba Colour(const float (&rgb)[3], float alpha) { return {rgb[0], rgb[1], rgb[2], alpha}; }   // DESIGN: red, green, blue

// a straight line of light: no flow, no orbs, the plain form
void Line(BeamsState& s, const Vec3& from, const Vec3& to, float width, const Rgba& colour) {
	KT1::FxDraw::AddBeam(s.beams, from, to, width, colour, 0.0f, 0.0f, 0.0f, 0.0f);
}

// a textured square facing the camera (`cell` picks one of a sheet's four)
void Sprite(BeamsState& s, const Vec3& at, float half, const Rgba& colour, float texture, float cell) {
	KT1::FxDraw::AddBeam(s.beams, at, at, half, colour, 0.0f, texture, cell / static_cast<float>(Shape::CELLS),
		Shape::FORM_SPRITE);
}

// indices of the wanted items, nearest first (equal distances keep their order), at most `most`
template<class T, class Want> void Nearest(std::vector<int32_t>& order, std::span<const T> items, int32_t most, Want want) {
	order.clear();
	for (int32_t i = 0; i < static_cast<int32_t>(items.size()); i++)
		if (want(items[i])) order.push_back(i);
	std::sort(order.begin(), order.end(), [&items](int32_t a, int32_t b) {
		return items[a].dist != items[b].dist ? items[a].dist < items[b].dist : a < b;
	});
	if (static_cast<int32_t>(order.size()) > most) order.resize(std::max(most, 0));
}

// the target the builder's zap is on; without a memory every zap counts as on the same target
bool SameTarget(const BeamsMemory* memory, int32_t builder, int32_t target) {
	if (memory == nullptr) return true;
	for (const ZapTarget& t : memory->targets)
		if (t.builder == builder) return t.target == target;
	return false;
}

void Remember(BeamsMemory* memory, int32_t builder, int32_t target) {
	if (memory == nullptr) return;
	for (ZapTarget& t : memory->targets)
		if (t.builder == builder) {
			t.target = target;
			return;
		}
	memory->targets.push_back({builder, target});
}

// the welding arc: the builder's zap while it lives on this target, else a new one with its sparks
void Weld(BeamsState& s, const BeamsConfig& c, const BuilderIn& b, BeamsMemory* memory, float now) {
	const BuildSample& w = *b.work;
	auto zap = std::find_if(s.zaps.begin(), s.zaps.end(), [&b](const Zap& z) { return z.builder == b.builder; });
	const bool live = zap != s.zaps.end() && now >= zap->born && now - zap->born < c.weld.life
		&& SameTarget(memory, b.builder, w.target);
	if (!live) {
		s.random.SeedFrom(static_cast<uint32_t>(b.builder), static_cast<uint32_t>(w.target),
			static_cast<uint32_t>(now * 1000.0f));   // DESIGN: a zap's numbers are of its builder, target and millisecond
		const Zap fresh{w.source, WeldPoint(c, w, s.random), now, b.builder};
		if (zap == s.zaps.end()) {
			s.zaps.push_back(fresh);
			zap = s.zaps.end() - 1;
		} else {
			*zap = fresh;
		}
		Remember(memory, b.builder, w.target);
		ThrowSparks(s, c.weld, fresh.to, now, c.weld.sparks);
		s.stats.welds++;
	}
	const float k = 1.0f - (now - zap->born) / c.weld.life;     // a slight fade through the zap
	ForEachSource(w, [&](const Vec3& from) {
		Line(s, from, zap->to, c.weld.glow,
			Colour(c.weld.rgb, c.weld.glow_alpha * (Shape::ZAP_FADE_FLOOR + Shape::ZAP_FADE_SPAN * k)));
		Line(s, from, zap->to, c.weld.core, Colour(c.weld.rgb, c.weld.core_alpha));
		s.stats.beams++;
	});
}

// DESIGN: scan across the near face of a rising Human build. The builder's bearing
// sets the sweep axis. Other forms and repairs still seek sampled pieces.
Vec3 Contact(const BeamsConfig& c, const BuildSample& w, int32_t faction, const Zap* previous, Random& random, const Vec3* capAxis, bool* basePick, const Skin& skin) {
	const bool rising = faction == static_cast<int32_t>(Core::Fx::Faction::Human) && w.kind == BuildWork::Build && w.targetBuild < 1.0f;
	if (!skin.points.empty() && !rising)   // never beside the target, whatever its shape
		return PickSkin(skin, {w.source, w.targetMid, previous != nullptr ? &previous->to : nullptr, w.targetBase,
			w.targetBase + std::max(c.weld.built_floor, w.targetBuild) * w.targetHeight, RadiusOf(w)}, random);
	// A finished generator keeps the same corner vertices. Repair can arrive as curBuild or Repair.
	const bool insetEdges = faction == static_cast<int32_t>(Core::Fx::Faction::Arachnid) &&
		(w.kind == BuildWork::Build || (w.kind == BuildWork::Repair && w.targetBuild >= 1.0f));
	Vec3 point = WeldPoint(c, w, random, insetEdges, capAxis, basePick);
	const float radius = RadiusOf(w);
	const float top = w.targetBase + std::max(c.weld.built_floor, w.targetBuild) * w.targetHeight;
	// A builder's curBuild also points at a fully built unit under repair. Only a rising site has a seam.
	if (rising) {
		const float dx = w.source.x - w.targetMid.x, dz = w.source.z - w.targetMid.z;
		const float length = std::hypot(dx, dz);
		if (length > Shape::SHORT_BEAM) {
			const float nx = dx / length, nz = dz / length;
			const float last = previous == nullptr ? random.Signed() :
				(previous->to.z - w.targetMid.z) * nx - (previous->to.x - w.targetMid.x) * nz;
			const float along = (last < 0.0f ? 0.38f : -0.38f) * radius;   // DESIGN: opposite end of the seam
			const float nearSide = 0.32f * radius;   // DESIGN: seam offset towards the builder
			point = {w.targetMid.x + nx * nearSide - nz * along, top, w.targetMid.z + nz * nearSide + nx * along};
			if (!skin.points.empty()) point = OntoSkin(skin, point, top, radius);   // a shipyard is narrower than the sweep
		}
	}
	// A low piece plus jitter can put the whole shower under the floor.
	point.y = std::clamp(point.y, w.targetBase, std::max(w.targetBase, top + c.weld.over));
	return point;
}

// #7. Project the normal random point onto a convex face of the same base.
// The line between any two corrected contacts lies entirely in those two triangles.
Vec3 OnPanel(const GreyPanel& panel, const Vec3& raw, float base, float top) {
	const Vec3& a = panel.low;
	const Vec3& d = panel.span;
	const Vec3& u = panel.up;
	const float length2 = d.x * d.x + d.y * d.y + d.z * d.z;
	if (length2 <= 0.0f || u.y < 0.996f) return raw;
	const float along = (raw.x - a.x) * d.x + (raw.y - a.y) * d.y + (raw.z - a.z) * d.z;
	const float t = std::clamp(along / length2, 0.04f, 0.96f);   // DESIGN: margin at the panel seams
	const Vec3 low{a.x + t * d.x, a.y + t * d.y, a.z + t * d.z};
	if (low.y < base || low.y > top) return raw;
	const float h = std::clamp((raw.y - low.y) / u.y, 0.0f, std::min(3.8f, (top - low.y) / u.y));
	return {low.x + h * u.x, low.y + h * u.y, low.z + h * u.z};
}

// #7. A point strayed past the corner or the sloped front of the base goes to that slope. Points over the base stay.
Vec3 OnFront(const HadeanFront& front, const Vec3& raw) {
	// DESIGN: base triangles 24 and 25 of final/t1_fac_air_z.s3o, the only faces across this strip
	constexpr float CORNER_X = -14.92f, LEFT = -13.2f, RIGHT = -9.76f, LOW = 0.29f, HIGH = 4.19f;
	constexpr float FOOT_Y = 0.19f, FOOT_Z = 18.71f, SLOPE = 2.28f / 4.10f;
	const Vec3 d{raw.x - front.origin.x, raw.y - front.origin.y, raw.z - front.origin.z};
	const auto along = [&d](const Vec3& axis) { return d.x * axis.x + d.y * axis.y + d.z * axis.z; };
	const float x = along(front.x), y = std::clamp(along(front.y), LOW, HIGH), z = along(front.z);
	const float faceZ = FOOT_Z - (y - FOOT_Y) * SLOPE;
	if (x >= CORNER_X && z <= faceZ) return raw;
	const float side = std::clamp(x, LEFT, RIGHT);
	const auto world = [&](float Vec3::* axis) {
		return front.origin.*axis + side * front.x.*axis + y * front.y.*axis + faceZ * front.z.*axis;
	};
	return {world(&Vec3::x), world(&Vec3::y), world(&Vec3::z)};
}

// A long slide to a different piece should rejoin its original trajectory.
// DESIGN: only a slide longer than twice the correction tapers. It then fades over
// 0.75 of the correction distance, before the path leaves the base wall for the gap.
void PanelTransition(Zap& fresh, const Zap& prior) {
	const bool before = !(prior.panelShift == Vec3{});
	const bool after = !(fresh.panelShift == Vec3{});
	if (before == after) return;
	const Vec3 shift = before ? prior.panelShift : fresh.panelShift;
	const float sign = before ? 1.0f : -1.0f;
	const float dx = fresh.to.x - fresh.from.x + sign * shift.x;
	const float dy = fresh.to.y - fresh.from.y + sign * shift.y;
	const float dz = fresh.to.z - fresh.from.z + sign * shift.z;
	const float length2 = dx * dx + dy * dy + dz * dz;
	const float shift2 = shift.x * shift.x + shift.y * shift.y + shift.z * shift.z;
	if (length2 <= 4.0f * shift2 || shift2 <= 0.0f) return;
	fresh.mixedShift = shift;
	fresh.taper = sign * std::sqrt(length2 / (0.5625f * shift2));
}

// the faction's textured construction beam: to a hit point that travels over the built part, with its glow, ring, licks and sparks
void Textured(BeamsState& s, const BeamsConfig& c, const BuilderIn& b, const BeamForm& form, int32_t faction,
		BeamsMemory* memory, float now, const CutCrowd* cut = nullptr) {
	const BuildSample& w = *b.work;
	const float hold = std::max(cut != nullptr ? c.cut.hold : form.hold, Shape::SHORT_BEAM);
	auto zap = std::find_if(s.zaps.begin(), s.zaps.end(), [&b](const Zap& z) { return z.builder == b.builder; });
	const bool same = zap != s.zaps.end() && SameTarget(memory, b.builder, w.target);
	if (!same || now < zap->born || now - zap->born >= hold) {
		s.random.SeedFrom(static_cast<uint32_t>(b.builder), static_cast<uint32_t>(w.target),
			static_cast<uint32_t>(now * 1000.0f));   // DESIGN: a hit point's numbers are of its builder, target and millisecond
		bool basePick = false;
		Skin drawn = b.skin;
		if (b.rises && drawn.rim != nullptr && !drawn.rim->reach.empty())   // another race helps: what is up of it is the top of the model
			drawn.origin.y -= Core::UnitMaterial::Sunk(w.targetBuild, drawn.rim->top, Core::UnitMaterial::FireOver(drawn.origin.y, drawn.rim->top));
		const Vec3 raw = Contact(c, w, faction, same ? &*zap : nullptr, s.random, b.capAxis, &basePick, drawn);
		Vec3 next = raw;
		if (basePick && b.faction == Core::Fx::Faction::Grey && b.greyPanel.up.y >= 0.996f) {
			const float top = w.targetBase + std::max(c.weld.built_floor, w.targetBuild) * w.targetHeight + c.weld.over;
			next = OnPanel(b.greyPanel, raw, w.targetBase, top);
		}
		if (basePick && b.faction == Core::Fx::Faction::Hadean && b.hadeanFront.on) next = OnFront(b.hadeanFront, raw);
		Zap fresh{same ? zap->to : next, next, now, b.builder, hold, same ? zap->sparked : now - form.spark_every};
		fresh.smoked = same ? zap->smoked : now;
		fresh.panelShift = {next.x - raw.x, next.y - raw.y, next.z - raw.z};
		if (same && b.faction == Core::Fx::Faction::Grey) PanelTransition(fresh, *zap);
		if (zap == s.zaps.end()) {
			s.zaps.push_back(fresh);
			zap = s.zaps.end() - 1;
		} else {
			*zap = fresh;
		}
		Remember(memory, b.builder, w.target);
		s.stats.welds++;
	}
	Vec3 at = zap->to;
	if (form.slide || cut != nullptr) {
		const float t = std::clamp((now - zap->born) / hold, 0.0f, 1.0f);
		const float k = t * t * (3.0f - 2.0f * t);  // DESIGN: ease into the turn
		at = {zap->from.x + (zap->to.x - zap->from.x) * k, zap->from.y + (zap->to.y - zap->from.y) * k,
			zap->from.z + (zap->to.z - zap->from.z) * k};
		if (zap->taper != 0.0f) {
			const float distance = zap->taper > 0.0f ? k : 1.0f - k;
			const float remain = std::max(0.0f, 1.0f - std::abs(zap->taper) * distance);
			const float add = remain * remain - (1.0f - distance);
			at.x += add * zap->mixedShift.x;
			at.y += add * zap->mixedShift.y;
			at.z += add * zap->mixedShift.z;
		}
	}
	// QA L001. Keep the raw zap, turn choice and hold. Move the shared eased contact before any sparks or sprites.
	const auto& deck = b.landDeck;
	if (deck.weight > 0.0f && b.faction == Core::Fx::Faction::Human && w.kind == BuildWork::Build &&
			!w.targetIsFeature && w.targetBuild < 1.0f && w.moreSources == 0) {
		const auto& a = deck.along;
		const auto& p = deck.center;
		const float along = (at.x - p.x) * a.x + (at.y - p.y) * a.y + (at.z - p.z) * a.z;
		// DESIGN: reduce the existing 0.38 radius sweep to the unobstructed four-elmo half span.
		const float z = 4.0f * std::clamp(along / (0.38f * RadiusOf(w)), -1.0f, 1.0f);
		at.x += deck.weight * (p.x + a.x * z - at.x);
		at.y += deck.weight * (p.y + a.y * z - at.y);
		at.z += deck.weight * (p.z + a.z * z - at.z);
	}
	if (cut != nullptr) return Cutting(s, c, b, *zap, at, *cut, now);
	const Rgb colour{form.rgb[0], form.rgb[1], form.rgb[2]};   // DESIGN: red, green, blue
	// DESIGN: the luminous contact is brighter than the feeder. Split the light
	// between sources on multi-bone models, without multiplying the hit flash.
	const float share = 1.0f / std::sqrt(1.0f + static_cast<float>(w.moreSources));
	const Rgba tint{colour.r, colour.g, colour.b, c.beam_alpha * share};
	const Rgba muzzle{colour.r, colour.g, colour.b, tint.a * 0.46f};   // DESIGN: barrel light
	const Rgba hit{colour.r, colour.g, colour.b, c.beam_alpha * 0.78f};   // DESIGN: contact light
	if (form.sparks > 0 && c.weld.max_sparks > 0 && (!same || now - zap->sparked >= form.spark_every)) {
		zap->sparked = now;
		ThrowSparks(s, c.weld, at, now, form.sparks, form.spark_size, colour);
		s.stats.showers[faction]++;
	}
	const float phase = static_cast<float>(b.builder % Shape::PHASE_STEPS) / static_cast<float>(Shape::PHASE_STEPS);
	// the licks change their cell several times a second
	const float cell = static_cast<float>((static_cast<int32_t>(now * Shape::LICK_RATE) + b.builder) % Shape::CELLS);
	ForEachSource(w, [&](const Vec3& from) {
		if (KT1::FxDraw::AddBeam(s.beams, from, at, form.beam_width, tint, form.scroll, static_cast<float>(faction), phase,
			Shape::FORM_TEX_BEAM)) s.stats.textured[faction]++;
		Sprite(s, from, form.glow * Shape::MUZZLE_GLOW, muzzle, Shape::SPRITE_GLOW, 0.0f);
		if (form.plasma > 0.0f) Sprite(s, from, form.plasma * Shape::MUZZLE_GLOW, muzzle, Shape::SPRITE_PLASMA, cell);
		s.stats.beams++;
	});
	if (form.glow > 0.0f) Sprite(s, at, form.glow, hit, Shape::SPRITE_GLOW, 0.0f);
	if (form.plasma > 0.0f) Sprite(s, at, form.plasma, hit, Shape::SPRITE_PLASMA, cell);
	if (form.ring > 0.0f) {
		float grown = now / Shape::RING_S + phase;
		grown -= std::floor(grown);
		Sprite(s, at, form.ring * grown, {colour.r, colour.g, colour.b, c.beam_alpha * (1.0f - grown)}, Shape::SPRITE_RING, 0.0f);
	}
}

void Stream(BeamsState& s, const BeamsConfig& c, const BuilderIn& b, bool limiting) {
	const BuildSample& w = *b.work;
	const BeamLook look = LookOfBeam(c, w.kind, limiting, b.faction);
	if (!look.on) return;
	const float phase = static_cast<float>(b.builder % Shape::PHASE_STEPS) / static_cast<float>(Shape::PHASE_STEPS);
	ForEachSource(w, [&](const Vec3& from) {
		KT1::FxDraw::AddBeam(s.beams, from, SurfaceEnd(c, from, w.targetMid, RadiusOf(w)), look.width,
			{look.colour.r, look.colour.g, look.colour.b, c.beam_alpha}, look.flow, look.orbs ? 1.0f : 0.0f, phase,
			static_cast<float>(look.form.id));
		s.stats.beams++;
		if (look.orbs) s.stats.orbs++;
	});
}

// a builder's work start: kept while it works on the same target, new when it turns to another; the rest are forgotten
void NoteStarts(BeamsState& s, std::span<const BuilderIn> builders, float now) {
	std::erase_if(s.starts, [&](const WorkStart& st) {
		return std::none_of(builders.begin(), builders.end(), [&st](const BuilderIn& b) {
			return b.builder == st.builder && b.work != nullptr && b.work->target == st.target;
		});
	});
	for (const BuilderIn& b : builders) {
		if (b.work == nullptr) continue;
		const bool known = std::any_of(s.starts.begin(), s.starts.end(), [&b](const WorkStart& st) {
			return st.builder == b.builder && st.target == b.work->target;
		});
		if (!known) s.starts.push_back({b.builder, b.work->target, now});
	}
}

// PARITY:AUD-BUILD-FX: the race's beam waits start_s after the work began (BFX-02)
bool Waiting(const BeamsState& s, const BeamsConfig& c, const BuilderIn& b, float now) {
	if (!Welds(b.work->kind) || b.work->targetIsFeature != 0) return false;   // build and repair only: reclaim, capture at once
	int32_t f = static_cast<int32_t>(b.faction);
	if (f < 0 || f >= static_cast<int32_t>(Core::Fx::Faction::Count)) f = 0;
	const float wait = c.forms[f].start_s;
	if (wait <= 0.0f) return false;
	for (const WorkStart& st : s.starts)
		if (st.builder == b.builder && st.target == b.work->target) return now - st.at < wait;
	return false;
}

// a zap past its life is never drawn again: forgotten
void ForgetZaps(BeamsState& s, const BeamsConfig& c, BeamsMemory* memory, float now) {
	std::erase_if(s.zaps, [&](const Zap& z) {
		// a travelling hit point outlives its hold by one more, so the next one starts where it was
		return now - z.born >= (z.life > 0.0f ? z.life * 2.0f : c.weld.life);
	});
	if (memory == nullptr) return;
	std::erase_if(memory->targets, [&s](const ZapTarget& t) {
		return std::none_of(s.zaps.begin(), s.zaps.end(), [&t](const Zap& z) { return z.builder == t.builder; });
	});
}

// the sparks: short streaks along their fall
void DrawSparks(BeamsState& s, const BeamsConfig& c, float now) {
	const WeldLook& weld = c.weld;
	const auto lifeOf = [&weld](const Spark& k) { return k.life > 0.0f ? k.life : weld.spark_life; };
	std::erase_if(s.sparks, [&](const Spark& k) { return now - k.born >= lifeOf(k); });
	for (const Spark& spark : s.sparks) {
		const float t = now - spark.born;
		if (t < 0.0f) continue;
		const float life = lifeOf(spark);
		const float alpha = 1.0f - Shape::SPARK_FADE * t / life;
		if (spark.size > 0.0f) {
			// DESIGN: incandescent at release, then narrow and cool to the faction hue.
			const float heat = 1.0f - t / life;
			const auto hot = [heat](float channel) { return channel + (1.0f - channel) * 0.48f * heat; };   // DESIGN: tip heat
			const float width = spark.size * (0.5f + 0.5f * heat);   // DESIGN: shrink to half
			const float intensity = heat * (2.0f - heat);   // DESIGN: quadratic fade to zero
			KT1::FxDraw::AddBeam(s.beams, SparkAt(c, spark, std::max(0.0f, t - weld.spark_trail * Shape::TEX_SPARK_TRAIL)),
				SparkAt(c, spark, t), width, {hot(spark.colour.r), hot(spark.colour.g), hot(spark.colour.b), intensity}, 0.0f, 0.0f,
				static_cast<float>(static_cast<uint32_t>(spark.born * 1000.0f + spark.vel.x * 7.0f + spark.vel.z * 7.0f + 4096.0f)
					% Shape::CELLS) / static_cast<float>(Shape::CELLS), Shape::FORM_TEX_SPARK);
		} else
			Line(s, SparkAt(c, spark, std::max(0.0f, t - weld.spark_trail)), SparkAt(c, spark, t), weld.spark_width,
				Colour(weld.spark_rgb, alpha));
		s.stats.sparks++;
	}
}

} // namespace

BeamLook LookOfBeam(const BeamsConfig& c, BuildWork kind, bool limiting, Core::Fx::Faction faction) {
	const int32_t k = static_cast<int32_t>(kind);
	if (k < 0 || k >= BEAM_KINDS) return {};
	int32_t f = static_cast<int32_t>(faction);
	if (f < 0 || f >= static_cast<int32_t>(Core::Fx::Faction::Count)) f = 0;     // an unknown race builds the Human way
	const BeamStyle& style = c.styles[k];
	BeamLook look;
	look.on = true;
	look.colour = {style.rgb[0], style.rgb[1], style.rgb[2]};   // DESIGN: red, green, blue
	look.orbColour = {style.orb[0], style.orb[1], style.orb[2]};   // DESIGN: red, green, blue
	look.flow = style.flow;
	look.form = c.forms[f];
	look.width = style.width * look.form.width;
	look.orbs = style.orbs && !limiting;
	return look;
}

bool Welds(BuildWork kind) { return kind == BuildWork::Build || kind == BuildWork::Repair; }

Vec3 SurfaceEnd(const BeamsConfig& c, const Vec3& source, const Vec3& target, float targetRadius) {
	const float dx = target.x - source.x, dy = target.y - source.y, dz = target.z - source.z;
	const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (len < Shape::SHORT_BEAM) return target;
	const float back = std::min(c.surface_share * targetRadius, len * Shape::BACK_SHARE_MAX);
	const float k = back / len;
	return {target.x - dx * k, target.y - dy * k, target.z - dz * k};
}

void BandOf(float progress, float height, float& bandY, float& left) {
	const float p = std::clamp(progress, 0.0f, 1.0f);
	bandY = p * height;
	left = 1.0f - p;
}

// a random sampled piece of the part built so far, strayed a little; without pieces a point in the built part of the body
Vec3 WeldPoint(const BeamsConfig& c, const BuildSample& work, Random& random, bool insetEdges, const Vec3* capAxis, bool* basePick) {
	const float base = work.targetBase;
	const float top = base + std::max(c.weld.built_floor, work.targetBuild) * work.targetHeight + c.weld.over;
	const int32_t points = std::min<int32_t>(work.points, Core::Fx::BUILD_POINTS);
	const Vec3* fit[Core::Fx::BUILD_POINTS] = {};
	const Vec3* low = nullptr;
	int32_t n = 0;
	for (int32_t i = 0; i < points; i++) {
		const Vec3& p = work.targetPieces[i];
		if (p.y <= top) fit[n++] = &p;
		if (low == nullptr || p.y < low->y) low = &p;
	}
	const float reach = c.weld.jitter * RadiusOf(work);
	const auto stray = [&random, reach]() { return random.Signed() * reach; };
	const Vec3* p = low;
	if (n >= 2) p = fit[static_cast<int32_t>(random.Unit() * static_cast<float>(n)) % n];   // DESIGN: a choice needs two
	else if (n == 1) p = fit[0];
	if (basePick != nullptr) *basePick = (p == work.targetPieces);
	Vec3 out;
	if (p == nullptr) {
		out.x = work.targetMid.x + stray();
		out.y = std::min(top, base + random.Unit() * (top - base));
		out.z = work.targetMid.z + stray();
		return out;
	}
	// A ship is narrower than the stray, which put the beam in the water beside it. From a hull point part of the way
	// to the middle is always over the hull, however it lies. The same three draws.
	if (work.targetHull != 0) {
		const float in = 0.5f * std::abs(random.Signed());   // DESIGN: up to half of the way
		out.y = std::min(top, p->y + stray() * Shape::WELD_Y_JITTER);
		random.Signed();
		out.x = p->x + (work.targetMid.x - p->x) * in;
		out.z = p->z + (work.targetMid.z - p->z) * in;
		return out;
	}
	// A mesh piece emits at its first vertex, which may be a corner (L24677). On axes where the
	// whole jitter span fits toward the centre, reflect outward travel. Keep central samples free.
	const auto lateral = [&](float at, float centre) {
		const float step = stray();
		const float offset = at - centre;
		return insetEdges && std::abs(offset) >= reach && step * offset > 0.0f ? at - step : at + step;
	};
	out.x = lateral(p->x, work.targetMid.x);
	out.y = std::min(top, p->y + stray() * Shape::WELD_Y_JITTER);
	out.z = lateral(p->z, work.targetMid.z);

	// A two-piece body with a small cap above a low base. At the cap the body's
	// full jitter would overshoot the roof (L24830). Keep the same three draws.
	if (capAxis != nullptr && insetEdges && work.targetBuild >= 1.0f && points == 2 &&
			low != nullptr && low->y < work.targetMid.y && p->y > work.targetMid.y) {
		const float dx = p->x - capAxis->x, dz = p->z - capAxis->z;
		const float gap = base + work.targetHeight - p->y;
		const float lift = reach * Shape::WELD_Y_JITTER;
		const float radius2 = dx * dx + dz * dz;
		if (gap >= 0.0f && gap < lift && radius2 > 0.0f && radius2 + gap * gap < lift * lift) {
			// DESIGN: a square one cap radius wide fits inside the sampled rim at every rotation.
			const float scale = 0.5f * std::sqrt(radius2) / reach;
			out.x = capAxis->x + (out.x - p->x) * scale;
			out.y = p->y;
			out.z = capAxis->z + (out.z - p->z) * scale;
		}
	}
	return out;
}

Vec3 SparkAt(const BeamsConfig& c, const Spark& spark, float age) {
	const float fall = 0.5f * c.weld.gravity * age * age;   // DESIGN: half g t squared
	return {spark.pos.x + spark.vel.x * age, spark.pos.y + spark.vel.y * age - fall, spark.pos.z + spark.vel.z * age};
}

// A late draw can run past the following step. Hold through offset corrections
// without advancing past the next tick. A real rewind reinitializes this state.
float BeamsState::AdvanceWeldTime(float now, float stepEnd) {
	weldTime = std::min(stepEnd, std::max(weldTime, now));
	return weldTime;
}

void ThrowSparks(BeamsState& s, const WeldLook& weld, const Vec3& at, float now, int count, float size, const Rgb& colour) {
	for (int i = 0; i < count && weld.max_sparks > 0; i++) {
		const float angle = s.random.Unit() * Shape::SPARK_TURN;
		const float speed = weld.spark_speed * (Shape::SPARK_SPEED_FLOOR + Shape::SPARK_SPEED_SPAN * s.random.Unit());
		const float up = speed * (Shape::SPARK_UP_FLOOR + Shape::SPARK_UP_SPAN * s.random.Unit());
		if (static_cast<int>(s.sparks.size()) >= weld.max_sparks) s.sparks.erase(s.sparks.begin());   // the oldest gives way
		s.sparks.push_back({at, {std::cos(angle) * speed, up, std::sin(angle) * speed}, now, size, colour});
	}
}

void InitBeamsState(BeamsState& s, const BeamsConfig& c) {
	s.weldTime = 0.0f;
	const int32_t sparks = std::max(c.weld.max_sparks, 0);
	// two ribbons a weld, a band round each framed unit, one a spark
	// two ribbons a weld; textured, a beam, a glow and a lick a source and a glow, a lick and a ring at the hit point
	KT1::FxDraw::InitBeams(s.beams, c.max_beams * (3 * Core::Fx::NANO_SOURCES + 3) + Shape::BAND_EDGES * c.max_frames + sparks + Shape::RECLAIM_ROOM + std::max(c.site.ember_max, 0));   // DESIGN
	s.zaps.clear();
	s.sparks.clear();
	s.smokes.clear();
	s.cuts.clear();
	s.seams.clear();
	s.starts.clear();
	s.order.clear();
	s.zaps.reserve(static_cast<size_t>(std::max(c.max_beams, 0)));
	s.sparks.reserve(static_cast<size_t>(sparks));
	s.random.Seed(1);
	s.stats = {};
}

void StepBeams(BeamsState& s, const BeamsConfig& c, std::span<const BuilderIn> builders, const BeamsEnv& env, float now) {
	s.beams.items.clear();
	s.cuts.clear();
	std::erase_if(s.smokes, [&](const Smoke& m) { return now < m.born || now - m.born >= c.cut.smoke_life; });
	if (env.stream != nullptr) env.stream->clear();
	NoteStarts(s, builders, now);
	Nearest(s.order, builders, c.max_beams, [](const BuilderIn& b) { return b.visible && b.work != nullptr; });
	// a site not yet whole is construction, whoever works at it and by which order; at a whole one the same order is a repair
	const auto cuts = [&c](const BuildSample& w) { return c.cut.on && Welds(w.kind) && w.targetIsFeature == 0 && w.targetBuild < 1.0f; };
	CutCrowd crowd{0, env.limiting};
	for (const int32_t i : s.order) crowd.workers += cuts(*builders[i].work) ? 1 : 0;
	for (const int32_t i : s.order) {
		const BuilderIn& b = builders[i];
		const BuildSample& w = *b.work;
		if (Waiting(s, c, b, now)) continue;
		const bool reclaim = w.kind == BuildWork::Reclaim;
		if (reclaim && env.memory != nullptr) env.memory->reclaim++;
		if (reclaim && env.stream != nullptr) {
			int32_t slot = 0;
			ForEachSource(w, [&](const Vec3& from) {
				env.stream->push_back({b.builder, from, w.targetMid, RadiusOf(w), w.builderMoving != 0, slot++, b.faction, w.targetBase, w.targetHeight, w.targetIsFeature != 0 ? w.targetBuild : 1.0f,
					w.targetIsFeature != 0 ? w.target : -1});
			});
		} else if (Welds(w.kind) && w.targetIsFeature == 0) {
			int32_t f = static_cast<int32_t>(b.faction);
			if (f < 0 || f >= static_cast<int32_t>(Core::Fx::Faction::Count)) f = 0;
			if (cuts(w) && Needles(c, b))
				Needle(s, c, b, crowd, now);
			else if (cuts(w))
				Textured(s, c, b, c.forms[f], f, env.memory, now, &crowd);
			else if (c.forms[f].textured)
				Textured(s, c, b, c.forms[f], f, env.memory, now);
			else
				Weld(s, c, b, env.memory, now);
		}
		else
			Stream(s, c, b, env.limiting);
	}
	ForgetZaps(s, c, env.memory, now);
	ForgetSeams(s, c, now);
	DrawSparks(s, c, now);
}

void StepBeams(BeamsState& s, const BeamsConfig& c, std::span<const BuilderIn> builders, bool limiting, float now) {
	BeamsEnv env;
	env.limiting = limiting;
	StepBeams(s, c, builders, env, now);
}

void StepBands(BeamsState& s, const BeamsConfig& c, std::span<const FrameIn> frames, std::vector<int32_t>& drawn) {
	drawn.clear();
	Nearest(s.order, frames, c.max_frames, [](const FrameIn&) { return true; });
	const Rgba colour = Colour(c.styles[static_cast<int>(BuildWork::Build)].rgb, c.band_alpha);
	for (const int32_t i : s.order) {
		const FrameIn& f = frames[i];
		drawn.push_back(f.unit);
		if (!f.worked) continue;   // its ghost stays, the band goes
		s.stats.bands++;
		if (f.shaded) continue;   // no second, floating box over a model-space band
		float bandY = 0.0f, left = 0.0f;
		BandOf(f.progress, f.height, bandY, left);
		const float hx = static_cast<float>(f.xsize > 0 ? f.xsize : Shape::DEFAULT_SQUARES) * Shape::ELMOS_PER_HALF_SQUARE;
		const float hz = static_cast<float>(f.zsize > 0 ? f.zsize : Shape::DEFAULT_SQUARES) * Shape::ELMOS_PER_HALF_SQUARE;
		const float y = f.pos.y + bandY;
		const Vec3 a{f.pos.x - hx, y, f.pos.z - hz}, b{f.pos.x + hx, y, f.pos.z - hz};
		const Vec3 d{f.pos.x - hx, y, f.pos.z + hz}, e{f.pos.x + hx, y, f.pos.z + hz};
		Line(s, a, b, c.band_width, colour);
		Line(s, b, e, c.band_width, colour);
		Line(s, e, d, c.band_width, colour);
		Line(s, d, a, c.band_width, colour);
	}
}

// The list is rebuilt for every draw. No timed ribbon, glow or retained world position.
bool AddLift(BeamsState& s, const Vec3& from, const Vec3& to) {
	const float dx = from.x - to.x, dy = from.y - to.y, dz = from.z - to.z;
	constexpr float LEAST = 0.5f;   // DESIGN: omit a sub-elmo stub at contact
	if (!(dx * dx + dy * dy + dz * dz > LEAST * LEAST)) return false;
	if (static_cast<int32_t>(s.beams.items.size()) + 2 > s.beams.max) return false;   // DESIGN: both instances or neither
	// DESIGN: a cool halo and an untextured white core, separate from stream and weapon beams.
	Line(s, from, to, 2.0f, {0.25f, 0.65f, 1.0f, 0.32f});   // DESIGN: halo
	Line(s, from, to, 0.55f, {0.83f, 0.96f, 1.0f, 0.86f});   // DESIGN: core
	return true;
}

// After all pairs, spend spare instances on one light per distinct admitted socket this draw.
void AddLiftGlows(BeamsState& s, std::span<const Vec3> sockets) {
	for (auto it = sockets.begin(); it != sockets.end(); ++it) {
		if (static_cast<int32_t>(s.beams.items.size()) >= s.beams.max) break;
		if (std::find(sockets.begin(), it, *it) != it) continue;
		// DESIGN: build_glow's soft shoulder reaches the coupler across the Arachnid's 1.51 elmo offset.
		Sprite(s, *it, 4.0f, {0.40f, 0.78f, 1.0f, 0.48f}, Shape::SPRITE_GLOW, 0.0f);
	}
}

} // namespace KT1::FxBuild

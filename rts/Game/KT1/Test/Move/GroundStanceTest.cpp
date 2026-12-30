/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/GroundStance.h, engine-free (owner 2026-12-26: a unit's feet stay on the ground, not in it).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Move/GroundStance.h"

using namespace KT1::Core::Move::Stance;

namespace {
	bool Near(float a, float b, float by = 0.001f) { return std::fabs(a - b) <= by; }
	bool Near(V3 a, V3 b, float by = 0.001f) { return Near(a.x, b.x, by) && Near(a.y, b.y, by) && Near(a.z, b.z, by); }
}

KT1_CASE("STANCE-MODEL-SCALE", "the drawn foot samples the bank where it appears, and a uniform plane keeps its slope") {
	for (const float scale : {0.80f, 1.95f, 0.73f, 0.90f, 1.0f}) {
		const auto plane = [](float x, float z, float t) { return x * 0.2f - z * 0.4f - t; };
		KT1_CHECK(Near(ModelGround(5, -5, scale, true, 0.01f, plane), 3.0f));
		const auto bank = [](float x, float, float t) { return std::max(0.0f, x - 4.0f) * 0.5f - t; };
		const float height = ModelGround(5, 0, scale, true, 0.01f, bank);
		KT1_CHECK(Near(height * scale, std::max(0.0f, 5 * scale - 4.0f) * 0.5f));
		KT1_CHECK(Near(ModelGround(5, 0, scale, false, 0.01f, bank), height));
	}
}

KT1_CASE("STANCE-STRIDE", "the lower commander foot supports a step, with the other still in swing") {
	// L24375 Human walk and Grey start blend. Convert observed world depth to model height.
	const float gap = 0.418f / 0.80f, sink = -0.344f / 0.73f;
	const float swing = 1.2f;
	const float down = StrideLift(gap, swing, 0.02f), up = StrideLift(swing, sink, 0.02f);
	KT1_CHECK(Near(gap + down, 0.02f) && Near(sink + up, -0.02f));
	KT1_CHECK(Near((swing + down) - (gap + down), swing - gap));
	KT1_CHECK(StrideLift(0.014f, 0.014f, 0.02f) == 0.0f);
	KT1_CHECK(StrideLift(5.0f, 6.0f, 0.02f) == -0.6f && StrideLift(-5.0f, 0.0f, 0.02f) == 0.6f);
}

KT1_CASE("STANCE-STRIDE-BANK", "the lowest heel projects along the bank normal after the sole turns") {
	KT1_CHECK(Near(PlantedGap(0.2f, -0.2f, 1.0f), -0.2f));
	// Normal (0, .8, -.6). The heel drops .32 and moves forward .24 on a bank rising .75.
	KT1_CHECK(Near(PlantedGap(0.2f, -0.2f, 0.8f), 0.2f - 0.32f - 0.75f * 0.24f));
}

KT1_CASE("STANCE-CRAWLER", "support on a central crest, no extra lift over a plane or a hollow") {
	const V3 soles[] = {{0, 0, -20}, {0, 0.1f, 0}, {0, 0, 20}};
	const auto plane = [](float, float) { return 0.01f; };
	const auto crest = [](float, float z) { return 5.2f - 0.26f * std::fabs(z); };
	const auto hollow = [](float, float z) { return -5.2f + 0.26f * std::fabs(z); };
	KT1_CHECK(Near(CrawlerRise(soles, crest, 0.02f), 5.1f));
	KT1_CHECK(CrawlerRise(soles, plane, 0.02f) == 0.0f);
	KT1_CHECK(CrawlerRise(soles, hollow, 0.02f) == 0.0f);
}

KT1_CASE("STANCE-CRAWLER-RIM", "a suspended chassis settles as one, until a tread or the overhang touches") {
	const V3 soles[] = {{0, 0, -20}, {0, 0, 20}};
	const auto clear = [](float, float z) { return -12.0f + 0.45f * std::fabs(z); };
	const auto deep = [](float, float) { return -20.0f; };
	const auto near = [](float, float) { return -0.01f; };
	KT1_CHECK(Near(CrawlerRise(soles, clear, 0.02f), -3.0f));
	KT1_CHECK(Near(CrawlerRise(soles, deep, 0.02f), -4.0f));
	KT1_CHECK(CrawlerRise(soles, near, 0.02f) == 0.0f);
	CrawlerRim rim;
	rim.Add({0, 0, -20});
	rim.Add({0, 0, 20});
	rim.Add({0, 1.5f, -34});
	rim.Add({0, 20, -40});
	KT1_CHECK(Near(CrawlerRise(rim.point, clear, 0.02f), 1.8f));
}

KT1_CASE("STANCE-NORMAL", "level ground gives straight up to the bit, a slope its normal, and nothing leans past the steepest ground") {
	const V3 flat = SlopeNormal(2.0f, 3.0f, {5.0f, 5.0f, 5.0f, 5.0f});
	KT1_CHECK(flat.x == 0.0f && flat.y == 1.0f && flat.z == 0.0f);
	const V3 up = SlopeNormal(2.0f, 3.0f, {1.2f, 1.2f, -1.2f, -1.2f});   // rises 0.4 along z
	KT1_CHECK(Near(up.x, 0.0f) && Near(up.z / up.y, -0.4f));
	const V3 wall = SlopeNormal(1.0f, 1.0f, {50.0f, -50.0f, 50.0f, -50.0f});
	KT1_CHECK(Near(-wall.x / wall.y, STEEPEST));
}

KT1_CASE("STANCE-LEG-REST", "a leg whose foot is where it belongs keeps its knee") {
	const V3 hip{2, 10, 0}, knee{3, 6, 2}, foot{4, 2, -1};
	const Leg l = Bend(hip, knee, foot, foot);
	KT1_CHECK(Near(l.knee, knee) && Near(l.foot, foot));
}

KT1_CASE("STANCE-LEG-BENDS", "the foot reaches its place, both bones keep their length, and the knee stays on its side") {
	const V3 hip{2, 10, 0}, knee{3, 6, 2}, foot{4, 2, -1};
	for (const V3 to : {V3{4, 5, -1}, V3{4, 1.6f, -1}, V3{3, 4, 2}}) {
		const Leg l = Bend(hip, knee, foot, to);
		KT1_CHECK(Near(l.foot, to, 0.002f));
		KT1_CHECK(Near(Length(l.knee - hip), Length(knee - hip), 0.002f) && Near(Length(l.foot - l.knee), Length(foot - knee), 0.002f));
		KT1_CHECK(l.knee.z > 0.0f);
	}
	const Leg straight = Bend({0, 10, 0}, {0, 5, 0}, {0, 0, 0}, {0, 3, 0});
	KT1_CHECK(Near(straight.foot, {0, 3, 0}) && straight.knee.z > 1.0f);
	const Leg far = Bend(hip, knee, foot, {4, -40, -1});   // out of reach: as far as it goes
	KT1_CHECK(Length(far.foot - hip) <= Length(knee - hip) + Length(foot - knee));
}

KT1_CASE("STANCE-BODY", "the body stays while every leg reaches, comes down for the lowest foot, and rises when a leg cannot fold further or the ground comes up to it") {
	const Range level[2] = {BentLeg(5, 5, 9, 1, 0), BentLeg(5, 5, 9, 1, 0)};
	KT1_CHECK(BodyShift(level, 2) == 0.0f);
	const Range slope[2] = {BentLeg(5, 5, 9, 1, 2), BentLeg(5, 5, 9, 1, -3)};
	KT1_CHECK(Near(BodyShift(slope, 2), std::sqrt(9.95f * 9.95f - 1) - 12, 0.01f));
	const Range both[2] = {BentLeg(5, 5, 9, 1, 6), BentLeg(5, 5, 9, 1, 6)};
	KT1_CHECK(BodyShift(both, 2) > 1.0f);
	const Range slide[1] = {SlidingLeg(4, -1)};
	KT1_CHECK(Near(BodyShift(slide, 1), -0.4f));
	KT1_CHECK(Near(BodyShift(level, 2, 1.5f), 1.5f));
	const Range apart[2] = {SlidingLeg(1, 3), SlidingLeg(1, -3)};   // too steep for both: the uphill foot stays out of the ground
	KT1_CHECK(Near(BodyShift(apart, 2), 2.4f));
}

KT1_CASE("STANCE-TURN", "the shortest turn from one direction to another is a unit quaternion about their common normal") {
	const Turn t = Between({0, 2, 0}, {0, 0, 3});
	KT1_CHECK(Near(t.x, std::sqrt(0.5f)) && Near(t.y, 0) && Near(t.z, 0) && Near(t.r, std::sqrt(0.5f)));
	const Turn same = Between({1, 2, 3}, {1, 2, 3});
	KT1_CHECK(same.x == 0.0f && same.y == 0.0f && same.z == 0.0f && Near(same.r, 1.0f));
}

KT1_CASE("STANCE-SOLE", "a sole along the slope is not in the ground; a level one goes in by the slope's rise under half its length and width") {
	const V3 n = SlopeNormal(1.0f, 1.0f, {0.4f, 0.4f, -0.4f, -0.4f});   // rises 0.4 along z
	KT1_CHECK(Near(SoleIn({2, 0, 0}, {0, 1.2f, 3}, n), 0.0f));
	KT1_CHECK(Near(SoleIn({2, 0, 0}, {0, 0, 3}, n), 1.2f));
	const V3 both = SlopeNormal(1.0f, 1.0f, {0.6f, 0.2f, -0.2f, -0.6f});   // 0.2 along x, 0.4 along z
	KT1_CHECK(Near(SoleIn({2, 0, 0}, {0, 0, 3}, both), 1.6f));
}

KT1_CASE("STANCE-OVER-CREST", "a foot past the crest of the slope its unit lies on comes down on the ground there, not short of it or in it") {
	const float up = 1.0f / std::sqrt(1.16f), side = -0.4f * up;   // the unit lies on ground that rises 0.4 along x, through 0
	const auto crest = [&](float t) { return ((6.0f - 0.4f * (10.0f + side * t)) - (4.0f + up * t)) * up; };   // the point is at 10, 4; past 7.5 the ground falls
	KT1_CHECK(std::fabs(crest(crest(0.0f))) > 0.4f);   // one look
	KT1_CHECK(std::fabs(crest(ToGround(crest, 0.01f))) < 0.01f);
	int looks = 0;
	const auto along = [&](float t) { ++looks; return ((2.0f + 0.4f * (10.0f + side * t)) - (4.0f + up * t)) * up; };   // parallel ground: the first look is right
	KT1_CHECK(Near(ToGround(along, 0.01f), 2.0f * up) && looks == 2);
	const auto level = [](float) { return 0.004f; };
	KT1_CHECK(ToGround(level, 0.01f) == 0.004f);
}

KT1_CASE("STANCE-KNEES", "a body on its way down for a foot out of reach stops before a knee goes into the ground, and never rises for one") {
	const auto knee = [](float shift) { return -3.0f - shift * 1.2f; };   // in the ground when the body is more than 2.5 down
	const float down = KeepKnees(-4.0f, knee, 0.02f);
	KT1_CHECK(knee(down) < 0.02f && down < -2.0f);   // clear of it, and still most of the way down
	KT1_CHECK(KeepKnees(-1.0f, knee, 0.02f) == -1.0f);
	KT1_CHECK(KeepKnees(-1.0f, [](float) { return 5.0f; }, 0.02f) == 0.0f);
	KT1_CHECK(KeepKnees(1.5f, [](float) { return 5.0f; }, 0.02f) == 1.5f);
}

KT1_CASE("STANCE-SHIN-CREST", "a ridge between the knee and the ankle clears the shin after a local re-bend") {
	// T4 Arachnid B, shin2 at 47/81 of its Walk clip. Synthetic 0.4 crest under a posed mesh vertex.
	const V3 hip{-3.825f, 10.002f, 5.054f}, knee{-8.660f, 10.464f, 12.149f}, ankle{-14.383f, 1.204f, 20.515f};
	const V3 vertex{-2.517f, -4.621f, 2.720f};   // from the knee before the ground adjustment
	const auto cross = [](V3 a, V3 b) { return V3{a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x}; };
	const auto posed = [&](float lift) { return Bend(hip, knee, ankle, {ankle.x, -2.423f + lift, ankle.z}); };
	const auto depth = [&](float lift) {
		const Leg to = posed(lift);
		const Turn t = Between(ankle - knee, to.foot - to.knee);
		const V3 axis{t.x, t.y, t.z};
		const V3 at = to.knee + vertex + cross(axis, vertex * t.r + cross(axis, vertex)) * 2.0f;
		const float beyond = -0.5f * at.x + 0.8660254f * at.z - 18.0f;
		const float len = std::sqrt(1.16f);
		return std::min((3.0f - at.y) * len, ((3.0f - at.y) * 0.84f - 0.8f * beyond) / len);
	};
	const float lift = ShinLift(Length(ankle - knee), depth, 0.02f);
	KT1_CHECK(depth(0.0f) > 1.4f && depth(lift) < 0.3f);
	KT1_CHECK(Near(Length(posed(lift).knee - hip), Length(knee - hip)));
	KT1_CHECK(Near(Length(posed(lift).foot - posed(lift).knee), Length(ankle - knee)));
}

KT1_CASE("STANCE-SHIN-LIMIT", "an ankle stays put when clear or when a lift makes contact worse, and the correction is bounded") {
	KT1_CHECK(ShinLift(12, [](float) { return 0.01f; }, 0.02f) == 0.0f);
	KT1_CHECK(ShinLift(12, [](float y) { return 1.0f + y; }, 0.02f) == 0.0f);
	KT1_CHECK(ShinLift(12, [](float y) { return 5.0f - y; }, 0.02f) == 3.0f);
	KT1_CHECK(ShinLift(12, [](float y) { return std::fabs(1.0f - y) + 0.5f; }, 0.02f) == 1.5f);
}

KT1_CASE("STANCE-CONTACT-START", "only a rising straight walk can receive the Hadean contact correction") {
	KT1_CHECK(StartFade(0.0f, 0.0f, 1.0f) == 0.0f && StartFade(1.0f, 0.0f, 1.0f) == 0.0f);
	KT1_CHECK(StartFade(0.5f, 0.125f, 1.0f) == 0.0f && StartFade(0.5f, 0.0f, 0.05f) == 0.0f);
	KT1_CHECK(Near(StartFade(0.125f, 0.0f, 1.0f), 0.25f) && Near(StartFade(0.5f, 0.0f, 1.0f), 1.0f));
	KT1_CHECK(Near(ContactLift(0.213f / 0.9f, 0.02f, 1.0f) * 0.9f, 0.195f));
	KT1_CHECK(ContactLift(0.00337f / 0.9f, 0.02f, 1.0f) == 0.0f);
	KT1_CHECK(Near(ContactLift(1.0f, 0.02f, 0.5f), 0.15f));
}

KT1_CASE("STANCE-CONTACT-GUARD", "a crest correction keeps support, knee continuity and shin clearance") {
	constexpr float depth = 0.228f / 1.95f;   // L24488 X braking witness in model units
	const float after = depth - ContactLift(depth, 0.02f, 1.0f);
	KT1_CHECK(Near(after * 1.95f, 0.039f));
	KT1_CHECK(ContactSafe(depth, after, 0.0f, 0.01f, 0.03f, 0.02f));
	KT1_CHECK(!ContactSafe(depth, -0.01f, 0.0f, 0.0f, 0.03f, 0.02f));
	KT1_CHECK(!ContactSafe(depth, depth, 0.0f, 0.0f, 0.03f, 0.02f));
	KT1_CHECK(!ContactSafe(depth, after, 0.0f, 0.03f, 0.03f, 0.02f));
	KT1_CHECK(!ContactSafe(depth, after, 0.05f, 0.06f, 0.03f, 0.02f));
	KT1_CHECK(!ContactSafe(depth, after, 0.0f, 0.0f, 0.31f, 0.02f));
}

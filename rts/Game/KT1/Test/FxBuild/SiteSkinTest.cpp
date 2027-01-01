/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild Core tests: a build beam touches the surface of its target, never the ground beside it (playtest 1290)

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

// a box from the ground up; its faces look outward
void Box(std::vector<Fx::Vec3>& out, float x0, float x1, float y1, float z0, float z1) {
	const Fx::Vec3 p[8] = {{x0, 0, z0}, {x1, 0, z0}, {x1, 0, z1}, {x0, 0, z1}, {x0, y1, z0}, {x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1}};
	const int faces[6][4] = {{4, 7, 6, 5}, {0, 1, 2, 3}, {0, 4, 5, 1}, {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}};
	for (const auto& f : faces)
		for (const int k : {0, 1, 2, 0, 2, 3}) out.push_back(p[f[k]]);
}

Fx::BuildSample Site(float build) {
	Fx::BuildSample w;
	w.kind = Fx::BuildWork::Build;
	w.target = 50;
	w.source = {160, 12, 200};
	w.targetMid = {100, 5, 200};
	w.targetRadius = 38;
	w.targetHeight = 12;
	w.targetBuild = build;
	w.points = 1;
	w.targetPieces[0] = {110, 0, 237};
	return w;
}

} // namespace

KT1_CASE("FXB-SKIN-OPEN", "surface points lie on the open faces: none below, none where two boxes touch") {
	std::vector<Fx::Vec3> corners;
	Box(corners, -10, 0, 10, -10, 10);
	Box(corners, 0, 10, 10, -10, 10);
	const auto skin = MakeSkin(corners, 200);
	KT1_CHECK_EQ(skin.size(), size_t{200});
	int sides = 0, roof = 0;
	for (const SkinPoint& s : skin) {
		KT1_CHECK(s.at.y > 0.0f && s.at.y <= 10.001f && std::abs(s.at.x) <= 10.001f && std::abs(s.at.z) <= 10.001f);
		KT1_CHECK(!(std::abs(s.at.x) < 0.01f && s.at.y < 9.0f && std::abs(s.out.x) > 0.9f));
		(s.out.y > 0.9f ? roof : sides)++;
	}
	KT1_CHECK(sides > 20 && roof > 20);
	KT1_CHECK(MakeSkin({}, 200).empty());
}

KT1_CASE("FXB-SKIN-CONTACT", "every race's beam stays on a narrow shipyard, turned a quarter or not, and still travels") {
	std::vector<Fx::Vec3> corners;
	Box(corners, -9, 9, 12, -37, 37);
	const auto points = MakeSkin(corners, 256);
	for (const auto faction : {Fx::Faction::Human, Fx::Faction::Arachnid, Fx::Faction::Grey, Fx::Faction::Hadean}) {
		for (const bool turned : {false, true}) {
			for (const float build : {0.1f, 0.6f, 1.0f}) {
				BeamsState s;
				BeamsConfig c;
				c.cut.on = true;   // as played
				for (auto& form : c.forms) form.textured = true;
				InitBeamsState(s, c);
				const auto w = Site(build);
				BuilderIn b{7, &w, faction, 1.0f, true};
				b.skin = {points, {100, 0, 200}, turned ? Fx::Vec3{0, 0, -1} : Fx::Vec3{1, 0, 0}, {0, 1, 0}, turned ? Fx::Vec3{1, 0, 0} : Fx::Vec3{0, 0, 1}};
				float low = 1e9f, high = -1e9f;   // along either side
				int beside = 0;
				for (int i = 0; i < 120; ++i) {
					StepBeams(s, c, {&b, 1}, false, 1.0f + static_cast<float>(i) * 0.5f);
					if (i == 0) continue;   // an Arachnid beam waits a little
					KT1_CHECK(!s.zaps.empty());
					if (s.zaps.empty()) return;
					const Fx::Vec3& at = s.zaps.front().to;
					const float dx = std::abs(at.x - 100), dz = std::abs(at.z - 200);
					// the Human seam keeps its own point while that is within four elmos of the surface
					const float slack = faction == Fx::Faction::Human ? 4.0f : 0.01f;
					beside += (turned ? dz : dx) > 9 + slack || (turned ? dx : dz) > 37 + slack || at.y > build * 12 + c.weld.over + 0.01f ? 1 : 0;
					const float along = at.x + at.z;
					low = std::min(low, along);
					high = std::max(high, along);
				}
				KT1_CHECK_EQ(beside, 0);
				KT1_CHECK(high - low > 10.0f);
			}
		}
	}
}

KT1_CASE("FXB-SKIN-ARM", "under a factory's arm the beam reaches out beside the arm's head") {
	std::vector<Fx::Vec3> corners;
	Box(corners, -3, 3, 2, -3, 3);
	const auto points = MakeSkin(corners, 256);
	const Skin skin{points, {}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	KT1::FxDraw::Random random(5);
	Fx::Vec3 last{};
	float way = 0.0f;
	for (int i = 0; i < 200; ++i) {
		const Fx::Vec3 at = PickSkin(skin, {{0, 5, 0}, {0, 1, 0}, i > 0 ? &last : nullptr, 0.0f, 2.0f, 3.3f}, random);
		way += std::hypot(at.x, at.z) / 200.0f;
		last = at;
	}
	KT1_CHECK(way > 2.0f);
}

KT1_CASE("FXB-RIM", "the rim is the outline of the model at each height; a height with a gap takes its neighbour's") {
	std::vector<Fx::Vec3> corners;
	Box(corners, -10, 10, 8, -20, 20);
	Box(corners, -4, 4, 32, -4, 4);
	const Rim rim = MakeRim(corners);
	KT1_CHECK(Near(rim.top, 32) && Near(rim.halfX, 10) && Near(rim.halfZ, 20));
	KT1_CHECK(Near(rim.At(2, 0.0f), 20, 0.6f));               // along +z
	KT1_CHECK(Near(rim.At(2, 1.5707963f), 10, 0.6f));         // along +x
	KT1_CHECK(Near(rim.At(2, -1.5707963f), 10, 0.6f));
	KT1_CHECK(Near(rim.At(24, 0.0f), 4, 0.6f));
	for (int y = 0; y < 32; ++y)
		for (int a = -40; a < 40; ++a) KT1_CHECK(rim.At(static_cast<float>(y), static_cast<float>(a) * 0.2f) > 3.0f);
	KT1_CHECK(MakeRim({}).reach.empty() && MakeRim({}).At(1, 1) == 0.0f);
}

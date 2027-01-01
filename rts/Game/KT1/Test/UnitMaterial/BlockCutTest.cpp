/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// A model cut into blocks for its construction (BlockCut.h, owner 2027-01-01).
#include <cmath>
#include <vector>

#include "../KT1Test.h"
#include "Game/KT1/Core/UnitMaterial/BlockCut.h"

using namespace KT1::Core::UnitMaterial;
using KT1::Core::Fx::Vec3;

namespace {

std::vector<Vec3> Box(float x, float y, float z) {
	const Vec3 p[8] = {{-x, 0, -z}, {x, 0, -z}, {x, 0, z}, {-x, 0, z}, {-x, y, -z}, {x, y, -z}, {x, y, z}, {-x, y, z}};
	const int faces[6][4] = {{4, 7, 6, 5}, {0, 1, 2, 3}, {0, 4, 5, 1}, {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}};
	std::vector<Vec3> out;
	for (const auto& f : faces)
		for (const int k : {0, 1, 2, 0, 2, 3}) out.push_back(p[f[k]]);
	return out;
}

float AreaOf(const BlockCut& cut) {
	float sum = 0.0f;
	for (const auto& f : cut.faces)
		for (uint32_t i = 1; i + 1 < f.count; ++i)
			sum += BlockCutDetail::Area(cut.corners[f.first].at, cut.corners[f.first + i].at, cut.corners[f.first + i + 1].at);
	return sum;
}

} // namespace

KT1_CASE("UNITMAT-BLOCKS-WHOLE", "the blocks together are the model: the same surface, every corner on its face") {
	const auto box = Box(20, 30, 12);
	const BlockCut cut = CutIntoBlocks(box);
	KT1_CHECK(std::fabs(AreaOf(cut) - 2 * (40.0f * 30 + 40.0f * 24 + 24.0f * 30)) < 1.0f);
	KT1_CHECK(cut.blocks.size() > 40 && cut.blocks.size() <= 125);
	for (const auto& f : cut.faces) {
		const Vec3* c = &box[f.from * 3];
		KT1_CHECK(f.count >= 3 && f.block >= 0 && f.block < static_cast<int>(cut.blocks.size()));
		for (uint32_t i = 0; i < f.count; ++i) {
			const auto& p = cut.corners[f.first + i];
			const float w = 1.0f - p.u - p.v;
			KT1_CHECK(w > -1e-3f && p.u > -1e-3f && p.v > -1e-3f);
			KT1_CHECK(std::fabs(c[0].x * w + c[1].x * p.u + c[2].x * p.v - p.at.x) < 0.01f);
			KT1_CHECK(std::fabs(c[0].y * w + c[1].y * p.u + c[2].y * p.v - p.at.y) < 0.01f);
			KT1_CHECK(std::fabs(c[0].z * w + c[1].z * p.u + c[2].z * p.v - p.at.z) < 0.01f);
			const Vec3& m = cut.blocks[f.block].middle;
			KT1_CHECK(std::fabs(p.at.x - m.x) < 8.1f && std::fabs(p.at.y - m.y) < 6.1f && std::fabs(p.at.z - m.z) < 8.1f);
		}
	}
}

KT1_CASE("UNITMAT-BLOCKS-ORDER", "blocks come from the ground up, each in its own turn, the same way every time") {
	const auto box = Box(15, 40, 15);
	const BlockCut a = CutIntoBlocks(box), b = CutIntoBlocks(box);
	float low = 0.0f, high = 0.0f;
	std::vector<float> turns;
	for (size_t i = 0; i < a.blocks.size(); ++i) {
		KT1_CHECK(a.blocks[i].turn == b.blocks[i].turn && a.blocks[i].middle.y == b.blocks[i].middle.y);
		turns.push_back(a.blocks[i].turn);
		if (a.blocks[i].turn < 0.2f) low = std::max(low, a.blocks[i].middle.y);
		if (a.blocks[i].turn > 0.8f) high = high == 0.0f ? a.blocks[i].middle.y : std::min(high, a.blocks[i].middle.y);
	}
	KT1_CHECK(low < high);
	std::sort(turns.begin(), turns.end());
	KT1_CHECK(turns.front() == 0.0f && turns.back() == 1.0f);
	for (size_t i = 1; i < turns.size(); ++i) KT1_CHECK(turns[i] > turns[i - 1]);
	KT1_CHECK(CutIntoBlocks({}).blocks.empty());
}

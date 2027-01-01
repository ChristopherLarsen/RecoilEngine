/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include <cmath>
#include <vector>

#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Core/TerrainTypes/HillShade.h"

using namespace KT1::Core::HillShade;

namespace {
constexpr int N = 161;     // corners a side

std::vector<float> Hills() {
	std::vector<float> h(N * N);
	for (int z = 0; z < N; ++z)
		for (int x = 0; x < N; ++x)
			h[z * N + x] = 90.0f * std::max(0.0f, std::sin(x * 0.11f) * std::cos(z * 0.083f)) + ((x > 60 && x < 75 && z > 40 && z < 90) ? 120.0f : 0.0f);
	return h;
}

float Ground(const std::vector<float>& h, float x, float z) {
	x = std::min(std::max(x, 0.0f), N - 1.001f); z = std::min(std::max(z, 0.0f), N - 1.001f);
	const int i = static_cast<int>(x), j = static_cast<int>(z);
	const float u = x - i, v = z - j;
	return (h[j * N + i] * (1 - u) + h[j * N + i + 1] * u) * (1 - v) + (h[(j + 1) * N + i] * (1 - u) + h[(j + 1) * N + i + 1] * u) * v;
}

const float SUNS[][3] = {{0.6f, 0.55f, 0.3f}, {-0.3f, 0.5f, 0.8f}, {-0.7f, 0.6f, -0.7f}, {0.1f, 0.47f, -0.9f}, {1.0f, 0.5f, 0.0f}};
}

KT1_CASE("TERRAIN-HILL-RAY", "item 34: the hill shade is where a ray to the sun meets the ground") {
	const auto h = Hills();
	for (const auto& s : SUNS) {
		Field f;
		KT1_CHECK(f.Full(h.data(), N, N, s[0], s[1], s[2]));
		const float flat = std::hypot(s[0], s[2]);
		int wrong = 0, shaded = 0, all = 0;
		for (int z = 2; z < N - 2; ++z) for (int x = 2; x < N - 2; ++x) {
			float over = -1e9f;
			for (float d = 1.0f; d < 60.0f; d += 0.25f)      // cells
				over = std::max(over, Ground(h, x + s[0] / flat * d, z + s[2] / flat * d) - h[z * N + x] - d * SQUARE * s[1] / flat);
			const bool dark = over > SOFT * 0.5f, ours = f.Over(x, z) > SOFT * 0.5f;
			++all; shaded += dark;
			// an edge may stand one cell aside
			if (dark != ours && std::abs(over - SOFT * 0.5f) > 8.0f) ++wrong;
		}
		KT1_CHECK(shaded > all / 50);
		KT1_CHECK(wrong < all / 100);
	}
}

KT1_CASE("TERRAIN-HILL-OPEN", "item 34: open level ground keeps its whole light") {
	std::vector<float> h(N * N, 40.0f);
	for (const auto& s : SUNS) {
		Field f;
		KT1_CHECK(f.Full(h.data(), N, N, s[0], s[1], s[2]));
		bool lit = true;
		for (int z = 0; z < N; ++z) for (int x = 0; x < N; ++x) lit = lit && Lit(f.Over(x, z)) == 1.0f;
		KT1_CHECK(lit);
	}
	Field none;
	KT1_CHECK(!none.Full(h.data(), N, N, 0.0f, 1.0f, 0.0f));
}

KT1_CASE("TERRAIN-HILL-REFRESH", "item 34: refreshing only the changed ground gives what working out the whole map gives") {
	for (const auto& s : SUNS) {
		auto h = Hills();
		Field part, whole;
		KT1_CHECK(part.Full(h.data(), N, N, s[0], s[1], s[2]));
		const struct { int x, z, r; float to; } digs[] = {{67, 60, 9, 0.0f}, {30, 100, 6, 70.0f}, {2, 3, 4, 50.0f}, {158, 150, 5, 20.0f}};
		for (const auto& d : digs) {
			Rect r{std::max(0, d.x - d.r), std::max(0, d.z - d.r), std::min(N - 1, d.x + d.r), std::min(N - 1, d.z + d.r)};
			for (int z = r.z0; z <= r.z1; ++z) for (int x = r.x0; x <= r.x1; ++x) h[z * N + x] = d.to;
			const Rect changed = part.Refresh(h.data(), r);
			KT1_CHECK(!changed.Empty());
			KT1_CHECK(part.Refresh(h.data(), r).Empty());
		}
		KT1_CHECK(whole.Full(h.data(), N, N, s[0], s[1], s[2]));
		int different = 0;
		for (int z = 0; z < N; ++z) for (int x = 0; x < N; ++x) different += std::abs(part.Over(x, z) - whole.Over(x, z)) > 0.01f;
		KT1_CHECK(different == 0);
	}
}

KT1_CASE("TERRAIN-HILL-LARGE", "item 34: a large map takes every second corner and keeps its places") {
	constexpr int W = 2 * MAX_SIDE - 1, H = 65;
	std::vector<float> h(static_cast<size_t>(W) * H, 0.0f);
	for (int z = 0; z < H; ++z) for (int x = 2000; x < 2010; ++x) h[static_cast<size_t>(z) * W + x] = 200.0f;
	Field f;
	KT1_CHECK(f.Full(h.data(), W, H, 1.0f, 1.0f, 0.0f));
	KT1_CHECK(f.Width() == MAX_SIDE && f.Cell() == 16.0f);
	KT1_CHECK(f.Over(995, 16) > SOFT && f.Over(1010, 16) < 0.0f && f.Over(980, 16) < 0.0f);     // 200 elmos of shade west of the wall
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 wave generators (05-044): the schedule, the zoom guard and the emission fields against the ported rules.

#include <cmath>
#include <cstdint>
#include <span>

#include "Game/KT1/Core/ViewSettings/WaveGen.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::View;

namespace {
bool Near(float a, float b, float eps = 0.001f) { return std::fabs(a - b) <= eps; }

WaveGenParams Gen(float minInterval, float maxInterval) {
	WaveGenParams p;
	p.minInterval = minInterval;
	p.maxInterval = maxInterval;
	p.minLifetime = 2.0f;
	p.maxLifetime = 2.0f;
	p.beginSize = 4.0f;
	p.endSize = 6.0f;
	return p;
}
}

KT1_CASE("WAVEGEN-TRAVEL", "an in-view wave travels from its origin and grows from begin to end size") {
	WaveGenParams p = Gen(0.0f, 0.0f);
	p.pos[0] = 100.0f;
	p.pos[2] = 12.0f;
	p.dir[0] = 3.0f;
	p.dir[2] = -4.0f;
	WaveGenState state;
	state.Init(std::span<const WaveGenParams>(&p, 1), 0.0f);
	RebuildVisible(state, [](float x, float, float z, float r) { return x + r > 90.0f && z < 20.0f; });
	const auto out = state.Update(1.0f, 100.0f, state.cache);
	KT1_CHECK_EQ(out.size(), size_t(1));
	if (out.empty()) return;
	const LiveWave wave{out.front(), 1.0f};
	KT1_CHECK(!wave.Expired(2.99f) && wave.Expired(3.0f));
	// The reusable emission buffer must not overwrite a crest already in flight.
	state.gens.front().p.pos[0] = 500.0f;
	const auto next = state.Update(2.0f, 100.0f, state.cache);
	KT1_CHECK(!next.empty() && Near(next.front().pos[0], 500.0f));
	const auto start = wave.At(1.0f), mid = wave.At(2.0f), end = wave.At(3.0f);
	KT1_CHECK(Near(start.x, 100.0f) && Near(start.z, 12.0f) && Near(start.halfSize, 2.0f));
	KT1_CHECK(Near(mid.x, 103.0f) && Near(mid.z, 8.0f) && Near(mid.halfSize, 2.5f));
	KT1_CHECK(Near(end.x, 106.0f) && Near(end.z, 4.0f) && Near(end.halfSize, 3.0f));
	RebuildVisible(state, [](float, float, float, float) { return false; });
	KT1_CHECK(state.cache.empty());
}

KT1_CASE("WAVEGEN-SCHEDULE", "strict >, one per call even after a long gap") {
	const int32_t inView[] = {0};
	{   // min=max interval 0 pins the init offset and interval to 0
		WaveGenState s;
		const WaveGenParams p = Gen(0.0f, 0.0f);
		s.Init(std::span<const WaveGenParams>(&p, 1), 10.0f);
		KT1_CHECK(s.Update(10.0f, 100.0f, inView).empty());          // 0 > 0 is false
		KT1_CHECK_EQ(s.Update(10.05f, 100.0f, inView).size(), size_t(1));
		KT1_CHECK(s.Update(10.05f, 100.0f, inView).empty());         // nothing twice at the same time
	}
	{   // min=max interval 2, a long gap: still exactly one
		WaveGenState s;
		const WaveGenParams p = Gen(2.0f, 2.0f);
		s.Init(std::span<const WaveGenParams>(&p, 1), 0.0f);
		KT1_CHECK_EQ(s.Update(100.0f, 100.0f, inView).size(), size_t(1));
		KT1_CHECK(s.Update(100.0f, 100.0f, inView).empty());
	}
}

KT1_CASE("WAVEGEN-GUARD", "nothing beyond 210 elmos; the due emission survives the guard; empty is a no-op") {
	const int32_t inView[] = {0};
	const WaveGenParams p = Gen(0.0f, 0.0f);
	WaveGenState s;
	s.Init(std::span<const WaveGenParams>(&p, 1), 10.0f);
	KT1_CHECK(s.Update(10.05f, 211.0f, inView).empty());
	KT1_CHECK_EQ(s.Update(10.05f, 209.0f, inView).size(), size_t(1));
	KT1_CHECK(s.Update(11.0f, 100.0f, std::span<const int32_t>{}).empty());
	WaveGenState empty;
	empty.Init({}, 0.0f);
	KT1_CHECK(empty.Update(100.0f, 100.0f, inView).empty());
}

KT1_CASE("WAVEGEN-FIELDS", "pinned ranges land in the emission; reciprocals and the radius") {
	const int32_t inView[] = {0};
	WaveGenParams p = Gen(0.0f, 0.0f);
	p.dir[0] = 3.0f;
	p.dir[2] = 4.0f;
	p.pos[0] = 100.0f;
	WaveGenState s;
	s.Init(std::span<const WaveGenParams>(&p, 1), 10.0f);
	const auto out = s.Update(10.05f, 100.0f, inView);
	KT1_CHECK_EQ(out.size(), size_t(1));
	if (!out.empty()) {
		KT1_CHECK(out[0].lifetime == 2.0f);
		KT1_CHECK(out[0].beginSize == 4.0f);
		KT1_CHECK(out[0].endSize == 6.0f);
		KT1_CHECK(Near(out[0].value1, 1.0f / 1.05f));
		KT1_CHECK(Near(out[0].value3, 1.0f / 1.05f));
		KT1_CHECK(out[0].textureSelection >= 0.0f && out[0].textureSelection < 1.0f);
		KT1_CHECK(out[0].rampSelection == 0.0f);
		KT1_CHECK(out[0].framerate >= 0.0f && out[0].framerate <= WAVE_DEFAULT_ONE);
	}
	KT1_CHECK(Near(Radius(p, 2.0f), 5.0f * 2.0f + 6.0f * 0.52f));
	RebuildCache(s, 100.0f, 0.0f);
	KT1_CHECK_EQ(s.cache.size(), size_t(1));
	RebuildCache(s, 200.0f, 0.0f);
	KT1_CHECK(s.cache.empty());
}

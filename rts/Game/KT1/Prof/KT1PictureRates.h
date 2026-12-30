/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FrameBench: the kinds of picture counted apart, for the log line [KT1Rate]. No engine includes, so it is tested on its own.
//   full     drawn by the main thread            extra    drawn by the display thread between two of those
//   moved    the camera stood somewhere new in it, counted only while it was moving: from the full picture before a move to the one after it
// Each as an average and as the rate of the slowest 5% of gaps, as tools/perf/frame_bench.py has them. A freeze is the longest gap.
#ifndef KT1_PICTURE_RATES_H
#define KT1_PICTURE_RATES_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace KT1::FrameBench {

struct Gaps {
	std::vector<double> ms;
	int64_t last = -1;
	void At(int64_t us) {
		if (last >= 0 && us > last) ms.push_back(static_cast<double>(us - last) / 1000.0);
		last = us;
	}
	double Rate() const {
		double sum = 0;
		for (const double g : ms) sum += g;
		return sum > 0 ? 1000.0 * static_cast<double>(ms.size()) / sum : 0.0;
	}
	double Slowest() const {
		if (ms.empty()) return 0.0;
		constexpr double SHARE = 0.05;         // REQ (the benchmark's plan): the slowest 5% of gaps
		std::vector<double> worst = ms;
		std::sort(worst.begin(), worst.end(), std::greater<>());
		const size_t count = std::max<size_t>(1, static_cast<size_t>(std::nearbyint(static_cast<double>(ms.size()) * SHARE)));
		double sum = 0;
		for (size_t i = 0; i < count; ++i) sum += worst[i];
		return sum > 0 ? 1000.0 * static_cast<double>(count) / sum : 0.0;
	}
	double Longest() const { return ms.empty() ? 0.0 : *std::max_element(ms.begin(), ms.end()); }
};

struct PictureRates {
	using View = std::array<float, 4>;         // the camera's place and field of view
	Gaps all, full, extra, moved;

	void Full(int64_t us) { all.At(us); full.At(us); }
	void Extra(int64_t us) { all.At(us); extra.At(us); }
	void Camera(bool isFull, int64_t us, const View& view) {
		if (!isFull && looks.empty()) return;     // a stretch starts at a full picture
		looks.push_back({us, view});
		if (!isFull) return;
		if (Moved(looks.front().view, view)) {
			size_t from = 0;
			for (size_t i = 1; i < looks.size(); ++i) {
				if (!Moved(looks[from].view, looks[i].view)) continue;
				moved.ms.push_back(static_cast<double>(looks[i].us - looks[from].us) / 1000.0);
				from = i;
			}
		}
		looks.erase(looks.begin(), looks.end() - 1);
	}
	// the next stretch goes on from the last picture of each kind
	void Next() { for (Gaps* g : {&all, &full, &extra, &moved}) g->ms.clear(); }

private:
	struct Look { int64_t us; View view; };
	std::vector<Look> looks;
	static bool Moved(const View& a, const View& b) {
		constexpr float LEAST = 0.01f;         // DESIGN: elmos or degrees; less is rounding
		for (size_t i = 0; i < a.size(); ++i) if (std::fabs(a[i] - b[i]) > LEAST) return true;
		return false;
	}
};

} // namespace KT1::FrameBench
#endif

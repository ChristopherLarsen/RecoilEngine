/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the displays and the window settings of a mode on one of them (code/LuaUI/lib/display.lua). Desktop
// coordinates, top-left origin; displays count from 1. No engine include.

#ifndef KT1_CORE_FRONT_DISPLAYS_H
#define KT1_CORE_FRONT_DISPLAYS_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace KT1::Core::Front {

struct Box {
	int x = 0, y = 0, w = 0, h = 0;
	bool operator==(const Box&) const = default;
};
struct VideoMode { int w = 0, h = 0, hz = 0; };
struct Display {
	int index = 1;
	std::string name;
	Box box, usable;                         // usable: without the task bar
	float scale = 0.0f;                      // the desktop's, 1 = 100 %; 0: not known
	std::vector<VideoMode> modes;            // largest first
};
struct WindowState {
	std::string mode;                        // windowed, borderless, fullscreen
	Box box;
	int display = 0;                         // 0: on none
	float share = 0.0f;                      // how much of it is on a display
};
struct WindowPlan {
	std::string mode;
	int display = 1;
	Box box;
};

class Displays {
public:
	std::vector<Display> list;

	// "x,y,w,h,dpi;...": the launcher's, as the engine does not report a monitor's scale
	void Scales(const std::string& text) {
		size_t at = 0;
		while (at < text.size()) {
			Box b;
			int dpi = 0;
			if (std::sscanf(text.c_str() + at, "%d,%d,%d,%d,%d", &b.x, &b.y, &b.w, &b.h, &dpi) == 5)
				for (auto& d: list) if (d.box == b) d.scale = static_cast<float>(dpi) / 96.0f;
			at = std::min(text.find(';', at), text.size() - 1) + 1;
		}
	}
	void SortModes() {
		for (auto& d: list) std::stable_sort(d.modes.begin(), d.modes.end(), [](const VideoMode& a, const VideoMode& b) { return a.w * a.h > b.w * b.h; });
	}
	const Display* Find(int index) const {
		for (const auto& d: list) if (d.index == index) return &d;
		return nullptr;
	}
	const Display* Primary() const {          // at the desktop's origin, else the first
		for (const auto& d: list) if (d.box.x == 0 && d.box.y == 0) return &d;
		return list.empty() ? nullptr : &list.front();
	}
	void Locate(WindowState& w) const {
		float best = 0.0f, total = 0.0f;
		w.display = 0;
		for (const auto& d: list) {
			const float a = Overlap(w.box, d.box);
			total += a;
			if (a <= best) continue;
			best = a;
			w.display = d.index;
		}
		const float area = static_cast<float>(w.box.w) * static_cast<float>(w.box.h);
		w.share = area > 0.0f ? total / area : 0.0f;
	}
	// a display that is gone becomes the primary one; a size that does not fit is fitted; w, h 0: none wanted
	WindowPlan Plan(const std::string& mode, int display, int w, int h) const {
		WindowPlan p;
		p.mode = mode.empty() ? "borderless" : mode;
		const Display* d = Find(display);
		if (d == nullptr) d = Primary();
		if (d == nullptr) return p;
		p.display = d->index;
		p.box = d->box;
		if (p.mode == "fullscreen") {
			const auto m = Nearest(*d, w > 0 ? w : d->box.w, w > 0 ? h : d->box.h);
			p.box.w = m.w;
			p.box.h = m.h;
		} else if (p.mode != "borderless") p.box = Windowed(*d, w, h);
		return p;
	}
	static bool Minimized(const WindowState& w) { return std::min(w.box.x, w.box.y) <= PARKED; }
	// a window mostly off every display: the same mode on the primary one
	std::optional<WindowPlan> Rescue(const WindowState& w) const {
		const auto* d = Primary();
		if (d == nullptr || Minimized(w) || w.share >= VISIBLE) return std::nullopt;
		return Plan(w.mode, d->index, w.box.w, w.box.h);
	}
	// a borderless window that does not cover its display
	std::optional<WindowPlan> Refit(const WindowState& w) const {
		const auto* d = Find(w.display);
		if (w.mode != "borderless" || d == nullptr || Minimized(w) || w.box == d->box) return std::nullopt;
		return Plan(w.mode, d->index, 0, 0);
	}
	// changes when a monitor comes, goes or changes resolution
	std::string Signature() const {
		std::string out;
		for (const auto& d: list) {
			if (!out.empty()) out += ";";
			out += std::to_string(d.box.x) + "," + std::to_string(d.box.y) + "," + std::to_string(d.box.w) + "x" + std::to_string(d.box.h);
		}
		return out;
	}
	// the desktop's scale under a windowed window; 0: not known, or another mode
	float ScaleOf(const WindowState& w) const {
		const auto* d = w.mode == "windowed" ? Find(w.display) : nullptr;
		return d != nullptr ? d->scale : 0.0f;
	}
	static std::vector<std::pair<std::string, int>> Keys(const WindowPlan& p) {
		const bool full = p.mode == "fullscreen";
		return {{"WindowPosX", p.box.x}, {"WindowPosY", p.box.y}, {full ? "XResolution" : "XResolutionWindowed", p.box.w},
			{full ? "YResolution" : "YResolutionWindowed", p.box.h}, {"WindowBorderless", p.mode == "borderless" ? 1 : 0}, {"Fullscreen", full ? 1 : 0}};
	}
	static constexpr const char* SAVED[] = {"WindowPosX", "WindowPosY", "XResolution", "YResolution", "XResolutionWindowed", "YResolutionWindowed", "WindowBorderless", "Fullscreen", "FullscreenRefreshRate"};

	// Exclusive fullscreen: zero lets SDL select the rate. Never offer a rate from another screen or resolution.
	std::vector<int> Rates(int display, const std::string& size) const {
		std::vector<int> rates = {0};
		int w = 0, h = 0;
		if (std::sscanf(size.c_str(), "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0) return rates;
		const auto plan = Plan("fullscreen", display, w, h);
		if (const auto* d = Find(plan.display)) {
			for (const auto& m: d->modes)
				if (m.w == plan.box.w && m.h == plan.box.h && m.hz > 0) rates.push_back(m.hz);
		}
		std::sort(rates.begin(), rates.end());
		rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
		return rates;
	}
	// "1280x720" of every size the window's display offers, smallest first, with `now`
	std::vector<std::string> Sizes(int display, const VideoMode& now) const {
		std::vector<VideoMode> sizes;
		for (const auto& d: list) if (list.size() == 1 || d.index == display) sizes.insert(sizes.end(), d.modes.begin(), d.modes.end());
		if (sizes.empty()) sizes = {{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};   // DESIGN: when no list exists
		sizes.push_back(now);
		std::stable_sort(sizes.begin(), sizes.end(), [](const VideoMode& a, const VideoMode& b) { return a.w * a.h < b.w * b.h; });
		std::vector<std::string> out;
		for (const auto& m: sizes) {
			const auto text = std::to_string(m.w) + "x" + std::to_string(m.h);
			if (std::find(out.begin(), out.end(), text) == out.end()) out.push_back(text);
		}
		return out;
	}

private:
	static constexpr int MIN_W = 1280, MIN_H = 720, TITLE = 31, BORDER = 8;   // DESIGN (2026-10-27)
	static constexpr float SHARE = 0.75f;
	static constexpr float VISIBLE = 0.5f;   // DESIGN (2026-10-27): less of a window on the displays is lost
	static constexpr int PARKED = -30000;    // DESIGN: Windows puts minimised windows at -32000
	static float Overlap(const Box& a, const Box& b) {
		const int w = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x), h = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
		return w > 0 && h > 0 ? static_cast<float>(w) * static_cast<float>(h) : 0.0f;
	}
	static VideoMode Nearest(const Display& d, int w, int h) {   // the same shape first, then the closest area
		if (d.modes.empty()) return {w, h};
		const VideoMode* best = nullptr;
		float least = 0.0f;
		for (const auto& m: d.modes) {
			const bool other = std::fabs(static_cast<float>(m.w) / m.h - static_cast<float>(w) / h) > 0.01f;
			const float cost = (other ? 1e9f : 0.0f) + std::fabs(static_cast<float>(m.w * m.h - w * h));
			if (best != nullptr && cost >= least) continue;
			best = &m;
			least = cost;
		}
		return *best;
	}
	static int Part(int a, int b, int c) { return static_cast<int>(static_cast<float>(a) * b / c); }   // a * b / c, down
	static Box Windowed(const Display& d, int w, int h) {
		const float s = d.scale > 0.0f ? d.scale : 1.0f;
		const int title = static_cast<int>(TITLE * s + 0.5f), border = static_cast<int>(BORDER * s + 0.5f);
		const int maxW = d.usable.w - 2 * border, maxH = d.usable.h - title - border;
		if (w <= 0) w = static_cast<int>(static_cast<float>(d.usable.w) * SHARE);
		if (h <= 0) h = Part(w, 9, 16);
		if (w > maxW) h = Part(h, maxW, w), w = maxW;
		if (h > maxH) w = Part(w, maxH, h), h = maxH;
		w = std::max(w, std::min(MIN_W, maxW));
		h = std::max(h, std::min(MIN_H, maxH));
		return {d.usable.x + (d.usable.w - w) / 2, d.usable.y + title + std::max(0, maxH - h) / 2, w, h};
	}
};

} // namespace KT1::Core::Front

#endif

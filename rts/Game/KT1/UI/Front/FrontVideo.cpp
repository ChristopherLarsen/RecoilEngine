/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "FrontVideo.h"

#include "FrontData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/GlobalRenderingInfo.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Platform/Hardware.h"
#include "System/Platform/Threading.h"

#include <SDL_rect.h>

#include <cstdio>

namespace KT1::Front::Video {
namespace {

namespace F = Core::Front;
constexpr float MEGA = 1e6f;   // DESIGN: bytes of a MB
constexpr int KILO = 1024;   // DESIGN: KB of a MB

struct Send: HudKit::Panel {
	using Panel::Command;
};
F::Box From(const SDL_Rect& r) { return {r.x, r.y, r.w, r.h}; }

// macOS: the window is in pixels, the displays in points (MacHighDPI)
float PixelRatio(const F::Displays& displays, const F::Box& at) {
#ifdef __APPLE__
	if (configHandler->GetIntSafe("MacHighDPI", 1) == 0) return 1.0f;
	F::WindowState w{.mode = {}, .box = {at.x, at.y, 1, 1}};
	displays.Locate(w);
	const auto* d = displays.Find(w.display);
	if (d == nullptr) d = displays.Primary();
	if (d == nullptr || d->modes.empty()) return 1.0f;
	const float r = static_cast<float>(d->modes.front().w) / d->box.w;
	constexpr float MOST = 4.0f;   // DESIGN: no display has more
	return r >= 1.0f && r <= MOST ? r : 1.0f;
#else
	(void)displays, (void)at;
	return 1.0f;
#endif
}

} // namespace

int Int(const char* key, int def) { return configHandler->GetIntSafe(key, def); }
void SetInt(const std::string& key, int value) { HudMatch::SetConfig(key.c_str(), std::to_string(value)); }
void Command(const std::string& command) { Send::Command(command); }

const F::Presets& Presets() {
	static const auto* presets = new F::Presets({[](const std::string& file) { return Facts::Read(file, SPRING_VFS_ZIP); },
		[](const std::string& key) { return HudMatch::Config(key.c_str()); },
		[](const std::string& key, const std::string& value) { HudMatch::SetConfig(key.c_str(), value); }, [](const std::string& c) { Command(c); }});
	return *presets;
}

F::Displays Displays() {
	F::Displays out;
	for (int i = 0; i < std::max(1, globalRendering->numDisplays); ++i) {
		SDL_Rect whole{}, usable{};
		globalRendering->GetDisplayBounds(whole, &i);
		globalRendering->GetUsableDisplayBounds(usable, &i);
		if (whole.w <= 0) continue;
		F::Display d{.index = i + 1, .name = "Display " + std::to_string(i + 1), .box = From(whole), .usable = From(usable), .modes = {}};
		for (const auto& m: globalRenderingInfo.availableVideoModes) {
			if (m.displayIndex != d.index) continue;
			d.modes.push_back({m.width, m.height, m.refreshRate});
			if (!m.displayName.empty()) d.name = m.displayName;
		}
		out.list.push_back(std::move(d));
	}
	out.Scales(HudMatch::Config("KardashevMonitorDpi"));
	out.SortModes();
	return out;
}
F::WindowState Window(const F::Displays& displays) {
	F::WindowState w;
	w.mode = Int("Fullscreen", 0) == 1 ? "fullscreen" : Int("WindowBorderless", 0) == 1 ? "borderless" : "windowed";
	w.box = {globalRendering->winPosX, globalRendering->winPosY, globalRendering->winSizeX, globalRendering->winSizeY};
	const float ratio = PixelRatio(displays, w.box);
	w.box.w = static_cast<int>(static_cast<float>(w.box.w) / ratio + 0.5f);   // DESIGN: to the nearest
	w.box.h = static_cast<int>(static_cast<float>(w.box.h) / ratio + 0.5f);   // DESIGN: to the nearest
	displays.Locate(w);
	return w;
}

F::Hardware Hardware() {
	F::Hardware hw;
	if (const char* name = globalRenderingInfo.gpuName) hw.gpu = name;
	if (const char* vendor = globalRenderingInfo.gpuVendor) hw.vendor = vendor;
	// the engine's figure is total memory for one vendor only: the launcher's wins
	hw.vram = std::atoi(HudMatch::Config("KardashevHwVramMB").c_str());
	if (hw.vram <= 0) hw.vram = std::max(0, globalRenderingInfo.gpuMemorySize.x) / KILO;
	hw.cores = Threading::GetLogicalCpuCores();
	hw.ram = static_cast<int>(static_cast<float>(Platform::TotalRAM()) / MEGA);
	const auto view = HudKit::ViewSize();
	hw.pixels = static_cast<float>(view.width) * static_cast<float>(view.height);
	// the play launch caps the window, so the view alone hides a large desktop
	const auto displays = Displays();
	if (const auto* d = displays.Primary()) hw.nativePixels = static_cast<float>(d->box.w) * static_cast<float>(d->box.h);
	return hw;
}

std::string Hint() {
	if (HudMatch::Config("KardashevGfxLadderRestore").empty()) return {};
	return F::Presets::Below(HudMatch::Config("KardashevGfxPreset"));
}

Keys Capture() {
	Keys out;
	for (const char* key: F::Displays::SAVED) out.emplace_back(key, Int(key, 0));
	return out;
}
void Write(const Keys& keys) {
	for (const auto& [key, value]: keys) SetInt(key, value);
}
F::WindowPlan Apply(const std::string& mode, int display, const std::string& size) {
	const auto displays = Displays();
	const auto now = Window(displays);
	int w = 0, h = 0;
	if (std::sscanf(size.c_str(), "%dx%d", &w, &h) != 1 + 1) w = h = 0;
	const auto plan = displays.Plan(mode.empty() ? now.mode : mode, display > 0 ? display : now.display, w, h);
	Write(F::Displays::Keys(plan));
	return plan;
}

} // namespace KT1::Front::Video

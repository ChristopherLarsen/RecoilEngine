/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 MeshDissolve core cases (port row 20-037): the fade over the band below the cutoff and the 0.2 skip.

#include <cmath>

#include "Game/KT1/Core/IconLexicon/BarState.h"
#include "Game/KT1/Core/IconLexicon/IconConfig.h"
#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Core/Input/CameraFeel.h"
#include "Game/KT1/Core/MeshDissolve/CutoffTable.h"
#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Game/KT1/Core/ModelLod/ModelLod.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::MeshDissolve;
bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }
bool Close(float a, float b) { return std::fabs(a - b) < 0.01f; }   // widths in map units
}

KT1_CASE("DISSOLVE-BAND", "a model at cutoff 235 is whole to 215, fades over the 20 band, gone past 235") {
	KT1_CHECK(Near(Alpha(100.0f, 235.0f), 1.0f));
	KT1_CHECK(Near(Alpha(215.0f, 235.0f), 1.0f));
	KT1_CHECK(Near(Alpha(225.0f, 235.0f), 0.5f));
	KT1_CHECK(Near(Alpha(230.0f, 235.0f), 0.25f));
	KT1_CHECK(Alpha(236.0f, 235.0f) == 0.0f);
}

KT1_CASE("DISSOLVE-SKIP", "below ren_MeshDissolveCutoff 0.2 the instance is not drawn") {
	KT1_CHECK(Near(Alpha(231.0f, 235.0f), 0.2f));
	KT1_CHECK(Alpha(231.5f, 235.0f) == 0.0f);
	KT1_CHECK(Alpha(234.0f, 235.0f) == 0.0f);
}

KT1_CASE("DISSOLVE-OFF", "a zero band pops at the cutoff; the parity constants") {
	KT1_CHECK(Alpha(234.9f, 235.0f, 0.0f, SKIP_BELOW) == 1.0f);
	KT1_CHECK(Alpha(235.0f, 235.0f, 0.0f) == 1.0f && Alpha(235.0f, 235.0f, BAND) == 0.0f);
	KT1_CHECK(Alpha(235.1f, 235.0f, 0.0f, SKIP_BELOW) == 0.0f);
	KT1_CHECK(BAND == 20.0f && SKIP_BELOW == 0.2f);
}

KT1_CASE("DISSOLVE-CUTOFF-BY-SIZE", "bots go first, factories later, experimentals last (bug-model-icon-zoom)") {
	KT1_CHECK(Near(CutoffForSize(1.0f), 235.0f));     // small bot: the original's 215 + band
	KT1_CHECK(Near(CutoffForSize(4.0f), 320.0f));
	KT1_CHECK(std::fabs(CutoffForSize(8.0f) - (520.0f + 100.0f * 1.5f / 3.5f)) < 1e-3f);  // T1 factory
	KT1_CHECK(Near(CutoffForSize(30.0f), 1020.0f));   // experimental cap
	float last = 0.0f;
	for (float s = 0.0f; s < 20.0f; s += 0.5f) { KT1_CHECK(CutoffForSize(s) >= last); last = CutoffForSize(s); }
	KT1_CHECK(CutoffForSize(8.0f) > CutoffForSize(1.0f) + 250.0f);  // a factory outlives a bot by far
}

KT1_CASE("DISSOLVE-CUTOFF-TABLE", "the size rule's table wins while its switch is on; a unit it does not list keeps its own value") {
	CutoffTable t;
	const char* text = R"({"units": [{"unit": "A", "gone_at": 245.2}, {"unit": "B", "gone_at": 460.9}]})";
	KT1_CHECK(KT1::Data::ParseInto(text, KT1::Data::Strictness::Dev, t).accepted);
	KT1_CHECK(Close(t.GoneAt("A"), 245.2f) && Close(t.GoneAt("B"), 460.9f) && t.GoneAt("C") == 0.0f);
	KT1_CHECK(Close(PickCutoff(true, t.GoneAt("A"), 235.0f, 300.0f), 245.2f));
	KT1_CHECK(Close(PickCutoff(false, t.GoneAt("A"), 235.0f, 300.0f), 235.0f));
	KT1_CHECK(Close(PickCutoff(true, t.GoneAt("C"), 235.0f, 300.0f), 235.0f));
	KT1_CHECK(Close(PickCutoff(true, CutoffTable{}.GoneAt("A"), 0.0f, 300.0f), 300.0f));   // no file, no value: by size
}

KT1_CASE("DISSOLVE-UNIT-DEPTH", "shlod-per-unit-depth: a unit's measure is the view width at its own depth, map units") {
	const float eye[3] = {0, 800, 0}, down[3] = {0, -1, 0};
	const WidthRow row = WidthRowOf(eye, down, 0.6f);   // 1.2 wide per unit of depth
	const float nearW = WidthAt(row, 50, 400, 0), farW = WidthAt(row, 0, 0, 0);
	KT1_CHECK(Close(nearW, 60.0f));    // 400 elmos deep = 50 map units
	KT1_CHECK(Close(farW, 120.0f));
	KT1_CHECK(Close(WidthAt(row, 3000, 0, -900), 120.0f));   // depth along the view, not distance from the eye
	KT1_CHECK_EQ(WidthAt(row, 0, 900, 0), 0.0f);             // behind the eye
	// a near unit keeps its model while a far one in the same view is gone
	KT1_CHECK_EQ(Alpha(nearW, 100.0f), 1.0f);
	KT1_CHECK_EQ(Alpha(farW, 100.0f), 0.0f);
}

KT1_CASE("DISSOLVE-UNIT-DEPTH-TILT", "a tilted camera far from the map origin: near and far ground, wide and narrow fov") {
	const float eye[3] = {8000, 1200, 6000}, dir[3] = {0, -0.6f, 0.8f};
	const WidthRow narrow = WidthRowOf(eye, dir, 0.5f), wide = WidthRowOf(eye, dir, 0.75f);
	// the ground point on the view axis is 2000 elmos out, 250 map units
	KT1_CHECK(Close(WidthAt(narrow, 8000, 0, 7600), 250.0f));
	KT1_CHECK(Close(WidthAt(wide, 8000, 0, 7600), 375.0f));
	// 1000 elmos further along the ground adds 800 of depth
	KT1_CHECK(Close(WidthAt(narrow, 8000, 0, 8600), 350.0f));
	KT1_CHECK(Close(WidthAt(narrow, 9500, 0, 8600), 350.0f));   // sideways does not count
}

KT1_CASE("DISSOLVE-DETAIL-OPTION", "RND-006 R14: the level-of-detail option moves a model's removal by the inverse of its factor") {
	constexpr float CUT = 230.0f, ELMOS = 8.0f;
	for (const float factor : {1.2f, 1.0f, 0.9f, 0.70f}) {   // PARITY: faf-re RCamManager.cpp 30 to 33, FAF options.lua 1744
		const auto shown = [&](float width) {
			const float eye[3] = {0, width * ELMOS, 0}, down[3] = {0, -1, 0};   // 0.5: the view is as wide as it is deep
			return Alpha(WidthAt(Scaled(WidthRowOf(eye, down, 0.5f), 1.0f / factor), 0, 0, 0), CUT, 0.0f);
		};
		KT1_CHECK(shown(CUT / factor - 1.0f) == 1.0f && shown(CUT / factor + 1.0f) == 0.0f);
	}
	const WidthRow row{1.0f, 2.0f, 3.0f, 4.0f}, same = Scaled(row, 0.0f);
	KT1_CHECK(same.x == row.x && same.y == row.y && same.z == row.z && same.w == row.w);
}

KT1_CASE("ZOOM-THRESHOLDS-WIDTH", "CAM-003: icons, health bars and models switch at the same view width at every field of view") {
	namespace In = KT1::Core::Input;
	namespace IL = KT1::Core::IconLexicon;
	namespace UB = KT1::Core::UnitBars;
	const IL::IconConfig icons;
	const UB::BarConfig bars;
	const IL::HudOptions shown{.bars = true};
	constexpr float ELMOS = 8.0f, MODEL = 235.0f, DEG = 3.14159265f / 180.0f;   // elmos in a map unit; a T1 bot's cut-off
	KT1_CHECK_EQ(icons.view.switch_zoom, 130.0f);
	KT1_CHECK_EQ(bars.hide_zoom, 200.0f * ELMOS);   // PARITY:BAR-LOD faf-re sim/CWldSession.cpp:735
	for (const float fov : {50.0f, 60.0f, 62.4f, 65.0f, 75.0f}) {
		// a camera that shows `width` map units at the focus, straight above the origin
		const auto view = [fov](float width) { return In::CameraZoom{width * ELMOS, fov}; };
		const auto measure = [&](float width) { return view(width).Measure(); };   // elmos
		const auto model = [&](float width) {
			const float eye[3] = {0, view(width).Eye(), 0}, down[3] = {0, -1, 0};
			return Alpha(WidthAt(WidthRowOf(eye, down, std::tan(fov * 0.5f * DEG)), 0, 0, 0), MODEL, 0.0f);
		};
		KT1_CHECK(measure(129.0f) / ELMOS < icons.view.switch_zoom && measure(131.0f) / ELMOS > icons.view.switch_zoom);
		KT1_CHECK(UB::BarsShown(bars, shown, measure(199.0f), 1.0f) && !UB::BarsShown(bars, shown, measure(201.0f), 1.0f));
		KT1_CHECK(model(234.0f) == 1.0f && model(236.0f) == 0.0f);
		// the view's measure and a unit's own agree at the focus, so nothing is corrected twice
		KT1_CHECK(std::fabs(measure(MODEL) / ELMOS - MODEL) < 0.05f);
	}
	// the eye distance is another number: at 60 degrees it reaches 130 only at a width of 150
	KT1_CHECK(std::fabs(In::EyeOfWidth(150.1f, 60.0f) - 130.0f) < 0.1f);
}

namespace {
// The visible width, map units, read off the picture alone: a pinhole camera with the engine's vertical fov looks at a
// focus far from the map's origin, and the ground points that land on the left and the right screen edge are searched.
struct Picture {
	float eye, tanV, aspect;
	float ScreenX(float side) const {     // -1 left edge .. 1 right edge, of a point `side` elmos to the right of the focus
		constexpr double FOCUS[3] = {5000, 120, 7000}, UP = 0.8, AHEAD = 0.6;   // DESIGN: a view tilted by about 53 degrees
		const double at[3] = {FOCUS[0], FOCUS[1] + UP * eye, FOCUS[2] + AHEAD * eye};
		const double to[3] = {FOCUS[0] + side - at[0], FOCUS[1] - at[1], FOCUS[2] - at[2]};
		const double depth = -UP * to[1] - AHEAD * to[2];
		return static_cast<float>(to[0] / (depth * tanV * aspect));
	}
	float Edge(float sign) const {
		float in = 0.0f, out = 1.0e6f;
		for (int i = 0; i < 80; ++i) {
			const float mid = 0.5f * (in + out);
			(sign * ScreenX(sign * mid) < 1.0f ? in : out) = mid;
		}
		return in;
	}
	float Width() const { return (Edge(-1.0f) + Edge(1.0f)) / 8.0f; }
};
}

KT1_CASE("ZOOM-THRESHOLDS-SEEN", "CAM-003: icons come at 130 and bars go at 200 of the width measured in the picture, at every fov, aspect and scale") {
	namespace In = KT1::Core::Input;
	namespace IL = KT1::Core::IconLexicon;
	namespace UB = KT1::Core::UnitBars;
	constexpr float DEG = 3.14159265f / 180.0f, ELMOS = 8.0f;
	const IL::IconConfig icons;
	const UB::BarConfig bars;
	const IL::IconClass tank = IL::ClassFor(IL::IconDefFacts{}, icons);
	IL::IconUnitFacts unit;
	unit.id = 1;
	unit.relation = IL::Relation::Self;
	unit.inLos = true;
	for (const float fov : {50.0f, 60.0f, 64.0f, 75.0f}) {
		for (const float aspect : {0.75f, 1.0f, 4.0f / 3.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f}) {
			// what the rules are told, once the picture shows `width` map units
			const auto told = [&](float width) {
				const float unscaled = 100.0f * ELMOS;
				const auto seen = [&](float zoom) {
					const In::CameraZoom view{zoom, fov, aspect};
					return Picture{view.Eye(), std::tan(In::VFovOf(fov, aspect) * 0.5f * DEG), aspect}.Width();
				};
				const float zoom = unscaled * width / seen(unscaled);
				KT1_CHECK(std::fabs(seen(zoom) - width) < 0.05f);
				return In::CameraZoom{zoom, fov, aspect}.Measure();
			};
			for (const float scale : {1.0f, 2.0f}) {
				IL::IconParams params;
				params.scale = scale;
				IL::HudOptions options;
				options.bars = true;
				options.iconScale = options.uiScale = scale;
				const auto icon = [&](float width) {
					params.zoom = told(width) / ELMOS;
					return IL::KindOf(&tank, unit, params) == IL::IconKind::Full;
				};
				const auto bar = [&](float width) { return UB::BarsShown(bars, options, told(width), 1.0f); };
				KT1_CHECK(!icon(129.5f) && icon(130.5f) && !icon(129.5f));   // and back in
				KT1_CHECK(bar(199.5f) && !bar(200.5f) && bar(199.5f));
				KT1_CHECK(bar(130.5f) && icon(199.5f));                      // between them both show
			}
		}
	}
}

KT1_CASE("DISSOLVE-UNIT-DEPTH-LOD", "in one view each unit takes the LOD mesh of its own depth") {
	const float eye[3] = {0, 1600, 0}, down[3] = {0, -1, 0};
	const WidthRow row = WidthRowOf(eye, down, 0.6f);
	const float cutoffs[2] = {100.0f, 215.0f};
	const float highW = WidthAt(row, 0, 1000, 0), lowW = WidthAt(row, 0, 0, 0);   // 90 and 240
	KT1_CHECK_EQ(KT1::Core::ModelLod::Pick(highW, cutoffs, 2), 0);
	KT1_CHECK_EQ(KT1::Core::ModelLod::Pick(lowW, cutoffs, 2), 1);
	KT1_CHECK_EQ(Alpha(highW, cutoffs[1] + BAND), 1.0f);
	KT1_CHECK_EQ(Alpha(lowW, cutoffs[1] + BAND), 0.0f);
}

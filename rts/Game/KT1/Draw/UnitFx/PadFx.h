/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the rift of a charging teleport pad: a tear that opens over the disc and one, the same, at the destination, with
// energy orbiting both; the POP as it fires, and the closing of a charge that ends. The destination starts as a small tear and grows
// steadily with the charge: its size is all an opponent has to tell how long is left. Driven by Core::Fx::TeleportPad alone, so a pad that is gone needs no unit. Each end shows
// only while the viewer sees that spot. The particles live in the shader (PadFxShaders.h): an end is one instance. Engine-free.

#ifndef KT1_UNIT_FX_PAD_H
#define KT1_UNIT_FX_PAD_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxEvent.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"

namespace KT1::UnitFx {

constexpr int PAD_ENDS = 2;                // the pad, the destination
constexpr float TEAR_SHARE = 0.80f;        // DESIGN: the tear's height, of the whole effect's
constexpr float TEAR_LIFT = 0.25f;         // DESIGN: its lower tip over the ground, of the orbit's radius (PadFxShaders.h has the same)

struct PadLook {
	int max_ends = 24;                     // DESIGN: ends drawn at once, nearest first
	float tear_start = 0.12f;              // BALANCE: the tear's first size, as a share of its size at the POP. Smaller is harder to notice
	float height = 40.0f;                  // DESIGN: of the full effect over a disc of radius 11.6, elmos
	float slit_height = 0.66f;             // DESIGN: half the slit's height, as a share of the tear's
	float slit_width = 0.125f;             // DESIGN: half the narrowest slit's width, as a share of its height
	float slit_vary = 0.06f;               // DESIGN: the widest slit is so much wider
	float slit_rough = 1.0f;               // DESIGN: 0: smooth edges, 1: uneven ones
	float slit_opacity = 0.5f;             // DESIGN: of the inside: 0 clear, 1 solid (owner 2027-01-02: half)
	float silent_s = 1.0f;                 // DESIGN: no word of the pad for so long ends the charge
	float snap_s = 0.15f;                  // DESIGN: pulled inwards for so long before it fires
	float burst_s = 0.9f;                  // DESIGN: from the flash to the last spark
	float unwind_s = 1.4f;                 // DESIGN: the tear closes after a charge that ends without firing
	float human[3] = {0.31f, 0.86f, 1.0f};      // DESIGN: cyan
	float arachnid[3] = {1.0f, 0.62f, 0.14f};   // DESIGN: amber
	float grey[3] = {0.45f, 0.70f, 1.0f};       // DESIGN: light blue
	float hadean[3] = {0.31f, 0.86f, 1.0f};     // DESIGN: cyan
	template<class S> void Describe(S& s) {
		s.Field("max_ends", max_ends);
		s.Field("tear_start", tear_start);
		s.Field("height", height);
		s.Field("slit_height", slit_height);
		s.Field("slit_width", slit_width);
		s.Field("slit_vary", slit_vary);
		s.Field("slit_rough", slit_rough);
		s.Field("slit_opacity", slit_opacity);
		s.Field("silent_s", silent_s);
		s.Field("snap_s", snap_s);
		s.Field("burst_s", burst_s);
		s.Field("unwind_s", unwind_s);
		s.Field("human", human);
		s.Field("arachnid", arachnid);
		s.Field("grey", grey);
		s.Field("hadean", hadean);
	}
};

struct Pad {
	int32_t unit = -1;                     // -1: fired, its burst plays out
	int32_t allyTeam = -1;
	Core::Fx::Faction faction{};
	Core::Fx::Vec3 at[PAD_ENDS];
	float radius = 0.0f;
	float charge = 0.0f, told = 0.0f;      // the last word and when it came
	float rate = 0.0f;                     // charge a second
	float shown = 0.0f;                    // what is drawn: follows the charge smoothly
	float snap = 0.0f;
	float fired = -1.0f, ended = -1.0f;    // when; below 0: not
	float phase = 0.0f, rise = 0.0f;       // turned and risen so far: summed, so a change of speed never jumps
	float fade[PAD_ENDS] = {};             // 0 out of sight
	bool popped[PAD_ENDS] = {};            // its POP was given to be heard
	float seed = 0.0f;
};

struct PadFxState {
	std::vector<Pad> pads;
	float last = -1.0f;
	uint32_t pops = 0, cancels = 0;
};

// one end as the shaders take it; five vec4
struct PadInstance {
	float place[4];                        // x, y, z, radius the energy orbits at
	float motion[4];                       // phase, rise, height, fade
	float amount[4];                       // energy 0..1, height of the tear in elmos, sparks 0..1, pull 0..1
	float burst[4];                        // seconds since it fired (-1: not), snap 0..1, seed, detail 0..1
	float colour[4];                       // sparks and flash; brightness
};
static_assert(sizeof(PadInstance) == 80);

// for a loop that rises and a POP: what each end in sight sounds like now (the hook; nothing plays it yet). An opponent hears nothing of
// the destination before the POP: the tear itself is the only sign (owner 2027-01-02)
struct PadSound { int32_t unit = -1, end = 0; Core::Fx::Vec3 at; float level = 0.0f; bool pop = false; };

struct PadView {
	float now = 0.0f;                      // the drawn frame's clock; stands still in a pause
	Core::Fx::Vec3 eye;
	float nearDist = 0.0f, midDist = 0.0f; // full detail, half detail, nothing
	float detail = 1.0f;                   // of the quality level; 0: off
	int32_t allyTeam = -1;                 // the viewer's
	bool fullView = false;
	void* ctx = nullptr;
	bool (*seen)(void* ctx, const Core::Fx::Vec3& at) = nullptr;   // null: all
};

// how the energy stands at a charge
struct PadStage { float height, spin, energy, sparks, pull; };
PadStage StageAt(float charge);
// the size of a tear as a share of its size at the POP: the one value both ends take. Grows evenly, so it can be read as a clock
float TearSize(const PadLook& look, float charge);

// the lens that bends the picture round an end: faint about the tear as it opens, then the bubble of the POP. False: none now
struct PadLens { float at[3]; float radius, height, amount, rim; };
bool LensOf(const PadInstance& end, PadLens& out);

// how much of it is drawn: the effect option, the abilities switch and the frame guard. It is a charge indicator, so the guard thins it only
float PadDetail(const KT1::FxDraw::SwitchState& abilities, float scale);

void OnTeleportPad(PadFxState& s, const PadLook& look, const Core::Fx::TeleportPad& m, float now);
// once a drawn frame: moves every pad on and gives what to draw and to hear
void StepPads(PadFxState& s, const PadLook& look, const PadView& v, std::vector<PadInstance>& out, std::vector<PadSound>& sounds);

} // namespace KT1::UnitFx

#endif

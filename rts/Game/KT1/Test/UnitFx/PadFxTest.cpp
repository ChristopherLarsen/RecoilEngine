/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx Core tests: the teleport pad's rift, its POP and its closing (Draw/UnitFx/PadFx.h).

#include <cmath>

#include "Game/KT1/Draw/UnitFx/PadFx.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::UnitFx;
namespace Fx = KT1::Core::Fx;

namespace {

struct PadRig {
	PadFxState s;
	PadLook look;
	PadView v;
	std::vector<PadInstance> out;
	std::vector<PadSound> sounds;
	bool seePad = true, seeDest = true;
	float now = 10.0f;

	PadRig() {
		v.nearDist = 1400.0f;
		v.midDist = 3200.0f;
		v.eye = {500, 600, 0};
		v.ctx = this;
		v.allyTeam = 1;
		v.seen = [](void* c, const Fx::Vec3& at) { const auto* r = static_cast<PadRig*>(c); return at.x < 500 ? r->seePad : r->seeDest; };
	}
	float ground = 5.0f;
	void Say(Fx::TeleportPadKind kind, float charge, int32_t unit = 7) {
		Fx::TeleportPad m;
		m.kind = kind;
		m.unit = unit;
		m.allyTeam = 1;
		m.faction = Fx::Faction::Arachnid;
		m.from = {100, ground, 0};
		m.to = {900, -30, 0};
		m.radius = 11.6f;
		m.charge = charge;
		OnTeleportPad(s, look, m, now);
	}
	void Step(float seconds) {
		for (const float end = now + seconds; now < end - 1e-4f;) {
			now += 1.0f / 60.0f;
			v.now = now;
			StepPads(s, look, v, out, sounds);
		}
	}
	// charge from a to b over so many seconds, told ten times a second
	void Charge(float a, float b, float seconds) {
		const int n = static_cast<int>(seconds * 10.0f);
		for (int i = 1; i <= n; i++) {
			Say(Fx::TeleportPadKind::Charge, a + (b - a) * static_cast<float>(i) / static_cast<float>(n));
			Step(0.1f);
		}
	}
};

} // namespace

KT1_CASE("UFXP-GROWS", "both ends open with the first charge and grow with it without a jump; the two tears are always the same size") {
	PadRig r;
	r.Charge(0.0f, 0.05f, 1.0f);
	KT1_CHECK_EQ(r.out.size(), size_t(2));
	float height = r.out[0].motion[2], phase = r.out[0].motion[0];
	for (int i = 0; i < 190; i++) {
		r.Say(Fx::TeleportPadKind::Charge, 0.05f + 0.005f * static_cast<float>(i));
		r.Step(0.1f);
		const auto& p = r.out[0];
		KT1_CHECK(p.motion[2] >= height - 1e-3f && p.motion[2] - height < 2.0f);
		KT1_CHECK(p.motion[0] > phase && p.motion[0] - phase < 2.5f);
		KT1_CHECK(r.out[1].amount[1] == p.amount[1] && p.place[3] == 11.6f);
		height = p.motion[2];
		phase = p.motion[0];
	}
	KT1_CHECK(height > 0.9f * r.look.height);
	r.ground = 8.0f; // the ground under it rose: the same charge, standing higher
	r.Say(Fx::TeleportPadKind::Charge, 1.0f);
	r.Step(0.1f);
	KT1_CHECK(r.out.size() == 2 && r.s.cancels == 0 && r.out[0].place[1] == 8.0f);
	KT1_CHECK_EQ(r.out[1].place[1], 0.0f);      // on the water, not on its bed
	KT1_CHECK_EQ(r.out[0].colour[0], 1.0f);     // amber
}

KT1_CASE("UFXP-TEAR", "the destination starts as one small tear, grows evenly with the charge, and has the pad's size as it fires") {
	PadRig r;
	r.Say(Fx::TeleportPadKind::Charge, 0.0f);
	r.Step(0.25f);
	const float full = r.look.height * TEAR_SHARE;
	KT1_CHECK(r.look.tear_start < 0.2f);
	KT1_CHECK(std::abs(r.out[1].amount[1] - r.look.tear_start * full) < 0.1f);
	KT1_CHECK(r.out[1].place[3] < 0.2f * r.out[0].place[3]);     // nothing of it is wider than the tear warrants
	float last = r.out[1].amount[1];
	for (int i = 1; i <= 100; i++) {
		const float charge = 0.01f * static_cast<float>(i);
		r.Say(Fx::TeleportPadKind::Charge, charge);
		r.Step(0.25f);
		const float tall = r.out[1].amount[1];
		KT1_CHECK(tall > last && std::abs(tall - TearSize(r.look, charge) * full) < 0.02f * full);
		last = tall;
	}
	r.Say(Fx::TeleportPadKind::Fire, 1.0f);
	r.Step(1.0f / 60.0f);
	KT1_CHECK_EQ(r.out.size(), size_t(2));
	KT1_CHECK_EQ(r.out[1].place[3], r.out[0].place[3]);
	KT1_CHECK_EQ(r.out[1].motion[2], r.out[0].motion[2]);
	KT1_CHECK_EQ(r.out[1].amount[1], r.out[0].amount[1]);
	KT1_CHECK_EQ(r.out[0].amount[1], full);
	PadLens pad, far;
	KT1_CHECK(LensOf(r.out[0], pad) && LensOf(r.out[1], far) && pad.radius == far.radius && pad.rim == 1.0f);
}

KT1_CASE("UFXP-LENS", "no lens round a young tear, a faint one without a rim round an open one, none after the POP") {
	PadRig r;
	PadLens lens;
	r.Charge(0.0f, 0.15f, 2.0f);
	KT1_CHECK(!LensOf(r.out[0], lens) && !LensOf(r.out[1], lens));
	r.Charge(0.15f, 0.8f, 4.0f);
	KT1_CHECK(LensOf(r.out[1], lens) && lens.amount < 0.4f && lens.rim == 0.0f);
	r.Say(Fx::TeleportPadKind::Fire, 1.0f);
	r.Step(0.6f);
	KT1_CHECK(r.out.size() == 2 && !LensOf(r.out[0], lens) && !LensOf(r.out[1], lens));
}

KT1_CASE("UFXP-SIGHT", "each end shows only while that spot is in sight, asked every frame, whoever owns the pad") {
	PadRig r;
	r.seePad = false;
	r.Charge(0.0f, 0.5f, 3.0f);
	KT1_CHECK_EQ(r.out.size(), size_t(1));
	KT1_CHECK(r.out[0].place[0] == 900.0f && r.sounds.size() == 1);
	r.seePad = true;
	r.seeDest = false;
	r.Charge(0.5f, 0.6f, 1.0f);
	KT1_CHECK_EQ(r.out.size(), size_t(1));
	KT1_CHECK(r.out[0].place[0] == 100.0f && r.out[0].motion[2] > 0.4f * r.look.height);   // as far on as the charge
	r.seePad = false;
	r.Say(Fx::TeleportPadKind::Fire, 1.0f);
	r.Step(0.05f);
	KT1_CHECK(r.out.empty() && r.sounds.empty());
}

KT1_CASE("UFXP-POP", "it is pulled in before it fires, flashes on the shot, and is gone within a second; one pop is heard at each end") {
	PadRig r;
	r.Charge(0.0f, 1.0f, 25.0f);
	KT1_CHECK(r.out[0].burst[0] < 0.0f && r.out[0].burst[1] > 0.5f);
	r.Say(Fx::TeleportPadKind::Fire, 1.0f);
	int pops = 0;
	for (int i = 0; i < 6; i++) {
		r.Step(1.0f / 60.0f);
		for (const auto& s : r.sounds) pops += s.pop ? 1 : 0;
	}
	KT1_CHECK_EQ(pops, 2);
	KT1_CHECK(r.out.size() == 2 && r.out[0].burst[0] >= 0.0f);
	r.Say(Fx::TeleportPadKind::Charge, 0.01f);      // the pad starts again under its own burst
	r.Step(1.0f);
	KT1_CHECK(r.out.size() == 2 && r.out[0].burst[0] < 0.0f && r.s.pops == 1);

	// the arrivals bring the sight of a place in the fog two frames late; the shot and the first frame share one clock
	PadRig fog;
	fog.seeDest = false;
	fog.Charge(0.0f, 1.0f, 5.0f);
	fog.Say(Fx::TeleportPadKind::Fire, 1.0f);
	int heard[PAD_ENDS] = {};
	for (int i = 0; i < 8; i++) {
		fog.v.now = fog.now;
		StepPads(fog.s, fog.look, fog.v, fog.out, fog.sounds);
		for (const auto& s : fog.sounds) heard[s.end] += s.pop ? 1 : 0;
		fog.now += 1.0f / 60.0f;
		fog.seeDest = i >= 1;
	}
	KT1_CHECK_EQ(heard[0], 1);
	KT1_CHECK_EQ(heard[1], 1);
}

KT1_CASE("UFXP-CANCEL", "a cancel, or a pad that falls silent, closes at both ends and never pops") {
	for (const bool told : {true, false}) {
		PadRig r;
		r.Charge(0.0f, 0.8f, 20.0f);
		const float height = r.out[0].motion[2];
		if (told) r.Say(Fx::TeleportPadKind::Cancel, 0.0f);
		else r.Step(r.look.silent_s);
		r.Step(0.5f);
		KT1_CHECK(r.out.size() == 2 && r.out[0].motion[2] < height && r.out[0].motion[3] < 0.8f && r.out[0].burst[0] < 0.0f);
		r.Step(r.look.unwind_s);
		KT1_CHECK(r.out.empty() && r.s.pads.empty() && r.s.pops == 0 && r.s.cancels == 1);
	}
}

KT1_CASE("UFXP-QUIET", "an opponent who sees both ends hears the pad's charge, nothing of the destination's, and the POP of both") {
	for (const bool fullView : {false, true}) {
		PadRig r;
		r.v.allyTeam = 0;
		r.v.fullView = fullView;
		r.Charge(0.0f, 0.9f, 4.0f);
		KT1_CHECK_EQ(r.out.size(), size_t(2));         // the tear is there to be seen
		KT1_CHECK_EQ(r.sounds.size(), size_t(fullView ? 2 : 1));
		KT1_CHECK(r.sounds[0].end == 0 && r.sounds[0].level > 0.5f);
		r.Say(Fx::TeleportPadKind::Fire, 1.0f);
		r.Step(1.0f / 60.0f);
		KT1_CHECK(r.sounds.size() == 2 && r.sounds[0].pop && r.sounds[1].pop);
	}
}

KT1_CASE("UFXP-SHAPE", "a tear's shape is the same for all who see it, also for one who comes late; its two ends and other pads differ") {
	PadRig first, late;
	late.Charge(0.0f, 0.5f, 1.0f);                     // this viewer saw another charge before
	late.Say(Fx::TeleportPadKind::Cancel, 0.5f);
	late.Step(5.0f);
	first.Charge(0.0f, 0.5f, 1.0f);
	late.Charge(0.4f, 0.5f, 0.3f);
	KT1_CHECK(first.out.size() == 2 && late.out.size() == 2);
	KT1_CHECK(first.out[0].burst[2] == late.out[0].burst[2] && first.out[1].burst[2] == late.out[1].burst[2]);
	KT1_CHECK(std::fabs(first.out[0].burst[2] - first.out[1].burst[2]) > 0.05f);
	std::vector<float> seen;
	for (int32_t unit = 100; unit < 120; unit++) {
		PadRig r;
		r.Say(Fx::TeleportPadKind::Charge, 0.5f, unit);
		r.Step(0.2f);
		const float seed = r.out[1].burst[2];
		KT1_CHECK(seed >= 0.0f && seed < 1.0f);
		for (const float other : seen) KT1_CHECK(seed != other);
		seen.push_back(seed);
	}
}

KT1_CASE("UFXP-LEVELS", "the switch and the option turn it off, the guard only thins it; far off half, beyond that nothing, nearest first") {
	KT1::FxDraw::SwitchState on, off = on, guarded = on;
	off.on = false;
	guarded.limiting = true;
	KT1_CHECK(PadDetail(on, 2.0f) == 1.0f && PadDetail(off, 2.0f) == 0.0f && PadDetail(on, 0.0f) == 0.0f);
	KT1_CHECK(PadDetail(guarded, 2.0f) > 0.0f && PadDetail(guarded, 2.0f) < PadDetail(on, 1.0f));
	PadRig r;
	r.v.eye = {100, 2000, 0};
	r.Charge(0.0f, 0.5f, 2.0f);
	KT1_CHECK(r.out.size() == 2 && r.out[0].burst[3] == 0.5f);
	r.look.max_ends = 1;
	r.Charge(0.5f, 0.6f, 1.0f);
	KT1_CHECK(r.out.size() == 1 && r.out[0].place[0] == 100.0f);
	r.v.eye = {100, 9000, 0};
	r.Step(0.1f);
	KT1_CHECK(r.out.empty() && r.sounds.size() == 2);
}

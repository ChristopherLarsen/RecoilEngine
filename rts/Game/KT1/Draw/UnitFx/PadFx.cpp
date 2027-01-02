/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: the teleport pad's rift (PadFx.h). Every number is DESIGN.

#include "Game/KT1/Draw/UnitFx/PadFx.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace KT1::UnitFx {
namespace {

using Core::Fx::TeleportPadKind;
using Core::Fx::Vec3;

constexpr float FOLLOW = 8.0f;             // how fast the picture follows the charge, a second
constexpr float FADE_IN_S = 0.35f;         // an end that comes into sight; out of sight it is gone at once
constexpr float LONGEST_STEP_S = 0.25f;
constexpr float MOVED = 1.0f;              // elmos: another destination is another charge
constexpr float SNAP_SPIN = 1.2f, BURST_SPIN = 0.35f;
constexpr float REFERENCE_RADIUS = 11.6f;

struct Key { float at; PadStage stage; };
constexpr Key KEYS[] = {                   // the height is a share of PadLook::height, the spin radians a second
	{0.00f, {0.06f, 0.9f, 0.00f, 0.00f, 0.0f}},
	{0.05f, {0.10f, 1.5f, 0.20f, 0.00f, 0.0f}},
	{0.30f, {0.24f, 2.8f, 0.48f, 0.10f, 0.0f}},
	{0.50f, {0.48f, 4.2f, 0.62f, 0.34f, 0.1f}},
	{0.70f, {0.74f, 6.2f, 0.80f, 0.66f, 0.4f}},
	{0.95f, {1.00f, 9.5f, 1.00f, 1.00f, 1.0f}},
};

// the ground may rise or sink under a charge: that is no other place
bool Moved(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.z - b.z) > MOVED; }
float Distance(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

const float* ColourOf(const PadLook& look, Core::Fx::Faction f) {
	switch (f) {
		case Core::Fx::Faction::Arachnid: return look.arachnid;
		case Core::Fx::Faction::Grey: return look.grey;
		case Core::Fx::Faction::Hadean: return look.hadean;
		default: return look.human;
	}
}

bool Live(const Pad& p) { return p.fired < 0.0f; }

// every tear has a shape of its own, by its pad and its place: the same for all who see it, whenever they come
float SeedOf(const Core::Fx::TeleportPad& m) {
	const auto whole = [](float v) { return static_cast<uint32_t>(static_cast<int32_t>(std::lround(v))); };
	uint32_t h = static_cast<uint32_t>(m.unit) * 2654435761u;
	for (const uint32_t v : {whole(m.to.x), whole(m.to.z)}) h = (h ^ v) * 2246822519u ^ (h >> 15);
	return static_cast<float>((h ^ (h >> 13)) % 9973u) / 9973.0f;
}

Pad& Begin(PadFxState& s, const Core::Fx::TeleportPad& m, float now) {
	Pad p;
	p.unit = m.unit;
	p.allyTeam = m.allyTeam;
	p.faction = m.faction;
	p.at[0] = m.from;
	p.at[1] = m.to;
	p.radius = m.radius;
	p.charge = m.charge;
	p.told = now;
	p.shown = m.charge;                    // a viewer who comes late meets it as it stands: the fade brings it in
	p.seed = SeedOf(m);
	s.pads.push_back(p);
	return s.pads.back();
}

void End(PadFxState& s, Pad& p, float now) {
	if (p.ended >= 0.0f) return;
	p.ended = now;
	++s.cancels;
}

void Move(PadFxState& s, Pad& p, const PadLook& look, float now, float dt) {
	if (Live(p) && p.ended < 0.0f && now - p.told > look.silent_s) End(s, p, now);
	float spin = 1.0f;
	if (!Live(p)) {
		p.shown = 1.0f;
		spin = BURST_SPIN;
	} else if (p.ended >= 0.0f) {
		// it sinks back through its own stages, slower and lower, and closes
		p.shown *= std::exp(-dt * 3.0f / look.unwind_s);
		p.snap = std::max(p.snap - dt / look.snap_s, 0.0f);
	} else {
		const float ahead = std::clamp(p.charge + p.rate * (now - p.told), 0.0f, 1.0f);
		p.shown += (ahead - p.shown) * (1.0f - std::exp(-dt * FOLLOW));
		// the pull inwards comes before the shot, so the flash falls on the step the units go
		const float left = p.rate > 0.0f ? (1.0f - ahead) / p.rate : look.snap_s;
		const float want = std::clamp(1.0f - left / look.snap_s, 0.0f, 1.0f);
		p.snap = want > p.snap ? want : std::max(p.snap - dt / look.snap_s, want);
	}
	const PadStage stage = StageAt(p.shown);
	p.phase += stage.spin * spin * (1.0f + SNAP_SPIN * p.snap) * dt;
	p.rise += (0.25f + 0.11f * stage.spin) * dt;
}

} // namespace

PadStage StageAt(float charge) {
	const Key* next = std::find_if(std::begin(KEYS), std::end(KEYS), [charge](const Key& k) { return k.at > charge; });
	if (next == std::begin(KEYS)) return next->stage;
	const Key& a = *(next - 1);
	if (next == std::end(KEYS)) return a.stage;
	const float t = (charge - a.at) / (next->at - a.at);
	const auto mix = [t](float x, float y) { return x + (y - x) * t; };
	const PadStage& b = next->stage;
	return {mix(a.stage.height, b.height), mix(a.stage.spin, b.spin), mix(a.stage.energy, b.energy), mix(a.stage.sparks, b.sparks), mix(a.stage.pull, b.pull)};
}

float TearSize(const PadLook& look, float charge) { return look.tear_start + (1.0f - look.tear_start) * std::clamp(charge, 0.0f, 1.0f); }

bool LensOf(const PadInstance& end, PadLens& out) {
	constexpr float LIFE = 0.5f, SIZE = 1.75f;       // of the bubble: seconds, its width by the disc's
	constexpr float FAINT = 0.34f, LEAST = 0.04f;
	const float age = end.burst[0], tall = end.amount[1];
	if (age >= LIFE) return false;
	if (age >= 0.0f) {
		const float t = age / LIFE, left = 1.0f - t;
		const float r = end.place[3] * SIZE * (0.3f + 0.7f * (1.0f - left * left));   // it springs open
		out = {{end.place[0], end.place[1], end.place[2]}, r, r * 0.85f, 1.0f - t * t, 1.0f};
		return true;
	}
	const float amount = FAINT * end.amount[0] * end.amount[0] * end.motion[3];
	if (amount < LEAST) return false;
	out = {{end.place[0], end.place[1] + TEAR_LIFT * end.place[3] + 0.5f * tall, end.place[2]}, 0.52f * tall, 0.62f * tall, amount, 0.0f};
	return true;
}

float PadDetail(const KT1::FxDraw::SwitchState& abilities, float scale) {
	if (!abilities.effects || !abilities.on || scale <= 0.0f) return 0.0f;
	if (abilities.limiting && abilities.guard) return 0.35f;
	return scale >= 2.0f ? 1.0f : scale >= 1.0f ? 0.7f : 0.45f;
}

void OnTeleportPad(PadFxState& s, const PadLook& look, const Core::Fx::TeleportPad& word, float now) {
	Core::Fx::TeleportPad m = word;
	for (Vec3* at : {&m.from, &m.to}) at->y = std::max(at->y, 0.0f);   // over water it stands on the surface
	auto it = std::find_if(s.pads.begin(), s.pads.end(), [&m](const Pad& p) { return p.unit == m.unit && Live(p); });
	if (m.kind == TeleportPadKind::Cancel) {
		if (it != s.pads.end()) End(s, *it, now);
		return;
	}
	if (it != s.pads.end() && (Moved(it->at[0], m.from) || Moved(it->at[1], m.to))) {
		End(s, *it, now);
		it->unit = -1;
		it = s.pads.end();
	}
	Pad& p = it != s.pads.end() ? *it : Begin(s, m, now);
	p.at[0].y = m.from.y;
	p.at[1].y = m.to.y;
	if (m.kind == TeleportPadKind::Fire) {
		p.fired = now;
		p.ended = -1.0f;
		p.snap = 1.0f;
		p.unit = -1;                       // the pad may start again while this burst plays
		++s.pops;
		return;
	}
	if (now > p.told) {
		const float rate = std::max(m.charge - p.charge, 0.0f) / (now - p.told);
		p.rate = std::min(rate, 1.0f / look.snap_s);
	}
	p.ended = -1.0f;
	p.charge = m.charge;
	p.told = now;
}

void StepPads(PadFxState& s, const PadLook& look, const PadView& v, std::vector<PadInstance>& out, std::vector<PadSound>& sounds) {
	out.clear();
	sounds.clear();
	const float dt = s.last < 0.0f ? 0.0f : std::clamp(v.now - s.last, 0.0f, LONGEST_STEP_S);
	s.last = v.now;
	std::erase_if(s.pads, [&](const Pad& p) {
		return (!Live(p) && v.now - p.fired >= look.burst_s) || (p.ended >= 0.0f && v.now - p.ended >= look.unwind_s);
	});
	struct Order { float dist; size_t index; };
	std::vector<Order> order;
	for (Pad& p : s.pads) {
		Move(s, p, look, v.now, dt);
		const PadStage stage = StageAt(p.shown);
		const float unwound = p.ended >= 0.0f ? 1.0f - (v.now - p.ended) / look.unwind_s : 1.0f;
		const float full = look.height * p.radius / REFERENCE_RADIUS, size = TearSize(look, p.shown) * unwound;
		const float* colour = ColourOf(look, p.faction);
		for (int i = 0; i < PAD_ENDS; i++) {
			if (v.seen != nullptr && !v.seen(v.ctx, p.at[i])) {
				p.fade[i] = 0.0f;
				continue;
			}
			// units that arrive bring the sight with them: the burst shows whole at once
			p.fade[i] = Live(p) ? std::min(p.fade[i] + dt / FADE_IN_S, 1.0f) : 1.0f;
			if (v.detail <= 0.0f) continue;
			const float age = Live(p) ? -1.0f : v.now - p.fired;
			const bool hears = i == 0 || !Live(p) || v.fullView || v.allyTeam == p.allyTeam;
			if (hears) sounds.push_back({p.unit, i, p.at[i], Live(p) ? p.shown * unwound : 0.0f, !Live(p) && !p.popped[i]});
			p.popped[i] = !Live(p);   // once, when the end is first seen
			const float dist = Distance(v.eye, p.at[i]);
			if (dist > v.midDist || p.fade[i] <= 0.0f) continue;
			order.push_back({dist, out.size()});
			// at the pad the energy orbits the disc; at the destination the tear, so that all of it has the tear's size
			out.push_back({{p.at[i].x, p.at[i].y, p.at[i].z, i == 0 ? p.radius : p.radius * size},
				{p.phase, p.rise, full * (i == 0 ? stage.height : size), p.fade[i] * unwound},
				{stage.energy, full * TEAR_SHARE * size, stage.sparks, stage.pull},
				{age, p.snap, std::fmod(p.seed + 0.37f * static_cast<float>(i), 1.0f), v.detail * (dist > v.nearDist ? 0.5f : 1.0f)},
				{colour[0], colour[1], colour[2], 0.55f + 0.45f * p.shown}});
		}
	}
	if (static_cast<int>(out.size()) <= look.max_ends) return;
	std::sort(order.begin(), order.end(), [](const Order& a, const Order& b) { return a.dist < b.dist; });
	std::vector<PadInstance> nearest;
	for (int i = 0; i < look.max_ends; i++) nearest.push_back(out[order[i].index]);
	out.swap(nearest);
}

} // namespace KT1::UnitFx

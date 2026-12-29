/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild Core tests: the beams, the welding arcs and their sparks, the stream's hand-over and the construction bands
// (LUA-FREE D15).

#include <algorithm>
#include <vector>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

Fx::BuildSample Work(Fx::BuildWork kind, int32_t target = 50) {
	Fx::BuildSample w;
	w.kind = kind;
	w.target = target;
	w.source = {0, 0, 0};
	w.targetMid = {100, 0, 0};
	w.targetRadius = 20;
	w.targetHeight = 40;
	w.targetBuild = 0.5f;
	return w;
}

BuilderIn Builder(int32_t id, const Fx::BuildSample& w, float dist = 1.0f, Fx::Faction faction = Fx::Faction::Human) {
	return {id, &w, faction, dist, true};
}

struct Rig {
	BeamsConfig c;
	BeamsState s;
	BeamsMemory memory;
	std::vector<ReclaimPair> pairs;

	Rig() { InitBeamsState(s, c); }
	void Step(const std::vector<BuilderIn>& builders, float now, bool stream = false, bool limiting = false) {
		BeamsEnv env;
		env.limiting = limiting;
		env.stream = stream ? &pairs : nullptr;
		env.memory = &memory;
		StepBeams(s, c, builders, env, now);
	}
};

} // namespace

KT1_CASE("FXB-BOARDING-GLOW", "lift pairs take priority, one frame-local glow per admitted socket") {
	Rig rig;
	const Vec3 a{10, 20, 30}, b{12, 20, 30}, rider{10, 0, 30};
	const Vec3 sockets[] = {a, a, b};
	for (int cap = 6; cap <= 9; ++cap) {
		rig.Step({}, 1.0f);
		rig.s.beams.max = cap;
		KT1_CHECK(!AddLift(rig.s, a, Vec3{10, 19.5f, 30}));
		for (const Vec3& at : sockets) KT1_CHECK(AddLift(rig.s, at, rider));
		AddLiftGlows(rig.s, sockets);
		const auto& items = rig.s.beams.items;
		KT1_CHECK_EQ(items.size(), static_cast<size_t>(std::min(cap, 8)));
		for (size_t i = 0; i < items.size(); ++i) {
			const auto& item = items[i];
			if (i < 6) {
				KT1_CHECK(Near(item.params[2], 0) && Near3(item.endPhase, 10, 0, 30));
				continue;
			}
			const float x = i == 6 ? a.x : b.x;
			KT1_CHECK(Near3(item.startW, x, 20, 30) && Near3(item.endPhase, x, 20, 30));
			KT1_CHECK(Near(item.params[2], BeamShape::FORM_SPRITE) && Near(item.params[1], BeamShape::SPRITE_GLOW));
			KT1_CHECK(Near(item.startW[3], 4.0f) && Near(item.color[3], 0.48f));
		}
	}
	rig.Step({}, 1.0f);
	KT1_CHECK(rig.s.beams.items.empty());
}

KT1_CASE("FXB-BOARDING", "one pair per valid beam, no stale image on the next draw even paused") {
	Rig rig;
	const Vec3 socket{10, 20, 10}, rider{10, 0, 10};
	rig.Step({}, 1.0f);
	KT1_CHECK(!AddLift(rig.s, socket, socket));
	KT1_CHECK(AddLift(rig.s, socket, rider));
	KT1_CHECK_EQ(rig.s.beams.items.size(), 2u);
	rig.s.beams.max = 3;
	KT1_CHECK(!AddLift(rig.s, socket, rider));
	KT1_CHECK_EQ(rig.s.beams.items.size(), 2u);
	rig.Step({}, 1.0f);
	KT1_CHECK(rig.s.beams.items.empty());
}

KT1_CASE("FXB-WELD-CLOCK", "draw offset corrections cannot restart a weld on a continuing target") {
	for (const bool textured : {true, false}) {
		Rig rig;
		BeamForm& grey = rig.c.forms[static_cast<int>(Fx::Faction::Grey)];
		grey.textured = textured;
		grey.hold = 0.9f;
		Fx::BuildSample w = Work(Fx::BuildWork::Build, 25900);
		const auto step = [&](float frame, float offset) {
			const float tick = 1.0f / 30.0f;  // recorded 30 Hz offsets
			const float now = rig.s.AdvanceWeldTime((frame + offset) * tick, (frame + 1.0f) * tick);
			rig.Step({Builder(6983, w, 1.0f, Fx::Faction::Grey)}, now);
		};
		if (textured) step(569, 0.035069428f);
		step(595, 1.086758494f);
		KT1_CHECK_EQ(rig.s.stats.welds, 1u);
		step(596, 0.035485867f);
		const unsigned expected = textured ? 2u : 1u;
		KT1_CHECK_EQ(rig.s.stats.welds, expected);
		KT1_CHECK_EQ(rig.s.zaps.size(), 1u);
		if (rig.s.zaps.empty()) continue;
		const float born = rig.s.zaps.front().born;
		step(596, 0.0f);
		KT1_CHECK_EQ(rig.s.stats.welds, expected);
		KT1_CHECK(!rig.s.zaps.empty() && rig.s.zaps.front().born == born);
		w.target++;
		step(596, 0.0f);
		KT1_CHECK_EQ(rig.s.stats.welds, expected + 1u);
		InitBeamsState(rig.s, rig.c);
		rig.memory = {};
		step(24, 0.0f);
		KT1_CHECK(!rig.s.zaps.empty() && Near(rig.s.zaps.front().born, 0.8f));
	}
}

KT1_CASE("FXB-WELD", "building a unit welds it: a halo and a core to one point on its built part, five sparks") {
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Build);
	w.points = 2;
	w.targetPieces[0] = {95, 5, 0};
	w.targetPieces[1] = {105, 100, 0};          // above the built half
	rig.Step({Builder(3, w)}, 10.0f);
	KT1_CHECK_EQ(rig.s.stats.beams, 1u);
	KT1_CHECK_EQ(rig.s.stats.welds, 1u);
	KT1_CHECK_EQ(rig.s.stats.sparks, 5u);
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(2 + 5));
	const auto& halo = rig.s.beams.items[0];
	const auto& core = rig.s.beams.items[1];
	KT1_CHECK(Near(halo.startW[3], 3.2f) && Near(core.startW[3], 0.7f));
	KT1_CHECK(Near(halo.color[3], 0.28f) && Near(core.color[3], 1.0f));
	// within the stray of the one built piece (0.35 of the radius), never above the built part (20) plus 2
	KT1_CHECK(std::fabs(core.endPhase[0] - 95) <= 7.0f && std::fabs(core.endPhase[2]) <= 7.0f);
	KT1_CHECK(core.endPhase[1] <= 22.0f && std::fabs(core.endPhase[1] - 5) <= 3.5f);
}

KT1_CASE("FXB-TEXTURED", "a textured form draws a beam, a glow at both ends and its sparks, and no weld") {
	Rig rig;
	BeamForm& human = rig.c.forms[0];
	human.textured = true;
	human.sparks = 3;
	const Fx::BuildSample w = Work(Fx::BuildWork::Build);
	rig.Step({Builder(3, w)}, 10.0f);
	KT1_CHECK_EQ(rig.s.stats.beams, 1u);
	KT1_CHECK_EQ(rig.s.stats.sparks, 3u);
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(1 + 2 + 3));
	KT1_CHECK(Near(rig.s.beams.items[0].params[2], 5.0f) && Near(rig.s.beams.items[0].startW[3], human.beam_width));
	// the hit point holds, then moves on from where it was
	const float x = rig.s.beams.items[0].endPhase[0];
	rig.Step({Builder(3, w)}, 10.0f + human.hold);
	KT1_CHECK(Near(rig.s.beams.items[0].endPhase[0], x));
	KT1_CHECK_EQ(rig.s.stats.welds, 2u);
}

KT1_CASE("FXB-LAND-DECK", "one Human wrist sweeps the low deck, leaving the raw zap and ordinary beam alone") {
	Rig trial, control;
	for (Rig* rig : {&trial, &control}) {
		rig->c.forms[0].textured = true;
		rig->c.forms[0].hold = 0.8f;
	}
	auto work = Work(Fx::BuildWork::Build);
	work.source = {137, 3, 0};
	work.targetHeight = 24.8f;
	work.targetRadius = 24.287f;
	work.targetBuild = 0.81f;
	auto builder = Builder(1, work);
	builder.landDeck = {{115.0f, 0.34f, 0}, {0, 0, 1}, 1.0f};
	float first = 0.0f;
	for (const float now : {0.0f, 0.8f, 1.2f, 1.6f}) {
		trial.Step({builder}, now);
		control.Step({Builder(1, work)}, now);
		KT1_CHECK_EQ(trial.s.beams.items.size(), control.s.beams.items.size());
		KT1_CHECK_EQ(trial.s.stats.welds, control.s.stats.welds);
		KT1_CHECK(!trial.s.beams.items.empty() && !trial.s.zaps.empty() && !control.s.zaps.empty());
		if (trial.s.beams.items.empty() || control.s.beams.items.empty() || trial.s.zaps.empty() || control.s.zaps.empty()) return;
		const auto& shot = trial.s.beams.items.front();
		KT1_CHECK(Near3(shot.startW, 137, 3, 0));
		KT1_CHECK(Near(shot.endPhase[0], 115.0f) && Near(shot.endPhase[1], 0.34f));
		KT1_CHECK(Near(control.s.beams.items.front().endPhase[1], 0.81f * 24.8f));
		KT1_CHECK(trial.s.zaps.front().to == control.s.zaps.front().to);
		if (now == 0.0f) first = shot.endPhase[2];
		if (now == 1.2f) KT1_CHECK(Near(shot.endPhase[2], 0));
		if (now == 1.6f) KT1_CHECK(Near(std::fabs(first), 4) && Near(shot.endPhase[2], -first));
	}
	trial.Step({}, 1.7f);
	KT1_CHECK(trial.s.beams.items.empty());
}

KT1_CASE("FXB-SEAM", "Human welds traverse the visible construction seam and change targets without a fly-through") {
	Rig rig;
	BeamForm& form = rig.c.forms[0];
	form.textured = true;
	form.hold = 0.5f;
	Fx::BuildSample w = Work(Fx::BuildWork::Build);
	w.source = {0, 12, 0};
	rig.Step({Builder(1, w)}, 0.0f);
	const auto a = rig.s.beams.items.front();
	KT1_CHECK(Near3(a.startW, 0, 12, 0));
	KT1_CHECK(a.endPhase[0] < w.targetMid.x && Near(a.endPhase[1], 20));
	rig.Step({Builder(1, w)}, 0.5f);
	rig.Step({Builder(1, w)}, 0.75f);
	KT1_CHECK(Near(rig.s.beams.items.front().endPhase[2], 0));
	rig.Step({Builder(1, w)}, 1.0f);
	KT1_CHECK(a.endPhase[2] * rig.s.beams.items.front().endPhase[2] < 0);
	w.target++;
	w.targetMid.x = 200;
	rig.Step({Builder(1, w)}, 1.1f);
	KT1_CHECK(rig.s.beams.items.front().endPhase[0] > 180);
}

KT1_CASE("FXB-REPAIR-CONTACT", "a completed curBuild uses the sampled repair point even when reported as Build") {
	for (const auto kind : {Fx::BuildWork::Build, Fx::BuildWork::Repair}) {
		Rig rig;
		rig.c.forms[0].textured = true;
		rig.c.weld.jitter = 0.0f;
		Fx::BuildSample w = Work(kind);
		w.targetBuild = 1.0f;
		w.points = 1;
		w.targetPieces[0] = {93, 7, 2};
		rig.Step({Builder(1, w)}, 0.0f);
		KT1_CHECK(!rig.s.beams.items.empty());
		if (!rig.s.beams.items.empty()) KT1_CHECK(Near3(rig.s.beams.items.front().endPhase, 93, 7, 2));
	}
}

KT1_CASE("FXB-GREY-RIM", "keep both fixed rear welds on a tilted crane deck before and after the tool rises") {
	// L25126. Relative to the deck origin, its centred hit midpoint is 2.8 along local up.
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Build, 25900);
	w.targetMid = {-0.06427f, 2.79874f, 0.05391f};
	w.targetHeight = 22.06f;
	w.targetRadius = 26.388647f;
	w.points = 7;
	w.targetPieces[0] = {3.12585f, 6.46299f, -17.05579f};
	w.targetPieces[1] = {-8.29407f, 20.25209f, -12.83582f};
	w.targetPieces[2] = {-16.74561f, 15.52328f, -6.99243f};
	w.targetPieces[3] = {-16.35266f, 15.24809f, -6.05396f};
	w.targetPieces[4] = {-0.22534f, 9.79344f, 2.34888f};
	w.targetPieces[5] = {-1.19910f, 10.52038f, -12.04077f};
	w.targetPieces[6] = {2.28418f, 11.34267f, -16.89038f};
	const CranePart parts[] = {{"base", "", true}, {"arm_yaw", "base", true}, {"arm", "arm_yaw", true},
		{"nano", "arm", false}, {"build", "base", false}, {"lamp1", "base", true}, {"upg1", "base", true}};
	auto slots = BindCrane(parts);
	slots.rearRadius = 20.0f;
	const Vec3 origin{};
	const auto pick = [&](uint32_t ms, const Vec3* axis) {
		rig.s.random.SeedFrom(6983, 25900, ms);
		return WeldPoint(rig.c, w, rig.s.random, false, axis, nullptr, slots);
	};
	w.targetBuild = 0.0f;
	const auto first = pick(18967, nullptr);
	KT1_CHECK(At(pick(18967, &origin), first.x, first.y, first.z));
	w.targetBuild = 0.22266668f;
	KT1_CHECK(pick(19867, nullptr).z < -23.0f);
	KT1_CHECK(At(pick(19867, &origin), 3.12585f, 6.46299f, -17.05579f));
	w.targetBuild = 0.81583333f;
	const auto old = pick(20800, nullptr);
	KT1_CHECK(old.x > 9.0f && old.z < -19.0f);
	KT1_CHECK(At(pick(20800, &origin), 2.28418f, 11.34267f, -16.89038f));
	slots.upgrade = -1;
	KT1_CHECK(At(pick(20800, &origin), old.x, old.y, old.z));
}

KT1_CASE("FXB-GREY-CRANE", "a sampled crane weld slides between posed tool points, never from the last deck point") {
	// L25069 f649 layout translated to the origin. Synthetic draw times force
	// non-tool, tool and non-tool in turn. No assumption about the film's RNG.
	Rig rig, plain;
	const auto grey = Fx::Faction::Grey;
	for (Rig* r : {&rig, &plain}) {
		auto& form = r->c.forms[static_cast<int>(grey)];
		form.textured = true;
		form.hold = 0.9f;
		form.sparks = 1;
		form.spark_every = 0.18f;
	}
	Fx::BuildSample w = Work(Fx::BuildWork::Build, 25900);
	w.targetMid = {0, 2.8f, 0};
	w.targetBuild = 0.973f;
	w.targetHeight = 22.06f;
	w.targetRadius = 26.38865f;
	w.points = 7;
	w.targetPieces[0] = {3.26956f, 6.06f, -17.17651f};
	w.targetPieces[1] = {-7.83f, 20.18625f, -13.22535f};
	w.targetPieces[2] = {-16.38667f, 15.76601f, -7.29368f};
	w.targetPieces[3] = {-16, 15.5f, -6.35f};
	w.targetPieces[4] = {0, 9.83944f, 2.15988f};
	w.targetPieces[5] = {-0.96f, 10.31138f, -12.24142f};
	w.targetPieces[6] = {2.54023f, 10.96f, -17.10529f};
	Fx::UnitDefFx def;
	def.faction = grey;
	def.flags = Fx::UnitDefFlag::Immobile | Fx::UnitDefFlag::Builder;
	Fx::UnitFxSample unit;
	CranePart parts[] = {{"base", "", true}, {"arm_yaw", "base", true}, {"arm", "arm_yaw", true},
		{"nano", "arm", false}, {"build", "base", false}, {"lamp1", "base", true}, {"upg1", "base", true}};
	auto b = Builder(6983, w, 1.0f, grey);
	const auto step = [&](float now) {
		b.crane = GreyCraneCandidate(w, def, unit) ? BindCrane(parts) : CraneSlots{};
		rig.Step({b}, now);
		plain.Step({Builder(6983, w, 1.0f, grey)}, now);
		KT1_CHECK_EQ(rig.s.stats.welds, plain.s.stats.welds);
		KT1_CHECK_EQ(rig.s.stats.sparks, plain.s.stats.sparks);
		auto rng = rig.s.random;
		auto control = plain.s.random;
		KT1_CHECK_EQ(rng.Unit(), control.Unit());
	};
	step(7.0f);
	KT1_CHECK(b.crane.Matches(w.points));
	float lo = 1, hi = 0;
	for (float t : {8.0f, 8.225f, 8.45f, 8.675f, 8.875f}) {
		step(t);
		KT1_CHECK(!rig.s.beams.items.empty());
		if (rig.s.beams.items.empty()) return;
		const auto& end = rig.s.beams.items.front().endPhase;
		KT1_CHECK(!rig.s.sparks.empty());
		if (!rig.s.sparks.empty()) KT1_CHECK(At(rig.s.sparks.back().pos, end[0], end[1], end[2]));
		const Vec3 a = w.targetPieces[2], n = w.targetPieces[3];
		const float f = (end[2] - a.z) / (n.z - a.z);
		KT1_CHECK(f >= 0 && f <= 1);
		KT1_CHECK(Near3(end, a.x + f * (n.x - a.x), a.y + f * (n.y - a.y), a.z + f * (n.z - a.z)));
		lo = std::min(lo, f);
		hi = std::max(hi, f);
	}
	KT1_CHECK(hi - lo > 0.4f);
	KT1_CHECK(plain.s.beams.items.front().endPhase[0] < -20.0f);
	step(9.0f);
	const Vec3 next = rig.s.zaps.front().to;
	KT1_CHECK(Near3(rig.s.beams.items.front().endPhase, next.x, next.y, next.z));
	unit.vel.z = 1.0f;
	step(9.4f);
	KT1_CHECK(!b.crane.Matches(w.points));
	const auto& raw = plain.s.beams.items.front().endPhase;
	KT1_CHECK(Near3(rig.s.beams.items.front().endPhase, raw[0], raw[1], raw[2]));
	unit.vel = {};
	step(13.0f);   // arm followed by arm, with the intervening deck pick omitted
	const float lastTip = rig.s.zaps.front().tipTo;
	KT1_CHECK(lastTip >= 0.0f);
	step(15.0f);
	KT1_CHECK(Near(rig.s.zaps.front().tipFrom, lastTip));
	KT1_CHECK(rig.s.zaps.front().tipTo >= 0.0f);
	++w.target;
	step(15.1f);
	KT1_CHECK(rig.s.zaps.front().tipFrom < 0.0f);
	w.kind = Fx::BuildWork::Repair;
	KT1_CHECK(!GreyCraneCandidate(w, def, unit));
	w.kind = Fx::BuildWork::Build;
	w.targetBuild = 1.0f;
	KT1_CHECK(!GreyCraneCandidate(w, def, unit));
	w.targetBuild = 0.973f;
	def.faction = Fx::Faction::Human;
	KT1_CHECK(!GreyCraneCandidate(w, def, unit));
	def.faction = grey;
	KT1_CHECK(!BindCrane(parts).Matches(w.points - 1));   // skipped emitter
	std::rotate(parts + 1, parts + 4, parts + 5);   // move build before the crane subtree
	const auto moved = BindCrane(parts);
	KT1_CHECK(moved.Matches(w.points) && moved.arm == 3 && moved.nano == 4);
	parts[4].parent = "base";
	KT1_CHECK(!BindCrane(parts).Matches(w.points));
	parts[4].parent = "arm";
	parts[6] = parts[4];
	KT1_CHECK(!BindCrane(parts).Matches(w.points));
}

KT1_CASE("FXB-ARACHNID-CORNER", "a jumping weld stays on a rising generator when its sampled piece starts at a corner") {
	Rig rig;
	auto& form = rig.c.forms[static_cast<int>(Fx::Faction::Arachnid)];
	form.textured = true;
	form.start_s = 0.0f;
	form.slide = false;
	Fx::BuildSample w = Work(Fx::BuildWork::Build);
	w.targetRadius = 5.91f;
	w.targetHeight = 4.01f;
	w.targetBuild = 0.2f;
	w.points = 2;
	w.targetPieces[1] = {100, 3.73f, 0};  // spin1 is above the built part
	float low = 4.0f, high = 0.0f;
	for (int i = 0; i < 64; ++i) {
		const float sx = (i & 1) ? -1.0f : 1.0f, sz = (i & 2) ? -1.0f : 1.0f;
		w.targetPieces[0] = {100 + sx * 3.96f, 0.12f, sz * 3.96f};
		++w.target;
		rig.Step({Builder(6983, w, 1.0f, Fx::Faction::Arachnid)}, static_cast<float>(i));
		KT1_CHECK(!rig.s.beams.items.empty());
		if (rig.s.beams.items.empty()) return;
		const auto& end = rig.s.beams.items.front().endPhase;
		const float dx = sx * (end[0] - 100), dz = sz * end[2];
		KT1_CHECK(dx > 0 && dx < 4 && dz > 0 && dz < 4);
		low = std::min(low, dx);
		high = std::max(high, dx);
	}
	KT1_CHECK(high - low > 1.0f);  // the contact still moves
}

KT1_CASE("FXB-ARACHNID-AXES", "central coordinates and the random sequence retain their original scatter") {
	const BeamsConfig c;
	Fx::BuildSample w = Work(Fx::BuildWork::Build);
	w.points = 1;
	w.targetPieces[0] = {80, 10, 0};
	KT1::FxDraw::Random plain, inset;
	bool reflected = false;
	for (int i = 0; i < 32; ++i) {
		const auto a = WeldPoint(c, w, plain);
		const auto b = WeldPoint(c, w, inset, true);
		KT1_CHECK(Near(b.x, 80 + std::abs(a.x - 80)) && Near(b.y, a.y) && Near(b.z, a.z));
		reflected |= a.x < 80;
	}
	KT1_CHECK(reflected);
	KT1_CHECK(Near(plain.Unit(), inset.Unit()));
}

KT1_CASE("FXB-ATTACHED-SWITCH", "a posed tip follows its worker through two target changes, sight rejection and cancellation") {
	for (int i = 0; i < static_cast<int>(Fx::Faction::Count); ++i) {
		Rig rig;
		const auto faction = static_cast<Fx::Faction>(i);
		auto& form = rig.c.forms[i];
		form.textured = true;
		form.sparks = 1;
		form.spark_every = 0.15f;
		rig.c.weld.jitter = 0.0f;
		Fx::BuildSample w = Work(Fx::BuildWork::Repair);
		w.targetBuild = 1.0f;
		w.points = 1;
		w.targetPieces[0] = {93, 7, 2};
		w.source = {3, 9, 1};
		BuilderIn b = Builder(1, w, 1.0f, faction);
		rig.Step({b}, 0.0f);
		const float wait = form.start_s;
		if (wait > 0.0f) {
			KT1_CHECK(rig.s.beams.items.empty());
			rig.Step({b}, wait + 0.01f);
		}
		KT1_CHECK_EQ(rig.s.stats.textured[i], 1u);
		KT1_CHECK_EQ(rig.s.stats.showers[i], 1u);
		if (rig.s.beams.items.empty()) { KT1_CHECK(false); continue; }
		KT1_CHECK(Near3(rig.s.beams.items.front().startW, 3, 9, 1));
		KT1_CHECK(Near3(rig.s.beams.items.front().endPhase, 93, 7, 2));
		w.source = {5, 8, 2};
		float now = wait + 0.04f;
		rig.Step({b}, now);
		KT1_CHECK_EQ(rig.s.stats.textured[i], 2u);
		KT1_CHECK_EQ(rig.s.stats.showers[i], 1u);
		if (rig.s.beams.items.empty()) { KT1_CHECK(false); continue; }
		KT1_CHECK(Near3(rig.s.beams.items.front().startW, 5, 8, 2));
		KT1_CHECK(Near3(rig.s.beams.items.front().endPhase, 93, 7, 2));
		for (int visit : {1, 0}) {
			w.target = 50 + visit;
			w.targetMid.x = 100.0f + 80.0f * visit;
			w.targetPieces[0].x = w.targetMid.x - 7.0f;
			const auto before = rig.s.stats.textured[i];
			const auto showers = rig.s.stats.showers[i];
			now += 0.03f;
			rig.Step({b}, now);
			if (wait > 0.0f) {
				KT1_CHECK_EQ(rig.s.stats.textured[i], before);
				KT1_CHECK_EQ(rig.s.stats.showers[i], showers);
				KT1_CHECK_EQ(rig.s.beams.items.size(), rig.s.sparks.size());
				now += wait + 0.01f;
				rig.Step({b}, now);
			}
			KT1_CHECK_EQ(rig.s.stats.textured[i], before + 1u);
			KT1_CHECK_EQ(rig.s.stats.showers[i], showers + 1u);
			if (rig.s.beams.items.empty()) { KT1_CHECK(false); continue; }
			const auto& beam = rig.s.beams.items.front();
			KT1_CHECK(Near3(beam.startW, 5, 8, 2));
			KT1_CHECK(Near3(beam.endPhase, w.targetMid.x - 7.0f, 7, 2));
		}
		const auto beams = rig.s.stats.textured[i];
		const auto showers = rig.s.stats.showers[i];
		b.visible = false;
		rig.Step({b}, now + 0.02f);
		KT1_CHECK(!rig.s.sparks.empty());
		KT1_CHECK_EQ(rig.s.beams.items.size(), rig.s.sparks.size());
		KT1_CHECK_EQ(rig.s.stats.textured[i], beams);
		KT1_CHECK_EQ(rig.s.stats.showers[i], showers);
		b.visible = true;
		rig.Step({b}, now + 0.04f);
		KT1_CHECK_EQ(rig.s.stats.textured[i], beams + 1u);
		KT1_CHECK_EQ(rig.s.stats.showers[i], showers);
		rig.Step({}, now + 0.06f);
		KT1_CHECK(rig.s.starts.empty() && !rig.s.sparks.empty());
		KT1_CHECK_EQ(rig.s.beams.items.size(), rig.s.sparks.size());
		// An omitted input is the frame adapter's actual LOS gate. Delay the first return again.
		now += 0.08f;
		rig.Step({b}, now);
		if (wait > 0.0f) {
			KT1_CHECK_EQ(rig.s.stats.textured[i], beams + 1u);
			KT1_CHECK_EQ(rig.s.beams.items.size(), rig.s.sparks.size());
			now += wait + 0.01f;
			rig.Step({b}, now);
		}
		KT1_CHECK_EQ(rig.s.stats.textured[i], beams + 2u);
		const auto resumed = rig.s.stats.showers[i];
		rig.Step({}, now + 0.01f);
		KT1_CHECK(rig.s.starts.empty());
		KT1_CHECK_EQ(rig.s.beams.items.size(), rig.s.sparks.size());
		rig.Step({}, now + rig.c.weld.spark_life + 0.1f);
		KT1_CHECK(rig.s.beams.items.empty() && rig.s.sparks.empty());
		KT1_CHECK_EQ(rig.s.stats.textured[i], beams + 2u);
		KT1_CHECK_EQ(rig.s.stats.showers[i], resumed);
	}
}

KT1_CASE("FXB-HEAT", "all textured forms register separately and the spark thins and cools after work stops") {
	for (int i = 0; i < static_cast<int>(Fx::Faction::Count); ++i) {
		Rig rig;
		BeamForm& form = rig.c.forms[i];
		form.textured = true;
		form.sparks = 1;
		form.rgb[0] = 0.2f;
		const Fx::BuildSample w = Work(Fx::BuildWork::Build);
		const BuilderIn b = Builder(1, w, 1.0f, static_cast<Fx::Faction>(i));
		rig.Step({b}, 0.0f);
		if (form.start_s > 0.0f) rig.Step({b}, form.start_s);
		KT1_CHECK_EQ(rig.s.stats.textured[i], 1u);
		KT1_CHECK_EQ(rig.s.stats.showers[i], 1u);
		const auto& beam = rig.s.beams.items.front();
		KT1_CHECK(Near(beam.params[1], static_cast<float>(i)));
		KT1_CHECK(rig.s.beams.items[1].color[3] < beam.color[3]);
		const auto spark = rig.s.beams.items.back();
		rig.Step({}, form.start_s + rig.c.weld.spark_life * 0.75f);
		KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(1));
		const auto& tail = rig.s.beams.items.front();
		KT1_CHECK(tail.startW[3] < spark.startW[3] && tail.color[3] < spark.color[3] && tail.color[0] < spark.color[0]);
		rig.Step({}, form.start_s + 1.0f);
		KT1_CHECK(rig.s.beams.items.empty());
	}
}

KT1_CASE("FXB-NANO-BONES", "a builder with three nano pieces welds and streams from each of them") {
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Repair);
	w.moreSources = 2;
	w.more[0] = {0, 10, 0};
	w.more[1] = {0, 20, 0};
	rig.Step({Builder(3, w)}, 10.0f);
	KT1_CHECK_EQ(rig.s.stats.beams, 3u);
	KT1_CHECK_EQ(rig.s.stats.welds, 1u);
	Rig stream;
	const Fx::BuildSample r = [&] { Fx::BuildSample x = Work(Fx::BuildWork::Reclaim); x.moreSources = 1; x.more[0] = {0, 5, 0}; return x; }();
	stream.Step({Builder(4, r)}, 10.0f, true);
	KT1_CHECK_EQ(stream.pairs.size(), size_t(2));
}

KT1_CASE("FXB-NANO-SIX", "a factory with six build bones draws six beams, also at the builder cap") {
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Repair);
	w.moreSources = 5;
	for (int i = 0; i < 5; ++i) w.more[i] = {0, 10.0f * (i + 1), 0};
	rig.Step({Builder(3, w)}, 10.0f);
	KT1_CHECK_EQ(rig.s.stats.beams, 6u);
	KT1_CHECK_EQ(rig.s.stats.welds, 1u);
	std::vector<BuilderIn> full;
	for (int i = 0; i < rig.c.max_beams; ++i) full.push_back(Builder(100 + i, w));
	Rig crowd;
	crowd.Step(full, 10.0f);
	KT1_CHECK_EQ(crowd.s.stats.beams, static_cast<uint32_t>(6 * crowd.c.max_beams));
}

KT1_CASE("FXB-WELD-LIFE", "a zap holds a tenth of a second on its target, fading; a new target gets a new one at once") {
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Repair);
	rig.Step({Builder(3, w)}, 10.0f);
	const float x = rig.s.beams.items[1].endPhase[0];
	rig.Step({Builder(3, w)}, 10.05f);
	KT1_CHECK_EQ(rig.s.stats.welds, 1u);
	KT1_CHECK(Near(rig.s.beams.items[1].endPhase[0], x));
	KT1_CHECK(Near(rig.s.beams.items[0].color[3], 0.28f * 0.8f, 0.002f));
	w.target = 51;
	rig.Step({Builder(3, w)}, 10.07f);
	KT1_CHECK_EQ(rig.s.stats.welds, 2u);
	rig.Step({Builder(3, w)}, 10.18f);
	KT1_CHECK_EQ(rig.s.stats.welds, 3u);
	rig.Step({}, 11.0f);
	KT1_CHECK_EQ(rig.s.zaps.size() + rig.s.sparks.size() + rig.s.beams.items.size(), size_t(0));
	KT1_CHECK_EQ(rig.memory.targets.size(), size_t(0));
}

KT1_CASE("FXB-BEAM-KINDS", "reclaim is an amber beam flowing back with orbs, capture violet, a build on a feature green") {
	Rig rig;
	const Fx::BuildSample reclaim = Work(Fx::BuildWork::Reclaim);
	const Fx::BuildSample capture = Work(Fx::BuildWork::Capture);
	Fx::BuildSample feature = Work(Fx::BuildWork::Build);
	feature.targetIsFeature = 1;
	rig.Step({Builder(20, reclaim, 1), Builder(21, capture, 2, Fx::Faction::Arachnid), Builder(22, feature, 3)}, 1.0f);
	KT1_CHECK_EQ(rig.s.stats.beams, 3u);
	KT1_CHECK_EQ(rig.s.stats.welds, 0u);
	KT1_CHECK_EQ(rig.s.stats.orbs, 1u);
	KT1_CHECK_EQ(rig.memory.reclaim, 1u);
	const auto& a = rig.s.beams.items[0];
	KT1_CHECK(Near3(a.color, 1.0f, 0.72f, 0.30f) && Near(a.color[3], 0.95f));
	KT1_CHECK(Near(a.startW[3], 2.6f * 1.7f) && Near(a.endPhase[0], 100 - 11) && Near(a.endPhase[3], 3.0f / 17.0f));
	KT1_CHECK(Near(a.params[0], -1.0f) && Near(a.params[1], 1.0f) && Near(a.params[2], 1.0f));
	const auto& b = rig.s.beams.items[1];
	KT1_CHECK(Near3(b.color, 0.85f, 0.55f, 1.0f) && Near(b.startW[3], 2.2f * 1.9f) && Near(b.params[2], 3.0f));
	KT1_CHECK(Near3(rig.s.beams.items[2].color, 0.45f, 1.0f, 0.70f));
	rig.Step({Builder(20, reclaim)}, 1.1f, false, true);
	KT1_CHECK_EQ(rig.s.stats.orbs, 1u);           // the guard drops the orbs
	KT1_CHECK(Near(rig.s.beams.items[0].params[1], 0.0f));
}

KT1_CASE("FXB-BEAM-STREAM", "with a stream version reclaim work goes to the stream, with whether the builder moves") {
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Reclaim);
	w.builderMoving = 1;
	rig.Step({Builder(8, w)}, 1.0f, true);
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(0));
	KT1_CHECK_EQ(rig.pairs.size(), size_t(1));
	KT1_CHECK(rig.pairs[0].builder == 8 && rig.pairs[0].moving);
	KT1_CHECK(At(rig.pairs[0].target, 100, 0, 0) && Near(rig.pairs[0].targetRadius, 20));
	KT1_CHECK_EQ(rig.memory.reclaim, 1u);
}

KT1_CASE("FXB-RECLAIM-SLOTS", "every reclaim source reaches the stream with its own slot per builder") {
	Rig rig;
	Fx::BuildSample w = Work(Fx::BuildWork::Reclaim);
	w.moreSources = 2;
	w.more[0] = {1, 2, 3};
	w.more[1] = {4, 5, 6};
	rig.Step({Builder(8, w), Builder(9, w, 2)}, 1.0f, true);
	KT1_CHECK_EQ(rig.pairs.size(), size_t(6));
	if (rig.pairs.size() != 6) return;
	for (size_t i : {size_t(0), size_t(3)}) {
		KT1_CHECK(rig.pairs[i].slot == 0 && At(rig.pairs[i].nozzle, 0, 0, 0));
		KT1_CHECK(rig.pairs[i + 1].slot == 1 && At(rig.pairs[i + 1].nozzle, 1, 2, 3));
		KT1_CHECK(rig.pairs[i + 2].slot == 2 && At(rig.pairs[i + 2].nozzle, 4, 5, 6));
	}
}

KT1_CASE("FXB-BEAM-CAP", "the nearest builders in view are drawn, at most max_beams") {
	Rig rig;
	rig.c.max_beams = 2;
	const Fx::BuildSample w = Work(Fx::BuildWork::Capture);
	BuilderIn hidden = Builder(4, w, 0.5f);
	hidden.visible = false;
	rig.Step({Builder(1, w, 30), Builder(2, w, 10), Builder(3, w, 20), hidden}, 1.0f);
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(2));
	KT1_CHECK(Near(rig.s.beams.items[0].endPhase[3], 2.0f / 17.0f) && Near(rig.s.beams.items[1].endPhase[3], 3.0f / 17.0f));
}

KT1_CASE("FXB-SPARKS", "sparks fall, live under a third of a second, and the oldest gives way at the cap") {
	Rig rig;
	const Spark k{{0, 0, 0}, {1, 2, 3}, 0.0f};
	KT1_CHECK(At(SparkAt(rig.c, k, 0.5f), 0.5f, 1.0f - 20.0f, 1.5f));
	rig.c.weld.max_sparks = 7;
	InitBeamsState(rig.s, rig.c);
	const Fx::BuildSample w = Work(Fx::BuildWork::Build);
	rig.Step({Builder(1, w), Builder(2, w)}, 5.0f);
	KT1_CHECK_EQ(rig.s.sparks.size(), size_t(7));
	rig.Step({}, 5.3f);
	KT1_CHECK_EQ(rig.s.sparks.size(), size_t(0));
}

KT1_CASE("FXB-BANDS", "a unit under construction has a green band round its footprint at the built height, nearest first") {
	Rig rig;
	rig.c.max_frames = 2;
	const std::vector<FrameIn> frames = {{5, {100, 10, 200}, 40, 0.25f, 4, 6, 9}, {6, {0, 0, 0}, 40, 1.0f, 0, 0, 1},
		{7, {0, 0, 0}, 40, 0.5f, 2, 2, 50}};
	std::vector<int32_t> drawn;
	StepBands(rig.s, rig.c, frames, drawn);
	KT1_CHECK((drawn == std::vector<int32_t>{6, 5}));
	KT1_CHECK_EQ(rig.s.stats.bands, 2u);
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(8));
	KT1_CHECK(Near(rig.s.beams.items[0].startW[0], -8) && Near(rig.s.beams.items[0].startW[1], 40));
	const auto& side = rig.s.beams.items[4];
	KT1_CHECK(Near3(side.startW, 100 - 16, 20, 200 - 24) && Near3(side.endPhase, 100 + 16, 20, 200 - 24));
	KT1_CHECK(Near(side.startW[3], 1.6f) && Near3(side.color, 0.45f, 1.0f, 0.70f) && Near(side.color[3], 0.9f));
	float bandY = 0, left = 0;
	BandOf(1.4f, 30, bandY, left);
	KT1_CHECK(Near(bandY, 30) && Near(left, 0));
}

KT1_CASE("FXB-MESH-BAND", "20-036: a shaded construction seam has no extra floating box") {
	Rig rig;
	const std::vector<FrameIn> frames = {{1, {}, 30, 0.5f, 4, 6, 4, true}, {2, {}, 10, 0.2f, 2, 2, 9, false}};
	std::vector<int32_t> drawn;
	StepBands(rig.s, rig.c, frames, drawn);
	KT1_CHECK((drawn == std::vector<int32_t>{1, 2}));
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(4));
	KT1_CHECK(Near3(rig.s.beams.items[0].startW, -8, 2, -8));
}

KT1_CASE("FXB-DS73-PAUSED-BAND", "a unit nobody works at (its builder paused) keeps its ghost and has no band") {
	Rig rig;
	const std::vector<FrameIn> frames = {{1, {}, 30, 0.5f, 4, 6, 4, false, false}, {2, {}, 10, 0.2f, 2, 2, 9, false, true}};
	std::vector<int32_t> drawn;
	StepBands(rig.s, rig.c, frames, drawn);
	KT1_CHECK((drawn == std::vector<int32_t>{1, 2}));
	KT1_CHECK_EQ(rig.s.stats.bands, 1u);
	KT1_CHECK_EQ(rig.s.beams.items.size(), size_t(4));
	KT1_CHECK(Near3(rig.s.beams.items[0].startW, -8, 2, -8));
}

KT1_CASE("FXB-START-DELAY", "BFX-02: an Arachnid builder's beam waits 0.2 s from the start of work on a target; others draw at once") {
	Rig rig;
	const Fx::BuildSample a = Work(Fx::BuildWork::Repair, 50);
	const Fx::BuildSample b = Work(Fx::BuildWork::Repair, 60);
	rig.Step({Builder(1, a, 1.0f, Fx::Faction::Arachnid), Builder(2, a)}, 10.0f);
	KT1_CHECK_EQ(rig.s.stats.welds, 1u);                 // the Human one only
	rig.Step({Builder(1, a, 1.0f, Fx::Faction::Arachnid), Builder(2, a)}, 10.15f);
	KT1_CHECK_EQ(rig.s.stats.welds, 2u);                 // the Human zap renewed; the Arachnid still waits
	rig.Step({Builder(1, a, 1.0f, Fx::Faction::Arachnid), Builder(2, a)}, 10.21f);
	KT1_CHECK_EQ(rig.s.stats.welds, 3u);                 // the Arachnid's first; the Human zap still lives
	rig.Step({Builder(1, b, 1.0f, Fx::Faction::Arachnid)}, 10.3f);   // a new target waits again
	KT1_CHECK_EQ(rig.s.stats.welds, 3u);
	rig.Step({}, 10.4f);                                  // it stopped: forgotten
	KT1_CHECK(rig.s.starts.empty());
	rig.Step({Builder(1, b, 1.0f, Fx::Faction::Arachnid)}, 10.5f);
	KT1_CHECK_EQ(rig.s.stats.welds, 3u);
	rig.Step({Builder(1, b, 1.0f, Fx::Faction::Arachnid)}, 10.71f);
	KT1_CHECK_EQ(rig.s.stats.welds, 4u);
}

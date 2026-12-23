/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "FxTestWorld.h"

#include "Game/KT1/Core/FxEvents/FxSave.h"

#include <array>
#include <string>
#include <vector>

using namespace KT1::Core;
using namespace KT1::Test::Fx;

namespace {

std::string Bytes(const FxState& state) {
	Registry::Writer writer;
	SaveFxState(state, writer);
	return writer.Bytes();
}

struct Flight {
	Rig rig;
	std::array<Vec3, 64> pos{};
	std::array<bool, 64> exists{};

	Flight() {
		rig.config.core.criteria_owns_hits = true;
		rig.defs.units.resize(5);
		rig.defs.features.resize(2);
		rig.defs.features[1].unitWreck = true;
		rig.defs.deathSets = {Ref(11), Ref(22)};
		rig.defs.wreck = MakeWreckParams(rig.config.wreck);
		rig.Init();
		rig.query.ctx = this;
		rig.query.groundHeight = [](void*, float, float) { return 0.0f; };
		rig.query.groundNormal = [](void*, float, float, Vec3& n) { n = {0.0f, 1.0f, 0.0f}; };
		rig.query.featurePos = [](void* ctx, int32_t id, Vec3& p) {
			Flight& f = *static_cast<Flight*>(ctx);
			p = f.pos[id];
			return f.exists[id];
		};
		rig.query.unit = [](void*, int32_t, UnitNow&) { return false; };
		rig.query.featureMass = [](void*, int32_t) { return 0.0f; };
		rig.query.unitsNear = [](void*, const Vec3&, float) { return false; };
		rig.query.seen = [](void*, const Vec3&) -> SeenMask { return 1; };
		rig.query.random = [](void*) { return 0.5f; };
		rig.query.randomRange = [](void*, int32_t lo, int32_t) { return lo; };
		rig.query.gravity = 0.125f;   // DESIGN: simple test fixture gravity, fixed in the paired worlds
	}

	void Place(int32_t id, const Vec3& p) {
		pos[id] = p;
		exists[id] = true;
		PlaceWreck(rig.state.wrecks, rig.config.wreck, id, rig.query);
	}

	void Tick(int32_t f) {
		rig.out.Clear();
		auto env = rig.Env(f);
		StartStep(env);
		StepFx(env);
		for (const auto& write : rig.out.wreckWrites) pos[write.feature] = write.pos;
	}
};

} // namespace

KT1_RATE_CASE("FX-SAVE-CONTINUATION", "two airborne wrecks resume in slot order, with delayed effects and the original hide owner") {
	// DESIGN: synthetic locations and ids, with the real S30 wreck, timed death and hidden-feature paths.
	Flight uninterrupted, reloaded;
	auto& s = uninterrupted.rig.state;
	uninterrupted.Place(23, {512.0f, 2.0f, 384.0f});
	uninterrupted.Place(4, {530.0f, 2.0f, 384.0f});
	SetWreckPose(s.wrecks, 41, {0.1f, 0.2f, 0.3f});   // pose may precede Placed, with sequence still at zero
	KT1_CHECK(PushWreck(s.wrecks, uninterrupted.rig.config.wreck, 23, 0.5f, -0.25f, 2.0f, 0.2f));
	KT1_CHECK(PushWreck(s.wrecks, uninterrupted.rig.config.wreck, 4, -0.5f, 0.25f, 1.0f, 0.15f));
	s.pending = {{103, 1, 15, 3, {522.0f, 0.0f, 388.0f}}, {103, 0, 8, 3, {532.0f, 0.0f, 388.0f}}};
	s.hideWaits.push_back({615.0f, 415.0f, 8.0f, 104, 110});
	OnFeatureCreated(uninterrupted.rig.Env(100), 13, 1, {615.0f, 0.0f, 415.0f});
	KT1_CHECK_EQ(s.hidden[0].live, 1);
	OnFeatureDestroyed(uninterrupted.rig.Env(100), 13);
	KT1_CHECK(s.hidden.size() == 1 && s.hidden[0].live == 0);   // its old show timer survives, but it must not hide a reused id
	s.hideWaits.push_back({620.0f, 420.0f, 8.0f, 104, 110});
	OnFeatureCreated(uninterrupted.rig.Env(100), 14, 1, {620.0f, 0.0f, 420.0f});
	s.hideWaits.push_back({625.0f, 425.0f, 8.0f, 106, 112});
	uninterrupted.Tick(101);

	reloaded.pos = uninterrupted.pos;        // engine feature positions are restored by CREG
	reloaded.exists = uninterrupted.exists;
	const std::string frozen = Bytes(s);
	Registry::Reader reader(frozen);
	KT1_CHECK(LoadFxState(reloaded.rig.state, reader, reloaded.rig.config, reloaded.rig.defs));
	KT1_CHECK_EQ(Bytes(reloaded.rig.state), frozen);
	KT1_CHECK_EQ(reloaded.rig.state.wrecks.moving.IdOf(0), 23);
	KT1_CHECK_EQ(reloaded.rig.state.wrecks.moving.IdOf(1), 4);
	KT1_CHECK(reloaded.rig.state.hidden[0].live == 0 && reloaded.rig.state.hidden[0].noDraw == 0);
	KT1_CHECK(reloaded.rig.state.hidden[1].live == 1 && reloaded.rig.state.hidden[1].noDraw == 1);

	Registry::Writer visible;
	SaveFxState(s, visible, [](int32_t) { return false; });
	Registry::Reader noHiddenNow(visible.Bytes());
	Flight other;
	KT1_CHECK(LoadFxState(other.rig.state, noHiddenNow, other.rig.config, other.rig.defs));
	KT1_CHECK(other.rig.state.hidden[1].live == 1 && other.rig.state.hidden[1].noDraw == 0);

	for (Flight* f : {&uninterrupted, &reloaded}) {
		OnFeatureCreated(f->rig.Env(102), 18, 1, {625.0f, 0.0f, 425.0f});
		KT1_CHECK(f->rig.out.hideFeatures == std::vector<int32_t>{18});
	}

	bool released = false;
	for (int32_t frame = 102; frame <= 280; ++frame) {
		uninterrupted.Tick(frame);
		reloaded.Tick(frame);
		KT1_CHECK_EQ(Bytes(reloaded.rig.state), Bytes(s));
		KT1_CHECK(reloaded.rig.Types() == uninterrupted.rig.Types());
		KT1_CHECK(reloaded.rig.out.showFeatures == uninterrupted.rig.out.showFeatures);
		KT1_CHECK(reloaded.rig.out.releaseWrecks == uninterrupted.rig.out.releaseWrecks);
		released |= !reloaded.rig.out.releaseWrecks.empty();
		const auto& before = uninterrupted.rig.out.wreckWrites;
		const auto& after = reloaded.rig.out.wreckWrites;
		KT1_CHECK_EQ(before.size(), after.size());
		for (size_t i = 0; i < before.size() && i < after.size(); ++i) {
			KT1_CHECK_EQ(before[i].feature, after[i].feature);
			KT1_CHECK_EQ(before[i].setRotation, after[i].setRotation);
			KT1_CHECK_EQ(before[i].rot.x, after[i].rot.x);
			KT1_CHECK_EQ(before[i].rot.y, after[i].rot.y);
			KT1_CHECK_EQ(before[i].rot.z, after[i].rot.z);
		}
		for (const int32_t id : {23, 4}) {
			KT1_CHECK_EQ(reloaded.pos[id].x, uninterrupted.pos[id].x);
			KT1_CHECK_EQ(reloaded.pos[id].y, uninterrupted.pos[id].y);
			KT1_CHECK_EQ(reloaded.pos[id].z, uninterrupted.pos[id].z);
		}
		if (frame == 103) {
			KT1_CHECK_EQ(reloaded.rig.Count<DeathSet>(), 2);
			KT1_CHECK_EQ(reloaded.rig.Get<DeathSet>(0).effect, 22);
			KT1_CHECK_EQ(reloaded.rig.Get<DeathSet>(1).effect, 11);
		}
		if (frame == 104) KT1_CHECK_EQ(reloaded.rig.out.showFeatures.size(), size_t(2));
		if (frame == 106) KT1_CHECK(reloaded.rig.out.showFeatures == std::vector<int32_t>{18});
	}
	KT1_CHECK(released);
}

KT1_RATE_CASE("FX-SAVE-ADMISSION", "budget and cooldown histories and strategic relay sequence cross the save") {
	Rig a, b;
	// DESIGN: a small budget to hit the real per-second refusal before and after the simulated reload.
	a.config.budget.points = {{0.0f, 0.0f}, {1.0f, 3.0f}};
	a.config.budget.share.fill(1.0f);
	b.config = a.config;
	a.Init();
	b.Init();
	for (int i = 0; i < 3; ++i) KT1_CHECK(a.state.budget.Admit(Priority::Hit));
	a.state.lastConfirm[10] = 32;
	a.state.hasGated[5] = 1;
	a.state.lastGated[5] = {1.0f, 2.0f, 3.0f};
	a.state.contact = {{16385, 24}, {16388, 26}};
	a.state.beamBlast = {{12345678, 32}};
	a.state.beamMark = {{4096 * 3 + 2, 40, 100.5f, 200.25f}, {4096 * 9 + 2, 41, 7.0f, 8.0f}};
	a.state.limitStep = 31;
	a.state.scriptUsed = 2;
	a.state.strategic.nextId = 14;
	a.state.strategic.tracked.push_back({8, 14, 0, 1, 1, 3.0f, 7.0f, 32.0f, 12.0f, 0.25f, 80.0f, 0.1f, 21.0f});
	a.state.strategic.interceptors.push_back(9);

	const std::string checkpoint = Bytes(a.state);
	Registry::Reader decoder(checkpoint);
	KT1_CHECK(LoadFxState(b.state, decoder, b.config, b.defs));
	KT1_CHECK_EQ(b.state.lastConfirm[10], 32);
	KT1_CHECK_EQ(b.state.lastGated[5].z, 3.0f);
	KT1_CHECK_EQ(b.state.contact[1].step, 26);
	KT1_CHECK_EQ(b.state.beamBlast[0].key, int64_t(12345678));
	KT1_CHECK_EQ(b.state.beamMark.size(), size_t(2));
	KT1_CHECK(b.state.beamMark[0].step == 40 && b.state.beamMark[0].x == 100.5f && b.state.beamMark[1].z == 8.0f);
	KT1_CHECK_EQ(b.state.scriptUsed, 2);
	KT1_CHECK_EQ(b.state.strategic.tracked[0].turnLength, 21.0f);
	KT1_CHECK_EQ(b.state.strategic.interceptors[0], 9);
	Refusal why = Refusal::None;
	KT1_CHECK(!b.state.budget.Admit(Priority::Ambient, &why) && why == Refusal::Second);
	KT1_CHECK_EQ(b.state.budget.Stats().spawned[0], 3u);
	b.state.budget.NewStep(Rate::StepsPerSecond());
	KT1_CHECK(b.state.budget.Admit(Priority::Ambient));
}

KT1_RATE_CASE("FX-SAVE-REJECT", "malformed and incompatible chunks leave the initialized rule unchanged") {
	Rig a, b;
	a.Init();
	b.Init();
	const std::string clean = Bytes(b.state);
	auto reject = [&](const std::string& chunk) {
		Registry::Reader r(chunk);
		KT1_CHECK(!LoadFxState(b.state, r, b.config, b.defs));
		KT1_CHECK_EQ(Bytes(b.state), clean);
	};
	reject(clean.substr(0, clean.size() / 2));
	reject(clean.substr(0, clean.size() - 1));
	reject(clean + 'x');
	a.state.lastConfirm.resize(3);
	reject(Bytes(a.state));
	a.Init();
	a.state.hasGated[2] = 2;
	reject(Bytes(a.state));
	a.Init();
	a.state.contact = {{10, 4}, {10, 6}};
	reject(Bytes(a.state));
}

KT1_RATE_CASE("FX-SAVE-V2", "a version 2 record loads whole: what waits in it has the set's own size and no wreck smoke") {
	Flight f;
	const std::string none = Bytes(f.rig.state);
	f.rig.state.pending = {{103, 1, 15, 3, {522.0f, 0.0f, 388.0f}}};
	f.rig.state.hideWaits.push_back({615.0f, 415.0f, 8.0f, 104, 110});
	const std::string newest = Bytes(f.rig.state);
	size_t at = 0;   // where the records part: the count of the waiting sets
	while (none[at] == newest[at]) ++at;
	Registry::Writer rows;   // the 1226 and 1227 releases' two lists, field by field
	rows.U32(1);
	rows.I32(103); rows.I32(1); rows.I32(15); rows.I32(3); rows.F32(522.0f); rows.F32(0.0f); rows.F32(388.0f);
	rows.U32(1);
	rows.F32(615.0f); rows.F32(415.0f); rows.F32(8.0f); rows.I32(104); rows.I32(110);
	constexpr size_t TWO_COUNTS = 8;   // DESIGN: bytes
	const std::string old = none.substr(0, at) + rows.Bytes() + none.substr(at + TWO_COUNTS);
	Flight g;
	Registry::Reader r(old);
	KT1_CHECK(LoadFxState(g.rig.state, r, g.rig.config, g.rig.defs, MIN_SAVE_VERSION));
	KT1_CHECK_EQ(Bytes(g.rig.state), newest);
	for (const uint32_t version : {MIN_SAVE_VERSION - 1, SAVE_VERSION, SAVE_VERSION + 1}) {
		Registry::Reader wrong(old);
		KT1_CHECK(!LoadFxState(g.rig.state, wrong, g.rig.config, g.rig.defs, version));
		KT1_CHECK_EQ(Bytes(g.rig.state), newest);
	}
}

KT1_RATE_CASE("FX-SAVE-SCRIPT-MARK", "a death script's crater that still waits is saved, and laid after the load") {
	Flight before, after;
	for (Flight* f : {&before, &after}) {
		f->rig.AllRows();
		f->rig.defs.death.marks = {{5.0f, 9.0f, 300.0f}, {20.0f, 0.0f, 1200.0f}};
	}
	before.rig.state.pending = {{103, MarkAsSet(1), 15, 3, {522.0f, -40.0f, 388.0f}}};
	const std::string saved = Bytes(before.rig.state);
	Registry::Reader reader(saved);
	KT1_CHECK(LoadFxState(after.rig.state, reader, after.rig.config, after.rig.defs));
	after.Tick(102);
	KT1_CHECK_EQ(after.rig.Count<Scorch>(), 0);
	after.Tick(103);
	KT1_CHECK_EQ(after.rig.Count<Scorch>(), 1);
	KT1_CHECK(after.rig.Get<Scorch>().size == 160.0f && after.rig.Get<Scorch>().lifeS < 0.0f);
	KT1_CHECK(after.rig.Count<DeathSet>() == 0 && after.rig.state.pending.empty());
}

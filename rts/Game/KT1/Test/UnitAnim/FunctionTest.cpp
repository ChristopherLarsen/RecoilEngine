/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the function parts of scripts/pm/work.lua (ANM-004): door, activation, deploy, lights,
// cargo door, carried pose and gear approach and move as the Lua's, in its order, and the saved part reads back the same.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/Function.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
}

KT1_CASE("ANM-FACTORY-STOCK", "shortage survives either recovery order, including a same-step swap") {
	for (const float m: {0.0f, 0.099f, 0.1f, 0.899f, 0.9f, 1.0f}) {
		for (const float e: {0.0f, 0.099f, 0.1f, 0.899f, 0.9f, 1.0f}) {
			KT1_CHECK(Function::FactoryStockLow(m, e) == (std::min(m, e) < 0.1f));
		}
	}
	for (const float invalid: {-1.0f, 1.1f, std::nanf("")}) {
		KT1_CHECK(!Function::FactoryStockLow(0.0f, invalid));
		KT1_CHECK(!Function::FactoryStockLow(invalid, 0.0f));
	}
}

KT1_CASE("ANM-STORAGE-WINK", "21-025 a slow wake preserves low, half and full storage, respecting shutdown") {
	FuncSpec spec;
	spec.lights = true;
	FuncState state;
	std::vector<FuncCall> calls;
	for (const int period: {15, 45}) {   // DESIGN: 1.5 seconds at both supported rates
		const int slow = period / 3;   // DESIGN: maximum 0.5 second tick
		for (int phase = 0; phase < period; ++phase) {
			for (const float share: {0.1f, 0.5f, 1.0f}) {   // DESIGN: empty, half, full
				FuncIn in;
				in.blinkAt = static_cast<float>(phase) / period;
				in.blinkLit = share;
				if (in.blinkAt >= share) Function::CatchStorageWink(in, phase, slow, period);
				in.built = in.operating = true;
				calls.clear();
				Function::AfterShield(state, spec, in, calls);
				const bool lit = phase < slow || (share >= 0.5f && phase < slow * 2) || share == 1.0f;
				KT1_CHECK(calls.size() == 1 && calls[0].piece == FP_LAMP && calls[0].op == (lit ? FUNC_SHOW : FUNC_HIDE));
				in.operating = false;
				calls.clear();
				Function::AfterShield(state, spec, in, calls);
				KT1_CHECK(calls.size() == 1 && calls[0].op == FUNC_HIDE);
			}
		}
	}
}

KT1_CASE("ANM-STORAGE-GAUGE", "22-029 empty, partial and full team storage move the gauge within the model's span") {
	KT1_CHECK(!Function::ShowStorage(false, false, 1.0f));
	KT1_CHECK(!Function::ShowStorage(true, true, 1.0f));
	KT1_CHECK(!Function::ShowStorage(true, false, 0.99f));
	KT1_CHECK(Function::ShowStorage(true, false, 1.0f));
	const auto empty = Function::StorageGauge(5, 2.0f, 0.0f, 500.0f);
	const auto half = Function::StorageGauge(5, 2.0f, 250.0f, 500.0f);
	const auto full = Function::StorageGauge(5, 2.0f, 520.0f, 500.0f);
	KT1_CHECK(empty.visible == 0 && empty.offset == -2.0f);
	KT1_CHECK(half.visible == 3 && half.offset == -1.0f);
	KT1_CHECK(full.visible == 5 && full.offset == 0.0f);
	KT1_CHECK_EQ(Function::StorageGauge(5, 2.0f, 1.0f, 0.0f).visible, 0);
	KT1_CHECK_EQ(Function::StorageGauge(0, 0.0f, 1.0f, 1.0f).visible, 0);
}

KT1_CASE("ANM-FUNC-01", "a door that opens once opens over 0.5 s after completion; its travel is the height share, at least 1") {
	FuncSpec d; d.open = FN_OPEN_ONCE; d.h = 10;
	FuncState s;
	FuncIn in; in.dt = 0.1f;
	std::vector<FuncCall> c;
	Function::Tick(s, d, in, c);
	KT1_CHECK(c.size() == 1 && c[0].op == FUNC_MOVE && c[0].piece == FP_DOOR && c[0].axis == 1 && c[0].dest == 0 && c[0].speed == 8);
	in.built = true;
	for (int k = 0; k < 3; ++k) { c.clear(); Function::Tick(s, d, in, c); }
	KT1_CHECK(s.doorOpen > 0.59f && s.doorOpen < 0.61f);
	KT1_CHECK_EQ(c[0].dest, s.doorOpen * 3.0f);
	for (int k = 0; k < 5; ++k) { c.clear(); Function::Tick(s, d, in, c); }
	KT1_CHECK_EQ(s.doorOpen, 1.0f);
	d.h = 1;
	c.clear(); Function::Tick(s, d, in, c);
	KT1_CHECK_EQ(c[0].dest, 1.0f);   // max(1, h * 0.3)
}

KT1_CASE("ANM-FUNC-OPEN-S", "anim-open-clips: a door with its own open time opens over it, its move keeping up") {
	FuncSpec d; d.open = FN_OPEN_ONCE; d.h = 100; d.openS = 2.0f;   // travel 30
	FuncState s;
	FuncIn in; in.dt = 0.5f; in.built = true;
	std::vector<FuncCall> c;
	Function::Tick(s, d, in, c);
	KT1_CHECK_EQ(s.doorOpen, 0.25f);
	KT1_CHECK(!c.empty() && std::fabs(c[0].speed - 15.0f) < 0.00001f);   // 30 over 2 s, above the default 8
	for (int k = 0; k < 3; ++k) { c.clear(); Function::Tick(s, d, in, c); }
	KT1_CHECK_EQ(s.doorOpen, 1.0f);
	KT1_CHECK_EQ(Function::OpenSeconds(FuncSpec{}), 0.5f);
	KT1_CHECK_EQ(Function::DoorSpeed(1.0f, 0.5f), 8.0f);
}

KT1_CASE("ANM-FUNC-02", "a function door opens while working, a param or a recent aim; it closes after") {
	FuncSpec d; d.open = FN_OPEN_FUNCTION;
	FuncState s;
	FuncIn in; in.dt = 0.5f;
	std::vector<FuncCall> c;
	in.aimed = true; Function::Tick(s, d, in, c); KT1_CHECK_EQ(s.doorOpen, 1.0f);
	in.aimed = false; Function::Tick(s, d, in, c); KT1_CHECK_EQ(s.doorOpen, 0.0f);
	in.fnParam = true; Function::Tick(s, d, in, c); KT1_CHECK_EQ(s.doorOpen, 1.0f);
	in.fnParam = false; in.workActive = true; Function::Tick(s, d, in, c); KT1_CHECK_EQ(s.doorOpen, 1.0f);
}

KT1_CASE("ANM-FUNC-03", "activation, deploy, lights, cargo door, carried pose and gear in the Lua's order and values") {
	FuncSpec d; d.actv = true; d.depl = true; d.lights = true; d.carrier = true; d.cpose = true; d.gear = true;
	FuncState s;
	FuncIn in; in.dt = 0.3f; in.built = true; in.operating = true; in.deployed = true; in.cargoOp = true; in.carried = true; in.agl = 20;
	std::vector<FuncCall> c;
	Function::Tick(s, d, in, c);
	KT1_CHECK_EQ(c.size(), size_t(6));
	KT1_CHECK(c[0].piece == FP_ACT && c[0].op == FUNC_MOVE && c[0].dest == s.actv * 1.2f && c[0].speed == 4);
	KT1_CHECK(c[1].piece == FP_DEP && c[1].op == FUNC_TURN && c[1].axis == 0 && c[1].dest == -s.depl * 1.2f && c[1].speed == 3);
	KT1_CHECK(c[2].piece == FP_LAMP && c[2].op == FUNC_SHOW && s.lights);
	KT1_CHECK(c[3].piece == FP_CDOOR && c[3].dest == -1.3f && s.cargo == 1 && s.carried == 1);
	KT1_CHECK(c[4].piece == FP_GEAR1 && c[4].dest == -1.5f && c[5].piece == FP_GEAR2 && s.gearDown == 0);
	KT1_CHECK_EQ(s.actv, 0.3f / 0.6f);
	in.agl = 13; in.operating = false; d.dock = true;
	c.clear(); Function::Tick(s, d, in, c);
	KT1_CHECK(s.gearDown == 1 && c[4].dest == 0 && s.lights);   // the dock's lamp stays lit
	d.wcyc = true;
	c.clear(); Function::Tick(s, d, in, c);
	KT1_CHECK(c[0].piece == FP_DEP);   // a work-cycle act piece is not moved
}

KT1_CASE("ANM-FUNC-04", "function parts in the saved part read back the same; version 4 has none") {
	Saved a;
	FuncSaved m;
	m.pieces[FP_DOOR] = 3; m.d.open = FN_OPEN_ONCE; m.d.lights = true; m.d.h = 7.5f; m.d.openS = 1.6f; m.s.doorOpen = 0.25f; m.s.lights = true; m.s.gearDown = 1;
	a.funcIds = {12};
	a.funcs = {m};
	KT1::Core::Registry::Writer w;
	Save(a, w);
	KT1::Core::Registry::Reader rd(w.Bytes());
	Saved b;
	KT1_CHECK(Load(b, rd, 100, SAVE_VERSION) && rd.AtEnd());
	KT1_CHECK(b.funcIds == a.funcIds && b.funcs[0].pieces[FP_DOOR] == 3 && b.funcs[0].d.open == FN_OPEN_ONCE && b.funcs[0].d.lights);
	KT1_CHECK(b.funcs[0].d.openS == 1.6f);
	KT1_CHECK(b.funcs[0].d.h == 7.5f && b.funcs[0].s.doorOpen == 0.25f && b.funcs[0].s.lights && b.funcs[0].s.gearDown == 1);
	KT1::Core::Registry::Writer w2;
	Save(b, w2);
	KT1_CHECK(w2.Bytes() == w.Bytes());
	Saved none;
	KT1::Core::Registry::Writer w1;
	Save(none, w1);
	const std::string v4 = w1.Bytes().substr(0, w1.Bytes().size() - 8);   // without the function and work counts
	KT1::Core::Registry::Reader r4(v4);
	Saved c4;
	KT1_CHECK(Load(c4, r4, 100, 4) && r4.AtEnd() && c4.funcIds.empty());
}

KT1_CASE("ANM-FUNC-05", "required function parts keep the two sides of the Lua shield-order boundary") {
	FuncSpec d;
	d.open = FN_OPEN_FUNCTION; d.actv = true; d.depl = true; d.lights = true;
	d.carrier = true; d.cpose = true; d.gear = true;
	FuncState s;
	FuncIn in;
	in.dt = 0.1f; in.workActive = true; in.built = true; in.operating = true;
	in.deployed = true; in.cargoOp = true; in.carried = true; in.agl = Function::GEAR_LOW;
	std::vector<FuncCall> before, after;
	Function::BeforeShield(s, d, in, before);
	KT1_CHECK(before.size() == 3 && before[0].piece == FP_DOOR && before[1].piece == FP_ACT && before[2].piece == FP_DEP);
	KT1_CHECK(s.doorOpen > 0 && s.actv > 0 && s.depl > 0 && !s.lights && s.cargo == 0 && s.carried == 0);
	Function::AfterShield(s, d, in, after);
	KT1_CHECK(s.lights && s.cargo == 1 && s.carried == 1 && s.gearDown == 0);
	KT1_CHECK(after.size() == 4 && after[0].piece == FP_LAMP && after[1].piece == FP_CDOOR);
	KT1_CHECK(after[2].piece == FP_GEAR1 && after[3].piece == FP_GEAR2 && after[2].dest == Function::GEAR_UP);

	const float door = s.doorOpen, act = s.actv, deploy = s.depl;
	in.operating = false; in.cargoOp = false; in.carried = false;
	in.agl = Function::GEAR_LOW - 0.01f; d.dock = true;
	after.clear();
	Function::AfterShield(s, d, in, after);
	KT1_CHECK(s.lights && s.cargo == 0 && s.carried == 0 && s.gearDown == 1);
	KT1_CHECK(s.doorOpen == door && s.actv == act && s.depl == deploy);
	KT1_CHECK(after.size() == 4 && after[1].dest == 0 && after[2].dest == 0);
	in.built = false;
	after.clear();
	Function::AfterShield(s, d, in, after);
	KT1_CHECK(!s.lights && !after.empty() && after[0].op == FUNC_HIDE);
}

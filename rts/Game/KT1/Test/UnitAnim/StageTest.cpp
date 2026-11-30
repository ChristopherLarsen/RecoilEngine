/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core cases (LUA-FREE S36): the build stages of scripts/pm/work.lua StageUpdate: the stage from the build progress,
// the pieces shown and hidden only on a change, the probes, and the saved part.

#include <string>
#include <vector>

#include "Game/KT1/Core/UnitAnim/Stage.h"
#include "Game/KT1/Core/UnitAnim/UnitAnimSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::UnitAnim;
}

KT1_CASE("ANM-STAGE-01", "the stage: 0 below 40 percent, 1 below 80, 2 above, 3 when finished") {
	KT1_CHECK_EQ(Stage::Of(true, 0.0f), 0);
	KT1_CHECK_EQ(Stage::Of(true, 0.399f), 0);
	KT1_CHECK_EQ(Stage::Of(true, 0.4f), 1);
	KT1_CHECK_EQ(Stage::Of(true, 0.79f), 1);
	KT1_CHECK_EQ(Stage::Of(true, 0.8f), 2);
	KT1_CHECK_EQ(Stage::Of(false, 0.1f), 3);
}

KT1_CASE("ANM-STAGE-02", "a stage change shows a piece once the stage reaches its group, hides the rest, and counts them; no change, no calls") {
	StageState s;
	KT1_CHECK(s.probeStage == 3 && s.hidden == 0 && s.stage == -1);
	const std::vector<int> pieces = {2, 5, 9}, groups = {1, 2, 1};
	std::vector<StageCall> c;
	Stage::Update(s, 0, pieces, groups, c);
	KT1_CHECK(c.size() == 3 && !c[0].show && !c[1].show && !c[2].show && c[1].piece == 5);
	KT1_CHECK(s.probeStage == 0 && s.hidden == 3);
	c.clear();
	Stage::Update(s, 0, pieces, groups, c);
	KT1_CHECK(c.empty());
	Stage::Update(s, 1, pieces, groups, c);
	KT1_CHECK(c.size() == 3 && c[0].show && !c[1].show && c[2].show && s.hidden == 1 && s.probeStage == 1);
	c.clear();
	Stage::Update(s, 3, pieces, groups, c);
	KT1_CHECK(c.size() == 3 && c[1].show && s.hidden == 0 && s.probeStage == 3);
}

KT1_CASE("ANM-STAGE-03", "build stages in the saved part read back the same; a bad group is refused") {
	Saved a;
	StageSaved m;
	m.pieces = {3, 4}; m.groups = {1, 2};
	std::vector<StageCall> c;
	Stage::Update(m.s, 1, m.pieces, m.groups, c);
	a.stageIds = {7};
	a.stages = {m};
	KT1::Core::Registry::Writer w;
	Save(a, w);
	KT1::Core::Registry::Reader rd(w.Bytes());
	Saved b;
	KT1_CHECK(Load(b, rd, 100, SAVE_VERSION) && rd.AtEnd());
	KT1_CHECK(b.stageIds == a.stageIds && b.stages[0].pieces == m.pieces && b.stages[0].groups == m.groups);
	KT1_CHECK(b.stages[0].s.stage == 1 && b.stages[0].s.hidden == 1 && b.stages[0].s.probeStage == 1);
	a.stages[0].groups[1] = 5;
	KT1::Core::Registry::Writer w2;
	Save(a, w2);
	KT1::Core::Registry::Reader r2(w2.Bytes());
	Saved d;
	KT1_CHECK(!Load(d, r2, 100, SAVE_VERSION));
}

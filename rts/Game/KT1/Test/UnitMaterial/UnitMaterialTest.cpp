/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Draw/UnitMaterial (LUA-FREE D06), engine-free: the values, the block state and one frame's pass.

#include "../KT1Test.h"

#include "Game/KT1/Draw/UnitMaterial/UnitMaterialPass.h"

#include <initializer_list>
#include <string>
#include <vector>

using namespace KT1::UnitMaterial;
using KT1::Test::AllocationCount;

namespace {

// "id+" a tint written, "id-" the blank block written, in order
std::string Writes(const UnitMaterialState& s) {
	std::string out;
	for (const UnitMaterialWrite& w : s.writes) out += std::to_string(w.id) + (w.values.tintOn == TINT_MAIN_VIEW ? "+" : "-") + " ";
	return out;
}

struct Frame {
	UnitMaterialState state;
	UnitMaterialConfig config;
	uint32_t changes = 0;

	Frame() { state.Init(64); }
	std::string Select(std::initializer_list<int> ids, int level) {
		const std::vector<int> list(ids);
		Pass(state, config, list, ++changes, level);
		return Writes(state);
	}
};

} // namespace

KT1_CASE("UNITMAT-VALUES", "a selected model is its lit colour times the gain up to the gain's level, on r, g and b alike") {
	UnitMaterialConfig config;
	UnitMaterialFacts selected;
	selected.selected = true;
	for (const int level : {-1, 0, 1, 2, 3}) {
		const UnitMaterialValues v = ValuesFor(config, selected, level);
		KT1_CHECK(v.tintOn == 2.0f && v.tint[0] == 1.05f && v.tint[1] == 1.05f && v.tint[2] == 1.05f);
	}
	for (const int level : {4, 7}) KT1_CHECK_EQ(ValuesFor(config, selected, level).tintOn, 0.0f);
	KT1_CHECK_EQ(ValuesFor(config, {}, 0).tintOn, 0.0f);
	UnitMaterialFacts hidden = selected;
	hidden.asIcon = true;
	KT1_CHECK_EQ(ValuesFor(config, hidden, 0).tintOn, 0.0f);
	hidden = selected;
	hidden.masked = true;
	KT1_CHECK_EQ(ValuesFor(config, hidden, 0).tintOn, 0.0f);
	config.select_gain = 1.5f;
	config.select_max_level = 1;
	KT1_CHECK_EQ(ValuesFor(config, selected, 1).tint[1], 1.5f);
	KT1_CHECK_EQ(ValuesFor(config, selected, 2).tintOn, 0.0f);
}

KT1_CASE("UNITMAT-SET", "a write is queued only when the block would differ, and only tinted units are kept") {
	UnitMaterialState s;
	s.Init(16);
	UnitMaterialValues tint;
	tint.tint[0] = 1.05f;
	tint.tintOn = TINT_MAIN_VIEW;
	KT1_CHECK(!Set(s, 3, {}));                  // the block is blank already
	KT1_CHECK(Set(s, 3, tint));
	KT1_CHECK(!Set(s, 3, tint));
	KT1_CHECK(!Set(s, -1, tint) && !Set(s, 16, tint));
	KT1_CHECK_EQ(s.units.Size(), 1);
	KT1_CHECK(Set(s, 3, {}));
	KT1_CHECK_EQ(s.units.Size(), 0);
	KT1_CHECK_EQ(Writes(s), std::string("3+ 3- "));
}

KT1_CASE("UNITMAT-PASS", "a changed selection clears who left it, then tints who joined; who stays is not written again") {
	Frame f;
	KT1_CHECK_EQ(f.Select({2, 5, 9}, 0), std::string("2+ 5+ 9+ "));
	KT1_CHECK_EQ(f.Select({5, 11}, 0), std::string("9- 2- 11+ "));
	KT1_CHECK_EQ(f.state.units.Size(), 2);
	f.Select({}, 0);
	KT1_CHECK_EQ(f.state.writes.size(), size_t(2));   // 5 and 11
	KT1_CHECK_EQ(f.state.units.Size(), 0);
}

KT1_CASE("UNITMAT-STILL", "while the selection counter and the level stand, the pass writes nothing") {
	Frame f;
	const std::vector<int> two{2, 3}, other{7};
	Pass(f.state, f.config, two, 1, 0);
	Pass(f.state, f.config, other, 1, 0);       // acts on the counter, not on the list
	KT1_CHECK(f.state.writes.empty());
	Pass(f.state, f.config, two, 1, 1);         // another level, the same values: nothing differs
	KT1_CHECK(f.state.writes.empty());
}

KT1_CASE("UNITMAT-LEVEL", "past the gain's level the tint is taken off, and put back on the way in") {
	Frame f;
	const std::vector<int> two{2, 3};
	Pass(f.state, f.config, two, 1, 3);
	KT1_CHECK_EQ(Writes(f.state), std::string("2+ 3+ "));
	Pass(f.state, f.config, two, 1, 4);
	KT1_CHECK_EQ(Writes(f.state), std::string("2- 3- "));
	KT1_CHECK_EQ(f.state.units.Size(), 0);
	Pass(f.state, f.config, two, 1, 3);
	KT1_CHECK_EQ(Writes(f.state), std::string("2+ 3+ "));
}

KT1_CASE("UNITMAT-SWITCH", "switched off, every written block is blanked; the next pass tints again with the counter unmoved") {
	Frame f;
	const std::vector<int> two{2, 3};
	Pass(f.state, f.config, two, 1, 0);
	Forget(f.state);
	KT1_CHECK_EQ(Writes(f.state), std::string("3- 2- "));
	KT1_CHECK_EQ(f.state.units.Size(), 0);
	Pass(f.state, f.config, two, 1, 0);
	KT1_CHECK_EQ(Writes(f.state), std::string("2+ 3+ "));
	f.config.select_gain = 1.2f;
	Dirty(f.state);
	Pass(f.state, f.config, two, 1, 0);
	KT1_CHECK_EQ(Writes(f.state), std::string("2+ 3+ "));
	KT1_CHECK_EQ(f.state.written[f.state.units.SlotOf(3)].tint[0], 1.2f);
}

KT1_CASE("UNITMAT-REMOVE", "removing a unit moves its column with the slot") {
	Frame f;
	f.Select({2, 3, 4}, 0);
	f.config.select_gain = 1.3f;
	Set(f.state, 4, ValuesFor(f.config, {true, false, false}, 0));
	f.state.Remove(2);                          // the first slot: unit 4's moves into it
	f.state.Remove(40);                         // not there
	KT1_CHECK_EQ(f.state.units.Size(), 2);
	KT1_CHECK_EQ(f.state.written[f.state.units.SlotOf(4)].tint[0], 1.3f);
	KT1_CHECK_EQ(f.state.written[f.state.units.SlotOf(3)].tint[0], 1.05f);
}

KT1_CASE("UNITMAT-NOALLOC", "a warm pass allocates nothing") {
	Frame f;
	std::vector<int> all, half;
	for (int id = 0; id < 64; ++id) all.push_back(id);
	for (int id = 0; id < 64; id += 2) half.push_back(id);
	Pass(f.state, f.config, all, 1, 0);
	const auto before = AllocationCount();
	Pass(f.state, f.config, half, 2, 0);
	Pass(f.state, f.config, all, 3, 0);
	Pass(f.state, f.config, all, 3, 5);
	Forget(f.state);
	KT1_CHECK_EQ(AllocationCount(), before);
}

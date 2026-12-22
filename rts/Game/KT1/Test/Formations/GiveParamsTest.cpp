// KT1 engine-free: SupComGiveNoAlloc: a braced list and a vector put the same numbers in the same command.
#include "../KT1Test.h"
#include "Game/KT1/Core/Formations/GiveParams.h"

#include <initializer_list>
#include <string>
#include <vector>

namespace {

struct MockCommand {
	std::vector<float> params;
	void PushParam(float p) { params.push_back(p); }
};

MockCommand ViaVector(const std::vector<float>& v) { MockCommand c; KT1::Core::GiveParams::PushAll(c, v); return c; }
MockCommand ViaList(std::initializer_list<float> v) { MockCommand c; KT1::Core::GiveParams::PushAll(c, v); return c; }

} // namespace

KT1_CASE("FRM-GIVE-PARAMS", "a braced list and a vector give the same command numbers, in order") {
	// The three-number move order the formation gives for every member (x, height, z).
	const MockCommand a = ViaList({12.5f, 3.25f, -40.0f});
	const MockCommand b = ViaVector({12.5f, 3.25f, -40.0f});
	KT1_CHECK(a.params == b.params);
	KT1_CHECK_EQ(a.params.size(), static_cast<size_t>(3));
	KT1_CHECK(a.params[0] == 12.5f && a.params[1] == 3.25f && a.params[2] == -40.0f);

	// The empty list and one, two, four numbers (patrol, stop, attack-area shapes).
	KT1_CHECK(ViaList({}).params == ViaVector({}).params);
	KT1_CHECK(ViaList({7.0f}).params == ViaVector({7.0f}).params);
	KT1_CHECK(ViaList({1.0f, 2.0f}).params == ViaVector({1.0f, 2.0f}).params);
	KT1_CHECK(ViaList({1.0f, 2.0f, 3.0f, 4.0f}).params == ViaVector({1.0f, 2.0f, 3.0f, 4.0f}).params);
}

KT1_CASE("FRM-GIVE-PARAMS-SEQUENCE", "many commands built both ways match one for one") {
	// A group order of 2000 members: each gets (x, height, z); the two ways agree for every one.
	unsigned s = 12345u;
	const auto next = [&s]() { s = s * 1664525u + 1013904223u; return static_cast<float>((s >> 8) & 0xFFFF) / 16.0f - 2000.0f; };
	int mismatches = 0;
	for (int i = 0; i < 2000; ++i) {
		const float x = next(), y = next(), z = next();
		if (ViaList({x, y, z}).params != ViaVector({x, y, z}).params) ++mismatches;
	}
	KT1_CHECK_MSG(mismatches == 0, std::string("commands that differ: ") + std::to_string(mismatches));
}

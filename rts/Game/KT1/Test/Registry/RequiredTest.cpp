/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core tests: a match is refused when the engine lacks, or runs off or in check, a system the package requires.

#include <string>

#include "Game/KT1/Data/Required.h"
#include "Game/KT1/Core/Registry/Switch.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using KT1::Core::Registry::SwitchMode;
using KT1::Data::MissingSystems;
using KT1::Data::REQUIRED;

constexpr const char* FILE_TEXT = R"({"_doc": "x", "systems": ["Orders", "UnitCap", "Fuel"]})";

std::string With(SwitchMode unitCap, bool hasFuel = true) {
	return MissingSystems(FILE_TEXT, [&](const std::string& name) {
		if (name == "Fuel") return hasFuel;
		return name != "UnitCap" || unitCap == SwitchMode::On;
	});
}

} // namespace

KT1_CASE("REG-REQUIRED-ON", "every required system on: nothing is missing") {
	KT1_CHECK(With(SwitchMode::On).empty());
}

KT1_CASE("REG-REQUIRED-REFUSED", "a system that is off, in check mode or not in this engine is named") {
	KT1_CHECK(With(SwitchMode::Off) == "UnitCap");
	KT1_CHECK(With(SwitchMode::Check) == "UnitCap");
	KT1_CHECK(With(SwitchMode::On, false) == "Fuel");
	KT1_CHECK(With(SwitchMode::Off, false) == "UnitCap, Fuel");
}

KT1_CASE("REG-REQUIRED-BAD-FILE", "a file that is no list of names refuses the match") {
	const auto yes = [](const std::string&) { return true; };
	for (const char* text : {"", "[]", "{}", R"({"systems": 1})", R"({"systems": []})", R"({"systems": [1]})", R"({"systems": [""]})", "{\"systems\": ["})
		KT1_CHECK(MissingSystems(text, yes) == REQUIRED);
}

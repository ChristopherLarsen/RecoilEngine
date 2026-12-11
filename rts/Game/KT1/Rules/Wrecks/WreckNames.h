/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <string>

namespace KT1::Wrecks {
// the name of the wreck drawn with a unit's own model: "pmu_" and the model's file name without ".s3o", lower case; no
// such file name: empty
inline std::string OwnWreckName(const std::string& model) {
	const std::string end = ".s3o";               // DESIGN: a model file name's ending
	if (model.size() <= end.size() || model.compare(model.size() - end.size(), end.size(), end) != 0) return {};
	std::string base = model.substr(0, model.size() - end.size());
	const size_t slash = base.find_last_of("/\\");
	if (slash != std::string::npos) base = base.substr(slash + 1);
	if (base.empty()) return {};
	for (char& c : base) {
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	}
	return "pmu_" + base;                         // DESIGN: pm_unit_wrecks.lua's prefix
}
// DESIGN: the game's wreck features are the plain wreck and the ones drawn with a unit's own model (WrecksDefs.cpp)
inline bool IsWreckDef(const std::string& name) { return name == "m2_wreck" || name.rfind("pmu_", 0) == 0; }
}

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free: also built into kt1_core_tests (KT1/Test/README.md).
// KT1 Data: parsing a config file (Config.h). Engine-free.

#include "Config.h"

#include "Json.h"

namespace KT1::Data {

std::string PathFor(std::string_view system) { return "data/kt1/" + std::string(system) + ".json"; }

std::string SetName(std::string_view option) {
	for (const char c : option)
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return {};
	return std::string(option);
}

std::string PathInSet(std::string_view system, std::string_view set, const std::function<bool(const std::string&)>& exists) {
	if (!set.empty()) {
		std::string own = PathFor(std::string(set) + "/" + std::string(system));
		if (exists(own)) return own;
	}
	return PathFor(system);
}

Report Parse(std::string_view text, Strictness strictness, const std::function<void(Schema&)>& describe) {
	Report report;
	report.strictness = strictness;

	Node root;
	std::string error;
	if (!ReadObject(text, root, error)) {
		report.Error("", error);
		return report;
	}

	Schema schema(root, "", report);
	describe(schema);
	schema.Finish();
	report.accepted = strictness == Strictness::Release || !report.HasErrors();
	return report;
}

std::string Line(std::string_view path, const Issue& issue) {
	std::string line = std::string(path) + ": ";
	if (!issue.where.empty()) line += issue.where + ": ";
	return line + issue.text;
}

} // namespace KT1::Data

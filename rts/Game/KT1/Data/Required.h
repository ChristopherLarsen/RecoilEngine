/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data: the systems a game package cannot be played without (data/kt1/required.json). Engine-free.

#ifndef KT1_DATA_REQUIRED_H
#define KT1_DATA_REQUIRED_H

#include <string>
#include <string_view>

#include "Game/KT1/Data/Json.h"

namespace KT1::Data {

inline constexpr const char* REQUIRED = "data/kt1/required.json";

// The systems the file names that on(name) does not give as running in mode on, comma separated in its order; empty: the match may
// start. A file that is no list of names cannot be kept: the file itself is what is missing.
template<class On> std::string MissingSystems(std::string_view text, On on) {
	Node root;
	std::string error;
	const Node* list = ReadObject(text, root, error) ? root.Find("systems") : nullptr;
	if (list == nullptr || list->kind != Node::Kind::List || list->items.empty()) return REQUIRED;
	std::string missing;
	for (const auto& name : list->items) {
		if (name.kind != Node::Kind::String || name.text.empty()) return REQUIRED;
		if (!on(name.text)) missing += (missing.empty() ? "" : ", ") + name.text;
	}
	return missing;
}

} // namespace KT1::Data

#endif

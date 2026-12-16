/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

namespace KT1::MatchFacts {

// A point without explicit dimensions uses the grid cell containing it.
// Malformed rows must never create a deposit at the origin.
inline void AppendDeposits(std::vector<Core::Placement::Deposit>& out, const Data::Node* list) {
	if (list == nullptr || list->kind != Data::Node::Kind::List) return;
	for (const auto& row : list->items) {
		const auto& v = row.items;
		if (row.kind != Data::Node::Kind::List || (v.size() != 2 && v.size() != 4)) continue;
		const auto read = [&](size_t i, auto& value) {
			return v[i].kind == Data::Node::Kind::Number && Data::ReadNumber(v[i].text, value) == Data::NumberError::Ok;
		};
		Core::Placement::Deposit d;
		if (!read(0, d.x) || !read(1, d.z)) continue;
		if (v.size() == 4 && (!read(2, d.nx) || !read(3, d.nz) || d.nx < 0 || d.nz < 0)) continue;
		out.push_back(d);
	}
}

} // namespace KT1::MatchFacts

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 02-119, 05-046: explicit map prop pathing overrides art-kit collision defaults.
#pragma once

namespace KT1::Core::Move {

enum class PropContact { Default, Solid, PassThrough, KnockDown };

template<typename Params>
PropContact PropPath(const Params& params) {
	const auto path = params.find("blocks_path");
	if (path == params.end()) return PropContact::Default;
	if (path->second == "1") return PropContact::Solid;
	if (path->second != "0") return PropContact::Default;
	const auto kind = params.find("prop_class");
	if (kind != params.end() && (kind->second == "knockable_single" || kind->second == "knockable_cluster"))
		return PropContact::KnockDown;
	return PropContact::PassThrough;
}

} // namespace KT1::Core::Move

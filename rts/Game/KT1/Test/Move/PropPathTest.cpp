/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/PropPath.h"

#include <map>
#include <string>

using namespace KT1::Core::Move;

KT1_CASE("MOVE-PROP-PATH", "02-119/05-046: hard obstacles, nonblocking scenery and plant contacts stay distinct") {
	std::map<std::string, std::string> props;
	KT1_CHECK(PropPath(props) == PropContact::Default); // untagged wreck
	props["blocks_path"] = "1";
	props["prop_class"] = "ruin_mass";
	KT1_CHECK(PropPath(props) == PropContact::Solid); // including the non-colliding crate model
	props["blocks_path"] = "0";
	props["prop_class"] = "boulder_small";
	KT1_CHECK(PropPath(props) == PropContact::PassThrough);
	props["prop_class"] = "ruin_inert";
	KT1_CHECK(PropPath(props) == PropContact::PassThrough);
	props["prop_class"] = "knockable_single";
	KT1_CHECK(PropPath(props) == PropContact::KnockDown);
	props["prop_class"] = "knockable_cluster";
	KT1_CHECK(PropPath(props) == PropContact::KnockDown);
	props["blocks_path"] = "unset";
	KT1_CHECK(PropPath(props) == PropContact::Default);
}

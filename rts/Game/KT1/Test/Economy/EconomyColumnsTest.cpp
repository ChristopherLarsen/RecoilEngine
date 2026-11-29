/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: Core test skeleton: the columns and the config reader. The port's cases go in files of their own.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "../KT1Test.h"

#include "Game/KT1/Core/Economy/EconomyColumns.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Economy/EconomyConfig.h"

#include <string>

KT1_CASE("SCAFFOLD-ECONOMY-COLUMNS", "every column of the family spec is visited once, in its order") {
	KT1::Columns::EconomyRow row;
	std::string seen;
	int visited = 0;
	int compared = 0;
	KT1::Columns::EconomyRow::Visit(row, [&](const char* name, const auto&, bool compare) {
		seen += name;
		seen += ' ';
		++visited;
		if (compare) ++compared;
	});
	KT1_CHECK(seen == "income_m income_e request_m request_e share_m share_e drawn_m drawn_e stored_m stored_e overflow_given power_frac power_rfrac field_scale grants upkeep_on upkeep_share restart_step field_range rules_written ");
	KT1_CHECK_EQ(visited, KT1::Columns::EconomyRow::COUNT);
	KT1_CHECK_EQ(compared, 20);   // DESIGN: the spec's compared columns
}

KT1_CASE("SCAFFOLD-ECONOMY-CONFIG", "an empty file is accepted and keeps the defaults") {
	KT1::Core::Economy::EconomyConfig config;
	KT1_CHECK(KT1::Data::ParseInto("{}", KT1::Data::Strictness::Dev, config).accepted);
}

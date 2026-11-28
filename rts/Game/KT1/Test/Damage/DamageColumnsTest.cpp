/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage: Core test skeleton: the columns and the config reader. The port's cases go in files of their own.
// KT1_SCAFFOLD generated from docs/engine/families/COMBAT.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/DamageColumns.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Core/Damage/DamageConfig.h"

#include <string>

KT1_CASE("SCAFFOLD-DAMAGE-COLUMNS", "every column of the family spec is visited once, in its order") {
	KT1::Columns::DamageRow row;
	std::string seen;
	int visited = 0;
	int compared = 0;
	KT1::Columns::DamageRow::Visit(row, [&](const char* name, const auto&, bool compare) {
		seen += name;
		seen += ' ';
		++visited;
		if (compare) ++compared;
	});
	KT1_CHECK(seen == "hit_result rule_hit dot_entries blast last_kill ");
	KT1_CHECK_EQ(visited, KT1::Columns::DamageRow::COUNT);
	KT1_CHECK_EQ(compared, 5);   // DESIGN: the spec's compared columns
}

KT1_CASE("SCAFFOLD-DAMAGE-CONFIG", "an empty file is accepted and keeps the defaults") {
	KT1::Core::Damage::DamageConfig config;
	KT1_CHECK(KT1::Data::ParseInto("{}", KT1::Data::Strictness::Dev, config).accepted);
}

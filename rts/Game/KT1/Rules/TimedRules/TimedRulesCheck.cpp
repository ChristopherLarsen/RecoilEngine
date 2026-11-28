/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/COMBAT.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "TimedRulesCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportTimedRulesColumns(int id, const Columns::TimedRulesRow& row) {
	Columns::TimedRulesRow::Visit(row, CheckColumns{Columns::TimedRulesRow::SYSTEM, id});
}

} // namespace KT1

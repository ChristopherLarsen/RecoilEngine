/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "EconomyRulesCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportEconomyRulesColumns(int id, const Columns::EconomyRulesRow& row) {
	Columns::EconomyRulesRow::Visit(row, CheckColumns{Columns::EconomyRulesRow::SYSTEM, id});
}

} // namespace KT1

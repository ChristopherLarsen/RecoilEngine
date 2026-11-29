/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "EconomyCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportEconomyColumns(int id, const Columns::EconomyRow& row) {
	Columns::EconomyRow::Visit(row, CheckColumns{Columns::EconomyRow::SYSTEM, id});
}

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/ORDERS.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "AMoveCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportAMoveColumns(int id, const Columns::AMoveRow& row) {
	Columns::AMoveRow::Visit(row, CheckColumns{Columns::AMoveRow::SYSTEM, id});
}

} // namespace KT1

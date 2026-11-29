/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "WrecksCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportWrecksColumns(int id, const Columns::WrecksRow& row) {
	Columns::WrecksRow::Visit(row, CheckColumns{Columns::WrecksRow::SYSTEM, id});
}

} // namespace KT1

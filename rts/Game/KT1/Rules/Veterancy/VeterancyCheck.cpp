/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Veterancy: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/COMBAT.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "VeterancyCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportVeterancyColumns(int id, const Columns::VeterancyRow& row) {
	Columns::VeterancyRow::Visit(row, CheckColumns{Columns::VeterancyRow::SYSTEM, id});
}

} // namespace KT1

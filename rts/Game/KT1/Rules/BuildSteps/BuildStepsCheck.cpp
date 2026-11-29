/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: a row's compared columns to the check helper.
// KT1_SCAFFOLD generated from docs/engine/families/ECON.spec.json by game-build tools/engine/kt1_scaffold.py.
// Do not edit: change the spec and run the generator again.

#include "BuildStepsCheck.h"

#include "Game/KT1/Host/CheckColumns.h"

namespace KT1 {

void ReportBuildStepsColumns(int id, const Columns::BuildStepsRow& row) {
	Columns::BuildStepsRow::Visit(row, CheckColumns{Columns::BuildStepsRow::SYSTEM, id});
}

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "SupComBuildSnap.h"
#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Sim/Units/UnitDef.h"

bool SupComBuildSnap::Fine(const UnitDef* def)
{
	if (def == nullptr)
		return false;
	const auto it = def->customParams.find("supcom_footprint_squares");
	return (it != def->customParams.end() && it->second == "1");
}

float SupComBuildSnap::Axis(float v, int size)
{
	// BLD-001 v10 R10: the footprint low edge snaps to the nearest square line; an edge exactly halfway goes to the even line
	return KT1::Core::Placement::SnapSquareLine(v, size);
}

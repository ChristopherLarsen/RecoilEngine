/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "SupComBuildSnap.h"
#include "Game/KT1/Core/Placement/DepositCells.h"
#include "Sim/Units/UnitDef.h"

#include <cstdlib>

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

int SupComBuildSnap::Skirt(const UnitDef* def, int facing, bool x, int size)
{
	if (def == nullptr)
		return size;
	const bool across = (facing & 1) != 0;   // east and west facings swap the axes
	const auto it = def->customParams.find((x != across) ? "place_x" : "place_z");
	if (it == def->customParams.end())
		return size;
	return KT1::Core::Placement::SnapSquares(size, std::strtof(it->second.c_str(), nullptr));
}

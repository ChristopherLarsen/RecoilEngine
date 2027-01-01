/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What a unit is, for a test: Is("T1-BLD-PD"), Is("T2-AIR-DRONE", Race::Human, 2).

#ifndef KT1_TEST_IDENT_H
#define KT1_TEST_IDENT_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

namespace KT1::Test {

using Core::Ident::Race;

inline Core::Ident::Unit Is(std::string_view kind, Race race = Race::Human, uint8_t variant = 1) {
	const auto k = Core::Ident::ReadKind(kind);
	return {race, k.domain, k.role, k.tier, variant};
}

} // namespace KT1::Test

#endif

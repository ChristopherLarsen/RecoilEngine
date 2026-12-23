/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Guard admission, DS-000061 and DS-000183. No engine include.

#pragma once

#include <string_view>

namespace KT1::Core::Orders {

// Parity: the original refuses a Guard aimed at the issuing unit itself, and a Guard on a unit that already
// guards the issuer, before any queue change (faf-re Sim.cpp ProcessIssuedUnitCommand). The target's guarded
// unit is its first non-internal order when that order is a Guard. guardOf returns the guarded id or -1.
template<class Queue, class Internal, class GuardOf>
bool GuardAdmits(int issuer, int target, const Queue& targetQueue, Internal internal, GuardOf guardOf) {
	if (target == issuer) return false;
	for (const auto& order : targetQueue) {
		if (internal(order)) continue;
		return guardOf(order) != issuer;
	}
	return true;
}

// A def counts as a factory for Guard when the engine builds units from it, except an engineering station: it has a
// yard map too, but the original's stations carry no FACTORY category. A mobile factory carries none either.
inline bool GuardFactory(bool factoryDef, std::string_view code) {
	const auto same = [](char c, char want) { return c == want || (want == '-' ? c == '_' : c == want - 'A' + 'a'); };
	constexpr std::string_view STATION = "-ENGSTN-";   // customParams.eco_code, as Core/EconomyRules/Tech.cpp reads it
	for (size_t i = 0; i + STATION.size() <= code.size(); ++i) {
		size_t n = 0;
		while (n < STATION.size() && same(code[i + n], STATION[n])) ++n;
		if (n == STATION.size()) return false;
	}
	return factoryDef;
}

// DS-000183, parity: a factory guards another factory only. Any other target, or none, is refused before the queue is
// touched (faf-re Sim.cpp ProcessIssuedUnitCommand).
constexpr bool FactoryGuardAdmits(bool issuerFactory, bool hasTarget, bool targetFactory) {
	return !issuerFactory || (hasTarget && targetFactory);
}

// OR2c, parity: a factory's Guard on a factory is refused when their build lists have nothing in common (faf-re Sim.cpp
// ProcessIssuedUnitCommand, the shared category); land, air and naval factories of one side share its engineers.
// Both are engine lists, menu place to unit name. A factory without a list is let in.
template<class Options>
bool SharesBuild(const Options& own, const Options& target) {
	if (own.empty() || target.empty()) return true;
	for (const auto& [place, name] : own)
		for (const auto& [at, other] : target)
			if (name == other) return true;
	return false;
}

} // namespace KT1::Core::Orders

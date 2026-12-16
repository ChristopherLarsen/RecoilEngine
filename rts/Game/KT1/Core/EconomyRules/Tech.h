/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, tech progression (eco_tech.lua, ported as it is; REQ ECO-013): each army's finished primary
// factories per domain, and whether a secondary factory is frozen for want of one of its tier. No engine include.

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Types.h"

namespace KT1::Core::EconomyRules::Tech {

enum class Role : uint8_t { None, Primary, Secondary };

constexpr int NO_DOMAIN = -1;

// what a unit def says, as the gadget reads it at load
struct DefInput {
	std::string code;                       // customParams.eco_code, else the def's name
	std::optional<std::string> role;        // customParams.tech_role
	std::optional<std::string> domain;      // customParams.tech_domain
	bool factory = false;                   // ud.isFactory
	float tier = 1;                         // customParams.tier, else eco_tier, else 1
};

struct DefTech {
	Role role = Role::None;
	int domain = NO_DOMAIN;
	float tier = 1;
};

// REQ ECO-013 R3/R4: a missing primary is temporary. A refusal must keep the queued order.
struct Creation { bool allow, drop; };
inline Creation Start(bool frozen, bool freeBuild, bool upgrading = false) {
	// The current plant is occupied. Keep orders for its replacement even with free construction.
	return upgrading || (frozen && !freeBuild) ? Creation{false, false} : Creation{true, true};
}

class Tech {
public:
	// nothing is kept; the defs are by unit def id
	void Reset(const std::vector<DefInput>& inputs);
	void Add(UnitId unit, int def, int team);           // a finished unit counts if it is a primary with a domain
	void Drop(UnitId unit, int def, int team);
	float Best(int team, int domain) const;             // the highest tier; 0: none
	// a secondary factory of this def and army without the primary it needs
	bool Frozen(int def, int team) const;
	float Tier(int def) const;

	int Domain(std::string_view name) const;            // NO_DOMAIN: no def names it
	const DefTech* Def(int def) const;

private:
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	int Intern(const std::string& name);

	std::vector<DefTech> defs;
	std::vector<std::string> domains;
	std::map<std::pair<int, int>, std::map<UnitId, float>> primaries;   // (team, domain) -> unit -> tier
};

} // namespace KT1::Core::EconomyRules::Tech

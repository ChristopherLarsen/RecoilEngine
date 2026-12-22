/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: tech progression (Tech.h).

#include "Tech.h"

#include <algorithm>

namespace KT1::Core::EconomyRules::Tech {

namespace {

// the code the roles are read from: upper case, every underscore a hyphen
std::string Normal(const std::string& code) {
	std::string out = code;
	for (char& c : out) {
		if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
		else if (c == '_') c = '-';
	}
	return out;
}

bool Has(const std::string& code, const char* part) { return code.find(part) != std::string::npos; }

} // namespace

void Tech::Reset(const std::vector<DefInput>& inputs) {
	defs.assign(inputs.size(), DefTech{});
	domains.clear();
	primaries.clear();
	for (size_t i = 0; i < inputs.size(); ++i) {
		const DefInput& in = inputs[i];
		const std::string code = Normal(in.code);
		// REQ ECO-013 R3, SPC-008 R2: static builders with a yard map also pass IsFactoryUnit().
		// Neither a drone station nor a deputy command gate unlocks land production.
		const bool factory = Has(code, "FAC-") || (in.factory && !Has(code, "-ENGSTN-") && !Has(code, "-GATE-"));
		DefTech& d = defs[i];
		d.tier = in.tier;
		d.mobile = in.mobile;
		d.engineer = in.mobile && Has(code, "-ENG-");
		if (in.role) {
			if (*in.role == "primary") d.role = Role::Primary;
			else if (*in.role == "secondary") d.role = Role::Secondary;
		} else if (factory) {
			d.role = Has(code, "SFAC-") ? Role::Secondary : Role::Primary;
		}
		if (in.domain) d.domain = Intern(*in.domain);
		else if (factory) d.domain = Intern(Has(code, "AIR") ? "air" : (Has(code, "NAV") ? "sea" : "land"));
	}
}

int Tech::Intern(const std::string& name) {
	const int found = Domain(name);
	if (found != NO_DOMAIN) return found;
	domains.push_back(name);
	return static_cast<int>(domains.size()) - 1;
}

int Tech::Domain(std::string_view name) const {
	const auto it = std::find(domains.begin(), domains.end(), name);
	return it == domains.end() ? NO_DOMAIN : static_cast<int>(it - domains.begin());
}

const DefTech* Tech::Def(int def) const {
	return (def >= 0 && static_cast<size_t>(def) < defs.size()) ? &defs[def] : nullptr;
}

void Tech::Add(UnitId unit, int def, int team) {
	const DefTech* d = Def(def);
	if (d == nullptr || d->role != Role::Primary || d->domain == NO_DOMAIN) return;
	primaries[{team, d->domain}][unit] = d->tier;
}

void Tech::Drop(UnitId unit, int def, int team) {
	const DefTech* d = Def(def);
	if (d == nullptr || d->domain == NO_DOMAIN) return;
	const auto it = primaries.find({team, d->domain});
	if (it != primaries.end()) it->second.erase(unit);
}

float Tech::Best(int team, int domain) const {
	float best = 0;
	const auto it = primaries.find({team, domain});
	if (it == primaries.end()) return best;
	for (const auto& [unit, tier] : it->second) best = std::max(best, tier);
	return best;
}

namespace {
std::string_view FactionOf(std::string_view domain) {
	const size_t dash = domain.rfind('-');
	return dash == std::string_view::npos ? std::string_view{} : domain.substr(dash + 1);
}
} // namespace

float Tech::BestOfFaction(int team, int domain) const {
	if (domain < 0 || static_cast<size_t>(domain) >= domains.size()) return 0;
	float best = 0;
	for (size_t i = 0; i < domains.size(); ++i) {
		if (FactionOf(domains[i]) == FactionOf(domains[static_cast<size_t>(domain)])) best = std::max(best, Best(team, static_cast<int>(i)));
	}
	return best;
}

bool Tech::MayBuild(int factory, int product, int team) const {
	constexpr float LIMITED_FROM = 2, LIMITED_TO = 3;   // PARITY:BP2c TECH2 and TECH3; tier 1 and experimentals are never barred
	const DefTech* f = Def(factory);
	const DefTech* p = Def(product);
	if (f == nullptr || p == nullptr || f->role != Role::Secondary || !p->mobile || p->tier < LIMITED_FROM || p->tier > LIMITED_TO) return true;
	return Best(team, f->domain) >= p->tier || (p->engineer && BestOfFaction(team, f->domain) >= p->tier);
}

// a secondary without a domain finds no primary, so it stays frozen (as the Lua: correction note C-ECO-R2)
bool Tech::Frozen(int def, int team) const {
	const DefTech* d = Def(def);
	if (d == nullptr || d->role != Role::Secondary) return false;
	return Best(team, d->domain) < d->tier;
}

float Tech::Tier(int def) const {
	const DefTech* d = Def(def);
	return d != nullptr ? d->tier : 1.0f;
}

} // namespace KT1::Core::EconomyRules::Tech

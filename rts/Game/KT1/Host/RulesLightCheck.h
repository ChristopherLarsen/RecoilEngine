/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 check mode of the rules' savings (match option kt1ruleslight 8): how much was compared, so that a match without any sight mark, sonar
// or cloak field cannot pass for a proof. Every ten seconds one line (IntelCoverage::Begin):
//   [KT1Light] rules f= marks= counted= beside= asks= yes=<by kind, NAMES> changes= sonars= cloaks= looks= moves= bad=
// Only counted with 8 on. Nothing synced reads any of this.

#ifndef KT1_HOST_RULES_LIGHT_CHECK_H
#define KT1_HOST_RULES_LIGHT_CHECK_H

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace KT1::RulesLightCheck {

constexpr std::array<std::string_view, 11> NAMES{"jam_field", "cloak_field", "omni", "water_vision", "stealth_radar", "stealth_sonar", "radar",
	"radar_leave", "sonar", "vision", "vision_leave"};

struct Counts {
	std::atomic<int64_t> marks{0};     // sight marks left out (kt1ruleslight 1)
	std::atomic<int64_t> counted{0};   // those the plain way would have counted as a structure at all
	std::atomic<int64_t> beside{0};    // structures beside them that were compared
	std::atomic<int64_t> asks{0};      // questions answered by a look (2)
	std::array<std::atomic<int64_t>, NAMES.size()> yes{};
	std::atomic<int64_t> changes{0};   // sources taken over alone (4)
	std::atomic<int64_t> looks{0};     // looks for traffic ahead (16)
	std::atomic<int64_t> moves{0};     // circles that changed their squares (32)
	std::atomic<int64_t> bad{0};
};
inline Counts counts;

inline void Asked(std::string_view kind, bool seen) {
	++counts.asks;
	if (!seen) return;
	for (size_t k = 0; k < NAMES.size(); ++k)
		if (NAMES[k] == kind) ++counts.yes[k];
}

constexpr int64_t SAID = 200;   // DESIGN: differences logged one by one; the rest are only counted
inline bool Say() { return ++counts.bad <= SAID; }

inline std::string YesText() {
	std::string out;
	for (size_t k = 0; k < NAMES.size(); ++k) out += (k == 0 ? "" : ",") + std::string(NAMES[k]) + ":" + std::to_string(counts.yes[k].load());
	return out;
}

} // namespace KT1::RulesLightCheck

#endif

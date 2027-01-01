/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: the sums of a traced run's bookings, by kind and by what booked them (docs/engine/rules/economy.md; the game's
// tools/parity/eco_scale.py reads them out of the log). Dev only: nothing reads it back. No engine include.

#ifndef KT1_CORE_ECONOMY_TALLY_H
#define KT1_CORE_ECONOMY_TALLY_H

#include <cstdint>
#include <map>
#include <string>
#include <utility>

#include "Game/KT1/Core/Economy/EconomyTrace.h"

namespace KT1::Core::Economy {

class Tally {
public:
	// `who`: the unit's def name, or the army's place
	void Count(const Input& in, const std::string& who) {
		switch (in.op) {
			case Op::Finished:
				Add("make", who, in.def.production);
				Add("own-make", who, in.def.engineMake);
				Add("upkeep", who, in.def.upkeep);
				Add("make-limit", who, in.def.productionCap);
				break;
			case Op::Extra: Add("extra", who, in.amount); break;
			case Op::Upkeep: Add("upgrade-upkeep", who, in.amount); break;
			case Op::Request: Add("request-of-" + std::to_string(in.consumer), who, in.amount); break;
			case Op::Gain: Add("gain", who, in.amount); break;
			default: break;
		}
	}
	void Add(const std::string& kind, const std::string& who, Amounts a) {
		if (a.m == 0 && a.e == 0) return;
		Sum& s = sums[{kind, who}];
		s.m += a.m, s.e += a.e, s.rows++, s.said = false;
	}
	// say(kind, who, m, e, rows) for every sum that changed since the last call
	template<class Fn> void Say(Fn&& say) {
		for (auto& [key, s]: sums) {
			if (s.said) continue;
			s.said = true;
			say(key.first, key.second, s.m, s.e, s.rows);
		}
	}

private:
	struct Sum {
		double m = 0, e = 0;   // not simulation: a dev figure only
		uint64_t rows = 0;
		bool said = false;
	};
	std::map<std::pair<std::string, std::string>, Sum> sums;
};

} // namespace KT1::Core::Economy

#endif

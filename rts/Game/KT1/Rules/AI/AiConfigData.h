/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: data/kt1/ai.json, the opponent's role tables. Engine-free.

#ifndef KT1_RULES_AI_CONFIG_DATA_H
#define KT1_RULES_AI_CONFIG_DATA_H

#include <string>
#include <vector>

#include "Game/KT1/Core/AI/AiTypes.h"
#include "Game/KT1/Data/Schema.h"

namespace KT1::AIRules {

// what the file holds; every list is empty without it (an opponent that picks no army units)
struct ConfigData {
	struct Share { std::string role; float share = 0; };
	struct Role { std::string cls, role; };
	struct Counter { std::string threat; std::vector<Share> weights; };
	std::vector<Role> roles;
	std::vector<std::string> army;
	std::vector<Share> base;
	std::vector<Counter> counter;

	void Describe(Data::Schema& s) {
		s.List("roles", roles, [](Data::Schema& e, Role& r) {
			e.Field("class", r.cls);
			e.Field("role", r.role);
		});
		s.Field("army", army);
		Shares(s, "base", base);
		s.List("counter", counter, [](Data::Schema& e, Counter& c) {
			e.Field("threat", c.threat);
			Shares(e, "weights", c.weights);
		});
	}

	void Apply(Core::AI::Config& c) const {
		c.roles.clear();
		for (const Role& r : roles) c.roles[r.cls] = r.role;
		c.army = army;
		c.base = MixOf(base);
		c.counter.clear();
		for (const Counter& k : counter) c.counter[k.threat] = MixOf(k.weights);
	}

private:
	static void Shares(Data::Schema& s, const char* key, std::vector<Share>& out) {
		s.List(key, out, [](Data::Schema& e, Share& x) {
			e.Field("role", x.role);
			e.Field("share", x.share, Data::AtLeast(0));
		});
	}
	static Core::AI::Mix MixOf(const std::vector<Share>& list) {
		Core::AI::Mix out;
		for (const Share& x : list) out[x.role] = x.share;
		return out;
	}
};

} // namespace KT1::AIRules

#endif

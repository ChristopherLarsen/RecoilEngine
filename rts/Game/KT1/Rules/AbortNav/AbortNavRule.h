/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule AbortNav: the rule class, shared by its files (KT1AbortNav.cpp says what it does).

#ifndef KT1_RULES_ABORTNAV_RULE_H
#define KT1_RULES_ABORTNAV_RULE_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/AbortNav/AbortNavState.h"
#include "Game/KT1/KT1Rule.h"

class CUnit;

namespace KT1 {

class AbortNav : public Rule {
public:
	AbortNav();
	void Start() override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	bool PlayerMessage(const std::string& msg, int player) override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::AbortNav::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static AbortNav* Find();   // the running rule, else nullptr

	// the sim AbortNavigation: abort the eligible units of `ids` for `player` (its team checked);
	// returns how many were aborted; 0: refused (none eligible, or the guard refused)
	int32_t Abort(const std::vector<int32_t>& ids, int32_t player);
	void Frame(int32_t f);   // the automatic transport drop

	Core::AbortNav::State state;

private:
	void Refocus(const std::vector<int32_t>& sorted);
};

} // namespace KT1

#endif

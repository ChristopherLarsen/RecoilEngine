/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Exp: the rule class, shared by its files (KT1Exp.cpp says what it does).

#ifndef KT1_RULES_EXP_RULE_H
#define KT1_RULES_EXP_RULE_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Exp/ExpState.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"

class CUnit;

namespace KT1 {

class Exp : public Rule {
public:
	Exp();
	void Start() override;
	void PushLua(lua_State* L) override;
	uint32_t SaveVersion() const override { return Core::Exp::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	void LoadConfig(const LuaTable& cfg) override;
	void ConfigValues(Data::Values& v) const override;
	static Exp* Find();   // the running rule, else nullptr

	bool Allow(int32_t u, int32_t def, int32_t cmd, const std::vector<float>& params, bool shift);
	bool AllowCreation(int32_t def, int32_t builder, const std::vector<float>& site);
	void Created(int32_t u, int32_t def, int32_t builder);
	void Finished(int32_t u, int32_t def, int32_t team);
	void Destroyed(int32_t u, int32_t def, int32_t team, bool removed, bool reclaimed);
	void Frame(int32_t f);

	Core::Exp::State state;
	std::vector<Doors::Note> notes;

private:
	void Make(const Core::Exp::Due& d);
	void Orders();
	void Beam(int32_t f, Core::Exp::Live& r, const CUnit& u);
	float MU = 0;
	int32_t FPS = 1;
};

} // namespace KT1

#endif

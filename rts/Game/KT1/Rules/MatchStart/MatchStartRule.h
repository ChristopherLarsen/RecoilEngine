/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: the rule class, shared by its files (KT1MatchStart.cpp says what it does).

#ifndef KT1_RULES_MATCHSTART_RULE_H
#define KT1_RULES_MATCHSTART_RULE_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/MatchStart/StartLayout.h"
#include "Game/KT1/Core/MatchStart/StartState.h"
#include "Game/KT1/KT1Rule.h"

namespace KT1 {

struct StartArmy {                   // what its gadget reads of one army
	int32_t team = 0, unit = -1, factory = -1, generator = -1, extractor = -1;   // unit defs, -1: none; the last three: the start base's
};

class MatchStart : public Rule {
public:
	MatchStart();
	void Start() override;
	void PushLua(lua_State* L) override;
	void LuaPasses(std::vector<LuaPass>& out) const override;    // StartPasses.cpp
	void RunPass(const std::string& pass, int f) override;
	int PassCallIn(const std::string& pass, const std::string& callin, lua_State* L, int first) override;
	void OptionLayout();                                         // the options' layout, and its values again after a test's
	uint32_t SaveVersion() const override { return Core::MatchStart::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static MatchStart* Find();   // the running rule, else nullptr

	// the layout (mch_start): the armies in team order; spec without points
	Core::MatchStart::Layout MakeLayout(Core::MatchStart::Spec spec);
	int32_t Prebuilt(int32_t team, const std::vector<int32_t>& defs);   // R7: how many were made
	bool ProtectCentre(int32_t team, float& x, float& z) const;   // the no-rush circle's centre (spawn + the map's offset); false: no spot
	bool Allow(int32_t team, int32_t cmd, const std::vector<float>& params) const;   // R9
	// the armies (game_spawn): where each starts, then its units
	void Positions(const std::string& mode, const std::vector<int32_t>& chosen, const std::vector<Core::MatchStart::Place>& spots);   // chosen: team, spot from 0
	int32_t Spawn(const StartArmy& army, bool base, const std::vector<Core::MatchStart::Point>& points);   // the unit, -1: none

	Core::MatchStart::State state;

private:
	void Begin();                                                // once: the final layout, the prebuilt units
	void SpawnAll();
	std::vector<std::vector<std::string>> PrebuiltLists(size_t points) const;
	std::vector<int32_t> Teams() const;   // without the neutral one, ascending
	void Base(const StartArmy& army, float x, float z, const std::vector<Core::MatchStart::Point>& points);
	// PARITY:15-060 the map's no-rush offsets by start point (from 1, index point - 1), elmos; read from the map list at
	// every Initialize, so not saved
	std::vector<Core::MatchStart::Place> protectOffsets;
};

} // namespace KT1

#endif

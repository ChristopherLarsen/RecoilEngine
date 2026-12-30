/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule MatchStart: the rule class, shared by its files (KT1MatchStart.cpp says what it does).

#ifndef KT1_RULES_MATCHSTART_RULE_H
#define KT1_RULES_MATCHSTART_RULE_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/MatchStart/Seats.h"
#include "Game/KT1/Rules/MatchStart/MatchStartApi.h"
#include "Game/KT1/Core/MatchStart/NoRush.h"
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
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	void OptionLayout();                                         // the options' layout, and its values again after a test's
	uint32_t SaveVersion() const override { return Core::MatchStart::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;
	static MatchStart* Find();   // the running rule, else nullptr

	// the layout (mch_start): the armies in team order; spec without points
	Core::MatchStart::Layout MakeLayout(Core::MatchStart::Spec spec);
	// R7: how many were made. at: where, else the army's start
	int32_t Prebuilt(int32_t team, const std::vector<int32_t>& defs, const Core::MatchStart::Place* at = nullptr);
	uint32_t MinLoadVersion() const override { return 1; }
	static std::vector<Core::MatchStart::Seat> Further();   // the further players of each common army (Core/MatchStart/Seats.h)
	bool Circle(int32_t team, Core::MatchStart::NoRush& out) const;   // the no-rush circle: the spawn + the map's offset, the match's radius; false: no spot
	bool Allow(int32_t team, int32_t cmd, const std::vector<float>& params) const;   // R9
	// the armies (game_spawn): where each starts, then its units
	// the unit, -1: none. at: where, else the army's start
	int32_t Spawn(const StartArmy& army, bool base, const std::vector<Core::MatchStart::Point>& points, const Core::MatchStart::Place* at = nullptr);

	Core::MatchStart::State state;

private:
	friend std::vector<MatchStartApi::FurtherStart> MatchStartApi::FurtherStarts(int32_t team);
	void Begin();                                                // once: the final layout, the prebuilt units
	void SpawnAll();
	std::vector<Core::MatchStart::Seated> seated;   // made with the layout: their spawn and their start plaques
	// Only needed during setup. Saves already contain assigned and spawned positions.
	Core::MatchStart::LayoutSeed layoutSeed;
	std::vector<std::vector<std::string>> PrebuiltLists(size_t points) const;
	bool Civilian(int32_t team) const;
	std::vector<int32_t> Teams() const;   // playable armies only, ascending
	void Base(const StartArmy& army, float x, float z, const std::vector<Core::MatchStart::Point>& points);
	// PARITY:15-060 the map's no-rush circle; read from the map list at every Initialize, so not saved
	Core::MatchStart::NoRushMap noRushMap;
};

} // namespace KT1

#endif

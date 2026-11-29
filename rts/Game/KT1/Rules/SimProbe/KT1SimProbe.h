/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: SimProbe, the sim host's test system (KT1SimProbe.cpp has the header). Shared by its two .cpp files.

#ifndef KT1_SIM_PROBE_H
#define KT1_SIM_PROBE_H

#include <array>
#include <cstdint>
#include <vector>

#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Core/SimHost/Phase.h"
#include "Game/KT1/Core/SimProbe/SimProbeCore.h"

namespace KT1 {

struct SimContext;

namespace SimProbe {

// The native Allow* validators, in AllowChain's order.
enum class Veto : uint8_t { Command, Creation, Transfer, BuildStep, CaptureStep, FeatureStep, Target, PreDamage, Count };

constexpr size_t VETOES = static_cast<size_t>(Veto::Count);

class SimProbeRule : public Rule {
public:
	SimProbeRule();

	void LoadConfig(const LuaTable& cfg) override;   // game setup: registers phases, validators and synced state
	void PushLua(lua_State* L) override;             // KT1SimProbeLua.cpp
	// LUA-FREE H07 test pass at Lua layer 0: what a layer -5 gadget set this frame, times 10 plus 1, for a layer 5 gadget
	void LuaPasses(std::vector<LuaPass>& out) const override {
		out.push_back({"SimProbe layer +pass", 0, {}});
		out.push_back({"SimProbe layer +ask", 0, {"AllowCommand"}});   // H07 call-in case: counts the commands it is asked about
	}
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;   // KT1SimProbeLua.cpp
	int askCount = 0, askDeny = -1;   // AllowCommand asks seen; a cmdID it answers no to (-1: none)
	void RunPass(const std::string& name, int frame) override { layerOut = layerIn * 10 + 1; layerFrame = frame; }   // DESIGN: a value no gadget writes
	int layerIn = 0, layerOut = 0, layerFrame = -1;
	bool CheckMode() const { return SwitchMode() == Mode::Check; }

	Core::SimProbe::State state;
	// check mode only, until the Lua twin takes them
	std::vector<Core::SimHost::Event> stream;        // every event, as raised
	std::vector<int32_t> commands;                   // (unit id, command id) the command validator saw
	std::array<uint64_t, Core::SimHost::PHASES> seen{};   // events each phase's reader has had
	std::array<uint64_t, VETOES> asked{};            // calls each validator has had
	int denyCommand = 0;                             // the one command id the probe refuses (0: none)
	uint64_t dropped = 0;                            // check-mode records nobody took

private:
	void RegisterPhases();
	void RegisterValidators();
	void FrameStart(const SimContext& c);
	void TryWrites(const SimContext& c, int unitID);
	void Count(const SimContext& c);
	bool Traced();
	void TraceEvent(const Core::SimHost::Event& e);
	void TraceCommand(int unitID, int commandID);
	bool traceStarted = false;
	void Report(int frame);

	int reportEvery = 1;
	bool tried = false;   // the check-mode order and display event
};

} // namespace SimProbe
} // namespace KT1

#endif

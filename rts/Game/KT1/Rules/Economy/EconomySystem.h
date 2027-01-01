/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy, the adapter's own header (the family's other systems use EconomyApi.h): the system's state around the Core
// settle step, the engine's facts and writes, and the Lua bridge.

#ifndef KT1_RULES_ECONOMY_SYSTEM_H
#define KT1_RULES_ECONOMY_SYSTEM_H

#include <array>
#include <cstdint>
#include <vector>

#include "EconomyApi.h"
#include "Game/KT1/Core/Economy/EconomyConfig.h"
#include "Game/KT1/Core/Economy/EconomyStep.h"
#include "Game/KT1/Core/Economy/EconomyTally.h"
#include "Game/KT1/Core/Economy/EconomyTrace.h"

class CUnit;

namespace KT1::Economy {

constexpr char NAME[] = "Economy";
constexpr ConsumerId LUA_CONSUMER = 0;           // a request of the Lua that still runs: Step hands its grant back

// what Lua knows and the engine does not, handed in before a step (EconomyBridge.h Facts, SetValues)
struct LuaFacts {
	std::vector<uint8_t> free;                   // per team: GG.FixedBuild
	std::vector<int8_t> overflow;                // per team: MATCH's switch; below 0: none
	bool overflowDefault = true;
};

class EngineWorld: public Core::Economy::World {
public:
	explicit EngineWorld(const LuaFacts& facts): facts(facts) {}
	bool Upgrading(int32_t unit) const override;
	bool Paused(int32_t unit) const override;
	int32_t Payer(const Core::Economy::Request& r) const override;
	bool Active(int32_t unit) const override;
	int32_t Team(int32_t unit) const override;
	bool Free(int32_t team) const override;
	bool Human(int32_t team) const override;
	float IncomeScale(int32_t team) const override;
	Core::Economy::Amounts Stored(int32_t team) const override;
	Core::Economy::Amounts Storage(int32_t team) const override;
	Core::Economy::Amounts Lost(int32_t team) const override;
	bool Passes(int32_t team) const override;
	bool Takes(int32_t from, int32_t to) const override;

private:
	const LuaFacts& facts;
};

struct Consumer {
	void* self = nullptr;
	GrantFn grant = nullptr;
};

class System {
public:
	explicit System(const Core::Economy::EconomyConfig& config): config(config), world(facts) {}

	void Start();                                // unit defs and teams are known
	void Reset();                                // the Lua side was loaded afresh: no unit, request or total is kept
	bool Checking() const;

	// the unit call-ins, forwarded by game_eco.lua's stub in its own order
	void Created(const CUnit& unit);
	void Finished(const CUnit& unit);
	void Destroyed(int unit);

	void SetValues(float windowSeconds, float fieldRestartSeconds, float stallRestartSeconds);
	void Request(int team, Core::Economy::Amounts amount, ConsumerId consumer, int unit, uint32_t tag);
	uint32_t NextHandle() { return handle = Core::Economy::NextHandle(handle); }

	// runs the settle to the next grant owed to Lua. True: `out` is it. False: the settle is done and written.
	bool Step(Core::Economy::Grant& out);
	void Done(bool ok);

	// the one way Core is changed between settles: applied, and recorded when the run is traced
	void Do(const Core::Economy::Input& in);
	// an input of `op` about `unit`
	static Core::Economy::Input Change(Core::Economy::Op op, int unit);
	void Gain(int team, Core::Economy::Resource resource, float amount);

	void SetBase(int team, Core::Economy::Amounts storage);

	ConsumerId AddConsumer(void* self, GrantFn grant);

	// a saved game (LUA-FREE H06): the Lua facts, the handle the restored Lua's closures are keyed by, and the settle state
	// (Core/Economy/EconomySave.h). Consumers, defs and the config are rebuilt by Start.
	void Save(Core::Registry::Writer& out) const;
	bool Load(Core::Registry::Reader& in);

	Core::Economy::EconomyStep& Core() { return step; }
	LuaFacts& Facts() { return facts; }
	const EngineWorld& World() const { return world; }

private:
	void Close();
	void RecordOpen();
	void RecordClose();
	void Record(const char* column);
	void CountTraced(const Core::Economy::Input& in);
	void SayTally();
	void WriteStores();
	void WriteFields();
	void WriteParams();
	void Report();

	const Core::Economy::EconomyConfig& config;
	LuaFacts facts;
	EngineWorld world;
	Core::Economy::EconomyStep step;
	Core::Economy::Snapshot taken;                // the world as a settle's trace row holds it
	Core::Trace::Bytes bytes;                     // the trace row under way
	Core::Economy::Tally tally;                   // a traced run's sums
	std::vector<Core::Economy::DefEconomy> defs;  // by unit def id
	std::vector<float> buildSpeed;                // by unit def id; 0: not a builder
	std::vector<Consumer> consumers;
	uint32_t handle = 0;
	Core::Economy::StepValues initial;            // the config's values
	int stepsPerHud = 1;
};

// the running system: nullptr when it is off. Live() also leaves it nullptr in check mode (Lua owns the state then).
System* Running();
System* Live();

} // namespace KT1::Economy

#endif

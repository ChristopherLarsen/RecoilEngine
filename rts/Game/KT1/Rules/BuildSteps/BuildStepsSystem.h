/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps, the adapter's own header (other systems use BuildStepsApi.h): the system's state around the Core walk,
// the engine's answers and writes (the walk's World), and the Lua bridge.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "BuildStepsApi.h"
#include "Game/KT1/Core/BuildSteps/BuildStepsConfig.h"
#include "Game/KT1/Core/BuildSteps/Replay.h"
#include "Game/KT1/Core/BuildSteps/Walk.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"

class CUnit;

namespace KT1::BuildSteps {

constexpr char NAME[] = "BuildSteps";

namespace CB = Core::BuildSteps;

// what the walk reads from the engine and writes to it. Every write asks MayWrite().
class EngineWorld: public CB::World {
public:
	void SetConsumer(Economy::ConsumerId id) { consumer = id; }

	CB::UnitFacts Unit(CB::UnitId unit) override;
	CB::CaptureCargo CargoOf(CB::UnitId unit) override;
	CB::HeldCargo HoldCargo(CB::UnitId transport, int32_t team) override;
	void BoardCargo(CB::UnitId successor, const CB::HeldCargo& held) override;
	bool Allied(int32_t team, int32_t other) override;
	CB::Place Where(CB::UnitId unit) override;
	CB::UnitId Building(CB::UnitId unit) override;
	bool Paused(CB::UnitId unit) override;
	bool Queued(CB::UnitId factory) override;
	bool HasOrders(CB::UnitId unit) override;
	CB::Guards GuardsOf(CB::UnitId unit) override;
	CB::CommandFacts Order(CB::UnitId unit) override;
	CB::FeatureFacts Feature(int32_t feature) override;
	CB::Amounts Stored(int32_t team) override;
	CB::Amounts Storage(int32_t team) override;
	float TeamValue(int32_t team, CB::Param param) override;
	void Near(const Core::Placement::Rect& rect, std::vector<CB::NearUnit>& out) override;

	CB::ShieldWork ShieldOf(CB::UnitId unit) override;
	void RepairShield(CB::UnitId unit, float amount) override;
	CB::FuelWork FuelOf(CB::UnitId unit) override;
	bool HelpsUpgrade(CB::UnitId builder, CB::UnitId target) override;
	void Refuel(CB::UnitId unit, float seconds) override;
	void SetHealth(CB::UnitId unit, float health) override;
	void SetBuild(CB::UnitId unit, float health, float progress) override;
	void SetMaxHealth(CB::UnitId unit, float health) override;
	void SetCapture(CB::UnitId unit, float progress) override;
	void Destroy(CB::UnitId unit) override;
	void ReclaimCue(CB::UnitId builder, int32_t target, bool feature) override;
	void DestroyReclaimed(CB::UnitId unit) override;
	CB::UnitId Create(int32_t def, const CB::Place& place, int32_t facing, int32_t team) override;
	bool MayCreate(int32_t def, int32_t team) override;
	void DestroyFeature(int32_t feature) override;
	void SetFeature(int32_t feature, CB::Amounts left, float progress, CB::Amounts maxima) override;
	CB::Amounts BuildFactors(CB::UnitId unit) override;
	void Request(int32_t team, CB::Amounts amount, CB::UnitId unit, uint32_t tag) override;
	void Gain(int32_t team, CB::Amounts amount) override;
	void ReclaimOrder(CB::UnitId builder, int32_t feature) override;
	void EndCapture(CB::UnitId captor, CB::UnitId target) override;
	void Reclaimed(CB::UnitId builder, float metal, float energy) override;
	void UnitValue(CB::UnitId unit, CB::Param param, float value) override;
	void SetTeamValue(int32_t team, CB::Param param, float value, bool allied) override;
	void Rolled(const CB::RollLine& line) override;
	void Note(CB::Column column, int32_t id, int32_t index, float value) override;

private:
	Economy::ConsumerId consumer = 0;
};

class System {
public:
	explicit System(const CB::BuildStepsConfig& config);

	void Start();                                  // unit defs and teams are known
	void Reset();                                  // the Lua side was loaded afresh: nothing is kept
	bool Checking() const;
	void Save(Core::Registry::Writer& out) const;
	bool Load(Core::Registry::Reader& in, uint32_t version);   // false: the saved game is refused

	// the one way the walk is changed from outside: applied, and recorded when the run is traced
	void Do(const CB::Input& in);
	static CB::Input Change(CB::Op op, int unit);
	bool Step(CB::Pending& out);
	void Grant(uint32_t tag, float share, int frame);
	bool AllowCommand(const CB::CommandAsk& ask);
	bool AllowCreation(const CB::CreationAsk& ask);

	CB::Walk& Core() { return walk; }
	const CB::Walk& Core() const { return walk; }
	// the defs with this eco code (customParams.eco_code), and the def of this unit name; for the Lua's tables
	std::span<const int> DefsOfCode(const std::string& code) const;
	int DefOfName(const std::string& name) const;
	std::span<const StepEvent> Events();           // BuildStepsApi.h

private:
	CB::World& Seen();                             // the engine's World, through the recorder when traced
	void Send();

	const CB::BuildStepsConfig& config;
	EngineWorld engine;
	CB::Recorder recorder;
	CB::Walk walk;
	Core::Trace::Bytes bytes;                      // the trace row under way
	std::vector<CB::DefFacts> defs;                // by unit def id
	std::vector<std::pair<std::string, std::vector<int>>> codes;
	std::vector<StepEvent> events;                 // Events()' answer
	Economy::ConsumerId consumer = 0;              // 0: not yet registered
	bool ready = false;                            // Reset was called
};

std::vector<CB::DefFacts> ReadDefs();              // BuildStepsDefs.cpp
bool Paused(const CUnit& unit);                    // REQ ORD-008 R2

// the running system: nullptr when it is off. Live() also leaves it nullptr in check mode (Lua owns the state then).
System* Running();
System* Live();

} // namespace KT1::BuildSteps

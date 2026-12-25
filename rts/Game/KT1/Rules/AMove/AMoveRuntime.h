/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove: the running system, shared by the rule (KT1AMove.cpp), its engine Port (AMoveWorld.cpp), the family calls
// (AMoveApi.cpp) and the Lua table (AMoveBridge.cpp). Not for other systems (AMoveApi.h).

#ifndef KT1_RULES_AMOVE_RUNTIME_H
#define KT1_RULES_AMOVE_RUNTIME_H

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "Game/KT1/Core/AMove/AMoveStep.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"

namespace KT1::AMove {

// the walk's questions and orders, answered by the engine: families Orders (queues, orders, own steps) and COMBAT
// (TargetingApi.h), the sight bits the intel rules set, the quad field and the pathfinder
class EnginePort final : public Core::AMove::Port {
public:
	using UnitId = Core::AMove::UnitId;

	void LookAhead(std::span<const Core::AMove::AheadAsk> asks) override;
	bool Valid(UnitId unit) override;
	bool Position(UnitId unit, float& x, float& z) override;
	float Height(UnitId unit) override;
	const Core::Orders::DefFacts& Facts(UnitId unit) override;
	std::int32_t AllyOf(UnitId unit) override;
	bool HoldsFire(UnitId unit) override;
	Core::AMove::FrontOrder Front(UnitId unit) override;
	Core::AMove::StepOrder OwnStepOf(UnitId unit) override;
	std::int32_t ScanSteps(UnitId unit) override;

	Core::AMove::Engaged Engage(UnitId unit, UnitId target, bool noLine, std::int32_t onlyWeapon) override;
	Core::AMove::EngagedPair Engage2(UnitId unit, UnitId target) override;
	bool BestKey(UnitId unit, UnitId target, std::int32_t& group, std::int32_t& rank) override;

	void Seen(std::int32_t ally, std::vector<Core::AMove::SeenUnit>& out) override;
	bool UnderWater(Core::AMove::UnitId unit) override;
	bool Wall(Core::AMove::UnitId unit) override;
	Core::AMove::Sight SightOf(std::int32_t ally, UnitId enemy) override;
	Core::MatchStart::NoRush PickArea(UnitId unit) override;

	void Friends(UnitId builder, float x, float z, float radius, std::vector<Core::AMove::Friend>& out) override;
	void Wrecks(float x, float z, float radius, std::vector<Core::AMove::Wreck>& out) override;
	void Path(UnitId unit, const Core::AMove::Goal& goal, std::vector<Core::AMove::Point>& out) override;

	void MoveGoal(UnitId unit, float x, float z, float radius) override;
	void DriveTo(UnitId unit, const Core::AMove::Goal& goal) override;
	void RemoveOrder(UnitId unit, std::uint32_t tag) override;
	bool WaitsForFormation(UnitId unit) override;
	bool HeldByScript(UnitId unit) override;
	bool Driving(UnitId unit) override;
	bool InFormation(UnitId unit) override;
	void DropOwnStep(UnitId unit) override;
	void InsertStep(UnitId unit, Core::Orders::OwnKind kind, std::int32_t target) override;
	bool SetMaxSpeed(UnitId unit, float speed) override;
	void ShowMode(UnitId unit, Core::AMove::Mode mode, UnitId target) override;

private:
	// the answers found for a walk before it (LookAhead), one for each ask
	struct Ahead {
		UnitId unit = Core::Orders::NO_UNIT;
		Core::AMove::FrontOrder front;
		UnitId target = Core::Orders::NO_UNIT;   // NO_UNIT: the fight was not looked at
		std::int32_t only = 0;
		Core::AMove::Engaged reach;              // without the line of fire
		bool lineRead = false;
		Core::AMove::Engaged line;
	};
	Ahead AnswerOf(const Core::AMove::AheadAsk& ask, bool guns);
	const Ahead* AheadOf(UnitId unit);
	Core::AMove::Engaged EngageNow(UnitId unit, UnitId target, bool noLine, std::int32_t onlyWeapon);
	Core::AMove::FrontOrder FrontNow(UnitId unit);
	std::vector<Ahead> ahead;
	std::size_t aheadAt = 0;
	UnitId asking = Core::Orders::NO_UNIT;
};

struct Runtime {
	Core::Orders::AMoveConfig config;
	Core::AMove::State state;
	Core::AMove::Params params;
	Core::AMove::Scratch scratch;
	EnginePort port;
	std::vector<std::int32_t> own;   // the tasks' units the family holds a step for
	bool ready = false;
};

void Install(const Core::Orders::AMoveConfig& config);   // game setup, system on
void Uninstall();
// nullptr while the system is off, or before the sim rate is known; reads the defs on its first use
Runtime* Live();
Core::AMove::Walker WalkerOf(Runtime& runtime, int step);

} // namespace KT1::AMove

#endif

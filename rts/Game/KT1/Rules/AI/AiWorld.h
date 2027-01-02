/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI: the engine as the AI core sees it (Core/AI/AiTypes.h World).

#ifndef KT1_RULES_AI_WORLD_H
#define KT1_RULES_AI_WORLD_H

#include "Game/KT1/Core/AI/AiTypes.h"

namespace KT1::AIRules {

namespace CA = Core::AI;

class EngineWorld final : public CA::World {
public:
	std::vector<CA::Event> events;                              // not match state: taken after each call-in
	bool trace = false;                                         // mod option kt1_ai_trace

	int Frame() override;
	float Height(float x, float z) override;
	int DefOf(int unit) override;
	bool Dead(int unit) override;
	int TeamOf(int unit) override;
	CA::Vec Position(int unit) override;
	bool BeingBuilt(int unit) override;
	float HealthShare(int unit) override;
	float BuildProgress(int unit) override;
	bool Submerged(int unit) override;
	std::vector<int> TeamUnits(int team) override;
	std::vector<int> AllUnits() override;
	std::vector<int> UnitsIn(float x, float z, float radius, int team) override;
	std::vector<CA::Salvage> SalvageNear(int unit, float radius) override;
	int CommandCount(int unit) override;
	bool FirstCommand(int unit, CA::Order& out) override;
	bool FirstGiven(int unit, CA::Order& out) override;
	bool Paused(int unit) override;
	int FactoryCommandCount(int unit) override;
	int Building(int unit) override;
	int Transporter(int unit) override;
	float Speed(int unit) override;
	bool ScriptMoved(int unit) override;
	bool InLos(int unit, int ally) override;
	CA::Sight Seen(int unit, int ally) override;
	std::string SightName(int unit, int ally) override;
	std::vector<CA::MemoryRecord> Memory(int ally) override;
	bool SuiteAllows(int unit, int def) override;
	bool Barred(int def, int team) override;
	bool MayMake(int factory, int def, int team) override;
	bool TestBuild(int def, const CA::Vec& p) override;
	CA::Vec BuildPos(int def, const CA::Vec& p) override;
	bool PlacementRefuses(int def, const CA::Vec& p, int team) override;
	bool RequestPath(const std::string& move, const CA::Vec& from, const CA::Vec& to, float radius, std::vector<CA::Vec>& out) override;
	bool CanStand(int def, const CA::Vec& p) override;
	bool CanStop(int def, const CA::Vec& p) override;
	CA::Store Mass(int team) override;
	CA::Store Energy(int team) override;
	float Income(int team, bool mass) override;
	int UnitLimit(int team) override;
	float UnitsUsed(int team) override;
	int AllyOf(int team) override;
	bool Allied(int a, int b) override;
	std::vector<int> Teams() override;
	int Gaia() override;
	std::string Side(int team) override;
	CA::Vec StartPos(int team) override;
	bool GivenStart(int team, float& x, float& z) override;
	int Random(int n) override;
	float Exp(float x) override;
	float Cos(float x) override;
	float Sin(float x) override;
	bool Give(int unit, int cmd, const std::vector<float>& params, int opts) override;
	void AddExtra(int unit, float mass, float energy) override;
	void SetBuildRate(int unit, float k) override;
	void SelectLoad(int transport, const std::vector<int>& cands, std::vector<int>& taken, std::vector<int>& left) override;
	float SiloStore(int unit) override;
	std::vector<int> UpgradeTasks() override;
	bool Upgrading(int unit) override;
	std::string Dropped(int unit) override;
	void Emit(const CA::Event& e) override;
	void Log(const std::string& line) override;
};

} // namespace KT1::AIRules

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule EcoFrame: the rule class, shared by its files (KT1EcoFrame.cpp says what it does).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Game/KT1/Core/EcoFrame/EcoFrameState.h"
#include "Game/KT1/Core/EconomyRules/Cancel.h"
#include "Game/KT1/Core/EconomyRules/Reasons.h"
#include "Game/KT1/Core/EconomyRules/T36.h"
#include "Game/KT1/Core/EconomyRules/Upgrade.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/BuildSteps/BuildStepsSystem.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Sim/Units/UnitTypes/Factory.h"

struct Command;

namespace KT1 {

class EcoFrame : public Rule {
public:
	EcoFrame();
	void LoadConfig(const LuaTable& t) override;
	void Start() override;
	void PushLua(lua_State* L) override;
	void LuaPasses(std::vector<LuaPass>& out) const override;
	void RunPass(const std::string& name, int frame) override;
	int PassCallIn(const std::string& name, const std::string& callin, lua_State* L, int first) override;
	bool PassGone(const std::string& name, const UnitGone& gone) override;
	OrderAnswer PassAllow(const std::string& name, const OrderAsk& ask) override;
	bool PlayerMessage(const std::string& msg, int player) override;
	uint32_t SaveVersion() const override { return Core::EcoFrame::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override;
	bool Load(Core::Registry::Reader& in, uint32_t version) override;

	static EcoFrame* Find();   // the running rule, else nullptr

	void Ask(int32_t team, Core::Economy::Amounts amount, const Core::EcoFrame::Ask& ask);
	void NoRemains(int32_t unit, bool noWreck);   // it goes without a blast (and without a wreck)
	bool CancelSite(int32_t unit, std::optional<int> team);
	bool Upgrading(int32_t unit) const;
	bool HelpsUpgrade(int32_t builder, int32_t unit) const;
	std::vector<int32_t> UpgradeUnits() const;
	void SetAdjacencyGap(float cells) { config.adjGap = cells; }

	// a development run's logs (GG.Eco.events, GG.Eco.refunds, GG.EcoUpgrade.log, .refunds): kept only once Lua asks
	struct Refund { int32_t unit, team; float m, e; };
	struct Upgraded { int32_t unit, made, kind, start, done; Core::EconomyRules::Upgrade::Task task; };
	bool keepLogs = false;
	std::vector<Core::BuildSteps::Event> events;
	std::vector<Refund> refunds, upgradeRefunds;
	std::vector<Upgraded> upgraded;
	struct LuaGrant { uint32_t handle; float share; };
	std::vector<LuaGrant> luaGrants;              // answers to a development gadget's own requests

	Core::EcoFrame::State state;

private:
	struct Hold { std::string factory, unit; float s; };
	struct Ideal { std::string name; float s; };
	struct Config {
		Core::BuildSteps::Values build;
		float refTick = 0, workTicks = 0, reclaimTicks = 0, exitWaitS = 0, animS = 0;
		float armTurnDegS = 0, armOnTargetDeg = 0;   // DS-000119: the work arm, degrees
		std::vector<Hold> holds;
		std::vector<Ideal> ideals;
		float window = 0, fieldRestart = 0, stallRestart = -1;   // stallRestart below 0: the economy's own
		float shieldTopUp = 1, healthStep = 0, adjGap = 1;
		Core::EconomyRules::Upgrade::Settings upgrade;
		Core::EconomyRules::Cancel::Settings cancel;
		Core::EconomyRules::T36::Values t36;
		bool factoryLog = false, reasonsDebug = false;
		float reasonsPeriodS = 1;
		int reasonsRefresh = 1;
		std::string restricted, cap, tier;        // tier: the text for tier 0, its 0 replaced
	};

	// EcoFrameEconomy.cpp
	void Construction(int frame);
	void Facts(int frame);
	void Pause(const Core::BuildSteps::Pending& p);
	void ShieldTopUp();
	void TopUp(int builder, int unit);
	void Settle();
	void Destroyed(int unit);
	int EconomyCallIn(const std::string& callin, lua_State* L, int first);
	bool EconomyOrder(int unit, const ::Command& c);
	int EconomyAllow(const std::string& callin, lua_State* L, int first);
	static void Granted(void* self, const SimContext& context, int unit, uint32_t tag, float share);
	// EcoFrameRules.cpp
	int UpgradeCallIn(const std::string& callin, lua_State* L, int first);
	void UpgradeFrame();
	void UpgradeStep(int unit);
	bool UpgradeGranted(int unit, uint32_t serial, float part, float share);
	int Replace(int unit, int def);
	int TechCallIn(const std::string& callin, lua_State* L, int first);
	int T36CallIn(const std::string& callin, lua_State* L, int first);
	int CancelCallIn(const std::string& callin, lua_State* L, int first);
	void CancelFrame(int frame);
	int ReasonsCallIn(const std::string& callin, lua_State* L, int first);
	void ReasonsFrame(int frame);
	int AdjacencyCallIn(const std::string& callin, lua_State* L, int first);
	// EcoFrameConfig.cpp
	void HandBuildValues();
	void ResetRules();

	Config config;
	int settle = 1;                               // steps in a settle
	float settlesPerSecond = 1;
	Economy::ConsumerId consumer = 0;
	std::vector<float> ownRate;                   // by unit def: an upgrading structure's own build rate
	struct {
		int level = 0;
		bool hasXp = false;
		float xp = 0, maxHealth = 0, base = 0, silo = -1, siloProg = 0, shield = 1, fuel = -1;
		std::optional<bool> shieldOn;
		std::optional<Core::Abilities::CarriedUpgrades> upgrades;
		CFactory::KT1Carry product;
	} carried;   // a captured unit's, within the call
	bool carrying = false;
};

} // namespace KT1

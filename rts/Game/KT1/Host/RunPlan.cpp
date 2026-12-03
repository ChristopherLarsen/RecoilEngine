/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "RunPlan.h"

#include <cstdlib>
#include <memory>
#include <string>

#include "Game/Action.h"
#include "Game/Game.h"
#include "Game/GameSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Net/GameServer.h"
#include "System/EventClient.h"
#include "System/EventHandler.h"
#include "System/Log/ILog.h"

namespace KT1::RunPlan {
namespace {

constexpr int ORDER = 1000000;   // DESIGN: after every rule of the step

std::string Option(const char* name) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(name);
	return it == options.end() ? std::string() : it->second;
}
int StepOf(const char* name) { return std::atoi(Option(name).c_str()); }

class Plan final : public CEventClient {
public:
	Plan() : CEventClient("[KT1RunPlan]", ORDER, false), save(StepOf("kt1_run_save")), end(StepOf("kt1_run_end")), speed(Option("kt1_run_speed")) {}

	bool WantsEvent(const std::string& name) override { return name == "GameFrame"; }
	int GetReadAllyTeam() const override { return AllAccessTeam; }

	void GameFrame(int step) override {
		if (game == nullptr) return;
		if (!speed.empty()) {
			game->ProcessCommandText("/setmaxspeed " + speed);
			game->ProcessCommandText("/setminspeed " + speed);
			LOG("[KT1RUN] speed %s", speed.c_str());
			speed.clear();
		}
		if (step == save) {
			game->Save("Saves/nolua.ssf", "");
			LOG("[KT1RUN] save asked step=%d", step);
		}
		if (end > 0 && step == end) {
			LOG("[KT1RUN] end step=%d", step);
			gu->globalQuit = true;
		}
	}

private:
	int save, end;
	std::string speed;
};

std::unique_ptr<Plan> plan;   // not static storage: see PassHost.cpp

} // namespace

void Start() {
	Reset();
	const bool asked = StepOf("kt1_run_save") > 0 || StepOf("kt1_run_end") > 0 || !Option("kt1_run_speed").empty();
	if (!asked) return;
	if (gameServer == nullptr || gameSetup->GetPlayerStartingDataCont().size() != 1) {
		LOG_L(L_ERROR, "[KT1RUN] refused: a planned run is a solo game on its own host");
		return;
	}
	plan = std::make_unique<Plan>();
	eventHandler.AddClient(plan.get());
	LOG("[KT1RUN] save=%d end=%d", StepOf("kt1_run_save"), StepOf("kt1_run_end"));
}
void Reset() {
	if (plan == nullptr) return;
	eventHandler.RemoveClient(plan.get());
	plan.reset();
}

} // namespace KT1::RunPlan

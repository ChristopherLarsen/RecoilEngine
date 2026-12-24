/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: StillHide (version 1). Port leaf 12-007: a unit that hides while it stands still (the original's hiding scout).
//
// Unit data:  customParams kt1_stillhide_on = "1" (KT1UnitData.h), from the roster's intel.hide_when_still
// Switch:     mod option kt1_stillhide (default on; a game with no such unit does nothing)
// Config:     data/kt1/stillhide.json: wait_s, radius_scale, stealth_mu (Core/StillHide/StillHide.h)
// Each step, for each such unit: built, its cloak switch on (Toggles; off when built), not carried and not moving, for wait_s,
// and not on an attack order then: it hides: int_cloak = 1 (IntelCoverage reads it), its own radar stealth field (unless its
// def has one), vision, sight and radar times radius_scale. Its weapons are off while hidden (UnitScript BlockShot); its
// fire state stays the player's. Moving, the toggle off or being carried shows it again at once.
// Its def's own radar stealth (IntelLos) and its upkeep (Economy) run only while it is hidden: StillHideApi.h.
// Determinism: units in id order (std::map); synced reads only.
// Saved game: Persist::Saved, Core/StillHide/StillHide.h.
// ORDER: 4003, before IntelCoverage (4005), so its pass sees the change in the same step.

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/StillHide/StillHide.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageRule.h"
#include "Game/KT1/Rules/StillHide/StillHideApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/GlobalUnsynced.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"

namespace KT1 {
namespace {

namespace SH = Core::StillHide;
namespace IC = Core::IntelCoverage;

constexpr const char* NAME = "StillHide";

class StillHide : public Rule {
public:
	StillHide() : Rule({NAME, 1, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		return Data::ParseInto(text, strictness, config);
	}

	void Start() override {
		const int n = unitDefHandler->NumUnitDefs();
		hideDef.assign(n + 1, 0);
		for (int d = 1; d <= n; ++d) hideDef[d] = DefBool(unitDefHandler->GetUnitDefByID(d), "stillhide", "on", false) ? 1 : 0;
		hiders.clear();
		for (int d = 1; d <= n; ++d) if (hideDef[d]) hiders.push_back(d);
		any = !hiders.empty();
	}

	void GameFrame(int f) override {
		if (!any) return;
		IntelCoverage* cov = IntelCoverage::Find();
		const int wait = static_cast<int>(std::lround(config.wait_s * GAME_SPEED));
		ids.clear();
		ForUnitsOfDefs(hiders, [this](const CUnit* u) { ids.push_back(u->id); });
		std::sort(ids.begin(), ids.end());
		std::erase_if(state.units, [this](const auto& p) { return !std::binary_search(ids.begin(), ids.end(), p.first); });
		for (const int id : ids) {
			CUnit* u = unitHandler.GetUnit(id);
			const SH::Input in{!u->beingBuilt && SwitchOn(*u) && u->GetTransporter() == nullptr, SH::Moves(u->speed.SqLength(), GAME_SPEED), Attacking(*u)};
			switch (state.Step(id, in, f, wait)) {
				case SH::Action::Hide: Hide(*u, cov); break;
				case SH::Action::Show: Show(*u, cov); break;
				case SH::Action::None: break;
			}
		}
	}

	uint32_t SaveVersion() const override { return SH::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override { return version == SH::SAVE_VERSION && state.Load(in); }

	static StillHide* Find() {
		static constinit Registry::Kept kept{NAME};
		Rule* r = kept.Get();
		return r != nullptr && r->SwitchMode() == Mode::On ? static_cast<StillHide*>(r) : nullptr;
	}
	void Fired(int32_t unit) { state.Fired(unit); }
	bool Hides(int32_t def) const { return def >= 0 && def < static_cast<int32_t>(hideDef.size()) && hideDef[def] != 0; }
	bool Hidden(int32_t unit) const {
		const auto it = state.units.find(unit);
		return it != state.units.end() && it->second.hidden;
	}

private:
	static bool SwitchOn(const CUnit& u) {
		constexpr auto cloak = Core::Toggles::Cap::Cloak;
		return SH::SwitchOn(Toggles::Active() && Toggles::Test(u.id, cloak), Toggles::Working(u.id, cloak), u.activated);
	}

	// an attack ordered, or met on a fight, patrol or guard order; not the idle search's (internal and alone in the queue)
	static bool Attacking(const CUnit& u) {
		if (u.commandAI == nullptr || u.commandAI->commandQue.empty()) return false;
		const auto& queue = u.commandAI->commandQue;
		return queue.front().GetID() == CMD_ATTACK && !(queue.size() == 1 && queue.front().IsInternalOrder());
	}

	static void Cloak(CUnit& u, bool on) {
		LuaRulesParams::Param& p = u.modParams["int_cloak"];
		p.los = LuaRulesParams::RULESPARAMLOS_PRIVATE | LuaRulesParams::RULESPARAMLOS_ALLIED;
		p.value.emplace<float>(on ? 1.0f : 0.0f);
	}

	static float Radius(IntelCoverage* cov, int id, IC::Kind k) {
		if (cov == nullptr) return 0;
		const auto it = cov->state.sources.find(id);
		return (it != cov->state.sources.end() && it->second.has[k]) ? it->second.r[k] : 0;
	}

	void Hide(CUnit& u, IntelCoverage* cov) {
		SH::Unit& s = state.units[u.id];
		s.vision = Radius(cov, u.id, IC::VISION);
		s.radar = Radius(cov, u.id, IC::RADAR);
		s.fireState = -1;
		s.los = static_cast<int32_t>(u.realLosRadius);
		Cloak(u, true);
		const float k = config.radius_scale;
		u.realLosRadius = static_cast<int>(s.los * k);
		u.ChangeLos(u.realLosRadius, u.realAirLosRadius);
		if (cov == nullptr) return;
		s.ownStealth = Radius(cov, u.id, IC::STEALTH_RADAR) > 0;
		if (!s.ownStealth) cov->SetRadius(u.id, IC::STEALTH_RADAR, config.stealth_mu);
		if (s.vision > 0) cov->SetRadius(u.id, IC::VISION, s.vision * k);
		if (s.radar > 0) cov->SetRadius(u.id, IC::RADAR, s.radar * k);
	}

	void Show(CUnit& u, IntelCoverage* cov) {
		const SH::Unit& s = state.units[u.id];
		Cloak(u, false);
		if (s.fireState >= 0) u.fireState = s.fireState;
		u.realLosRadius = s.los;
		u.ChangeLos(u.realLosRadius, u.realAirLosRadius);
		if (cov == nullptr) return;
		if (!s.ownStealth) cov->SetRadius(u.id, IC::STEALTH_RADAR, 0);
		if (s.vision > 0) cov->SetRadius(u.id, IC::VISION, s.vision);
		if (s.radar > 0) cov->SetRadius(u.id, IC::RADAR, s.radar);
	}

	SH::Config config;
	SH::State state;
	std::vector<char> hideDef;   // per def id
	std::vector<int> hiders;     // the def ids set in it
	bool any = false;
	std::vector<int> ids;        // scratch
};

} // namespace

namespace StillHideApi {

bool Hides(int32_t def) { const StillHide* r = StillHide::Find(); return r != nullptr && r->Hides(def); }
bool Hidden(int32_t unit) { const StillHide* r = StillHide::Find(); return r != nullptr && r->Hidden(unit); }
void Fired(int32_t unit) { if (StillHide* r = StillHide::Find()) r->Fired(unit); }

} // namespace StillHideApi

KT1_REGISTER_SYSTEM(StillHide, 4003, StillHide)

} // namespace KT1

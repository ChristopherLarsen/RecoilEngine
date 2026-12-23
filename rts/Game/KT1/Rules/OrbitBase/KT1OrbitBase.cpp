/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: OrbitBase (version 1). Port leaf 12-065: the satellite base keeps one satellite.
//
// Unit data:  customParams kt1_orbitbase_child = the child's unit def name (a factory def)
// Switch:     mod option kt1_orbitbase (default on; nothing happens without such a def)
// A finished base seen for the first time gets a finished child, free, sent off as a factory sends its product.
// Each step, for each finished base: the unit it is building of its child def becomes its child; with no living child and
// an empty queue it orders one built (the factory then sends it to its rally point, as any factory does). The base's death
// kills the child; the base given to another army gives the child too.
// A child ordered by hand is refused (AllowCommand) while the base has a living child, one in the build or one in its queue.
// Determinism: bases in id order; synced reads only. Saved game: Persist::Saved, Core/OrbitBase/OrbitBase.h.

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Game/KT1/Core/OrbitBase/OrbitBase.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Factory.h"

namespace KT1 {
namespace {

namespace OB = Core::OrbitBase;
constexpr const char* NAME = "OrbitBase";

class OrbitBase : public Rule {
public:
	OrbitBase() : Rule({NAME, 1, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	void Start() override {
		const int n = unitDefHandler->NumUnitDefs();
		childDef.assign(n + 1, 0);
		for (int d = 1; d <= n; ++d) {
			const std::string* name = DefParam(unitDefHandler->GetUnitDefByID(d), "orbitbase", "child");
			const UnitDef* c = name != nullptr ? unitDefHandler->GetUnitDefByName(*name) : nullptr;
			childDef[d] = c != nullptr ? c->id : 0;
			any = any || childDef[d] != 0;
		}
		if (!any) return;
		AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const Command& c, int, bool, bool, Faked) {
			if (u == nullptr || u->unitDef->id >= (int)childDef.size() || childDef[u->unitDef->id] == 0) return true;
			const int cd = childDef[u->unitDef->id];
			// CTRL+INSERT addresses a factory's build queue. Its inner command adds exactly one item.
			const bool insert = c.GetID() == CMD_INSERT && (c.GetOpts() & CONTROL_KEY) &&
				c.GetNumParams() >= 3 && c.GetParam(1) == -cd;
			if (!insert && c.GetID() != -cd) return true;
			const bool multiple = !insert && (c.GetOpts() & (SHIFT_KEY | CONTROL_KEY));
			int ordered = 0;
			const CFactory* fac = dynamic_cast<const CFactory*>(u);
			if (fac != nullptr && fac->curBuild != nullptr && fac->curBuild->unitDef->id == cd) ++ordered;
			if (u->commandAI != nullptr)
				for (const Command& q : u->commandAI->commandQue) if (q.GetID() == -cd) ++ordered;
			return !state.RefusesManual(u->id, Doors::Living(state.Of(u->id)) != nullptr, ordered, multiple);
		});
		// Repeated commands and pre-existing queues do not pass through AllowCommand a second time.
		AllowChain::AddUnitCreation(NAME, 0, [this](const UnitDef* d, const CUnit* u, const BuildInfo*, bool& drop, Faked) {
			if (!d || !u || u->unitDef->id >= (int)childDef.size() || childDef[u->unitDef->id] != d->id) return true;
			if (Doors::Living(state.Of(u->id)) == nullptr) return true;
			drop = true;
			return false;
		});
		SimHooks::AddUnitDeleted(NAME, 0, [this](int id) {
			state.Unlink(id);
			doomed.erase(std::remove(doomed.begin(), doomed.end(), id), doomed.end());
			handed.erase(std::remove_if(handed.begin(), handed.end(), [id](const auto& p) { return p.first == id; }), handed.end());
		});
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) {
			const int32_t c = state.Gone(u->id);
			if (c != OB::NONE) doomed.push_back(c);
		});
		SimHooks::AddUnitGiven(NAME, 0, [this](const CUnit* u, int, int newTeam) {
			const int32_t c = state.Of(u->id);
			if (c != OB::NONE) handed.push_back({c, newTeam});
			else state.Gone(u->id);   // PARITY: XEB2402_Script.lua:79-81: with its satellite lost, a captured base opens again as a new one
		});
	}

	void GameFrame(int) override {
		if (!any) return;
		for (const int32_t c : doomed) if (CUnit* u = Doors::Living(c)) Doors::Kill(*u, false, false);
		doomed.clear();
		for (const auto& [c, team] : handed) if (CUnit* u = Doors::Living(c)) Doors::Give(*u, team);
		handed.clear();
		ids.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits())
			if (!u->beingBuilt && u->unitDef->id < (int)childDef.size() && childDef[u->unitDef->id] != 0) ids.push_back(u->id);
		std::sort(ids.begin(), ids.end());
		for (const int32_t id : ids) {
			CUnit* u = unitHandler.GetUnit(id);
			const int cd = childDef[u->unitDef->id];
			const CFactory* fac = dynamic_cast<const CFactory*>(u);
			if (state.First(id) && (fac == nullptr || fac->curBuild == nullptr)) {
				Gift(*u, cd);
				continue;
			}
			const bool makes = fac != nullptr && fac->curBuild != nullptr && fac->curBuild->unitDef->id == cd;
			if (makes) state.Adopt(id, fac->curBuild->id);
			const bool alive = Doors::Living(state.Of(id)) != nullptr;
			if (makes) making.insert(id);
			else if (making.erase(id) != 0 && alive) Cues::Raise(ARMS, id);
			const bool idle = (fac == nullptr || fac->curBuild == nullptr) && u->commandAI != nullptr && u->commandAI->commandQue.empty();
			if (state.Wants(id, alive, idle)) Doors::Order(*u, -cd, {}, INTERNAL_ORDER);
		}
	}

	uint32_t SaveVersion() const override { return OB::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override { return version == OB::SAVE_VERSION && state.Load(in); }

private:
	// the free first child; refused (the unit cap, a stopped match): asked again next step
	void Gift(CUnit& base, int def) {
		CUnit* c = Doors::Create(unitDefHandler->GetUnitDefByID(def), base.pos.x, base.pos.y, base.pos.z, base.buildFacing, base.team);
		if (c == nullptr) return;
		state.Adopt(base.id, c->id);
		Cues::Raise(ARMS, base.id);
		if (auto* fac = dynamic_cast<CFactory*>(&base)) fac->KT1SendOff(c);
	}

	// PARITY: units/XEB2402/XEB2402_Script.lua:38: the arms carry a finished satellite out. Their way back in (:29) is not heard
	static constexpr const char* ARMS = "arms_move";
	std::set<int32_t> making;                     // bases with a child under construction, for that sound; not saved
	OB::State state;
	std::vector<int> childDef;                    // per def id: its child's def id (0: not a base)
	bool any = false;
	std::vector<int32_t> doomed;                  // children whose base died this step (not saved: between steps)
	std::vector<std::pair<int32_t, int>> handed;  // children to give with their base
	std::vector<int32_t> ids;                     // scratch
};

} // namespace

KT1_REGISTER_SYSTEM(OrbitBase, 4745, OrbitBase)

} // namespace KT1

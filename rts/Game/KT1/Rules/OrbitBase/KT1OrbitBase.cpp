/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: OrbitBase (version 1). Port leaf 12-065: the satellite base keeps one satellite.
//
// Unit data:  customParams kt1_orbitbase_child = the child's unit def name (a factory def)
// Switch:     mod option kt1_orbitbase (default on; nothing happens without such a def)
// A finished base seen for the first time opens its arms, then gets a finished child, free, sent off as a factory sends its product.
// Each step, for each finished base: the unit it is building of its child def becomes its child; for each finished child it lost,
// once and with an empty queue, it orders one built (the factory then sends it to its rally point, as any factory does). The base's death
// kills the child; the base given to another army gives the child too.
// A child ordered by hand is refused (AllowCommand) while the base has a living child, one in the build or one in its queue.
// Determinism: bases in id order; synced reads only. Saved game: Persist::Saved, Core/OrbitBase/OrbitBase.h.

#include <algorithm>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/OrbitBase/OrbitBase.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/SimHooks.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Game/KT1/Rules/OrbitBase/OrbitBaseApi.h"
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
		bases.clear();
		for (int d = 1; d <= n; ++d) {
			const std::string* name = DefParam(unitDefHandler->GetUnitDefByID(d), "orbitbase", "child");
			const UnitDef* c = name != nullptr ? unitDefHandler->GetUnitDefByName(*name) : nullptr;
			childDef[d] = c != nullptr ? c->id : 0;
			any = any || childDef[d] != 0;
			if (childDef[d] != 0) bases.push_back(d);
		}
		if (!any) return;
		AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const Command& c, int, bool, bool, Faked) {
			if (u == nullptr || u->unitDef->id >= (int)childDef.size() || childDef[u->unitDef->id] == 0) return true;
			const int cd = childDef[u->unitDef->id];
			// CTRL+INSERT addresses a factory's build queue. Its inner command adds exactly one item.
			const bool insert = c.GetID() == CMD_INSERT && (c.GetOpts() & CONTROL_KEY) &&
				c.GetNumParams() >= 3 && c.GetParam(1) == -cd;
			if (!insert && c.GetID() != -cd) return true;
			if (!insert && (c.GetOpts() & RIGHT_MOUSE_KEY)) return true;   // the player takes a replacement away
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
			state.Removed(id);
		});
		SimHooks::AddUnitDestroyed(NAME, 0, [this](const CUnit* u, const CUnit*, int) {
			const int32_t c = state.Gone(u->id);
			if (c != OB::NONE) state.doomed.push_back(c);
		});
		SimHooks::AddUnitGiven(NAME, 0, [this](const CUnit* u, int, int newTeam) {
			const int32_t c = state.Of(u->id);
			if (c != OB::NONE) state.handed.push_back({c, newTeam});
			else state.Gone(u->id);   // PARITY: XEB2402_Script.lua:79-81: with its satellite lost, a captured base opens again as a new one
		});
	}

	void GameFrame(int f) override {
		if (!any) return;
		for (const int32_t c : std::exchange(state.doomed, {})) if (CUnit* u = Doors::Living(c)) Doors::KillAsHit(*u);   // PARITY: XEB2402_Script.lua:136-139; XEA0002_script.lua:17: an AirUnit, it falls
		for (const auto& [c, team] : std::exchange(state.handed, {})) if (CUnit* u = Doors::Living(c)) Doors::Give(*u, team);
		ids.clear();
		ForUnitsOfDefs(bases, [this](const CUnit* u) { if (!u->beingBuilt) ids.push_back(u->id); });
		std::sort(ids.begin(), ids.end());
		for (const int32_t id : ids) {
			CUnit* u = unitHandler.GetUnit(id);
			const int cd = childDef[u->unitDef->id];
			const CFactory* fac = dynamic_cast<const CFactory*>(u);
			if (state.First(id) && (fac == nullptr || fac->curBuild == nullptr)) {
				if (state.Opened(id, f, Core::Rate::Steps(OB::ARMS_S))) Gift(*u, cd, f);
				continue;
			}
			if (fac != nullptr && fac->curBuild != nullptr && fac->curBuild->unitDef->id == cd) state.Adopt(id, fac->curBuild->id, true);
			CUnit* child = Doors::Living(state.Of(id));
			const bool alive = child != nullptr;
			if (alive && !child->beingBuilt) {
				if (state.Finished(id, f, Core::Rate::Steps(OB::ARMS_S + OB::CAGE_S))) Hold(*child, true);
				if (state.Leaves(id, f)) Hold(*child, false);
				else if (state.held.count(id) != 0) {
					const float3 at = Berth(*u, cd);
					Doors::PlaceAt(*child, at.x, at.y, at.z);
				}
			}
			const bool idle = (fac == nullptr || fac->curBuild == nullptr) && u->commandAI != nullptr && u->commandAI->commandQue.empty();
			if (state.Wants(id, alive, idle)) Doors::Order(*u, -cd, {}, INTERNAL_ORDER);
		}
	}

	OB::Way WayOf(const CUnit& base) const {
		if (base.beingBuilt || base.unitDef->id >= static_cast<int>(childDef.size()) || childDef[base.unitDef->id] == 0) return OB::Way::SHUT;
		const CUnit* c = Doors::Living(state.Of(base.id));
		const bool near = c != nullptr && !c->beingBuilt && c->pos.y - base.pos.y < OB::NEAR_UP
			&& math::fabs(c->pos.x - base.pos.x) < OB::NEAR_ASIDE && math::fabs(c->pos.z - base.pos.z) < OB::NEAR_ASIDE;
		return state.WayOf(base.id, near);
	}

	uint32_t MinLoadVersion() const override { return OB::PAIRS_SAVE_VERSION; }
	uint32_t SaveVersion() const override { return OB::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override { return state.Load(in, version); }

private:
	// the free first child; refused (the unit cap, a stopped match): asked again next step
	// it waits with its orders while the base opens
	static void Hold(CUnit& child, bool on) {
		if (Doors::Paused(child) != on) Doors::Order(child, CMD_WAIT, {}, INTERNAL_ORDER);
	}
	// where the base builds: PARITY: XEB2402_Script.lua CreateSatellite, at the attach point
	static float3 Berth(CUnit& base, int def) {
		auto* fac = dynamic_cast<CFactory*>(&base);
		return fac != nullptr ? fac->CalcBuildPos(-1, unitDefHandler->GetUnitDefByID(def)) : float3(base.pos);
	}
	void Gift(CUnit& base, int def, int f) {
		const float3 at = Berth(base, def);
		CUnit* c = Doors::Create(unitDefHandler->GetUnitDefByID(def), at.x, at.y, at.z, base.buildFacing, base.team);
		if (c == nullptr) return;
		state.Adopt(base.id, c->id);
		if (auto* fac = dynamic_cast<CFactory*>(&base)) fac->KT1SendOff(c);
		state.held[base.id] = f + Core::Rate::Steps(OB::CAGE_S);
		Hold(*c, true);
	}

	OB::State state;
	std::vector<int> childDef;                    // per def id: its child's def id (0: not a base)
	std::vector<int> bases;                       // the def ids that have one
	bool any = false;
	std::vector<int32_t> ids;                     // scratch
};

} // namespace

OB::Way OrbitBaseApi::WayOf(const CUnit& base) {
	const auto* r = static_cast<OrbitBase*>(Registry::Get().Find(NAME));
	return r != nullptr && r->SwitchMode() == Rule::Mode::On ? r->WayOf(base) : OB::Way::SHUT;
}

KT1_REGISTER_SYSTEM(OrbitBase, 4745, OrbitBase)

} // namespace KT1

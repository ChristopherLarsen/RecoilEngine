/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Settle (version 1). A unit that makes its income only while it stands settled: the T4 mobile generators.
//
// Unit data:  customParams kt1_settle_s, seconds from a full stop until it settles; absent or 0: an ordinary unit.
//             kt1_settle_rise_s, seconds its body takes up again before it drives, the length of its Activate clip; absent: none. What it makes
//             is its eco_production_mass and eco_production_energy, as any producer's.
// Switch:     mod option kt1_settle (default on; a game with no such unit does nothing)
// Each step, for each such unit (Core/Settle/Settle.h): not settled, its production is off in the Economy rule (SetProductionOff),
// so the army's income and the unit's own rates leave it out from the same step's settle on. The sea floor is ground like any other.
// The unit's script asks SettleApi.h: its Activate clip goes forward while settled and back while not, its light shows and its
// spinners turn while settled.
// Held (its body is not up and it has an order), kt1MotionLock keeps it from driving and turning, as it does a unit that unpacks a gun:
// its order waits, it does not count as stuck, and no unit pushes it. A script that sets the lock itself asks SettleApi::Held too.
// Determinism: units in id order (std::map, sorted ids); synced reads only.
// Saved game: Persist::Saved, Core/Settle/Settle.h. A save from before the rule has no such unit and loads.
// ORDER: 4605, after the step's moves and before the economy (BuildSteps 4610, Economy 4620).

#include <algorithm>
#include <vector>

#include "Game/KT1/Core/Settle/Settle.h"
#include "Game/KT1/Host/SimContext.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Game/KT1/Rules/Economy/EconomyApi.h"
#include "Game/KT1/Rules/Settle/SettleApi.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {
namespace {

namespace ST = Core::Settle;

constexpr const char* NAME = "Settle";

float Seconds(int32_t def, const char* key = "s") { return DefNum(unitDefHandler->GetUnitDefByID(def), "settle", key, 0.0f); }   // no such def: 0

class Settle : public Rule {
public:
	Settle() : Rule({NAME, 1, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	void Start() override {
		const int n = unitDefHandler->NumUnitDefs();
		waits.assign(n + 1, 0);
		rises.assign(n + 1, 0);
		settlers.clear();
		for (int d = 1; d <= n; ++d) {
			const float seconds = Seconds(d);
			if (!(seconds > 0)) continue;
			waits[d] = ST::WaitSteps(seconds, GAME_SPEED);
			rises[d] = ST::RiseSteps(Seconds(d, "rise_s"), GAME_SPEED);
			settlers.push_back(d);
		}
	}

	void GameFrame(int f) override {
		if (settlers.empty()) return;
		ids.clear();
		// not the dead: the economy's record of one is cleared already, and the next unit with its number would take over "off"
		ForUnitsOfDefs(settlers, [this](const CUnit* u) { if (!u->isDead) ids.push_back(u->id); });
		std::sort(ids.begin(), ids.end());
		std::erase_if(state.units, [this](const auto& p) { return !std::binary_search(ids.begin(), ids.end(), p.first); });
		static const Core::SimHost::EventBatch NONE;
		const SimContext context{f, Core::SimHost::Phase::FrameStart, {}, NONE, false};
		for (const int id : ids) {
			CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr) continue;
			// under way from the order on, before it has any speed, and while it only turns
			const auto* mover = dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
			const bool atStop = mover != nullptr && mover->CoverHolding() && !mover->StartedAsFollower();   // beyond a crowd on its goal: it stands, its order open
			const bool underWay = u->moveType != nullptr && u->moveType->progressState == AMoveType::Active && !atStop;
			const ST::Input in{ST::Ready(u->beingBuilt, u->IsStunned(), u->GetTransporter() != nullptr),
				underWay || ST::Moves(u->speed.SqLength(), GAME_SPEED), u->pos.x, u->pos.z,
				!atStop && u->commandAI != nullptr && !u->commandAI->commandQue.empty()};
			const bool held = state.Held(id);
			if (state.Step(id, in, f, waits[u->unitDef->id], rises[u->unitDef->id])) Economy::SetProductionOff(context, id, !state.Settled(id));
			if (state.Held(id)) u->kt1MotionLock = true;
			else if (held) u->kt1MotionLock = false;
		}
	}

	bool LoadWithoutChunk() override { return true; }
	uint32_t SaveVersion() const override { return ST::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override { state.Save(out); }
	bool Load(Core::Registry::Reader& in, uint32_t version) override { return version == ST::SAVE_VERSION && state.Load(in); }

	static Settle* Find() {
		static constinit Registry::Kept kept{NAME};
		Rule* r = kept.Get();
		return r != nullptr && r->SwitchMode() == Mode::On ? static_cast<Settle*>(r) : nullptr;
	}
	bool Settled(int32_t unit) const { return state.Settled(unit); }
	bool Held(int32_t unit) const { return state.Held(unit); }
	void MoveStarts(CUnit& unit) { if (state.Hold(unit.id)) unit.kt1MotionLock = true; }   // GameFrame lets it go

private:
	ST::State state;
	std::vector<int32_t> waits;  // per def id, steps; 0: an ordinary unit
	std::vector<int32_t> rises;  // per def id, steps
	std::vector<int> settlers;   // the def ids set in it
	std::vector<int> ids;        // scratch
};

} // namespace

namespace SettleApi {

bool Settles(int32_t def) { return Settle::Find() != nullptr && Seconds(def) > 0; }   // from the def: a script may ask before Start
bool Settled(int32_t unit) { const Settle* r = Settle::Find(); return r != nullptr && r->Settled(unit); }
bool Held(int32_t unit) { const Settle* r = Settle::Find(); return r != nullptr && r->Held(unit); }
void MoveStarts(CUnit& unit) { if (Settle* r = Settle::Find(); r != nullptr) r->MoveStarts(unit); }
float RiseSeconds(int32_t def) { return Settles(def) ? Seconds(def, "rise_s") : 0.0f; }

} // namespace SettleApi

KT1_REGISTER_SYSTEM(Settle, 4605, Settle)

} // namespace KT1

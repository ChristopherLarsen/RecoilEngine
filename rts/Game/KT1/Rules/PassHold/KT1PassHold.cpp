/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: PassHold (version 1; LUA-FREE S23). A light own unit is held still, and does not block, while a heavy own unit passes it.
//
// Replaces:   the hold and release of LuaRules/Gadgets/mov_own_pass.lua (the rule OwnPass finds the pairs): the pass "Own unit pass" (0)
// Switch:     mod option kt1_passhold (default on)
// Config:     none: its values are DESIGN, its sizes the unit defs', and are saved
// Timer:      KT1::PassHold
// Lua:        none
// Synced:     yes; saved (Persist::Saved)
//
// Differences from the Lua: held units are looked at in ascending id (the Lua: its table's order); the result of one does not read another's.
// KT1 lint: allow direct-write the gadget's writes; the rule has no check mode
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "Game/KT1/Core/PassHold/PassHoldState.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Rule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/OwnPass/OwnPassApi.h"
#include "Game/KT1/Rules/PassHold/PassHoldApi.h"
#include "lib/lua/include/LuaInclude.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/SpringMath.h"
#include "System/StringHash.h"
#include "System/SupComSimSwitch.h"
#include "System/TimeProfiler.h"
#include "Game/KT1/Core/Common/Rate.h"

namespace KT1 {

namespace PH = Core::PassHold;

namespace {

constexpr const char* NAME = "PassHold";
constexpr float STANDING = 0.05f;      // DESIGN: elmos a step of 30 a second below which the heavy one stands
constexpr float BESIDE_GAP = 6.0f;     // DESIGN: elmos beyond the two half sizes it is sent to
constexpr float BESIDE_RADIUS = 4.0f;  // DESIGN: how near that spot it stops
constexpr int32_t BESIDE_STEPS = 90;   // DESIGN: steps of 30 a second it has for all its trips, 3 s; one with room takes 2 s

float Sq(float v) { return math::pow(v, 2.0f); }   // DESIGN: Lua's ^ 2
void SetBlocking(CUnit& u, bool blocking, bool solid) {   // SetUnitBlocking(u, blocking, solid)
	if (solid) u.SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	else u.ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
	if (blocking) u.Block();
	else u.UnBlock();
}

class PassHold : public Rule {
public:
	PassHold() : Rule({NAME, 1, true, "LuaRules/Gadgets/mov_own_pass.lua (hold and release)", false, false, true, Core::Registry::Persist::Saved}) {}
	void Start() override {
		CTimeProfiler::RegisterTimer("KT1::PassHold");
		state.apart = 28;                   // DESIGN: elmos beyond the two sizes at which a pair is apart again (4 beyond OwnPass's ahead)
		state.check = 3;                    // DESIGN: steps between the looks at the held units
		for (const UnitDef& ud : unitDefHandler->GetUnitDefsVec())
			if (ud.id > 0 && ud.canmove && !ud.canfly) state.sizes[ud.id] = OwnPassApi::SizeOf(ud);
	}
	void LuaPasses(std::vector<LuaPass>& out) const override { out.push_back({"Own unit pass", 0, {"GameFrame", "UnitCreated", "UnitDestroyed"}, {}, {}}); }   // DESIGN: the gadget layer
	void RunPass(const std::string&, int frame) override {
		const std::vector<int32_t> events = OwnPassApi::Run();
		for (const int32_t light : Frame(frame, events)) OwnPassApi::Closed(light);   // it may be opened again
	}
	bool PassGone(const std::string& name, const UnitGone& gone) override {
		state.open.erase(gone.unit);
		state.sent.erase(gone.unit);
		OwnPassApi::Destroyed(gone.unit);
		return true;
	}
	int PassCallIn(const std::string&, const std::string& callin, lua_State* L, int first) override {
		const int32_t unit = lua_toint(L, first);
		if (callin == "UnitCreated") OwnPassApi::Created(unit);
		if (callin == "UnitDestroyed") {
			state.open.erase(unit);
			state.sent.erase(unit);
			OwnPassApi::Destroyed(unit);
		}
		return 0;
	}
	uint32_t SaveVersion() const override { return PH::SAVE_VERSION; }
	void Save(Core::Registry::Writer& w) const override {
		PH::State copy = state;
		Core::Registry::WalkOut a(w);
		a(copy);
	}
	bool Load(Core::Registry::Reader& r, uint32_t version) override {
		if (version < 1 || version > PH::SAVE_VERSION) return false;
		Core::Registry::WalkIn a(r, version);
		a(state);
		return a.Ok();
	}
	static PassHold* Find() {
		Rule* r = Registry::Get().Find(NAME);
		return (r != nullptr && r->SwitchMode() == Mode::On) ? static_cast<PassHold*>(r) : nullptr;
	}
	void LetGo(int32_t light) {
		const std::optional<PH::Hold> h = state.LetGo(light);
		if (!h) return;
		if (CUnit* u = Doors::Unit(light); u != nullptr) Free(*u, *h);
		OwnPassApi::Closed(light);
	}

private:
	float SizeOf(const CUnit& u) const {
		const auto it = state.sizes.find(u.unitDef->id);
		return it != state.sizes.end() ? it->second : u.radius;
	}
	bool Apart(const CUnit* a, const CUnit* b) const {
		if (a == nullptr || b == nullptr) return true;
		const float r = SizeOf(*a) + SizeOf(*b) + state.apart;
		return Sq(a->pos.x - b->pos.x) + Sq(a->pos.z - b->pos.z) > r * r;
	}
	bool Open(int32_t light, int32_t heavy) {
		CUnit* u = Doors::Unit(light);
		if (!PH::MayHold(u != nullptr, Doors::Unit(heavy) != nullptr, u != nullptr && u->HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS))) return false;
		u->EnableScriptMoveType();     // held still, the engine's push does not move it
		state.open[light] = {heavy, u->HasPhysicalStateBit(CSolidObject::PSTATE_BIT_BLOCKING), u->HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS)};
		SetBlocking(*u, false, false); // both: the engine pushes any blocking unit
		return true;
	}
	void Free(CUnit& u, const PH::Hold& h) {
		// an order given while it was held could not start its move type: the queue is given again once it is free
		const CCommandQueue& q = Doors::Queue(u);
		const std::vector<Command> queue(q.begin(), q.end());
		u.DisableScriptMoveType();
		SetBlocking(u, h.blocking, h.solid);
		if (queue.empty()) return;
		Doors::Order(u, CMD_STOP, {});
		for (size_t i = 0; i < queue.size(); ++i) {
			std::vector<float> params;
			for (unsigned k = 0; k < queue[i].GetNumParams(); ++k) params.push_back(queue[i].GetParam(k));
			Doors::Order(u, queue[i].GetID(), params, i == 0 ? 0 : SHIFT_KEY);
		}
	}
	// true: the heavy one still overlaps and has been sent just beside; the light one stays held meanwhile
	bool StepBeside(CUnit& heavy, const CUnit& light) const {
		const float need = SizeOf(heavy) + SizeOf(light);   // the def sizes the pair was opened by, not the move class footprint
		float3 away = heavy.pos - light.pos;
		away.y = 0.0f;
		const float d = away.Length2D();
		if (d >= need) return false;
		if (d > 1.0f) away = away / d;
		else {
			away = float3(-heavy.frontdir.x, 0.0f, -heavy.frontdir.z);
			away.SafeNormalize2D();
		}
		const float3 goal = light.pos + away * (need + BESIDE_GAP);
		heavy.moveType->StartMoving(goal, BESIDE_RADIUS, heavy.moveType->GetMaxSpeed());
		return true;
	}
	void Release(int32_t f, std::vector<int32_t>& closed) {
		static const SupComSimSwitch::Switch givesUp{"SupComPassGivesUp", true};   // 0: it tries for good
		const std::map<int32_t, PH::Hold> list = state.open;
		std::set<int32_t> holding, done;   // the heavy ones that hold one; of these, the ones that had their time
		for (const auto& [light, h] : list) holding.insert(h.heavy);
		for (auto it = state.sent.begin(); it != state.sent.end();) {
			CUnit* heavy = Doors::Unit(it->first);
			// it is over with a new order, or when it stands clear of all in time
			if (heavy == nullptr || !Doors::Queue(*heavy).empty() || (it->second != PH::GAVE_UP && holding.count(it->first) == 0)) {
				it = state.sent.erase(it);
				continue;
			}
			if (givesUp && PH::GivesUp(it->second, f, Core::Rate::Of30(BESIDE_STEPS))) {
				it->second = PH::GAVE_UP;
				done.insert(it->first);
				if (heavy->moveType->progressState == AMoveType::Active) heavy->moveType->StopMoving();
			}
			++it;
		}
		for (const auto& [light, h] : list) {
			CUnit* u = Doors::Unit(light);
			CUnit* heavy = Doors::Unit(h.heavy);
			// one that is given an order is released at once
			if (u != nullptr && Doors::Queue(*u).empty()) {
				// a heavy one that came to a stop on it steps off first: held until apart, the two would stay stacked for good
				const bool parked = heavy != nullptr && Doors::Queue(*heavy).empty() && heavy->speed.w < Core::Rate::Speed30(STANDING) &&
					heavy->moveType->progressState != AMoveType::Active;
				if (done.count(h.heavy) == 0) {
					const auto was = state.sent.find(h.heavy);
					if (parked && (was == state.sent.end() || was->second != PH::GAVE_UP) && StepBeside(*heavy, *u)) {
						state.sent.emplace(h.heavy, f);   // the first trip's step stays
						continue;
					}
					if (!parked && !Apart(u, heavy)) continue;
				}
			}
			if (u != nullptr) Free(*u, h);
			state.open.erase(light);
			closed.push_back(light);
		}
	}

	std::vector<int32_t> Frame(int32_t f, const std::vector<int32_t>& events) {
		ScopedTimer t(hashString("KT1::PassHold"));
		std::vector<int32_t> closed;
		for (size_t i = 0; i + 1 < events.size(); i += 2)   // DESIGN: pairs
			if (!Open(events[i], events[i + 1])) closed.push_back(events[i]);
		if (f % state.check == 0) Release(f, closed);
		return closed;
	}

	PH::State state;
};

} // namespace

void PassHoldApi::LetGo(int light) { if (PassHold* r = PassHold::Find()) r->LetGo(light); }

// ORDER: 4820, no phase: its pass
KT1_REGISTER_SYSTEM(PassHold, 4820, PassHold)

} // namespace KT1

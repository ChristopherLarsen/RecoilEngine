/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: OwnPass (version 1). A heavy own unit drives through a standing light own unit without pushing it (mov_own_pass.lua;
// WINDOW-2026-11-12-A, WINDOW-2026-11-12-C). The engine does the per-frame walk and the light-unit search; Lua keeps the
// hold (MoveCtrl, blocking flags) and the release (apart test, order replay) of the few open pairs.
//
// Replaces:   LuaRules/Gadgets/mov_own_pass.lua (the walk and search; PassHold has the hold and release, and runs this from its pass)
// Switch:     mod option kt1_ownpass (default off)
// Config:     gamedata/kt1/ownpass.lua or, with kt1_jsonconfig, data/kt1/ownpass.json (OwnPassConfig.h)
//               slice          frames between the speed reads of one unit (DESIGN 3)
//               ahead          elmos beyond the two sizes at which the light unit stops blocking (DESIGN 24)
//               search_margin  elmos added to the search radius for the heavy's cylinder (DESIGN 64)
//               idle_speed     speed (elmos per frame) below which a unit counts as standing (DESIGN 0.05)
// Unit data:  none (mass, radius and footprint come from the unit def, as in the Lua)
// Timer:      KT1::OwnPass
// Lua:        Spring.KT1.OwnPass.Events()      -> { light, heavy, ... }   pairs opened since the last pull, then cleared (synced only)
//             Spring.KT1.OwnPass.Config()      -> { slice, ahead, search_margin, idle_speed }
//                                          GetAllUnits order): lists a ground mover, once. Of two heavy units in reach the pass
//                                          records the one listed first, as the Lua walk did; a unit not reported is listed
//                                          when the pass first sees it (ascending id)
//                                          returns): it runs before every gadget, so it saw the Lua's state one step late
// Rule, each frame f. Step 1 goes over unit ids in ascending order (no result depends on that order, beyond the listing of
// units not reported to Created). Step 2 goes over the list of ground movers as the Lua kept it: a unit is appended when
// listed, and at its death the last one takes its place. Of two heavy candidates the earliest listed is recorded, see Created.
//   1. every ground mover (canmove, not canfly) whose id % slice == f % slice re-reads whether it moves (speed above idle_speed);
//      the last read stays between. Moving units set the heaviest mass per team and the largest size.
//   2. a ground mover on its slice frame that is not open, not moving, lighter than its team's heaviest mover and standing
//      (speed below idle_speed, empty command queue) looks for a moving unit of its team, heavier, within the heavy's size + ahead
//      + search_margin and within the two sizes + ahead of it; the earliest listed one found opens the pair: an event (light, heavy).
// Determinism: the walks are over ids 0..MaxUnits in order and over the list, whose order is set by the Created and
// Destroyed calls alone; float maths on synced state (position, speed, def mass and size) in one fixed
// expression order; the search result is the earliest listed unit, so the order the quad field returns units in never reaches a result;
// no thread, clock or hash-ordered container is read; per-team maxima are order-free.
// Events:     pairs, in the list order of the light units; the gadget pulls them in its GameFrame (after this rule), as the Lua did in the same frame.
// Saved game: Persist::Saved (LUA-FREE H06 part 2), Core/OwnPass/OwnPassState.h: per unit id the moving flag, the open flag, the
//             last moving frame, the listed place, and whether the pointer kept there was the unit holding the id (re-bound by
//             id on load; nullptr elsewhere); the list in its order (walkAt rebuilt from it), the units listed so far, the
//             unpulled pairs, Drive's luaDriven (the gadget's saved Lua does not call Drive again, so the list is not reset on
//             load) and the last frame stepped. Rebuilt, not saved: the config, the per-def tables (Start, from the unit defs),
//             the per-team maxima (each step). The gadget's open pairs are in its saved Lua, matched by the open flags.
// Doc:        game-build docs/engine/rules/ownpass.md

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/OwnPass/OwnPassState.h"
#include "Game/KT1/Data/Config.h"
#include "Game/KT1/Rules/OwnPass/OwnPassConfig.h"
#include "Game/KT1/KT1UnitData.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaParser.h"
#include "Game/KT1/KT1Config.h"
#include "Game/KT1/Rules/OwnPass/OwnPassApi.h"
#include "Lua/LuaUtils.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

class OwnPass : public Rule {
public:
	// saves its state in a saved game (LUA-FREE H06)
	OwnPass() : Rule({"OwnPass", 1, true, "LuaRules/Gadgets/mov_own_pass.lua", false, false, false, Core::Registry::Persist::Saved}) {}

	uint32_t SaveVersion() const override { return Core::OwnPass::SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		Core::OwnPass::State s;
		s.moveRead = moveRead; s.isOpen = isOpen;
		s.movingAt.assign(movingAt.begin(), movingAt.end());
		s.listed.assign(listed.begin(), listed.end());
		s.walkAt.assign(walkAt.begin(), walkAt.end());
		s.walk.assign(walk.begin(), walk.end());
		s.appeared = appeared;
		s.events.assign(events.begin(), events.end());
		s.luaDriven = luaDriven; s.stepped = stepped;
		// held: the pointer kept at the id is the unit holding it now; every other pointer is stale or null and only ever
		// compares unequal to a live unit (pass 1 renews it before pass 2 reads it), as nullptr does after the load
		std::vector<char> held(owner.size(), 0);
		for (size_t id = 0; id < owner.size(); ++id)
			held[id] = (owner[id] != nullptr && owner[id] == unitHandler.GetUnit(id)) ? 1 : 0;
		s.Save(out, held);
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		Core::OwnPass::State s;
		std::vector<int32_t> heldIds;
		if (version != Core::OwnPass::SAVE_VERSION || !s.Load(in, unitHandler.MaxUnits(), heldIds)) return false;
		std::vector<CUnit*> bound(s.Size(), nullptr);
		for (const int32_t id : heldIds) {
			CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr) return false;   // the save's units are loaded before this: a held id with no unit is bad data
			bound[id] = u;
		}
		owner = std::move(bound);
		moveRead = std::move(s.moveRead); isOpen = std::move(s.isOpen);
		movingAt.assign(s.movingAt.begin(), s.movingAt.end());
		listed.assign(s.listed.begin(), s.listed.end());
		walkAt.assign(s.walkAt.begin(), s.walkAt.end());
		walk.assign(s.walk.begin(), s.walk.end());
		appeared = s.appeared;
		events.assign(s.events.begin(), s.events.end());
		luaDriven = s.luaDriven; stepped = s.stepped;
		return true;
	}

	void LoadConfig(const LuaTable& t) override {
		slice = KT1::ConfigFrames(t, "slice_s", "slice", 3);   // DESIGN: the default of the old key, frames at 30 Hz, which KT1::ConfigFrames converts
		ahead = t.GetFloat("ahead", 24.0f);
		margin = t.GetFloat("search_margin", 64.0f);
		idleSpeed = KT1::ConfigPerFrame30(t, "idle_speed", 0.05f);   // DESIGN: fallback in elmos per frame at 30 Hz (KT1::ConfigPerFrame30 converts)
	}

	void ConfigValues(Data::Values& v) const override {
		v.Add("slice", slice);
		v.Add("ahead", ahead);
		v.Add("search_margin", margin);
		v.Add("idle_speed", idleSpeed);
	}

	Data::Report ReadConfig(std::string_view text, Data::Strictness strictness) override {
		const Data::Report report = Data::ParseInto(text, strictness, cfg);
		slice = Core::Rate::Every(cfg.sliceS);
		ahead = cfg.ahead;
		margin = cfg.searchMargin;
		// per frame in float: the same bits the .lua config's per-frame value had
		idleSpeed = cfg.idleSpeedPerS / static_cast<float>(Core::Rate::StepsPerSecond());
		return report;
	}

	void Start() override {
		stepped = -1;
		luaDriven = true;   // PassHold's pass runs it, where the gadget did
		const int n = unitDefHandler->NumUnitDefs();
		ground.assign(n + 1, 0);
		mass.assign(n + 1, 0.0f);
		size.assign(n + 1, 0.0f);
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			if (ud == nullptr || !ud->canmove || ud->canfly) continue;
			ground[d] = 1;
			mass[d] = ud->mass;
			size[d] = OwnPassApi::SizeOf(*ud);
		}
	}

	void GameFrame(int frame) override { if (!luaDriven) Step(frame); }

	void Step(int frame) {
		if (frame == stepped) return;
		stepped = frame;
		Grow();
		const int nt = teamHandler.ActiveTeams();
		heaviest.assign(nt, -1.0f);
		const int slot = frame % slice;

		// pass 1: moving flags, heaviest mover per team, the movers. The listed units (ground movers) and any not listed yet, those
		// ascending; nothing here depends on the order of the others
		movers.clear();
		late.clear();
		for (const CUnit* u : unitHandler.GetActiveUnits()) {
			const int d = u->unitDef->id;
			if (listed[u->id] == 0 && !u->isDead && d >= 0 && d < (int)ground.size() && ground[d]) late.push_back(u->id);
		}
		std::sort(late.begin(), late.end());
		for (const int id : late) List(id, unitHandler.GetUnit(id));
		for (const int id : walk) {
			CUnit* u = unitHandler.GetUnit(id);
			// a dead unit the engine still keeps (its death script runs) is out of the pass, as the Lua dropped it at UnitDestroyed
			if (u == nullptr || u->isDead) { owner[id] = nullptr; continue; }
			if (owner[id] != u) {
				owner[id] = u; moveRead[id] = 0; isOpen[id] = 0; movingAt[id] = -1;
			}
			const int d = u->unitDef->id;
			if (d < 0 || d >= (int)ground.size() || !ground[d]) continue;
			if (id % slice == slot)
				moveRead[id] = (u->speed.w > idleSpeed) ? 1 : 0;
			if (!moveRead[id]) continue;
			movingAt[id] = frame;
			const int t = u->team;
			if (t < 0 || t >= nt) continue;
			heaviest[t] = std::max(heaviest[t], mass[d]);
			movers.push_back({id, t, mass[d], size[d], u->pos.x, u->pos.z});
		}

		// pass 2: standing light units on their slice frame look for a heavier moving unit of their team. A walk over the movers
		// (few), not a quad field query a light unit: the pair tests below decide alone
		for (const int id : walk) {
			CUnit* light = owner[id];
			if (light == nullptr || id % slice != slot) continue;
			const int d = light->unitDef->id;
			if (d < 0 || d >= (int)ground.size() || !ground[d]) continue;
			if (isOpen[id] || movingAt[id] == frame) continue;
			const int t = light->team;
			if (t < 0 || t >= nt || heaviest[t] < 0.0f || !(mass[d] < heaviest[t])) continue;
			if (!(light->speed.w < idleSpeed)) continue;
			if (light->commandAI != nullptr && !light->commandAI->commandQue.empty()) continue;

			const float ls = size[d];
			int first = -1;
			for (const Mover& h : movers) {
				if (h.team != t || !(h.mass > mass[d])) continue;
				if (first >= 0 && listed[h.id] > listed[first]) continue;
				const float dx = light->pos.x - h.x, dz = light->pos.z - h.z;
				const float dd = dx * dx + dz * dz;
				const float rr = h.size + ls + ahead;
				const float rh = h.size + ahead + margin;
				if (dd <= rh * rh && dd <= rr * rr && !StopsOn(h.id, light->pos, h.size + ls)) first = h.id;
			}
			if (first >= 0 && events.size() < MAX_EVENTS) {
				isOpen[id] = 1;
				events.push_back(id);
				events.push_back(first);
			}
		}
	}

	void PushLua(lua_State* L) override { LuaPushRawNamedCFunc(L, "Config", LConfig); }

	void Created(int id) {
		if (id < 0 || id >= (int)unitHandler.MaxUnits()) return;
		const CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr) return;
		Grow();
		List(id, u);
	}
	void Destroyed(int id) {
		if (id < 0 || id >= (int)owner.size()) return;
		owner[id] = nullptr;
		isOpen[id] = 0;
		movingAt[id] = -1;
		moveRead[id] = 0;
		Unlist(id);
	}
	void Closed(int id) { if (id >= 0 && id < (int)isOpen.size()) isOpen[id] = 0; }
	std::vector<int32_t> Run() {
		ScopedTimer t(hashString("KT1::OwnPass"));   // as the registry times GameFrame
		Step(gs->GetLuaSimFrame());
		std::vector<int32_t> out(events.begin(), events.end());
		events.clear();
		return out;
	}
	static OwnPass* Self() {
		Rule* r = Registry::Get().Find("OwnPass");
		return r != nullptr && r->Enabled() ? static_cast<OwnPass*>(r) : nullptr;
	}

private:
	static constexpr int CUSTOM_STEP = 39401;   // DESIGN: the orders rule's waypoint step
	static constexpr size_t MAX_EVENTS = 2 * 65536;   // DESIGN: room for a pair of every unit (the Lua had no limit); beyond it the light stays unopened
	static_assert(MAX_EVENTS == Core::OwnPass::MAX_EVENTS, "the saved state's limit is the rule's");

	void Grow() {
		const unsigned int maxU = unitHandler.MaxUnits();
		if (owner.size() >= maxU) return;
		owner.resize(maxU, nullptr);
		moveRead.resize(maxU, 0);
		isOpen.resize(maxU, 0);
		movingAt.resize(maxU, -1);
		listed.resize(maxU, 0);
		walkAt.resize(maxU, 0);
	}
	// the heavy one is ordered to a spot within reach of the light one: it is not passing, it would park on top, and the
	// light one, held until the two are apart, would never be let go. No pass: it moves as round any standing unit (PTH-008 R3)
	static bool StopsOn(int heavy, const float3& at, float reach) {
		const CUnit* h = unitHandler.GetUnit(heavy);
		if (h == nullptr || h->commandAI == nullptr) return false;
		for (const ::Command& c : h->commandAI->commandQue) {
			const int id = c.GetID();
			if ((id != CMD_MOVE && id != CMD_FIGHT && id != CUSTOM_STEP) || c.GetNumParams() < 3) continue;
			const float dx = c.GetParam(0) - at.x, dz = c.GetParam(2) - at.z;
			if (dx * dx + dz * dz <= reach * reach) return true;
		}
		return false;
	}
	// ground movers only, as the Lua listed: a place left behind on a dead structure or aircraft (listed after its death, inside
	// a creation call-in) would give the next heavy unit under the id an earlier place. From the def, so Start() need not have run
	void List(int id, const CUnit* u) {
		const UnitDef* ud = u->unitDef;
		if (listed[id] != 0 || !ud->canmove || ud->canfly) return;
		listed[id] = ++appeared;
		walk.push_back(id);
		walkAt[id] = (int)walk.size();
	}
	// the last one in the list takes the dead unit's place, as in the Lua
	void Unlist(int id) {
		listed[id] = 0;
		const int at = walkAt[id];
		if (at == 0) return;
		const int last = walk.back();
		walk[at - 1] = last;
		walkAt[last] = at;
		walk.pop_back();
		walkAt[id] = 0;
	}

	static int LConfig(lua_State* L) {
		const OwnPass* r = Self();
		if (r == nullptr) return 0;
		lua_newtable(L);
		lua_pushnumber(L, r->slice);     lua_setfield(L, -2, "slice");
		lua_pushnumber(L, r->ahead);     lua_setfield(L, -2, "ahead");
		lua_pushnumber(L, r->margin);    lua_setfield(L, -2, "search_margin");
		lua_pushnumber(L, r->idleSpeed); lua_setfield(L, -2, "idle_speed");
		return 1;
	}

	OwnPassConfig cfg;
	int slice = 3;   // DESIGN: fallback of gamedata/kt1/ownpass.lua slice, a frame count (SIM-10HZ stage 0)
	float ahead = 24.0f, margin = 64.0f, idleSpeed = 0.05f;   // DESIGN: fallbacks of gamedata/kt1/ownpass.lua
	std::vector<char> ground;             // per def id
	std::vector<float> mass, size;        // per def id
	std::vector<CUnit*> owner;            // per unit id: who the state below belongs to (an id is reused)
	std::vector<char> moveRead, isOpen;   // per unit id
	std::vector<int> movingAt;            // per unit id: the last frame the unit counted as moving
	std::vector<int> listed;              // per unit id: its place in the order the units appeared, 0: not listed
	int appeared = 0;                     // units listed so far
	std::vector<int> walk;                // the listed unit ids, in the Lua list's order
	std::vector<int> walkAt;              // per unit id: its index in walk + 1, 0: not in it
	struct Mover { int id, team; float mass, size, x, z; };
	std::vector<Mover> movers;            // this frame
	std::vector<int> late;                // scratch: ground movers not listed yet
	std::vector<float> heaviest;          // per team, this frame
	std::vector<int> events;              // (light, heavy) pairs since the last pull
	bool luaDriven = true;                // PassHold calls Run()
	int stepped = -1;                     // the last step run
};

} // namespace

bool OwnPassApi::Active() { return OwnPass::Self() != nullptr; }
void OwnPassApi::Created(int32_t unit) { if (OwnPass* r = OwnPass::Self()) r->Created(unit); }
void OwnPassApi::Destroyed(int32_t unit) { if (OwnPass* r = OwnPass::Self()) r->Destroyed(unit); }
std::vector<int32_t> OwnPassApi::Run() {
	OwnPass* r = OwnPass::Self();
	return r != nullptr ? r->Run() : std::vector<int32_t>();
}
void OwnPassApi::Closed(int32_t light) { if (OwnPass* r = OwnPass::Self()) r->Closed(light); }
float OwnPassApi::SizeOf(const UnitDef& ud) {
	const float foot = std::sqrt(float(ud.xsize) * float(ud.xsize) + float(ud.zsize) * float(ud.zsize)) * 4.0f;   // DESIGN: footprints count 8-elmo map squares; half a square, in elmos
	const S3DModel* model = ud.LoadModel();   // the Lua unit def radius is the model radius
	return std::max(model != nullptr ? model->radius : 0.0f, foot);   // the engine collides by footprint as well as by radius
}

KT1_REGISTER_SYSTEM(OwnPass, 400, OwnPass)

} // namespace KT1

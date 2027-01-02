/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Giants (version 2). Two behaviours of the T4 stand-in giants, read from unit customParams (band abilities):
//   13-024 rotating barrels: a unit with spc_barrel_count turns its piece "barrels" one barrel on (360/n degrees about z)
//          each time its first weapon fires (reloadStatus moves forward). As the original: a six-barrel drum that steps
//          to the next barrel per shot (visual only).
//   13-028 tractor claw: each arm (the second and third weapons) of a unit with spc_tractor_range takes the unit it
//          fires at, one at a time and never one another arm holds. The weapon's own rules choose the target; the arm
//          also asks: between spc_tractor_min and spc_tractor_range elmos, mobile, below tier 4, not a commander. The
//          unit is pulled to the arm's muzzle at a speed by its tier (spc_tractor_speed_t1/t2/t3, elmos per second);
//          nobody picks it as a new target meanwhile. At the arm it takes spc_tractor_damage every
//          spc_tractor_damage_frames while it has spc_tractor_floor health or more, then it is let go: an aircraft
//          dies there, any other unit falls and dies on the ground. The giant dying lets its targets go.
//
// Replaces:   nothing (no gadget had it)
// Switch:     mod option kt1_giants = 0 / 1; on by default; family combat. No check mode
// Unit data:  customParams spc_barrel_count; spc_tractor_* (game design/bands/land_mega.toml)
// State:      per giant: barrel step, last reload; per arm: held unit, stage, distance left, next frame; falling units. Earlier saves start without held units.
// Writes:     piece turns (script Turn), held units: position, script move type, blocking, neutral, orders (stop); the arm's target; damage and kill
// Determinism: giants by id ascending, then arms in weapon order; falling units by id ascending

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>
#include "Game/KT1/Core/Giants/Claw.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include <unordered_set>

#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Giants/GiantsApi.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Game/KT1/Rules/PassHold/PassHoldApi.h"
#include "Map/Ground.h"
#include "Map/MapInfo.h"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponTarget.h"

namespace KT1 {
namespace {

using Data::ParamNumber;
constexpr const char* NAME = "Giants";
constexpr float TAU = 6.28318531f;

struct Barrel { std::int64_t owner = -1; int piece = -1; int step = 0; int lastReload = -1; int count = 0; };
using ArmId = std::pair<int, int>;   // the giant, the weapon
const std::unordered_set<int>* clawHeld = nullptr;   // the running rule's held units
struct Claw {
	std::int64_t owner = -1, instance = -1;
	int target = -1, nextGrab = 0, lastReload = -1;
	Core::Giants::ClawHold hold;
	bool taken = false;                                         // the arm moves the target: the three below are its own values
	bool blocking = false, solid = false, neutral = false;
};
struct Fall { std::int64_t instance = -1; float speed = 0; };   // elmos a frame, downwards

int Tier(const CUnit* u) { return static_cast<int>(ParamNumber(u->unitDef->customParams, "tier", 1)); }

class Giants : public Rule {
public:
	Giants() : Rule({NAME, 2, true, "", true, false, false, Core::Registry::Persist::Saved}) {}
	~Giants() override { if (clawHeld == &held) clawHeld = nullptr; }

	// Save only live handles, in unit-ID order. Sync IDs protect against
	// recycled slots within a match. They are local, not part of the wire data.
	void Save(Core::Registry::Writer& out) const override {
		for (const auto& [arm, c] : claws) {
			if (!Current(arm.first, c.owner)) continue;
			out.I32(arm.first);
			out.I32(arm.second);
			out.I32(Current(c.target, c.instance) ? c.target : -1);
			out.I32(c.nextGrab);
			out.I32(c.lastReload);
			out.I32(static_cast<int>(c.hold.stage));
			out.F32(c.hold.left);
			out.I32(c.hold.next);
			out.I32((c.taken ? 1 : 0) | (c.blocking ? 2 : 0) | (c.solid ? 4 : 0) | (c.neutral ? 8 : 0));
		}
		out.I32(-1);
		for (const auto& [id, b] : barrels) {
			if (!Current(id, b.owner)) continue;
			out.I32(id);
			out.I32(b.step);
			out.I32(b.lastReload);
		}
		out.I32(-1);
		for (const auto& [id, f] : falls) {
			if (!Current(id, f.instance)) continue;
			out.I32(id);
			out.F32(f.speed);
		}
		out.I32(-1);
	}
	uint32_t SaveVersion() const override { return 2; }
	uint32_t MinLoadVersion() const override { return 1; }

	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != 1 && version != 2) return false;
		decltype(claws) loadedClaws;
		decltype(barrels) loadedBarrels;
		decltype(held) loadedHeld;
		decltype(falls) loadedFalls;
		while (in.Ok()) {
			const int id = in.I32();
			if (id == -1) break;
			const CUnit* g = unitHandler.GetUnit(id);
			if (!g || g->isDead || !g->unitDef || ParamNumber(g->unitDef->customParams, "spc_tractor_range", 0) <= 0) return false;
			if (version == 1) {   // one claw to a giant, which did not take its unit over: it starts again
				for (int k = 0; k < 3; ++k) in.I32();
				continue;
			}
			const int slot = in.I32();
			if (std::find(std::begin(Core::Giants::CLAW_SLOTS), std::end(Core::Giants::CLAW_SLOTS), slot) == std::end(Core::Giants::CLAW_SLOTS)
					|| loadedClaws.contains({id, slot})) return false;
			Claw& c = loadedClaws[{id, slot}];
			c.owner = g->GetSyncID();
			c.target = in.I32();
			c.nextGrab = in.I32();
			c.lastReload = in.I32();
			const int stage = in.I32();
			c.hold.left = in.F32();
			c.hold.next = in.I32();
			const int bits = in.I32();
			if (c.nextGrab < 0 || stage < 0 || stage > 2 || !(c.hold.left >= 0) || c.hold.next < 0 || bits < 0 || bits > 15) return false;
			c.hold.stage = static_cast<Core::Giants::ClawStage>(stage);
			c.taken = (bits & 1) != 0; c.blocking = (bits & 2) != 0; c.solid = (bits & 4) != 0; c.neutral = (bits & 8) != 0;
			if (c.target == -1) { c.taken = false; continue; }
			const CUnit* t = unitHandler.GetUnit(c.target);
			if (!t || t->isDead || t == g || !loadedHeld.insert(c.target).second) return false;
			c.instance = t->GetSyncID();
		}
		while (in.Ok()) {
			const int id = in.I32();
			if (id == -1) break;
			const CUnit* g = unitHandler.GetUnit(id);
			if (!g || g->isDead || !g->unitDef || loadedBarrels.contains(id)) return false;
			Barrel& b = loadedBarrels[id];
			b.owner = g->GetSyncID();
			b.step = in.I32();
			b.lastReload = in.I32();
			// Resolve model piece indices from the restored script on first use.
			if (b.step < 0 || b.step >= ParamNumber(g->unitDef->customParams, "spc_barrel_count", 0)) return false;
		}
		while (version >= 2 && in.Ok()) {
			const int id = in.I32();
			if (id == -1) break;
			const CUnit* t = unitHandler.GetUnit(id);
			const float speed = in.F32();
			if (!t || t->isDead || !(speed >= 0) || !loadedHeld.insert(id).second) return false;
			loadedFalls[id] = {t->GetSyncID(), speed};
		}
		if (!in.Ok() || !in.AtEnd()) return false;
		claws.swap(loadedClaws);
		barrels.swap(loadedBarrels);
		held.swap(loadedHeld);
		falls.swap(loadedFalls);
		return true;
	}

	bool LoadWithoutChunk() override {
		// Earlier versions tracked no persistent giant actions.
		claws.clear();
		barrels.clear();
		held.clear();
		falls.clear();
		return true;
	}

	static bool Current(int id, std::int64_t instance) {
		const CUnit* u = unitHandler.GetUnit(id);
		return u && !u->isDead && u->GetSyncID() == instance;
	}

	void Start() override {
		clawHeld = &held;
		giantDefs.clear();
		for (int d = 1, n = unitDefHandler->NumUnitDefs(); d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			if (ud != nullptr && (ud->customParams.contains("spc_barrel_count") || ud->customParams.contains("spc_tractor_range"))) giantDefs.push_back(d);
		}
	}

	void GameFrame(int frame) override {
		// Drop old handles before the next owner of a recycled ID can act.
		for (auto it = claws.begin(); it != claws.end();) {
			const CUnit* g = unitHandler.GetUnit(it->first.first);
			Claw& c = it->second;
			if (g == nullptr || g->isDead || g->GetSyncID() != c.owner) {
				Release(c);
				it = claws.erase(it);
				continue;
			}
			if (c.target >= 0) {
				const auto* t = unitHandler.GetUnit(c.target);
				if (!t || t->isDead || t->GetSyncID() != c.instance || t->GetTransporter() || teamHandler.Ally(g->allyteam, t->allyteam)) Release(c);
			}
			++it;
		}
		Falling();
		for (auto it = barrels.begin(); it != barrels.end();) {
			const auto* u = unitHandler.GetUnit(it->first);
			if (!u || u->isDead || u->GetSyncID() != it->second.owner) it = barrels.erase(it); else ++it;
		}
		// Only the owners need sorting. Do not hold an active-list iterator
		// across an effect that can create or remove units.
		owners.clear();
		ForUnitsOfDefs(giantDefs, [this](const CUnit* u) { if (!u->isDead && !u->beingBuilt) owners.push_back(u->id); });
		std::sort(owners.begin(), owners.end());
		for (int id: owners) {
			CUnit* u = unitHandler.GetUnit(id);
			if (!u || u->isDead || u->beingBuilt) continue;
			const auto& cp = u->unitDef->customParams;
			if (ParamNumber(cp, "spc_barrel_count", 0) > 0) Barrels(u, cp);
			if (ParamNumber(cp, "spc_tractor_range", 0) > 0) {
				for (const int slot : Core::Giants::CLAW_SLOTS) {
					if (u->isDead || slot >= static_cast<int>(u->weapons.size())) break;
					Tractor(u, slot, cp, frame);
				}
			}
		}
	}

private:
	template<class CP> void Barrels(CUnit* u, const CP& cp) {
		if (u->script == nullptr || u->weapons.empty()) return;
		Barrel& b = barrels[u->id];
		if (b.count == 0) {
			b.owner = u->GetSyncID();
			b.count = std::max(1, static_cast<int>(ParamNumber(cp, "spc_barrel_count", 6)));
			for (size_t i = 0; i < u->script->pieces.size(); ++i) {
				const auto& name = u->script->pieces[i]->original->name;
				if (name == "barrels") { b.piece = static_cast<int>(i); break; }
				if (name == "barrel1") b.piece = static_cast<int>(i);
			}
		}
		if (b.piece < 0) return;
		const int r = u->weapons[0]->reloadStatus;
		if (b.lastReload >= 0 && r > b.lastReload) {
			b.step = (b.step + 1) % b.count;
			const float speed = ParamNumber(cp, "spc_barrel_turn_speed", 6.0f);   // rad/s, from the band (DESIGN there)
			u->script->Turn(b.piece, 2, speed, TAU * b.step / b.count);   // KT1 lint: allow direct-write no check mode
		}
		b.lastReload = r;
	}

	bool Grabbable(const CUnit* g, const CUnit* t) const {
		if (t == g || t->isDead || t->beingBuilt || t->GetTransporter() || teamHandler.Ally(g->allyteam, t->allyteam)) return false;
		if (t->unitDef->IsImmobileUnit() || Tier(t) >= 4 || held.count(t->id) != 0) return false;
		const auto& cp = t->unitDef->customParams;
		if (ParamNumber(cp, "command_unit", 0) != 0 || Data::ParamIs(cp, "icon_cmd", "support") || Data::ParamIs(cp, "icon_cmd", "cmd")) return false;
		return true;   // ships and aircraft in flight: the arm's own target rules
	}

	static void SetBlocking(CUnit& u, bool blocking, bool solid) {
		if (solid) u.SetCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		else u.ClearCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		if (blocking) u.Block(); else u.UnBlock();
	}

	// the arm has it: it no longer moves itself, stands in no one's way and forgets what it was doing
	void Take(CUnit& t, Claw& c) const {
		PassHoldApi::LetGo(t.id);   // one held while a heavy unit passes is not solid now: noted so, it stayed not solid after the claw
		c.blocking = t.HasPhysicalStateBit(CSolidObject::PSTATE_BIT_BLOCKING);
		c.solid = t.HasCollidableStateBit(CSolidObject::CSTATE_BIT_SOLIDOBJECTS);
		c.neutral = t.neutral;
		c.taken = true;
		Doors::Order(t, CMD_STOP, {});
		t.EnableScriptMoveType();
		SetBlocking(t, false, false);
	}

	// the arm lets go of it alive
	void Release(Claw& c) {
		held.erase(c.target);
		CUnit* t = c.taken && Current(c.target, c.instance) ? unitHandler.GetUnit(c.target) : nullptr;
		c.target = -1;
		c.taken = false;
		if (t == nullptr) return;
		t->neutral = c.neutral;
		t->DisableScriptMoveType();
		SetBlocking(*t, c.blocking, c.solid);
	}

	// let go at the arm, it drops to the ground (or the water) and dies there, whatever has become of the giant
	void Falling() {
		for (auto it = falls.begin(); it != falls.end();) {
			CUnit* t = Current(it->first, it->second.instance) ? unitHandler.GetUnit(it->first) : nullptr;
			if (t == nullptr) { held.erase(it->first); it = falls.erase(it); continue; }
			it->second.speed -= mapInfo->map.gravity;   // the map's is per frame and downwards: negative
			const float room = t->pos.y - CGround::GetHeightAboveWater(t->pos.x, t->pos.z);
			t->Move(UpVector * -std::max(0.0f, std::min(it->second.speed, room)), true);   // KT1 lint: allow direct-write no check mode
			if (it->second.speed < room) { ++it; continue; }
			held.erase(it->first);
			it = falls.erase(it);
			t->ForcedKillUnit(nullptr, false, false, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write no check mode
		}
	}

	// PARITY: UAL0401_Script.lua:30-44: an eye asks at each of its shots, one a tick, and lets go. Its own target test comes up to half a second later
	void EyesLetGo(const CUnit& t) const {
		for (const int id : owners) {
			const CUnit* g = unitHandler.GetUnit(id);
			if (g == nullptr || g->isDead) continue;
			for (CWeapon* w : g->weapons)
				if (w->GetCurrentTarget().unit == &t && GiantsApi::Refuses(*w, t.id)) w->DropCurrentTarget();   // KT1 lint: allow direct-write no check mode
		}
	}

	template<class CP> void Tractor(CUnit* g, int slot, const CP& cp, int frame) {
		CWeapon* w = g->weapons[slot];
		Claw& c = claws[{g->id, slot}];
		c.owner = g->GetSyncID();
		const bool fired = c.lastReload >= 0 && w->reloadStatus > c.lastReload;
		c.lastReload = w->reloadStatus;
		if (c.target < 0) {
			if (!w->HaveUnitTarget()) return;
			CUnit* t = w->GetCurrentTarget().unit;
			const float lo = ParamNumber(cp, "spc_tractor_min", Core::Giants::CLAW_MIN), hi = ParamNumber(cp, "spc_tractor_range", Core::Giants::CLAW_RANGE);
			const bool may = Grabbable(g, t) && Core::Giants::ClawReaches(g->pos.SqDistance2D(t->pos), lo, hi);
			const Core::Giants::ClawGrab grab = Core::Giants::ClawTry(fired, may, frame, c.nextGrab);
			if (grab == Core::Giants::ClawGrab::Refuse) w->DropCurrentTarget();   // KT1 lint: allow direct-write no check mode
			if (grab != Core::Giants::ClawGrab::Take) return;
			c.target = t->id; c.instance = t->GetSyncID(); held.insert(t->id);
			EyesLetGo(*t);
			c.hold.Start(frame, w->weaponMuzzlePos.distance(t->pos));
			return;
		}
		CUnit* t = unitHandler.GetUnit(c.target);   // alive: GameFrame dropped the rest
		static const char* const SPEED[3] = {"spc_tractor_speed_t1", "spc_tractor_speed_t2", "spc_tractor_speed_t3"};
		const int tier = std::max(1, std::min(3, Tier(t)));
		const Core::Giants::ClawAct act = c.hold.Step(frame, ParamNumber(cp, SPEED[tier - 1], Core::Giants::ClawSpeed(tier)), GAME_SPEED,
			t->health, ParamNumber(cp, "spc_tractor_floor", 241), Core::Giants::ClawHurtSteps(ParamNumber(cp, "spc_tractor_damage_frames", 0)));
		// the arm stays on what it holds, and shoots at nothing else
		if (w->GetCurrentTarget().unit != t && !w->Attack(SWeaponTarget(t, true))) w->DropCurrentTarget();   // KT1 lint: allow direct-write no check mode
		if (!c.hold.Attached()) return;
		if (!c.taken) Take(*t, c);
		t->neutral = c.neutral || c.hold.Hidden();
		if (!t->UsingScriptMoveType()) t->EnableScriptMoveType();   // after a load
		const float3 muzzle = w->weaponMuzzlePos, away = t->pos - muzzle;
		const float d = away.Length();
		const float3 at = d > c.hold.left ? muzzle + away * (c.hold.left / d) : t->pos;
		t->Move(at, false);   // KT1 lint: allow direct-write no check mode
		if (act == Core::Giants::ClawAct::Hurt) {
			DamageArray dmg(ParamNumber(cp, "spc_tractor_damage", 240));
			t->DoDamage(dmg, ZeroVector, g, -1, -1);   // KT1 lint: allow direct-write no check mode
			return;
		}
		if (act != Core::Giants::ClawAct::Drop) return;
		w->DropCurrentTarget();   // KT1 lint: allow direct-write no check mode
		t->neutral = c.neutral;
		c.target = -1;
		c.taken = false;
		if (t->unitDef->canfly) {
			held.erase(t->id);
			t->ForcedKillUnit(g, false, false, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write no check mode
			return;
		}
		falls[t->id] = {t->GetSyncID(), 0.0f};
	}

	std::vector<int> owners;
	std::vector<int> giantDefs;   // the defs with barrels or claws (read in Start, not saved)
	std::map<int, Barrel> barrels;
	std::map<ArmId, Claw> claws;
	std::map<int, Fall> falls;
	std::unordered_set<int> held;   // by an arm, or falling from one
};

} // namespace

bool GiantsApi::Refuses(const CWeapon& weapon, int unit) {
	if (clawHeld == nullptr || clawHeld->empty() || !clawHeld->contains(unit)) return false;
	const bool clawed = Data::ParamNumber(weapon.owner->unitDef->customParams, "spc_tractor_range", 0) > 0;
	return Core::Giants::LetsGoOfHeld(true, clawed, weapon.weaponNum);
}

KT1_REGISTER_SYSTEM(Giants, 4860, Giants)

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Giants (version 2). Two behaviours of the T4 stand-in giants, read from unit customParams (band abilities):
//   13-024 rotating barrels: a unit with spc_barrel_count turns its piece "barrels" one barrel on (360/n degrees about z)
//          each time its first weapon fires (reloadStatus moves forward). As the original: a six-barrel drum that steps
//          to the next barrel per shot (visual only).
//   13-028 tractor claw: a unit with spc_tractor_range grabs one enemy unit at a time between spc_tractor_min and
//          spc_tractor_range elmos, every spc_tractor_reload frames (PARITY: the original's 0.5 s). Targets: mobile, not air-immune, not a structure,
//          not naval, below tier 4, not already held. The target is pulled to the giant at a speed by its tier
//          (spc_tractor_speed_t1/t2/t3, elmos per second) and takes spc_tractor_damage every spc_tractor_damage_frames
//          while above spc_tractor_floor health. On arrival, or at the floor, it is destroyed (the original crushes
//          aircraft and drops land units to their death). The giant dying lets its target go.
//
// Replaces:   nothing (no gadget had it)
// Switch:     mod option kt1_giants = 0 / 1; on by default; family combat. No check mode
// Unit data:  customParams spc_barrel_count; spc_tractor_* (game design/bands/land_mega.toml)
// State:      per giant: barrel step, last reload; held target and next grab/damage frame. Earlier saves start without held units.
// Writes:     piece turns (script Turn), unit position (Move), damage and kill
// Determinism: units scanned by id ascending

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <map>
#include "Game/KT1/Core/Giants/Claw.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include <unordered_set>

#include "Game/KT1/Data/LuaParams.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Scripts/UnitScript.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Weapons/Weapon.h"

namespace KT1 {
namespace {

using Data::ParamNumber;
constexpr const char* NAME = "Giants";
constexpr float TAU = 6.28318531f;

struct Barrel { std::int64_t owner = -1; int piece = -1; int step = 0; int lastReload = -1; int count = 0; };
struct Claw { std::int64_t owner = -1; std::int64_t instance = -1; int target = -1; int nextGrab = 0; int nextHurt = 0; };

int Tier(const CUnit* u) { return static_cast<int>(ParamNumber(u->unitDef->customParams, "tier", 1)); }

class Giants : public Rule {
public:
	Giants() : Rule({NAME, 2, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	// Save only live handles, in unit-ID order. Sync IDs protect against
	// recycled slots within a match. They are local, not part of the wire data.
	void Save(Core::Registry::Writer& out) const override {
		for (const auto& [id, c] : claws) {
			if (!Current(id, c.owner)) continue;
			out.I32(id);
			out.I32(Current(c.target, c.instance) ? c.target : -1);
			out.I32(c.nextGrab);
			out.I32(c.nextHurt);
		}
		out.I32(-1);
		for (const auto& [id, b] : barrels) {
			if (!Current(id, b.owner)) continue;
			out.I32(id);
			out.I32(b.step);
			out.I32(b.lastReload);
		}
		out.I32(-1);
	}

	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		if (version != 1) return false;
		decltype(claws) loadedClaws;
		decltype(barrels) loadedBarrels;
		decltype(held) loadedHeld;
		while (in.Ok()) {
			const int id = in.I32();
			if (id == -1) break;
			const CUnit* g = unitHandler.GetUnit(id);
			if (!g || g->isDead || !g->unitDef || loadedClaws.contains(id)
					|| ParamNumber(g->unitDef->customParams, "spc_tractor_range", 0) <= 0) return false;
			Claw& c = loadedClaws[id];
			c.owner = g->GetSyncID();
			c.target = in.I32();
			c.nextGrab = in.I32();
			c.nextHurt = in.I32();
			if (c.nextGrab < 0 || c.nextHurt < 0) return false;
			if (c.target == -1) continue;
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
		if (!in.Ok() || !in.AtEnd()) return false;
		claws.swap(loadedClaws);
		barrels.swap(loadedBarrels);
		held.swap(loadedHeld);
		return true;
	}

	bool LoadWithoutChunk() override {
		// Earlier versions tracked no persistent giant actions.
		claws.clear();
		barrels.clear();
		held.clear();
		return true;
	}

	static bool Current(int id, std::int64_t instance) {
		const CUnit* u = unitHandler.GetUnit(id);
		return u && !u->isDead && u->GetSyncID() == instance;
	}

	void GameFrame(int frame) override {
		// Drop old handles before the next owner of a recycled ID can act.
		for (auto it = claws.begin(); it != claws.end();) {
			const CUnit* g = unitHandler.GetUnit(it->first);
			Claw& c = it->second;
			if (g == nullptr || g->isDead || g->GetSyncID() != c.owner) {
				held.erase(c.target);
				it = claws.erase(it);
				continue;
			}
			if (c.target >= 0) {
				const auto* t = unitHandler.GetUnit(c.target);
				if (!t || t->isDead || t->GetSyncID() != c.instance || t->GetTransporter() || teamHandler.Ally(g->allyteam, t->allyteam)) {
					held.erase(c.target);
					c.target = -1;
				}
			}
			++it;
		}
		for (auto it = barrels.begin(); it != barrels.end();) {
			const auto* u = unitHandler.GetUnit(it->first);
			if (!u || u->isDead || u->GetSyncID() != it->second.owner) it = barrels.erase(it); else ++it;
		}
		// Only the owners need sorting. Do not hold an active-list iterator
		// across an effect that can create or remove units.
		owners.clear();
		for (const CUnit* u: unitHandler.GetActiveUnits()) {
			if (u->isDead || u->beingBuilt) continue;
			const auto& cp = u->unitDef->customParams;
			if (cp.contains("spc_barrel_count") || cp.contains("spc_tractor_range")) owners.push_back(u->id);
		}
		std::sort(owners.begin(), owners.end());
		for (int id: owners) {
			CUnit* u = unitHandler.GetUnit(id);
			if (!u || u->isDead || u->beingBuilt) continue;
			const auto& cp = u->unitDef->customParams;
			if (ParamNumber(cp, "spc_barrel_count", 0) > 0) Barrels(u, cp);
			if (ParamNumber(cp, "spc_tractor_range", 0) > 0) Tractor(u, cp, frame);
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
		if (!t->unitDef->canfly && t->IsInWater()) return false;   // naval
		return true;
	}

	template<class CP> void Tractor(CUnit* g, const CP& cp, int frame) {
		Claw& c = claws[g->id];
		c.owner = g->GetSyncID();
		CUnit* t = c.target >= 0 ? unitHandler.GetUnit(c.target) : nullptr;
		if (t != nullptr && t->isDead) t = nullptr;
		if (t == nullptr) {
			if (c.target >= 0) { held.erase(c.target); c.target = -1; }
			if (frame < c.nextGrab) return;
			c.nextGrab = frame + static_cast<int>(ParamNumber(cp, "spc_tractor_reload", 15));
			const float lo = ParamNumber(cp, "spc_tractor_min", Core::Giants::CLAW_MIN), hi = ParamNumber(cp, "spc_tractor_range", Core::Giants::CLAW_RANGE);
			float best = hi * hi + 1;
			for (CUnit* o: unitHandler.GetActiveUnits()) {
				if (!Grabbable(g, o)) continue;
				const float d2 = g->pos.SqDistance2D(o->pos);
				if (Core::Giants::ClawReaches(d2, lo, hi) && (d2 < best || (d2 == best && t && o->id < t->id))) { best = d2; t = o; }
			}
			if (t == nullptr) return;
			c.target = t->id; c.instance = t->GetSyncID(); held.insert(t->id);
			c.nextHurt = frame + static_cast<int>(ParamNumber(cp, "spc_tractor_damage_frames", 33));
		}
		const float floorHp = ParamNumber(cp, "spc_tractor_floor", 241);
		if (frame >= c.nextHurt && t->health > floorHp) {
			c.nextHurt = frame + static_cast<int>(ParamNumber(cp, "spc_tractor_damage_frames", 33));
			DamageArray dmg(ParamNumber(cp, "spc_tractor_damage", 240));
			t->DoDamage(dmg, ZeroVector, g, -1, -1);   // KT1 lint: allow direct-write no check mode
		}
		static const char* const SPEED[3] = {"spc_tractor_speed_t1", "spc_tractor_speed_t2", "spc_tractor_speed_t3"};
		const int tier = std::max(1, std::min(3, Tier(t)));
		const float speed = ParamNumber(cp, SPEED[tier - 1], Core::Giants::ClawSpeed(tier));
		const float3 to = g->pos + UpVector * g->height * 0.5f - t->pos;
		const float d = to.Length();
		if (d <= g->radius || t->health <= floorHp) {
			held.erase(t->id); c.target = -1;
			t->ForcedKillUnit(g, false, false, -CSolidObject::DAMAGE_KILLED_LUA);   // KT1 lint: allow direct-write no check mode
			return;
		}
		t->Move(to * (Core::Giants::ClawStep(speed, d, GAME_SPEED) / d), true);   // KT1 lint: allow direct-write no check mode
	}

	std::vector<int> owners;
	std::map<int, Barrel> barrels;
	std::map<int, Claw> claws;
	std::unordered_set<int> held;
};

} // namespace

KT1_REGISTER_SYSTEM(Giants, 4860, Giants)

} // namespace KT1

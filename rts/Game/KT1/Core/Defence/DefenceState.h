/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core (LUA-FREE S22): missile and torpedo defence (REQ CMB-015 v1, CMB-025 v1), ported from cmb_defence.lua.
// No engine include. C-PRJ-1: the nearest missile is chosen over ascending projectile id (the Lua: hash order on a tie).

#ifndef KT1_CORE_DEFENCE_DEFENCESTATE_H
#define KT1_CORE_DEFENCE_DEFENCESTATE_H

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace KT1::Core::Defence {

constexpr int32_t NONE = -1;
enum class MissileKind : uint8_t { Rocket, Torpedo };

struct DefenceWeapon {             // per weapon def that defends
	float range = 0;               // elmos
	int32_t period = 1;            // steps: max(1, floor(fire period x rate + 0.5))
	float damage = 0;
	bool roster = false;           // targets "incoming rocket": shares its period with the silo-missile defence
	bool sure = false;             // a roster or torpedo defence always destroys what it hits
	MissileKind kind = MissileKind::Rocket;
};

struct Missile { int32_t projectile = NONE; int32_t ally = NONE; float health = 0; MissileKind kind = MissileKind::Rocket; };
struct Gun { int32_t weapon = 0; int32_t weaponDef = NONE; int32_t ready = 0; };   // weapon number from 1
struct Defender { int32_t unit = NONE; std::vector<Gun> guns; };                    // guns ascending weapon number

struct DefenceState {
	std::vector<DefenceWeapon> weapons;   // by weapon def id
	std::vector<bool> defends;            // by weapon def id
	std::vector<Missile> missiles;        // ascending projectile id
	std::vector<Defender> defenders;      // ascending unit id
	bool shares = false;                  // spc_silo.lua shares its missile defence's table (GG.SpcSilo.abmReady)
	std::map<int32_t, int32_t> sharedReady;   // unit -> the step of its next shot; absent: 0
	int32_t SharedReady(int32_t unit) const {
		const auto it = sharedReady.find(unit);
		return it == sharedReady.end() ? 0 : it->second;
	}
	void MissileCreated(int32_t projectile, int32_t ally, float health, MissileKind kind);
	void MissileGone(int32_t projectile);
	void DefenderCreated(int32_t unit, const std::vector<std::pair<int32_t, int32_t>>& weapons);   // (number, def)
	void DefenderGone(int32_t unit);
};

class DefenceWorld {
public:
	virtual ~DefenceWorld() = default;
	virtual bool UnitPosition(int32_t unit, float (&p)[3]) = 0;
	virtual int32_t AllyTeam(int32_t unit) = 0;
	virtual bool BeingBuilt(int32_t unit) = 0;
	virtual bool MissilePosition(int32_t projectile, float (&p)[3]) = 0;
	virtual int32_t PeriodOverride(int32_t unit) = 0;            // design/rules.lua fire_period by unit def, steps; NONE
	virtual void Shot(int32_t unit, int32_t step, int32_t missile) = 0;         // GG.CmbDefence.shots
	virtual void Kill(int32_t unit, int32_t step, int32_t missile) = 0;         // log, then DeleteProjectile
};

struct StepValues { float threshold = 0; int32_t extraSteps = 0; };   // death_threshold; scan_extra_tick x steps per tick

// one GameFrame: each defender ascending, each gun ascending
void Step(DefenceState& state, int32_t step, const StepValues& values, DefenceWorld& world);

} // namespace KT1::Core::Defence

#endif

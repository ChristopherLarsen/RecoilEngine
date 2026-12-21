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

constexpr float FLARE_CONTACT_RADIUS = 1.05f;   // DESIGN: near the flare projectile body's 1.0
constexpr int32_t FLARE_MAX_REDIRECTED = 3;     // the original cap, exact
constexpr float FLARE_KILL_BASE_S = 1.05f;      // DESIGN: near the original 1.0-1.5 s delayed kill
constexpr float FLARE_KILL_SPREAD_S = 0.5f;

struct DefenceWeapon {             // per weapon def that defends
	float range = 0;               // elmos
	int32_t period = 1;            // steps: max(1, floor(fire period x rate + 0.5))
	float damage = 0;
	bool roster = false;           // targets "incoming rocket": shares its period with the silo-missile defence
	MissileKind kind = MissileKind::Rocket;
	int32_t shots = 1;             // interceptors leaving in one firing, all at the one target; one reload for them all
};

struct FlareWeapon {                 // per weapon def that spawns a lure flare
	float radii[3] = {13.5f, 18.5f, 23.5f};   // elmos; only radii[2] (the outer) is checked
	float damage = 205;
};

struct ChargeWeapon {                // per weapon def that spawns a decoy charge
	float radius = 9.5f;             // elmos; DESIGN: near the original 9 (UEF)
	int32_t deflect = 3;             // torpedoes it can deflect; the original cap, exact
};

struct Missile {
	int32_t projectile = NONE; int32_t ally = NONE; float health = 0; MissileKind kind = MissileKind::Rocket;
	bool redirected = false; int32_t killAt = NONE; int32_t launcher = NONE;   // a flare's delayed kill, by its launcher unit
};
struct Flare { int32_t projectile = NONE; int32_t ally = NONE; int32_t launcher = NONE; int32_t weaponDef = NONE; int32_t redirected = 0; };
struct Charge { int32_t projectile = NONE; int32_t ally = NONE; int32_t launcher = NONE; int32_t weaponDef = NONE; int32_t deflected = 0; };
struct Gun { int32_t weapon = 0; int32_t weaponDef = NONE; int32_t ready = 0; };   // weapon number from 1
struct Defender { int32_t unit = NONE; std::vector<Gun> guns; };                    // guns ascending weapon number

struct DefenceState {
	std::vector<DefenceWeapon> weapons;   // by weapon def id
	std::vector<bool> defends;            // by weapon def id
	std::vector<FlareWeapon> flareWeapons;   // by weapon def id
	std::vector<bool> isFlare;            // by weapon def id
	std::vector<ChargeWeapon> chargeWeapons;   // by weapon def id
	std::vector<bool> isCharge;           // by weapon def id
	std::vector<Missile> missiles;        // ascending projectile id
	std::vector<Flare> flares;            // ascending projectile id
	std::vector<Charge> charges;          // ascending projectile id
	std::vector<Defender> defenders;      // ascending unit id
	bool shares = false;                  // spc_silo.lua shares its missile defence's table (GG.SpcSilo.abmReady)
	std::map<int32_t, int32_t> sharedReady;   // unit -> the step of its next shot; absent: 0
	int32_t SharedReady(int32_t unit) const {
		const auto it = sharedReady.find(unit);
		return it == sharedReady.end() ? 0 : it->second;
	}
	void MissileCreated(int32_t projectile, int32_t ally, float health, MissileKind kind);
	void MissileGone(int32_t projectile);
	void FlareCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef);
	void FlareGone(int32_t projectile);
	void ChargeCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef);
	void ChargeGone(int32_t projectile);
	void DefenderCreated(int32_t unit, const std::vector<std::pair<int32_t, int32_t>>& weapons);   // (number, def)
	void DefenderGone(int32_t unit);
};

class DefenceWorld {
public:
	virtual ~DefenceWorld() = default;
	virtual bool UnitPosition(int32_t unit, float (&p)[3]) = 0;
	virtual int32_t AllyTeam(int32_t unit) = 0;
	virtual bool Inactive(int32_t unit) = 0;
	virtual bool MissilePosition(int32_t projectile, float (&p)[3]) = 0;
	virtual int32_t PeriodOverride(int32_t unit) = 0;            // design/rules.lua fire_period by unit def, steps; NONE
	virtual void Shot(int32_t unit, int32_t step, int32_t missile) = 0;         // GG.CmbDefence.shots
	virtual void Kill(int32_t unit, int32_t step, int32_t missile) = 0;         // log, then DeleteProjectile
	virtual void Lure(int32_t missile, int32_t flare) = 0;                      // retarget the missile onto the flare projectile
	virtual float Random() = 0;                                                 // the synced math.random()
};

// scan_extra_tick x steps per tick; stepsPerSecond handed in by the adapter. threshold (the config's death_threshold) is kept
// harmless for the config's sake: since 07-026 a missile dies only when its health reaches 0 (CMB-015 v1 R4)
struct StepValues { float threshold = 0; int32_t extraSteps = 0; int32_t stepsPerSecond = 1; };

// one GameFrame: each defender ascending, each gun ascending
void Step(DefenceState& state, int32_t step, const StepValues& values, DefenceWorld& world);

} // namespace KT1::Core::Defence

#endif

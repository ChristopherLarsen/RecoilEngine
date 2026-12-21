/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core (LUA-FREE S22): cmb_drop.lua's bookkeeping round DropFit: the salvo per (carrier, weapon def), the fall set at
// release and once more on the next step. Map units and seconds, except where the World says elmos. No engine include.

#ifndef KT1_CORE_DROP_DROPSTATE_H
#define KT1_CORE_DROP_DROPSTATE_H

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Drop/DropFit.h"
#include "Game/KT1/Core/Registry/SaveLists.h"

namespace KT1::Core::Drop {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when what SaveDrop writes changes

struct BombDef {                   // per weapon def that drops fitted bombs
	bool known = false;
	int32_t n = 1;                 // the salvo's size
	float salvoDelay = 0;          // seconds
	bool carpet = false;           // the bombs after the first fall about the place the first was aimed at, whatever the target does
};

struct DropValues {
	float elmosPerMu = 1;
	int32_t stepsPerSecond = 1;
	float factor = 0, defaultAccel = 0;
};

// what the engine gives one release
class World {
public:
	virtual ~World() = default;
	virtual bool ShotPosition(int32_t pro, float (&p)[3]) = 0;                // elmos; false: gone
	virtual bool ShotVelocity(int32_t pro, float& vx, float& vz) = 0;         // elmos a step
	virtual bool UnitVelocity(int32_t unit, float& vx, float& vz) = 0;        // elmos a step; false: no such unit
	// the owner's weapon target or attack order: a unit (moving) or a ground point; elmos, elmos a step
	virtual bool TargetOf(int32_t owner, int32_t weapon, Target& out) = 0;
	virtual float Ground(float x, float z) = 0;                               // elmos
	virtual std::vector<float> Offsets(int32_t owner) = 0;                    // its def's drop_offsets
	virtual void SetShotGravity(int32_t pro, float g) = 0;                    // elmos a step squared
};

// GG.CmbDrop.last
struct DropRecord {
	bool made = false;
	int32_t k = 0, n = 0;
	FitResult fit;
	float rx = 0, rz = 0;
	bool hasTarget = false;
	Target target;
};

struct DropState {
	std::vector<BombDef> bombs;    // by weapon def id
	DropValues values;
	std::map<std::pair<int32_t, int32_t>, Salvo> salvos;   // (owner, weapon def)
	std::vector<std::pair<int32_t, float>> refit;          // projectile, gravity: set again on the next step

	DropRecord Created(int32_t pro, int32_t owner, int32_t weapon, int32_t step, World& world);   // gadget:ProjectileCreated
	void GameFrame(World& world);
	void UnitDestroyed(int32_t unit);
};

void SaveDrop(const DropState& state, Registry::Writer& w);
bool LoadDrop(DropState& state, Registry::Reader& r);

} // namespace KT1::Core::Drop

#endif

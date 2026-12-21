/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES
// KT1 AI core: giant (experimental) and carrier roles (port 14-051), and the missing platoon kinds (port 14-052).
// No engine include. Behaviour in our words, after the original's experimental and platoon behaviours (read for
// reference only): a carrier or mobile factory keeps building air or land units and holds back behind the army; a
// giant saucer hunts the most valuable structure in reach; a battleship or other giant attack unit joins the strongest
// attack target. Reclaim, capture, guard, hunt and tactical missile platoons are new kinds with their own target pick.
#pragma once

#include <vector>

namespace KT1::Core::AI::Roles {

enum class Giant { Carrier, MobileFactory, Saucer, Battleship, Walker };
enum class GiantAct { BuildAndHold, HuntStructure, Assault };

struct GiantValues {
	float holdBehind = 40;   // PARITY:14-051 elmos a carrier or mobile factory keeps behind the army's front
	int carrierQueue = 5;    // PARITY:14-051 units a carrier keeps queued
};
GiantAct ActFor(Giant g);

enum class Platoon { Reclaim, Capture, Guard, Hunt, TacticalMissile };

struct Thing {
	int id = -1;
	float x = 0, z = 0;
	float mass = 0;        // wreck mass, or the structure's cost for hunt and missile picks
	float health = 1;      // share 0..1; capture wants it low
	bool structure = false, enemy = false, shielded = false;
};

struct PlatoonValues {
	float reclaimMinMass = 10;    // PARITY:14-052 wrecks below this mass are not worth a trip
	float reclaimReach = 256;     // PARITY:14-052 map units (not elmos) from the engineer it looks for wrecks; the original searches 8 or 16 grid cells, up to the whole map (DS-000187)
	float captureMaxHealth = 0.5f; // DESIGN: capture only half-dead structures, the capture takes longer on healthy ones
	float missileReach = 1024;    // PARITY:14-052 tactical missile range in elmos
};

// the best target for that platoon kind from (x,z), or -1; ties: higher worth, then nearer, then lower id
int PickTarget(Platoon p, float x, float z, const std::vector<Thing>& things, const PlatoonValues& v = {});

// a guard platoon follows its charge and stays within this many elmos
constexpr float GUARD_LEASH = 30;   // PARITY:14-052

} // namespace KT1::Core::AI::Roles

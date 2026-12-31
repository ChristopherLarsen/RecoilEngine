/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields core (LUA-FREE S22): the shots in flight and the blasts cmb_shields.lua keeps (its flying, blasts and byShooter
// tables) and the walks over them. No engine include.

#ifndef KT1_CORE_SHIELDS_SHIELDBOOK_H
#define KT1_CORE_SHIELDS_SHIELDBOOK_H

#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Shields/ShieldState.h"

namespace KT1::Core::Shields {

constexpr float BLAST_KEEP_S = 1.0f;   // DESIGN (2026-10-30): seconds a blast is kept for the units its damage reaches later (30 frames in the Lua)

// per weapon def
struct ShotDef {
	bool known = false;
	float damage = 0;
	float blast = -1;              // an area hit's amount at impact (CMB-010 R8; the damage rule's FirstHitAmount); -1: damage
	float Blast() const { return blast >= 0 ? blast : damage; }
	std::string dtype = "kinetic";
	bool area = false;
	float radius = 0;              // elmos
	bool artillery = false;
	bool beam = false;
	float shieldDamage = 0;        // port 13-025: more damage that only a shield takes (weapon customParam shield_damage)
	float OnShield() const { return damage + shieldDamage; }
};

struct Flight {
	int32_t weapon = NONE, ally = NONE, attacker = NONE;
	std::map<int32_t, bool> inside;   // by shield unit
	float p[3] = {0, 0, 0};           // where it was last seen
	bool stopped = false;
	bool Inside(int32_t u) const { const auto it = inside.find(u); return it != inside.end() && it->second; }
};

// a projectile id, "x<n>" for GG.Shields.Blast, or "e<weapon>:<owner>:<frame>"
struct BlastKey {
	enum Kind : uint8_t { Projectile, Called, Exploded } kind = Projectile;
	int32_t a = 0, b = 0, c = 0;
	bool operator<(const BlastKey& o) const { return std::tie(kind, a, b, c) < std::tie(o.kind, o.a, o.b, o.c); }
};

// projectiles, as the walks ask
class ShotWorld {
public:
	virtual ~ShotWorld() = default;
	virtual bool ShotPosition(int32_t projectile, float (&p)[3]) = 0;
	virtual void DeleteShot(int32_t projectile) = 0;
	// shield-upgrade-damage: what this shot itself carries, when an upgrade of its shooter changed it: the damage, the blast's radius
	// (elmos) and the blast's amount at impact. false: as the weapon's def says
	virtual bool ShotOwn(int32_t /*projectile*/, float& /*damage*/, float& /*radius*/, float& /*blast*/) { return false; }
	// DS-000094: the shot's area damage, dealt at p (no burst look of its own: the bubble's hit shows)
	virtual void BurstShot(int32_t /*projectile*/, const float (&/*p*/)[3]) {}
	// a shield stopped the shot at p, before it is deleted: the weapon's own look on a shield (look only)
	virtual void ShotStruck(int32_t /*projectile*/, int32_t /*weapon*/, int32_t /*attacker*/, const float (&/*p*/)[3]) {}
	// a shell that splits on impact splits where the shield stops it, too; its pieces start outside and strike the shield themselves
	virtual void SplitShot(int32_t /*projectile*/, const float (&/*p*/)[3]) {}
};

struct ShieldBook {
	std::vector<ShotDef> shots;       // by weapon def id
	std::map<int32_t, Flight> flying;
	std::map<BlastKey, Blast> blasts;
	std::map<std::pair<int32_t, int32_t>, Blast> byShooter;   // (weapon def, attacker or NONE)
	int32_t blastSeq = 0;
	bool nuclear = false;   // set while an instant strategic warhead deals its damage; not saved
	// above 0 while a strategic warhead or a command unit's death deals its damage: a transport shield does not cover its
	// cargo then. PARITY: units/XEA0306/XEA0306_script.lua:81-86 (Nuke and Deathnuke); a count, as deaths chain; not saved
	int32_t cargoOpen = 0;

	const ShotDef* Shot(int32_t weapon) const {
		return (weapon >= 0 && static_cast<size_t>(weapon) < shots.size() && shots[weapon].known) ? &shots[weapon] : nullptr;
	}
	// the weapon's def as shot pro carries it (ShotOwn); own: where the changed copy is kept. nullptr: an unknown weapon
	const ShotDef* ShotOf(int32_t weapon, int32_t pro, ShotWorld& shotWorld, ShotDef& own) const;
	// gadget:ProjectileCreated; ally: the owner's, NONE without a valid owner
	void Created(const ShieldState& state, int32_t pro, int32_t owner, int32_t ally, int32_t weapon, ShieldWorld& world, ShotWorld& shotWorld);
	Blast& NewBlast(ShieldState& state, const BlastKey& key, const float (&p)[3], float r, float amount, const std::string& dtype,
		int32_t ally, int32_t attacker, int32_t step, ShieldWorld& world, int32_t weapon = NONE, float vsStructure = -1, float vsCommand = -1);
	// a ring of a slow strategic warhead (RingAbsorb), from inner to r
	Blast& NewRing(ShieldState& state, const BlastKey& key, const float (&p)[3], float inner, float r, float amount, const std::string& dtype,
		int32_t ally, int32_t attacker, int32_t step, ShieldWorld& world);
	Blast* ProjectileBlast(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, ShotWorld& shotWorld);
	void Destroyed(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, ShotWorld& shotWorld);
	// gadget:Explosion; ownerAlly: the owner's ally team, NONE without a valid owner
	void Exploded(ShieldState& state, int32_t weapon, const float (&p)[3], int32_t owner, int32_t ownerAlly, int32_t pro, int32_t step,
		ShieldWorld& world, ShotWorld* shotWorld = nullptr);
	// where shot pro, that went off at p in this step, burst for the bubbles: where its blast stands in the book, or will (BurstPoint); else p
	void BurstAt(ShieldState& state, int32_t pro, int32_t step, ShieldWorld& world, float (&p)[3]);
	// CMB-006 v5 R6, CMB-022 v4 (derived from CMB-010 R4, R8): a pulse or later stage of an area weapon is a blast of its own
	// with its own amount; it is the shooter's blast for the damage it deals now
	void FollowUp(ShieldState& state, int32_t weapon, const float (&p)[3], float r, float amount, int32_t owner, int32_t ownerAlly,
		int32_t step, ShieldWorld& world);
	void Expire(int32_t step);
	void Crossing(ShieldState& state, int32_t step, ShieldWorld& world, ShotWorld& shotWorld);

	struct Hit { int32_t unit, carrier, weapon, projectile, attacker; };   // NONE where there is none
	struct BeamHit { int32_t unit = NONE; float dist = 0; float point[3] = {0, 0, 0}; };
	// CMB-009 v4 R9: the nearest up bubble the beam segment from..from+dir*len enters; its shield takes the pulse
	bool BeamStop(ShieldState& state, int32_t weaponDefId, const ShotDef& shot, int32_t attacker, bool collideFriendly,
		const float (&from)[3], const float (&dir)[3], float len, int32_t step, ShieldWorld& world, BeamHit& out);
	// silo-tml-bubble: a silo tactical missile's ground track prev..at (x, z) crossing into an enemy up bubble. heights: the
	// missile's at prev and at; none: the bubble is met as a cylinder. The first bubble the track touches takes amount, with spill. True: the missile is stopped
	bool MissileStop(ShieldState& state, const float (&prev)[2], const float (&at)[2], int32_t ally, int32_t attacker, float amount,
		int32_t step, ShieldWorld& world, const float* heights = nullptr);
	// gadget:UnitPreDamaged: the damage; stopped: the impulse is 0 too
	float PreDamaged(ShieldState& state, const Hit& h, float damage, int32_t step, bool& stopped, ShieldWorld& world, ShotWorld& shotWorld);
	float ShelterCalled(const ShieldState& state, int32_t handle, int32_t unit, float damage, ShieldWorld& world) const;
	float ShelterCalledAt(const ShieldState& state, int32_t handle, const float (&p)[3], float damage, ShieldWorld& world) const;   // a wreck or a prop
};

} // namespace KT1::Core::Shields

#endif

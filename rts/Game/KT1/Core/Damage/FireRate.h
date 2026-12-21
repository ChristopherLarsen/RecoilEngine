/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Damage core: how much damage a weapon deals in a second, for the auto-targeting estimate. Engine-free.

#ifndef KT1_CORE_DAMAGE_FIRERATE_H
#define KT1_CORE_DAMAGE_FIRERATE_H

namespace KT1::Core::Damage {

// damage: of one projectile; salvo: shots a firing; projectiles: those leaving together in each shot; reload: frames
inline float DamagePerSecond(float damage, int salvo, int projectiles, int reload, int fps) {
	return damage * salvo * projectiles / reload * fps;
}

} // namespace KT1::Core::Damage

#endif

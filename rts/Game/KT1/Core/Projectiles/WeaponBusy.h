#pragma once
// DS-000054: the original's unit-wide weapon Busy lock. A weapon in the middle of a salvo holds its unit busy
// unless it is NotExclusive (customparams not_exclusive = "1"); while the unit is busy no other weapon starts firing.
#include <cstddef>

namespace Core::Projectiles {

inline bool HoldsBusy(int salvoLeft, bool notExclusive) { return salvoLeft > 0 && !notExclusive; }

// any weapon other than `self` holds the unit busy; Weapons: indexable, each with salvoLeft and notExclusive via `get`
template <class List, class Get>
bool BusyByOther(const List& weapons, std::size_t self, Get get) {
	for (std::size_t i = 0; i < weapons.size(); ++i) {
		if (i == self) continue;
		int salvoLeft = 0;
		bool notExclusive = false;
		get(weapons[i], salvoLeft, notExclusive);
		if (HoldsBusy(salvoLeft, notExclusive)) return true;
	}
	return false;
}

}

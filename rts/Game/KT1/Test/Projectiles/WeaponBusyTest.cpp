// DS-000054: the unit-wide weapon Busy lock
#include "../KT1Test.h"
#include "Game/KT1/Core/Projectiles/WeaponBusy.h"

#include <vector>

namespace {
struct W { int salvoLeft; bool notExclusive; };
const auto GET = [](const W& w, int& left, bool& ne) { left = w.salvoLeft; ne = w.notExclusive; };
}

KT1_CASE("WPN-DS54-BUSY-LOCK", "DS-000054: another weapon's salvo blocks firing unless that weapon is NotExclusive") {
	using Core::Projectiles::BusyByOther;
	using Core::Projectiles::HoldsBusy;
	KT1_CHECK(HoldsBusy(3, false));
	KT1_CHECK(!HoldsBusy(0, false));
	KT1_CHECK(!HoldsBusy(3, true));
	std::vector<W> racks{{9, false}, {0, false}};          // rack 0 mid-salvo
	KT1_CHECK(BusyByOther(racks, 1, GET));                  // rack 1 waits
	KT1_CHECK(!BusyByOther(racks, 0, GET));                 // its own salvo does not count
	racks[0].notExclusive = true;
	KT1_CHECK(!BusyByOther(racks, 1, GET));                 // NotExclusive never holds the unit
	std::vector<W> idle{{0, false}, {0, false}};
	KT1_CHECK(!BusyByOther(idle, 1, GET));
}

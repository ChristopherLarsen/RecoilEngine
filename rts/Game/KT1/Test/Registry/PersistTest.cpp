/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core tests (LUA-FREE H06 part 1): which running systems stop a saved game's load.

#include "Game/KT1/Core/Registry/Persist.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Registry;

PersistRow Row(const char* name, bool synced, SwitchMode mode, Persist persist) { return {name, synced, mode, persist}; }

} // namespace

KT1_CASE("REG-LOAD-NONE", "with no system running, or only declared ones, a load goes ahead") {
	KT1_CHECK(LoadBlockers({}).empty());
	KT1_CHECK(LoadBlockers({Row("Economy", true, SwitchMode::Off, Persist::Unknown)}).empty());
	KT1_CHECK(LoadBlockers({Row("Census", true, SwitchMode::On, Persist::Stateless),
		Row("Economy", true, SwitchMode::Check, Persist::Saved)}).empty());
	KT1_CHECK(LoadBlockMessage({}).empty());
}

KT1_CASE("REG-LOAD-BLOCK", "a running synced system with no declaration stops the load, on or in check") {
	const auto b = LoadBlockers({Row("Economy", true, SwitchMode::On, Persist::Unknown),
		Row("Census", true, SwitchMode::On, Persist::Stateless), Row("UnitAnim", true, SwitchMode::Check, Persist::Unknown)});
	KT1_CHECK(b.size() == 2);
	KT1_CHECK(b.size() == 2 && b[0] == "Economy" && b[1] == "UnitAnim");
	const std::string m = LoadBlockMessage(b);
	KT1_CHECK(m.find(" Economy UnitAnim.") != std::string::npos);
}

KT1_CASE("REG-LOAD-ONE", "one blocker among saved and stateless systems is named alone") {
	const auto b = LoadBlockers({Row("Economy", true, SwitchMode::Check, Persist::Saved),
		Row("UnitAnim", true, SwitchMode::On, Persist::Unknown), Row("Census", true, SwitchMode::On, Persist::Stateless)});
	KT1_CHECK(b.size() == 1 && b[0] == "UnitAnim");
	KT1_CHECK(LoadBlockMessage(b).find("have: UnitAnim. ") != std::string::npos);
}

KT1_CASE("REG-LOAD-UNSYNCED", "an unsynced system never stops a load") {
	KT1_CHECK(LoadBlockers({Row("UnitDraw", false, SwitchMode::On, Persist::Unknown)}).empty());
}

KT1_CASE("REG-LOAD-REQUIRED-WHEN-OFF", "required synced work holds saved state even with the optional switch off") {
	PersistRow row{"UnitAnim", true, SwitchMode::Off, Persist::Unknown, true};
	const auto b = LoadBlockers({row});
	KT1_CHECK(b.size() == 1 && b[0] == "UnitAnim");
	row.persist = Persist::Saved;
	KT1_CHECK(LoadBlockers({row}).empty());
}

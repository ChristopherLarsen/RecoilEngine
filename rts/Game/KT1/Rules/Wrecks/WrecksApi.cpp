/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: WrecksApi.h, for native callers (none yet: the Lua gadgets that mark and release wrecks still do it
// through eco_wrecks.lua's stub). Writes are skipped in check mode.

#include "WrecksApi.h"

#include "Game/KT1/Core/Wrecks/WrecksReport.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/Host/SimContext.h"
#include "WrecksSystem.h"

namespace KT1::Wrecks {

namespace {

// the system, for a write: on, ready, and the caller may write
System* Writer() {
	System* system = Live();
	return (system != nullptr && system->Ready() && Check::MayWrite()) ? system : nullptr;
}

} // namespace

bool Active() { return Live() != nullptr; }

void NoWreck(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().MarkNoWreck(unit);
}

void NoOverkill(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().MarkNoOverkill(unit);
}

// the contact is the caller's step (the header gives no other; the Lua's callers may name an earlier one)
bool Release(const SimContext& context, int unit, float x, float y, float z) {
	System* system = Writer();
	CW::Wreck wreck;
	if (system == nullptr || !system->Core().Release(unit, x, y, z, context.frame, system->World(), wreck)) return false;
	CW::ReportRelease(wreck, [](const char* column, int id, int index, int count, float value) {
		Give(false, column, id, index, count, value);
	});
	return true;
}

bool ReleaseAt(int unit, float x, float y, float z, int contact) {
	System* system = Live();
	if (system == nullptr) return false;
	const Check::Running scope(NAME, false);
	system->EnsureReady();
	CW::Wreck wreck;
	return system->Core().Release(unit, x, y, z, contact, system->World(), wreck);
}

void Drop(const SimContext&, int unit) {
	if (System* system = Writer()) system->Core().Drop(unit);
}

bool PendingFor(int unit) {
	auto* system = Live();
	return system != nullptr && system->Ready() && system->Core().PendingFor(unit);
}

Made MadeOf(const SimContext&, int unit, int& feature) {
	System* system = Live();
	if (system == nullptr || !system->Ready()) return Made::Unknown;
	switch (system->Core().MadeOf(unit, feature)) {
		case CW::Made::None: return Made::None;
		case CW::Made::Held: return Made::Held;
		case CW::Made::Placed: return Made::Placed;
		case CW::Made::Unknown: break;
	}
	return Made::Unknown;
}

} // namespace KT1::Wrecks

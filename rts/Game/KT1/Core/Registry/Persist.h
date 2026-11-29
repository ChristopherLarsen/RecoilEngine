/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 registry core: whether a saved game may be loaded with the systems the game switched on (LUA-FREE H06 part 1).
// No engine include.
//
// The KT1 host saves no rule state yet (H06 part 2 adds each system's Save and Load). A synced system that holds state and
// runs (on or check) would start a loaded game empty: the economy with no stores, the animation with no poses. So the load
// stops instead, naming every such system. A system declares in RuleInfo.persist:
//
//   Unknown    (the default) treated as holding state: it blocks a load while it runs
//   Stateless  nothing to save: every value it uses is read again from the sim each frame
//   Saved      it implements Save and Load (part 2)
//
// Unsynced systems (draw, interface, audio) never block: their state is rebuilt from the sim and is not in a save.

#ifndef KT1_CORE_REGISTRY_PERSIST_H
#define KT1_CORE_REGISTRY_PERSIST_H

#include <cstdint>
#include <string>
#include <vector>

#include "Switch.h"

namespace KT1::Core::Registry {

enum class Persist : uint8_t { Unknown, Stateless, Saved };

struct PersistRow {
	std::string name;
	bool synced = false;
	SwitchMode mode = SwitchMode::Off;
	Persist persist = Persist::Unknown;
};

// the systems that stop a load, in the order given
inline std::vector<std::string> LoadBlockers(const std::vector<PersistRow>& rows) {
	std::vector<std::string> out;
	for (const PersistRow& r : rows)
		if (r.synced && r.mode != SwitchMode::Off && r.persist == Persist::Unknown) out.push_back(r.name);
	return out;
}

// the error a blocked load stops with; empty when nothing blocks
inline std::string LoadBlockMessage(const std::vector<std::string>& blockers) {
	if (blockers.empty()) return {};
	std::string m = "[KT1] this saved game cannot be loaded: these native systems hold state the save does not have:";
	for (const std::string& b : blockers) m += " " + b;
	m += ". A save keeps the switches it was made with, and their Lua stood down, so it cannot be loaded until these systems save"
	     " their state (LUA-FREE H06 part 2).";
	return m;
}

} // namespace KT1::Core::Registry

#endif

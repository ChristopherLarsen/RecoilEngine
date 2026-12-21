/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: what a saved game keeps of each part (LUA-FREE H06 pattern). No engine include.
//
// Scouts     each scout's place, still time and deployment, the pack holds, the period handed in
// Tech       each army's primaries per domain
// Adjacency  the structures placed
// Reasons    the settings handed in, the builders' slots in order, the unit caps, what each button shows and its own tooltip
// Upgrades   the settings handed in but the engine's two command ids, the tasks, the serial
// Cancels    the settings handed in, the builders, sites, cancelled items and flags, refund totals, temporary fast-decay health loss
// Not saved: what the parts read from the unit defs (Load needs a part Reset with the same defs); Reasons' last looks (they
// hold the identity of a Lua table, which a load changes: every builder is redone once, and writes what stands already);
// Cancels' worked units and the scratch lists (a pass makes them).

#ifndef KT1_CORE_ECONOMY_RULES_SAVE_H
#define KT1_CORE_ECONOMY_RULES_SAVE_H

#include "Adjacency.h"
#include "Cancel.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Reasons.h"
#include "T36.h"
#include "Tech.h"
#include "Upgrade.h"

namespace KT1::Core::EconomyRules {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: bump when what EconomyRulesSave or the rule's System writes changes

struct SaveAccess {
	// on a false Load the part is not to be used
	static void Save(const T36::Values& s, Registry::Writer& out);
	static bool Load(T36::Values& s, Registry::Reader& in);
	static void Save(const T36::Scouts& s, Registry::Writer& out);
	static bool Load(T36::Scouts& s, Registry::Reader& in);
	static void Save(const Tech::Tech& s, Registry::Writer& out);
	static bool Load(Tech::Tech& s, Registry::Reader& in);
	static void Save(const Adjacency::Adjacency& s, Registry::Writer& out);
	static bool Load(Adjacency::Adjacency& s, Registry::Reader& in, uint32_t version = SAVE_VERSION);
	static void Save(const Reasons::Reasons& s, Registry::Writer& out);
	static bool Load(Reasons::Reasons& s, Registry::Reader& in);
	static void Save(const Upgrade::Upgrades& s, Registry::Writer& out);
	static bool Load(Upgrade::Upgrades& s, Registry::Reader& in);
	static void Save(const Cancel::Cancels& s, Registry::Writer& out);
	static bool Load(Cancel::Cancels& s, Registry::Reader& in, uint32_t version = SAVE_VERSION);
};

} // namespace KT1::Core::EconomyRules

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Relations and MatchEnd: the typed display events the interface announces (Core/Common/DisplayTypes.h). The sim
// sends them with DisplayEvents::Send; nothing synced reads them back. No engine include.

#ifndef KT1_CORE_RELATIONS_RELATIONS_EVENTS_H
#define KT1_CORE_RELATIONS_RELATIONS_EVENTS_H

#include <cstdint>
#include <cstdio>
#include <string_view>

#include "Game/KT1/Core/Common/DisplayTypes.h"

namespace KT1::Core::Relations {

enum class Handover : uint8_t { Full, Partial, Killer, Defectors, DisconnectTemporary, Disconnect };

// why a beaten or absent army's units went to a player's army. rule: the share rule of this handover;
// loan: the disconnected army's commanders came with it; until: the frame the loan ends, negative: none
inline Handover HandoverOf(std::string_view rule, bool loan, int32_t until) {
	if (loan) return until >= 0 ? Handover::DisconnectTemporary : Handover::Disconnect;
	if (rule == "partial") return Handover::Partial;
	if (rule == "killer") return Handover::Killer;
	if (rule == "defect") return Handover::Defectors;
	return Handover::Full;
}

// units of army `from` are now army `to`'s
struct ArmyHanded {
	static constexpr int32_t TYPE = Core::DisplayRange::RELATIONS + 0;
	int32_t from = -1, to = -1;
	uint8_t reason = 0;             // Handover
	char after[24] = {0};           // a disconnect: the share rule once the loan ends
	void After(std::string_view rule) { std::snprintf(after, sizeof(after), "%.*s", static_cast<int>(rule.size()), rule.data()); }
};

enum class Deed : uint8_t { Accepted, Rejected, Ignored, Broken };

// army `from` answered or broke an alliance with army `to`
struct Diplomacy {
	static constexpr int32_t TYPE = Core::DisplayRange::RELATIONS + 1;
	int32_t from = -1, to = -1;
	uint8_t kind = 0;               // Deed
};

// this army left the battle by a recall
struct TeamRecalled {
	static constexpr int32_t TYPE = Core::DisplayRange::RELATIONS + 2;
	int32_t team = -1;
};

} // namespace KT1::Core::Relations

#endif

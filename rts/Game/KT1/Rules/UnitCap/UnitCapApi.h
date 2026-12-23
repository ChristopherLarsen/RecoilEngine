/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitCap: a script spawn asked by a native rule (Spring.CreateUnit asks the same; MCH-003), and the match end's defeats.

#ifndef KT1_RULES_UNITCAP_API_H
#define KT1_RULES_UNITCAP_API_H

#include <cstdint>
#include <vector>

namespace KT1::UnitCapApi {
void Defeated(int32_t team, const std::vector<int32_t>& left);   // R6: its cap is shared; left: the armies in play
bool AllowReplacement(int fromDef, int toDef, int team);
bool AllowSpawn(int def, int team);   // true while the rule is off; a refusal logs the gadget's line
bool AllowBuild(int def, int team);  // silent: true while the rule is off; false when a counted unit would pass the cap (02-074)
bool FitsTransfer(int from, int to, const std::vector<int32_t>& defs);   // MCH-004: total blueprint cost, including cargo
void TransferRefused(int to);         // FitsTransfer said no to a transfer being carried out: the receiving army hears it
bool AtCap(int team, int extra);      // GG.Mch.Cap.AtCap; false while the rule is off
bool Use(int team, float& used, float& limit);   // cap cost used and the army's cap; false: the rule is off or the army has no cap
void Bypass(bool on);                // GG.Mch.Cap.Bypass
}

#endif

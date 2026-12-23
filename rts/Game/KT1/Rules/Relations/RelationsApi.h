/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Relations: for other native rules.

#ifndef KT1_RULES_RELATIONS_API_H
#define KT1_RULES_RELATIONS_API_H

#include <cstdint>
#include <vector>

class CUnit;
namespace KT1::Core::Economy { class EconomyStep; }

namespace KT1::RelationsApi {
inline constexpr char LAST_DAMAGE[] = "mch_command_damage";   // positive damage, including non-attack damage
inline constexpr char SHARED_COMMAND[] = "mch_shared_from";   // original army + 1
inline constexpr char RECALL_AT[] = "mch_dc_recall_at";        // delayed commander leaves at this step
bool WaitingToShare(int32_t team);
void NameCommander(CUnit& unit);  // its player's name on a starting commander, for everyone who sees it; an AI's stays unnamed
inline constexpr char LOAN_OWNER[] = "kt1_oldowner";   // 15-080 first giver, +1, or zero for an unloaned unit
bool MayShare(int from, int to);   // MCH-004 R4-R6: two living, mutually allied armies
// RR-2: the engine's own share packets. True: settled here, as the HUD's gifts are or refused; false (the rule is off, and the two
// are allies): the engine's own transfer goes on
bool PacketGift(bool observer, int from, int to, float metal, float energy, const std::vector<int32_t>& units);
bool HandsOverArmies();   // may the engine give a whole army away (quit box, /aikill, /take)? Not with the rule: share_on_defeat and disconnect_share decide
void BookOverflow(const Core::Economy::EconomyStep& step);   // MCH-004 R4: once per completed live settlement
void Defeated(int32_t team, int32_t f);   // MCH-006: its units are handed over or destroyed, by the option share_on_defeat
void Abandoned(int32_t team, int32_t f);  // MCH-002 v6 R7: as Defeated by disconnect_share, at once, its command units kept for the grace
void Removing(int32_t team);              // its units are about to be destroyed: borrowed units go back, lent ones die
void Reconnected(int32_t team);           // revoke temporary control on return or defeat
void Disconnected(int32_t team);          // its allies may focus it (army_control union_on_disconnect); refreshes player control
bool Controls(int32_t team, int32_t owner);   // a player of team holds control of owner's units by hand-over, focus or union (CPlayer::SetControlledTeams)
bool IsDisconnected(int32_t team);       // its last player left and its allies took it over (recheck 01-019)
}

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Toggles core (port leaf 11-021): the unit blueprint's toggle caps and its runtime script bits. No engine include.
//
// The blueprint mask names which caps a def has (shield, weapon, jamming, intel, production, stealth, generic,
// special, cloak); the runtime mask is the blueprint copy that Add/Remove edit and Restore moves back. The script bits
// are the unit's own switches: a bit set means shield on, but jamming, intel, production, stealth, generic and cloak
// off. Weapon and special are raw bits.

#ifndef KT1_CORE_TOGGLES_TOGGLE_CAPS_H
#define KT1_CORE_TOGGLES_TOGGLE_CAPS_H

#include <cstdint>
#include <string>
#include <string_view>

namespace KT1::Core::Toggles {

enum class Cap : uint32_t {
	None = 0,
	Shield = 1,
	Weapon = 2,
	Jamming = 4,
	Intel = 8,
	Production = 16,
	Stealth = 32,
	Generic = 64,
	Special = 128,
	Cloak = 256,
};

uint32_t StartBits(uint32_t caps, bool hides);        // a new unit's script bits; hides: it cloaks by standing still (Core/StillHide)
uint32_t InitialBits(uint32_t caps, bool activated); // old saves with only a native on/off switch
inline bool SlotVisible(bool disabled, int mode, bool alternate) {
	return !disabled && (mode < 0 || alternate == (mode == 1));
}
uint32_t Value(Cap cap);
const char* Name(Cap cap);                 // "shield", "stealth"; "" for None
int BitIndex(uint32_t value);              // highest set bit: 1 -> 0 ... 256 -> 8; -1 outside 1..256
uint32_t MaskFromKinds(std::string_view kinds);   // "shield, stealth", "RULEUTC_ShieldToggle"
Cap KindFrom(std::string_view kinds);              // one kind or one RULEUTC_*Toggle; None when none or more

bool Test(uint32_t blueprint, Cap cap);           // the def names the cap
bool Allowed(uint32_t runtime, Cap cap);          // the runtime mask still has it
bool MayFlip(uint32_t runtime, Cap cap, bool carried);   // allowed and not carried

uint32_t Set(uint32_t bits, Cap cap, bool on);    // the script bit itself
uint32_t Flip(uint32_t bits, Cap cap);
// N45: beside the caps in the saved bits: the weapon mode was changed at least once, there and back too. Stays set
constexpr uint32_t MODE_WAS_SET = 1u << 16;
constexpr uint32_t NoteMode(uint32_t before, uint32_t after) {
	return after | (before & MODE_WAS_SET) | (((before ^ after) & static_cast<uint32_t>(Cap::Weapon)) != 0 ? MODE_WAS_SET : 0u);
}
uint32_t AddCap(uint32_t runtime, Cap cap);
uint32_t RemoveCap(uint32_t runtime, Cap cap);
uint32_t RestoreCaps(uint32_t blueprint);
std::string NamesForMask(uint32_t runtime);
// Update only caps controlled by the upgrade set. Existing switches keep their player settings.
void SyncUpgrades(uint32_t blueprint, uint32_t managed, uint32_t installed, uint32_t& runtime, uint32_t& bits);

// A structure that is upgrading has no weapon, production, generic or special switch; the switch keeps its setting.
// PARITY: lua/sim/units/StructureUnit.lua:977-1038 and lua/sim/Unit.lua DisableDefaultToggleCaps
bool UpgradeLocked(Cap cap, bool upgrading);
uint32_t Unlocked(uint32_t runtime, bool upgrading);   // the caps still offered; Working and upkeep keep the runtime mask
// The switches an installed upgrade has taken from the player (URL0001_script.lua:234-236, URL0301_script.lua: the cloak
// generator removes the stealth toggle cap): not offered and no upkeep of their own; the setting and its effect stay.
uint32_t Offered(uint32_t runtime, bool upgrading, uint32_t taken);

bool Inverted(Cap cap);                    // working on is the bit clear
bool Working(uint32_t bits, Cap cap);
bool PausedLook(uint32_t runtime, uint32_t bits);         // a switch the unit has is off: its working sound stops
bool Wanted(bool hasParam, float param, bool current);   // 1 on, 0 off, absent flip

} // namespace KT1::Core::Toggles

#endif

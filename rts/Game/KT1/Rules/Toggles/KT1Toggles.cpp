/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule: Toggles (version 1). The unit blueprint's toggle caps and the unit's runtime script bits (port leaf 11-021).
//
// Replaces:   the Lua script bits of lua/sim/Unit.lua (ToggleCaps and SetScriptBit/ToggleScriptBit/TestToggleCaps)
// Switch:     mod option kt1_toggles (default on)
// Unit data:  customParams spc_toggles, the caps a def has (Core/Toggles/ToggleCaps.h parses the names and RULEUTC_* spellings)
// State:      per unit: the runtime cap mask and the script bits
// Upgrading:  a structure's upgrade takes its weapon, production, generic and special switches away (Core UpgradeLocked):
//             their orders are refused and their buttons withdrawn, the settings stay. Read from EcoFrame, not saved.
// Command:    CUSTOM_TOGGLE [bitIndex, optional working on]: non-queued; a CMD_ONOFF on a unit with one cap maps into it
// Saved game: Persist::Saved, version 1; an old save seeds shield from activated and leaves the other bits clear
// ORDER: 4002, with the after-move range (IntelFacts 4000, IntelLos 4001, StillHide 4003).
//
// A unit's lane starts at its def's blueprint mask and Core StartBits: a shield on, a hiding scout's cloak off. Reads
// of a missing lane answer the def's default; GameFrame makes the lane and prunes the dead ids.

#include <algorithm>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/Toggles/ToggleCaps.h"
#include "Game/KT1/Core/Cues/AbilityCue.h"
#include "Game/KT1/Host/AllowChain.h"
#include "Game/KT1/Host/Check.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/KT1UnitData.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Common/UnitsOfDefs.h"
#include "Game/KT1/Rules/EcoFrame/EcoFrameApi.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Game/KT1/Audio/Cues/CueApi.h"   // KT1 lint: allow sim-draw-include cue API
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1 {

namespace TC = Core::Toggles;
using TC::Cap;

namespace {
constexpr const char* NAME = "Toggles";
constexpr uint32_t SAVE_VERSION = 1;
constexpr Cap CAPS[] = {Cap::Shield, Cap::Weapon, Cap::Jamming, Cap::Intel, Cap::Production, Cap::Stealth, Cap::Generic,
	Cap::Special, Cap::Cloak};
} // namespace

class TogglesRule : public Rule {
public:
	TogglesRule() : Rule({NAME, SAVE_VERSION, true, "", true, false, false, Core::Registry::Persist::Saved}) {}

	void Start() override {
		const int n = unitDefHandler->NumUnitDefs();
		defCaps.assign(n + 1, 0);
		defStart.assign(n + 1, 0);
		for (int d = 1; d <= n; ++d) {
			const UnitDef* ud = unitDefHandler->GetUnitDefByID(d);
			if (ud == nullptr) continue;
			if (const std::string* kinds = DefParams::Find(*ud, "spc_toggles")) defCaps[d] = TC::MaskFromKinds(*kinds);
			defStart[d] = TC::StartBits(defCaps[d], DefBool(ud, "stillhide", "on", false));
		}
		toggled.clear();
		for (int d = 1; d <= n; ++d) if (defCaps[d] != 0) toggled.push_back(d);
		caps.clear();
		bits.clear();
		granted.clear();
		Unlane();
		RegisterValidators();
	}

	void GameFrame(int frame) override {
		PublishUpgradeLocks();
		// most steps no unit is new and none is gone (P17): then there is nothing to make, publish or prune
		bool all = !swept;
		if (!all) ForUnitsOfDefs(toggled, [&](const CUnit* u) { all = all || !Laned(u->id); });
		if (!all) all = std::any_of(lanes.begin(), lanes.end(), [](int32_t id) { return unitHandler.GetUnit(id) == nullptr; });
		if (!all) return;
		for (CUnit* u : unitHandler.GetActiveUnits()) {
			if (u == nullptr || u->unitDef == nullptr) continue;
			const int def = u->unitDef->id;
			if (def < 0 || def >= static_cast<int>(defCaps.size()) || DefCaps(def) == 0) continue;
			const bool fresh = caps.find(u->id) == caps.end() || bits.find(u->id) == bits.end();
			EnsureLane(u->id, def);
			if (fresh) Publish(*u, bits[u->id]);
		}
		std::erase_if(caps, [](const auto& p) { return unitHandler.GetUnit(p.first) == nullptr; });
		std::erase_if(bits, [](const auto& p) { return unitHandler.GetUnit(p.first) == nullptr; });
		std::erase_if(granted, [](const auto& p) { return unitHandler.GetUnit(p.first) == nullptr; });
		Unlane();
		for (const auto& p : caps) if (bits.contains(p.first)) Lane(p.first);
		swept = true;
	}

	uint32_t SaveVersion() const override { return SAVE_VERSION; }
	void Save(Core::Registry::Writer& out) const override {
		out.U32(static_cast<uint32_t>(caps.size()));
		for (const auto& [id, mask] : caps) { out.I32(id); out.U32(mask); }
		out.U32(static_cast<uint32_t>(bits.size()));
		for (const auto& [id, mask] : bits) { out.I32(id); out.U32(mask); }
	}
	bool Load(Core::Registry::Reader& in, uint32_t version) override {
		Unlane();
		if (version != SAVE_VERSION || !ReadMap(in, caps) || !ReadMap(in, bits)) return false;
		granted.clear();
		for (const auto& [id, mask] : caps) {   // 11-115: what the runtime mask holds beyond the def counts as granted
			const CUnit* gu = unitHandler.GetUnit(id);
			if (gu != nullptr && gu->unitDef != nullptr) granted[id] = mask & ~DefCaps(gu->unitDef->id);
		}
		for (CUnit* u : unitHandler.GetActiveUnits()) {
			if (u == nullptr || u->unitDef == nullptr) continue;
			// Earlier saves did not recognize the generated "sensors"
			// spelling, so those units used the native activation state.
			const uint32_t mask = DefCaps(u->unitDef->id);
			if (!caps.contains(u->id) && mask == TC::Value(Cap::Intel)) {
				caps[u->id] = mask;
				bits[u->id] = TC::InitialBits(mask, u->activated);
			}
			Publish(*u, BitsOf(u->id));
		}
		return true;
	}
	bool LoadWithoutChunk() override {
		Unlane();
		caps.clear();
		bits.clear();
		granted.clear();
		for (CUnit* u : unitHandler.GetActiveUnits()) {
			if (u == nullptr || u->unitDef == nullptr) continue;
			const int def = u->unitDef->id;
			if (def < 0 || def >= static_cast<int>(defCaps.size())) continue;
			caps[u->id] = DefCaps(def);
			bits[u->id] = TC::InitialBits(DefCaps(def), u->activated);
			Publish(*u, bits[u->id]);
		}
		return true;
	}

	static TogglesRule* Find() {
		static constinit Registry::Kept kept{NAME};
		Rule* r = kept.Get();
		return r != nullptr && r->SwitchMode() == Mode::On ? static_cast<TogglesRule*>(r) : nullptr;
	}

	bool Test(int32_t unit, Cap cap) const { return TC::Test(DefCaps(DefOf(unit)), cap); }
	bool Allowed(int32_t unit, Cap cap) const { return TC::Allowed(CapsOf(unit), cap); }
	bool Working(int32_t unit, Cap cap) const { return Allowed(unit, cap) && TC::Working(BitsOf(unit), cap); }

	bool ModeWasSet(int32_t unit) const { return (BitsOf(unit) & TC::MODE_WAS_SET) != 0; }
	bool PausedLook(int32_t unit) const { return TC::PausedLook(CapsOf(unit), BitsOf(unit)); }

	bool Set(int32_t unit, Cap cap, bool on) {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->unitDef == nullptr || !Check::MayWrite()) return false;
		EnsureLane(unit, u->unitDef->id);
		if (!TC::MayFlip(caps[unit], cap, u->GetTransporter() != nullptr)) return false;
		bits[unit] = TC::NoteMode(bits[unit], TC::Set(bits[unit], cap, on));
		Publish(*u, bits[unit]);   // no cue: a rule set it, not the player
		return true;
	}
	bool Toggle(int32_t unit, Cap cap) {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->unitDef == nullptr || !Check::MayWrite()) return false;
		EnsureLane(unit, u->unitDef->id);
		if (!TC::MayFlip(caps[unit], cap, u->GetTransporter() != nullptr)) return false;
		const bool was = TC::Working(bits[unit], cap);
		bits[unit] = TC::NoteMode(bits[unit], TC::Flip(bits[unit], cap));
		Publish(*u, bits[unit]);
		if (cap == Cap::Jamming) if (const char* cue = Core::Cues::JamCue(was, TC::Working(bits[unit], cap))) Cues::Raise(cue, unit);
		return true;
	}
	void SyncUpgrades(int32_t unit, uint32_t managed, uint32_t installed) {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->unitDef == nullptr || !Check::MayWrite()) return;
		const int def = u->unitDef->id;
		EnsureLane(unit, def);
		const uint32_t before = caps[unit];
		TC::SyncUpgrades(DefCaps(def), managed, installed, caps[unit], bits[unit]);
		if (before == caps[unit]) return;
		granted[unit] |= (before | caps[unit]) & ~DefCaps(def);
		Publish(*u, bits[unit]);
	}
	bool AddCap(int32_t unit, Cap cap) {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->unitDef == nullptr || !Check::MayWrite()) return false;
		EnsureLane(unit, u->unitDef->id);
		// 11-115: a cap the def lacks and an upgrade grants starts working (shield bit set, the inverted bits clear)
		if (!TC::Allowed(caps[unit], cap) && !TC::Test(DefCaps(u->unitDef->id), cap)) bits[unit] = TC::Set(bits[unit], cap, !TC::Inverted(cap));
		caps[unit] = TC::AddCap(caps[unit], cap);
		granted[unit] |= TC::Value(cap);
		Publish(*u, bits[unit]);
		return true;
	}
	bool RemoveCap(int32_t unit, Cap cap) {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->unitDef == nullptr || !Check::MayWrite()) return false;
		EnsureLane(unit, u->unitDef->id);
		caps[unit] = TC::RemoveCap(caps[unit], cap);
		Publish(*u, bits[unit]);
		return true;
	}
	bool RestoreCaps(int32_t unit) {
		CUnit* u = unitHandler.GetUnit(unit);
		if (u == nullptr || u->unitDef == nullptr || !Check::MayWrite()) return false;
		EnsureLane(unit, u->unitDef->id);
		caps[unit] = TC::RestoreCaps(DefCaps(u->unitDef->id));
		Publish(*u, bits[unit]);
		return true;
	}

private:
	int DefOf(int32_t unit) const {
		const CUnit* u = unitHandler.GetUnit(unit);
		return u != nullptr && u->unitDef != nullptr ? u->unitDef->id : -1;
	}
	uint32_t DefCaps(int def) const {
		return def >= 0 && def < static_cast<int>(defCaps.size()) ? defCaps[def] : 0;
	}
	uint32_t DefBits(int def) const {
		return def >= 0 && def < static_cast<int>(defStart.size()) ? defStart[def] : 0;
	}
	uint32_t CapsOf(int32_t unit) const {
		const auto it = caps.find(unit);
		return it != caps.end() ? it->second : DefCaps(DefOf(unit));
	}
	uint32_t BitsOf(int32_t unit) const {
		const auto it = bits.find(unit);
		return it != bits.end() ? it->second : DefBits(DefOf(unit));
	}
	void EnsureLane(int32_t unit, int def) {
		if (Laned(unit)) return;
		if (caps.find(unit) == caps.end()) caps[unit] = DefCaps(def);
		if (bits.find(unit) == bits.end()) bits[unit] = DefBits(def);
		Lane(unit);
	}
	// which units have a lane: a quick answer to what caps and bits hold, made again by the first step after a load
	bool Laned(int32_t unit) const { return unit >= 0 && unit < static_cast<int32_t>(laned.size()) && laned[unit] != 0; }
	void Lane(int32_t unit) {
		if (unit < 0 || Laned(unit)) return;
		if (unit >= static_cast<int32_t>(laned.size())) laned.resize(unit + 1, 0);
		laned[unit] = 1;
		lanes.push_back(unit);
	}
	static bool Upgrading(const CUnit& u) {
		return !u.beingBuilt && u.unitDef->IsImmobileUnit() && EcoFrameApi::Upgrading(u.id);
	}
	// republish the buttons of a structure whose upgrade started or ended since the last step
	void PublishUpgradeLocks() {
		std::vector<int32_t> now;
		for (const int32_t id : EcoFrameApi::UpgradeUnits()) {
			const CUnit* u = unitHandler.GetUnit(id);
			if (u != nullptr && Upgrading(*u) && TC::Unlocked(CapsOf(id), true) != CapsOf(id)) now.push_back(id);
		}
		if (now == locked) return;
		std::vector<int32_t> changed;
		std::set_symmetric_difference(now.begin(), now.end(), locked.begin(), locked.end(), std::back_inserter(changed));
		locked.swap(now);
		for (const int32_t id : changed)
			if (CUnit* u = unitHandler.GetUnit(id); u != nullptr && u->unitDef != nullptr) Publish(*u, BitsOf(id));
	}
	void Unlane() {
		locked.clear();
		laned.clear();
		lanes.clear();
		swept = false;
	}
	static std::string Key(Cap cap) { return std::string("spc_toggle_") + TC::Name(cap); }
	void Publish(CUnit& u, uint32_t mask) {
		const uint32_t blueprint = DefCaps(DefOf(u.id));
		const uint32_t runtime = CapsOf(u.id);
		const auto g = granted.find(u.id);
		const uint32_t named = blueprint | (g != granted.end() ? g->second : 0u);   // 11-115: a granted cap publishes too, and its 0 after the upgrade goes
		// The HUD discovers buttons by name. A per-cap state alone cannot add
		// an upgrade button or withdraw it when that upgrade goes away.
		if (named != 0) Doors::Param(u, "spc_toggles", TC::NamesForMask(TC::Offered(runtime, Upgrading(u), AbilitiesApi::LockedSwitches(u.id))), Doors::ALLIED);
		for (const Cap cap : CAPS) {
			if (!TC::Test(named, cap)) continue;
			const bool on = TC::Allowed(runtime, cap) && TC::Working(mask, cap);
			Doors::Param(u, Key(cap).c_str(), on ? 1.0f : 0.0f, Doors::ALLIED);
		}
	}
	static bool ReadMap(Core::Registry::Reader& in, std::map<int32_t, uint32_t>& out) {
		out.clear();
		const uint32_t n = in.U32();
		if (!in.Ok() || !in.Fits(n, 8)) return false;
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t id = in.I32();
			const uint32_t mask = in.U32();
			if (!in.Ok() || out.count(id) != 0) return false;
			out[id] = mask;
		}
		return in.Ok();
	}

	static int OnlyCap(uint32_t runtime) {
		int n = 0;
		Cap only = Cap::None;
		for (const Cap cap : CAPS) {
			if (!TC::Allowed(runtime, cap)) continue;
			++n;
			only = cap;
		}
		return n == 1 ? static_cast<int>(only) : 0;
	}
	bool ApplyWorking(CUnit& u, Cap cap, bool hasParam, float param) {
		if (!Check::MayWrite()) return false;
		EnsureLane(u.id, u.unitDef->id);
		if (!TC::MayFlip(caps[u.id], cap, u.GetTransporter() != nullptr)) return false;
		if (TC::UpgradeLocked(cap, Upgrading(u))) return false;   // the order, not only the button
		if (AbilitiesApi::LockedSwitches(u.id) & TC::Value(cap)) return false;
		if (cap == Cap::Production && u.unitDef->canKamikaze) {   // PARITY: XRL0302_Script.lua:150-152, XRL0302_unit.bp:113-119: the Detonate button
			if (!u.beingBuilt) u.StartSelfD(0.0f);                // KT1 lint: allow direct-write the order's own effect
			return true;
		}
		const bool current = TC::Working(bits[u.id], cap);
		const bool wanted = TC::Wanted(hasParam, param, current);
		const bool raw = TC::Inverted(cap) ? !wanted : wanted;
		bits[u.id] = TC::NoteMode(bits[u.id], TC::Set(bits[u.id], cap, raw));
		Publish(u, bits[u.id]);
		if (cap == Cap::Jamming) if (const char* cue = Core::Cues::JamCue(current, wanted)) Cues::Raise(cue, u.id);
		return true;
	}
	bool ToggleOrder(CUnit& u, const Command& c) {
		if (c.GetNumParams() < 1) return false;
		const float value = c.GetParam(0);
		const int index = static_cast<int>(value);
		if (value != static_cast<float>(index) || index < 0 || index > 8) return false;
		ApplyWorking(u, static_cast<Cap>(1u << index), c.GetNumParams() > 1, c.GetNumParams() > 1 ? c.GetParam(1) : 0.0f);
		return false;
	}
	bool OnOffOrder(CUnit& u, const Command& c) {
		const int only = OnlyCap(CapsOf(u.id));
		// a carrier's on/off is its auto deploy (Rules/Exp), whatever else it can switch. PARITY: lua/system/blueprints-units.lua:706-729
		const std::string* deploys = DefParams::Find(*u.unitDef, "spc_auto_deploy");
		if (only == 0 || (deploys != nullptr && (*deploys == "true" || *deploys == "1"))) return true;   // not one cap: the engine's own on/off
		const bool has = c.GetNumParams() > 0;
		ApplyWorking(u, static_cast<Cap>(only), has, has ? c.GetParam(0) : 0.0f);
		return false;
	}
	void RegisterValidators() {
		AllowChain::AddCommand(NAME, 0, [this](const CUnit* u, const ::Command& c, int, bool, bool, Faked) {
			if (u == nullptr) return true;
			CUnit* unit = unitHandler.GetUnit(u->id);
			if (unit == nullptr) return true;
			if (c.GetID() == Core::Orders::CUSTOM_TOGGLE) return ToggleOrder(*unit, c);
			if (c.GetID() == CMD_ONOFF) return OnOffOrder(*unit, c);
			return true;
		});
	}

	std::vector<uint32_t> defCaps;              // by def id
	std::vector<uint32_t> defStart;             // a new unit's script bits, by def id
	std::vector<int> toggled;                   // the def ids with caps
	std::vector<char> laned;                    // by unit id: caps and bits both hold it
	std::vector<int32_t> lanes;                 // the ids set in laned
	std::vector<int32_t> locked;                // upgrading structures whose buttons are withdrawn, ascending; not saved
	bool swept = false;                         // a whole step ran since the start or a load
	std::map<int32_t, uint32_t> caps;           // runtime mask, ascending
	std::map<int32_t, uint32_t> bits;           // script bits, ascending
	std::map<int32_t, uint32_t> granted;        // caps an upgrade ever granted the unit (not in the def); publish only, not saved
};

namespace Toggles {

bool Active() { return TogglesRule::Find() != nullptr; }
bool Test(int32_t unit, Cap cap) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->Test(unit, cap); }
bool Allowed(int32_t unit, Cap cap) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->Allowed(unit, cap); }
bool Working(int32_t unit, Cap cap) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->Working(unit, cap); }
bool ModeWasSet(int32_t unit) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->ModeWasSet(unit); }
bool PausedLook(int32_t unit) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->PausedLook(unit); }
bool Set(int32_t unit, Cap cap, bool on) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->Set(unit, cap, on); }
bool Toggle(int32_t unit, Cap cap) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->Toggle(unit, cap); }
void SyncUpgrades(int32_t unit, uint32_t managed, uint32_t installed) {
	if (TogglesRule* r = TogglesRule::Find()) r->SyncUpgrades(unit, managed, installed);
}
bool AddCap(int32_t unit, Cap cap) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->AddCap(unit, cap); }
bool RemoveCap(int32_t unit, Cap cap) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->RemoveCap(unit, cap); }
bool RestoreCaps(int32_t unit) { TogglesRule* r = TogglesRule::Find(); return r != nullptr && r->RestoreCaps(unit); }

} // namespace Toggles

KT1_REGISTER_SYSTEM(Toggles, 4002, TogglesRule)

} // namespace KT1

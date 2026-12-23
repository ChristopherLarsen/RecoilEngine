/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core, build item availability reasons (bld_reasons.lua with gamedata/build_reasons.lua, ported as
// they are): a build button the player cannot start is disabled and carries one reason. Each builder is looked at once
// in a period of steps, one share a step. No engine include.

#ifndef KT1_CORE_ECONOMY_RULES_REASONS_H
#define KT1_CORE_ECONOMY_RULES_REASONS_H

#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Types.h"

namespace KT1::Core::EconomyRules::Reasons {

// DESIGN: the check's numbers; the Lua's keys "restricted", "tier", "cap", and none
enum class Reason : uint8_t { None, Restricted, Tier, Cap };

// the first that holds, in this order (build_reasons.lua M.Pick); need: the missing primary's tier for this option
Reason Pick(bool restricted, const std::optional<float>& need, bool capped);

// handed in at every (re)load of the gadget
struct Settings {
	int period = 0;                    // steps between two looks at a builder (the Lua's Every(1/3))
	int refresh = 0;                   // steps: every builder is redone in full once in this many
	std::string textRestricted;
	std::string textCap;
	std::map<float, std::string> textTier;   // by the tier needed
};

// the unit cap as the last period start read it: unknown until then (the Lua's "nil" in a builder's signature)
enum class Capped : uint8_t { Unknown, No, Yes };

class World {
public:
	virtual ~World() = default;
	// false: not a unit with build options, or still being built
	virtual bool Builder(UnitId unit, int& def, int& team) = 0;
	virtual std::span<const int> Options(int def) = 0;       // the def's build options, in the Lua's order
	virtual std::optional<float> Needed(UnitId unit) = 0;    // tech: a secondary's state, another number when the primaries change; none: no limit
	virtual std::optional<float> NeededFor(UnitId unit, int option) = 0;   // tech: the primary's tier this option waits for
	virtual bool Restricted(int def) = 0;                    // the skirmish setup took it out
	virtual void Looked(UnitId unit, int def, int team, const std::optional<float>& need) = 0;   // a full redo starts
	virtual int Find(UnitId unit, int option) = 0;           // the button's command description; NONE: none
	virtual std::string Tooltip(UnitId unit, int index, int option) = 0;
	virtual void Edit(UnitId unit, int index, int option, Reason reason, const std::string& tooltip) = 0;
};

class Reasons {
public:
	void Reset(Settings now);
	void Created(UnitId unit, bool hasOptions);
	void Destroyed(UnitId unit);
	bool CapStep(int frame) const { return settings.period > 0 && frame % settings.period == 0; }
	void Caps(const std::vector<bool>& atCap);               // by team, at a period start
	// restricted: the identity of the Lua's restrictions table (a new table redoes every builder)
	void Pass(int frame, const std::string& restricted, World& world);

	const std::vector<UnitId>& Slot(int k) const { return slots[k]; }

private:
	friend struct EconomyRules::SaveAccess;   // a saved game (EconomyRulesSave.h)
	struct Signature {
		std::optional<float> need;
		Capped capped = Capped::Unknown;
		std::string restricted;
		bool operator==(const Signature&) const = default;
	};
	struct Unit {
		std::optional<Signature> last;
		std::map<int, Reason> shown;           // by build option: the reason last written
		std::map<int, std::string> original;   // the button's own tooltip
	};

	Capped CapOf(int team) const;
	void Look(int frame, UnitId unit, const std::string& restricted, World& world);
	void Redo(UnitId unit, int def, const std::optional<float>& limits, bool capped, Unit& state, World& world);

	Settings settings;
	std::vector<std::vector<UnitId>> slots;    // builders by unit id modulo the period
	std::map<UnitId, size_t> slotAt;
	std::map<UnitId, Unit> units;
	std::vector<bool> caps;
};

} // namespace KT1::Core::EconomyRules::Reasons

#endif

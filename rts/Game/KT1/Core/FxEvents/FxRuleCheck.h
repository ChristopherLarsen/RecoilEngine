/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: check mode of the synced effect system. Per step it holds the events the native system raised and the
// messages the Lua gadgets report (the same ones they send with SendToUnsynced), both in order, and the two wreck_impulse
// columns, and compares them bit for bit at the step's end. No engine include.
//
// Compared: the kinds whose sending gadget reports them: Scale, Scorch of source Parity, DepthHit, DepthIntercept,
// ScriptBlast, Teleport, Crash, Remnant, Sacrifice, with the fields the Lua message carries. Every other event is left
// out on both sides: it has no Lua message, or its gadget does not report (fx_blasts, gfx_scorch, gfx_criteria_fx,
// gfx_fog_death_puff, fx_depth's launch, fx_strategic). Effect spawns, random draws and the budget are not compared.

#ifndef KT1_FX_RULE_CHECK_H
#define KT1_FX_RULE_CHECK_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxWreck.h"
#include "Game/KT1/Core/SimHost/DisplayQueue.h"

namespace KT1::Core::Fx {

enum class CheckKind : uint8_t {
	Scale, ParityScorch, DepthHit, DepthIntercept, ScriptBlast, Teleport, Crash, Remnant, Sacrifice, Count
};

constexpr size_t CHECK_FIELDS = 7;   // DESIGN: the most numbers one compared message carries

struct CheckRecord {
	CheckKind kind = CheckKind::Count;
	int32_t count = 0;                         // fields used
	std::array<float, CHECK_FIELDS> v{};
};

// false: this event takes no part in the check
bool RecordOfEvent(const SimHost::DisplayEvent& e, CheckRecord& out);
// a message the Lua sent, by its SendToUnsynced name, with its numbers in order (the script blast's tree name given as
// its ScriptTree number, a missing value as 0); false: not a compared message
bool RecordOfMessage(std::string_view message, std::span<const float> args, CheckRecord& out);
std::string Describe(const CheckRecord& r);

struct CheckResult {
	int64_t compared = 0, differed = 0;
	std::string detail;                        // the first difference; empty: none
};

class FxRuleCheck {
public:
	void StartStep();                          // before the step's wreck motion: both columns start empty
	void Native(const SimHost::DisplayEvent& e);
	bool Lua(std::string_view message, std::span<const float> args);
	// the Lua's wreck_impulse column: a push it gave a wreck, a wreck it dropped, and the first counted explosion
	void LuaImpulse(int32_t feature, float vx, float up, float vz);
	void LuaImpulseGone(int32_t feature) { impulses.erase(feature); }
	void LuaImpulseClear() { impulses.clear(); }
	// compares the step's two event lists, place by place, and the columns; the lists start over
	CheckResult Close(const WreckState& wrecks);
	void Clear();

private:
	void CompareEvents(CheckResult& r) const;
	void CompareColumn(const WreckState& wrecks, CheckResult& r) const;

	std::vector<CheckRecord> native, lua;
	std::map<int32_t, Vec3> impulses;          // by feature id
};

} // namespace KT1::Core::Fx

#endif

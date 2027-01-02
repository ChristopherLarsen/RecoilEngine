/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the engine-free parts of the adapter. See FxRuleAdapter.h. No engine include.

#include "Game/KT1/Core/FxEvents/FxRuleAdapter.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>

namespace KT1::Core::Fx {

namespace {

constexpr float LUA_FRAMES_PER_S = 30.0f;   // KT1 lint: allow frame-literal DESIGN: the rate the Lua callers' per frame values are written at

// in the order of the enums
constexpr std::array<const char*, PRIORITIES> PRIORITY_NAMES = {"hit", "death", "shield", "trail", "state", "ambient"};   // DESIGN: gamedata/fx_budget.lua names
constexpr std::array<const char*, 5> CLASS_NAMES = {"small_arms", "tank_shell", "artillery", "building_death", "experimental_death"};   // DESIGN: gamedata/fx_blast.lua CLASSES
constexpr std::array<const char*, 7> FAMILY_NAMES = {"cannon", "beam", "missile", "flak", "torpedo", "plasma", "flame"};   // DESIGN: gamedata/fx_blast.lua FAMILIES
constexpr std::array<const char*, 3> TELEPORT_PAD_NAMES = {"charge", "fire", "cancel"};   // DESIGN
constexpr std::array<const char*, 3> TELEPORT_NAMES = {"start", "jump", "cancel"};   // DESIGN: fx_events.lua KIND
constexpr std::array<const char*, static_cast<size_t>(MoveKind::Count)> MOVE_NAMES = {"dust", "spray", "wake", "bubbles", "silt", "downwash"};   // DESIGN: gamedata/fx_move.lua kinds
constexpr std::array<const char*, static_cast<size_t>(SizeBucket::Count)> SIZE_NAMES = {"s", "m", "l", "x"};   // DESIGN: gamedata/fx_move.lua sizes
constexpr std::array<const char*, 6> TREE_NAMES = {"nuk_dq", "nuk_dp", "nuk_dz", "cls_a", "stm_dh", "lch_dz"};   // DESIGN: fx_script_relay.lua TREE_OF_CLASS

// the index of a name; -1: none
template<size_t N> int32_t IndexOf(const std::array<const char*, N>& names, std::string_view name) {
	for (size_t i = 0; i < N; ++i)
		if (name == names[i]) return static_cast<int32_t>(i);
	return -1;
}

void HashVec(SimHost::StateHash& h, const Vec3& v) {
	h.Add(v.x);
	h.Add(v.y);
	h.Add(v.z);
}

void HashUnits(FxState& s, SimHost::StateHash& h) {
	h.Add(s.building.Size());
	for (const int32_t id: s.building.AscendingIds()) {
		h.Add(id);
		h.Add(s.slot[s.building.SlotOf(id)]);
	}
	h.Add(s.damaged.Size());
	for (const int32_t id: s.damaged.AscendingIds()) {
		h.Add(id);
		for (const Column<int32_t>& next: s.stateNext) h.Add(next[s.damaged.SlotOf(id)]);
	}
	for (const PendingSet& p: s.pending) {
		h.Add(p.at);
		h.Add(p.set);
		h.Add(p.unit);
		h.Add(p.defId);
		HashVec(h, p.pos);
		h.Add(p.scale);
	}
	for (const HideWait& w: s.hideWaits) {
		h.Add(w.x);
		h.Add(w.z);
		h.Add(w.reach);
		h.Add(w.unit);
		h.Add(w.sx);
		h.Add(w.sy);
		h.Add(w.sz);
		h.Add(w.show);
		h.Add(w.ends);
	}
	for (const HiddenFeature& f: s.hidden) {
		h.Add(f.feature);
		h.Add(f.show);
	}
}

void HashWrecks(WreckState& s, SimHost::StateHash& h) {
	h.Add(s.nextSeq);
	h.Add(s.lastThud);
	h.Add(s.budgetStep);
	h.Add(s.budget);
	for (const int32_t id: s.placed.AscendingIds()) {
		const DenseIndex::Slot i = s.placed.SlotOf(id);
		h.Add(id);
		h.Add(s.seq[i]);
		HashVec(h, s.pose[i]);
		h.Add(s.posed[i]);
		h.Add(s.thudAt[i]);
	}
	for (const int32_t id: s.moving.AscendingIds()) {
		const DenseIndex::Slot i = s.moving.SlotOf(id);
		h.Add(id);
		h.Add(i);   // wrecks move in slot order
		HashVec(h, s.vel[i]);
		HashVec(h, s.rot[i]);
		HashVec(h, s.spin[i]);
		h.Add(s.air[i]);
		h.Add(s.tilted[i]);
	}
}

} // namespace

int32_t RandomRange(int32_t lo, int32_t hi, float r) {
	const float diff = static_cast<float>(hi - lo);
	return std::clamp(lo + static_cast<int32_t>(r * (diff + 1)), lo, std::max(lo, hi));
}

float StepOfLuaFrame(float perLuaFrame, int32_t stepsPerSecond) {
	return perLuaFrame * (LUA_FRAMES_PER_S / static_cast<float>(stepsPerSecond));
}

float LuaFrameOfStep(float perStep, int32_t stepsPerSecond) {
	return perStep * (static_cast<float>(stepsPerSecond) / LUA_FRAMES_PER_S);
}

bool OptionNumber(const std::string& text, float& out) {
	if (text.empty()) return false;
	char* end = nullptr;
	const float v = std::strtof(text.c_str(), &end);
	if (end == text.c_str()) return false;
	while (*end != 0 && std::isspace(static_cast<unsigned char>(*end)) != 0) ++end;
	if (*end != 0) return false;
	out = v;
	return true;
}

void ApplyToConfig(const FxRuleOptions& o, FxEventsConfig& config) {
	if (o.buildSetsOff) config.build.enabled = false;
	if (o.deathSetsOff) config.death.enabled = false;
	if (o.criteriaOff || o.frontend) config.core.criteria_owns_hits = false;   // gfx_criteria_fx is not loaded
}

Priority ParsePriority(std::string_view name) {
	const int32_t i = IndexOf(PRIORITY_NAMES, name);
	return (i < 0) ? Priority::Hit : static_cast<Priority>(i + 1);
}

BlastClass ParseBlastClass(std::string_view name) { return static_cast<BlastClass>(IndexOf(CLASS_NAMES, name) + 1); }

BlastFamily ParseBlastFamily(std::string_view name) { return static_cast<BlastFamily>(IndexOf(FAMILY_NAMES, name) + 1); }

const char* ClassName(BlastClass c) {
	const int32_t i = static_cast<int32_t>(c) - 1;
	return (i >= 0 && i < static_cast<int32_t>(CLASS_NAMES.size())) ? CLASS_NAMES[i] : nullptr;
}

const char* FamilyName(BlastFamily f) {
	const int32_t i = static_cast<int32_t>(f) - 1;
	return (i >= 0 && i < static_cast<int32_t>(FAMILY_NAMES.size())) ? FAMILY_NAMES[i] : nullptr;
}

bool ParseFaction(int32_t luaIndex, Faction& out) {
	if (luaIndex < 1 || luaIndex > static_cast<int32_t>(Faction::Count)) return false;
	out = static_cast<Faction>(luaIndex - 1);
	return true;
}

bool ParseTeleportKind(std::string_view name, TeleportKind& out) {
	const int32_t i = IndexOf(TELEPORT_NAMES, name);
	if (i < 0) return false;
	out = static_cast<TeleportKind>(i + 1);
	return true;
}

bool ParseTeleportPadKind(std::string_view name, TeleportPadKind& out) {
	const int32_t i = IndexOf(TELEPORT_PAD_NAMES, name);
	if (i < 0) return false;
	out = static_cast<TeleportPadKind>(i + 1);
	return true;
}

bool ParseMoveKind(std::string_view name, MoveKind& out) {
	const int32_t i = IndexOf(MOVE_NAMES, name);
	if (i < 0) return false;
	out = static_cast<MoveKind>(i);
	return true;
}

const char* MoveKindName(MoveKind k) { return (k < MoveKind::Count) ? MOVE_NAMES[static_cast<size_t>(k)] : ""; }

bool ParseSize(std::string_view name, SizeBucket& out) {
	const int32_t i = IndexOf(SIZE_NAMES, name);
	if (i < 0) return false;
	out = static_cast<SizeBucket>(i);
	return true;
}

std::string MoveName(MoveKind k, SizeBucket size) {
	if (k >= MoveKind::Count || size >= SizeBucket::Count) return {};
	return std::string("sp_mv_") + MoveKindName(k) + "_" + SIZE_NAMES[static_cast<size_t>(size)];
}

ScriptTree ParseScriptTree(std::string_view name) { return static_cast<ScriptTree>(IndexOf(TREE_NAMES, name) + 1); }

std::string CountsText(const BudgetStats& stats) {
	std::string text;
	for (size_t i = 0; i < PRIORITY_NAMES.size(); ++i) {
		if (i > 0) text += " ";
		text += PRIORITY_NAMES[i];
		text += " " + std::to_string(stats.spawned[i]) + "/" + std::to_string(stats.requested[i]);
	}
	return text;
}

void HashFxState(FxState& state, SimHost::StateHash& h) {
	HashUnits(state, h);
	HashWrecks(state.wrecks, h);
}

} // namespace KT1::Core::Fx

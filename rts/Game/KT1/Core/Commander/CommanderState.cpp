/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: CommanderState.h, as the unit_cmd gadgets have it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Commander/CommanderState.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Commander {

const Def* State::DefOf(int32_t def) const {
	const auto it = defs.find(def);
	return it != defs.end() ? &it->second : nullptr;
}
bool State::IsCommand(int32_t def) const {
	const Def* d = DefOf(def);
	return d != nullptr && d->command;
}
bool State::Begin(int32_t projectile, int32_t team, int32_t target) {
	if (!shells.emplace(projectile, Shell{team, target, target == NONE, false}).second) return false;
	++inFlight[team];
	return true;
}
void State::ForgetTarget(int32_t unit) {
	// The numeric ID may refer to a new object by the time the event completes.
	for (auto& [id, s] : shells) {
		if (s.target != unit) continue;
		s.target = NONE;
		s.ground = true;
	}
}
int32_t State::Claim(int32_t projectile) {
	const auto it = shells.find(projectile);
	if (it == shells.end() || it->second.paid) return 0;
	it->second.paid = true;
	const auto n = inFlight.find(it->second.team);
	return std::max(1, n != inFlight.end() ? n->second : 1);
}
void State::Uncount(int32_t team) {
	const auto n = inFlight.find(team);
	inFlight[team] = std::max(0, (n != inFlight.end() ? n->second : 1) - 1);
}
int32_t State::Release(int32_t projectile) {
	const int32_t had = Claim(projectile);
	if (had > 0) Uncount(shells.at(projectile).team);
	return had;
}

bool LargestWanted(const std::vector<Wanted>& list, float& best) {
	bool any = false;
	for (const Wanted& w : list) {
		if (w.sheltered) continue;
		const float v = w.hp + w.personal;
		if (!any || v > best) best = v;
		any = true;
	}
	return any;
}

Shot ShotOf(const Shot& base, int32_t weapon, float range, float elmosPerMu, int32_t stepsPerSecond, const std::function<std::optional<float>(const char*)>& number) {
	Shot v = base;
	v.weapon = static_cast<float>(weapon);
	v.range = range;
	if (const auto n = number("cmd_shot_radius")) v.radius = *n * elmosPerMu;
	if (const auto n = number("cmd_shot_period")) v.period = *n * static_cast<float>(stepsPerSecond);
	v.minStored = number("cmd_shot_min_stored").value_or(base.minStored);
	v.dmgMin = number("cmd_shot_dmg_min").value_or(base.dmgMin);
	v.dmgMax = number("cmd_shot_dmg_max").value_or(base.dmgMax);
	v.fraction = number("cmd_shot_fraction").value_or(base.fraction);
	v.vsStructure = number("cmd_shot_vs_structure").value_or(base.vsStructure);
	v.vsCommand = number("cmd_shot_vs_command").value_or(base.vsCommand);
	return v;
}

bool ExperimentalCounts(float hp, float best, bool any, float gap, float size, float radius) {
	return (!any || hp > best) && gap < size + radius;
}

bool ShieldCounts(float bubbleMax, float best) {
	return bubbleMax > 0 && bubbleMax > best;
}

Hit HitOf(const Shot& v, float energy, float split, float wanted, bool ground) {
	const float affordable = energy * v.fraction / split / v.perDamage;
	Hit out;
	out.wanted = wanted;
	out.damage = std::max(v.dmgMin, std::min(v.dmgMax, std::min(wanted, affordable)));
	// the requirement's exception: below the minimum stored the shot does what the energy buys, but only when it
	// struck an entity; a ground hit keeps the minimum (PARITY: the original's projectile impact sizes only a struck target)
	if (energy < v.minStored && !ground) out.damage = affordable;
	out.cost = out.damage * v.perDamage;
	return out;
}

float BubbleWanted(const Shot& v, float bubble, bool structure, float wanted) {
	if (!(bubble > 0)) return wanted;
	return structure ? v.dmgMin : bubble;
}

float Wrap(float d) {
	constexpr float HALF = 32768.0f, FULL = 65536.0f;    // DESIGN: the engine's heading units
	const float a = d + HALF;
	return (a - std::floor(a / FULL) * FULL) - HALF;
}

bool ShotPaused(const Shot& v, int32_t now, int32_t lastShot, float energy)
{
	if (energy < v.minStored) return true;
	return lastShot != NONE && static_cast<float>(now - lastShot) < v.period;
}

ShotStatus ReadShotStatus(const Shot& v, int32_t now, int32_t lastShot, float energy, bool inactive, bool reloading)
{
	const bool paused = inactive || reloading || energy < v.minStored;
	return {paused, paused || ShotPaused(v, now, lastShot, energy)};
}

} // namespace KT1::Core::Commander

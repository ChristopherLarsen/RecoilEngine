/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05 selected-unit card condition readout, derived from hud_unitpanel.lua and hud/d_logic.lua.
#ifndef KT1_CORE_HUD_UNIT_PANEL_CONDITION_H
#define KT1_CORE_HUD_UNIT_PANEL_CONDITION_H

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudUnitPanel {

struct Selection {
	int count = 0;
	int types = 0;
	float hp = 0;
	float maxHp = 0;
	float shield = 0;
	float maxShield = 0;
	bool anyShieldUp = false;

	void AddShield(float current, float capacity, bool up);
};

struct Activity {
	std::optional<float> job;
	std::optional<std::string> building;
	std::optional<float> hold;
	std::optional<float> reclaimFull;
	std::optional<float> work;
	bool active = false;
	bool constructing = false, upgrading = false, repairing = false;
	bool canIdle = true;              // CanIdle() of the unit
};

// "Idle" says something only of a unit that could be at work: one that moves, builds or shoots. A generator, a store or a
// radar has no orders or work of its own and shows no such word.
inline bool CanIdle(bool moves, bool builds, bool shoots) { return moves || builds || shoots; }

// UI-160, UI-163. A builder may also be restoring a completed unit's health.
struct Job {
	float part;
	bool repairing;
};
Job TargetJob(float progress, float hp, float maximum);
std::optional<float> UpgradeProgress(bool factory, std::optional<float> factoryPart, bool commander, std::optional<float> commanderPart);
std::string ReclaimLine(bool own, bool observer, std::optional<float> metal, std::optional<float> energy);
std::string ShortName(std::string_view name, size_t characters);

struct QueueSource { bool factory; int guarding = -1; };

// UI-164: follow the active assist chain, including a factory assisting another
// factory. A temporary cycle must not loop forever or display an unrelated queue.
template<class Lookup>
std::optional<int> QueueOwner(int unit, Lookup lookup) {
	constexpr size_t LIMIT = 8; // DESIGN: maximum chain followed in a hover read
	std::array<int, LIMIT> seen{};
	for (size_t i = 0; i < LIMIT; ++i) {
		for (size_t j = 0; j < i; ++j) if (seen[j] == unit) return std::nullopt;
		seen[i] = unit;
		const QueueSource node = lookup(unit);
		if (node.guarding < 0) return node.factory ? std::optional<int>(unit) : std::nullopt;
		unit = node.guarding;
	}
	return std::nullopt;
}

struct Condition {
	std::array<int, 3> lit; // health, shield, job; -1 means hidden
	bool critical;
	bool dimShield;
	std::optional<int> jobPercent;
	std::string state;
};

// What hudUnitPanel.Band may report. A portrait can arrive before its
// aggregate, and a missing or rebuilt band has no reading until painted.
class BandCache {
	std::array<int, 3> lit{-1, -1, -1};
public:
	void Clear() { lit.fill(-1); }
	void Set(size_t i, int on, bool painted) { lit[i] = painted ? on : -1; }
	std::optional<int> Get(size_t i) const {
		if (i >= lit.size() || lit[i] < 0) return std::nullopt;
		return lit[i];
	}
};

Condition Read(const Selection& selection, const Activity& activity, int segments);

} // namespace KT1::Core::HudUnitPanel

#endif

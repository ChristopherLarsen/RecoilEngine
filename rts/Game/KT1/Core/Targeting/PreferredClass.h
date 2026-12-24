/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: the player's "preferred class" (ports 17-199, 06-061; owner decision Q-PORT17-PRIORITIES a, 2026-12-12).
// A unit may hold one preferred class: its weapons take a target of that class before any other target the weapon may
// take, and fall back to their usual priorities when none is in reach. The class is taken from the type of the unit the
// player points at. No engine include.
//
// The classes are the project's own class names (UnitTargets flags). A type that has several is named by the first of
// them in this order (DESIGN): command, constructor, air, defence, plant, generator, sensor post, barrier, mobile.

#ifndef KT1_CORE_TARGET_PREFERRED_CLASS_H
#define KT1_CORE_TARGET_PREFERRED_CLASS_H

#include <algorithm>
#include <cstdint>

#include "Game/KT1/Core/Targeting/TargetState.h"

namespace KT1::Core::Targeting {

// 0: none (the default priorities). The values are part of the order's parameters and of the saved state: never renumber.
enum class PreferredClass : uint8_t { None = 0, Command, Constructor, Air, Defence, Plant, Generator, SensorPost, Barrier, Mobile, Count };

constexpr uint8_t PREFERRED_CLASS_COUNT = static_cast<uint8_t>(PreferredClass::Count);

// the class a unit type stands for when the player points at it
inline PreferredClass ClassOf(const UnitTargets& u) {
	if (u.command) return PreferredClass::Command;
	if (u.constructor) return PreferredClass::Constructor;
	if (u.air) return PreferredClass::Air;
	if (u.defence) return PreferredClass::Defence;
	if (u.plant) return PreferredClass::Plant;
	if (u.generator) return PreferredClass::Generator;
	if (u.sensorPost) return PreferredClass::SensorPost;
	if (u.barrier) return PreferredClass::Barrier;
	if (u.mobile) return PreferredClass::Mobile;
	return PreferredClass::None;
}

// whether a unit type belongs to the class (it may belong to several; ClassOf names only one)
inline bool InClass(PreferredClass c, const UnitTargets& u) {
	switch (c) {
		case PreferredClass::Command: return u.command;
		case PreferredClass::Constructor: return u.constructor;
		case PreferredClass::Air: return u.air;
		case PreferredClass::Defence: return u.defence;
		case PreferredClass::Plant: return u.plant;
		case PreferredClass::Generator: return u.generator;
		case PreferredClass::SensorPost: return u.sensorPost;
		case PreferredClass::Barrier: return u.barrier;
		case PreferredClass::Mobile: return u.mobile;
		default: return false;
	}
}

// the table the step reads: [unit def] -> the class's bit set (bit n: the type is in class n)
inline std::vector<uint16_t> BuildClassMasks(const std::vector<UnitTargets>& units) {
	std::vector<uint16_t> out(units.size(), 0);
	for (size_t i = 0; i < units.size(); ++i)
		for (uint8_t c = 1; c < PREFERRED_CLASS_COUNT; ++c)
			if (InClass(static_cast<PreferredClass>(c), units[i])) out[i] = static_cast<uint16_t>(out[i] | (1u << c));
	return out;
}

// the rank a target has for a gun that prefers class `cls`. base: its rank otherwise (0: the weapon may not take it, left
// so). A target of the class ranks 1, ahead of every other; the others keep their order behind it. 255 at most.
inline int32_t PreferredRank(uint8_t cls, uint16_t targetMask, int32_t base) {
	if (cls == 0 || cls >= PREFERRED_CLASS_COUNT || base <= 0) return base;
	if ((targetMask >> cls) & 1u) return 1;
	return std::min<int32_t>(base + 1, 255);
}

// PARITY:faf-re CAiAttackerImpl.cpp:827, 881, CUnitMeleeAttackTargetTask.cpp:1082 (category BENIGN: the four walls): no gun picks a wall by
// itself. An attack order takes one, and so does a gun whose player prefers walls (DESIGN: that is a choice too)
inline bool WallOpen(uint16_t targetMask, uint8_t cls) {
	constexpr uint8_t WALLS = static_cast<uint8_t>(PreferredClass::Barrier);
	return ((targetMask >> WALLS) & 1u) == 0 || cls == WALLS;
}

// the order's parameters (command target_priority): param 0 the mode, param 1 the class
//   mode 0: default priorities (clears the class), mode 1: the snipe list, mode 2: prefer the class of param 1
struct PriorityOrder {
	int mode = 0;
	uint8_t cls = 0;
};
inline PriorityOrder ParsePriorityOrder(int nparams, float p0, float p1) {
	PriorityOrder o;
	const float m = nparams > 0 ? p0 : 0.0f;
	o.mode = m >= 1.5f ? 2 : (m >= 0.5f ? 1 : 0);
	if (o.mode == 2) {
		const int c = nparams > 1 ? static_cast<int>(p1 + 0.5f) : 0;
		if (c <= 0 || c >= PREFERRED_CLASS_COUNT) o.mode = 0;   // an unknown class is a reset
		else o.cls = static_cast<uint8_t>(c);
	}
	return o;
}

} // namespace KT1::Core::Targeting

#endif

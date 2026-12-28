/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

namespace KT1::Core::HudStrip {

constexpr size_t CAPACITY = 12;   // DESIGN: Bulkhead, six columns in two rows
constexpr bool Overflow(size_t types) { return types > CAPACITY; }
constexpr size_t Shown(size_t types) { return Overflow(types) ? CAPACITY - 1 : types; }
constexpr bool NeedsPicker(size_t types, bool canSave) { return Overflow(types) || (canSave && types > CAPACITY / 2); }

// Stored aircraft have no native transport attachment. Ask the selected
// carrier for the combined passenger list only when the player clicks.
template<class Rider>
bool SameRider(const Rider& pressed, const Rider& shown, const std::vector<int>& aboard) {
	return pressed == shown && std::find(aboard.begin(), aboard.end(), pressed.unit) != aboard.end();
}

// Fuel is a mark. Only the idle/busy option splits a kind in this look.
using Type = std::pair<int, int>;
inline Type Key(int def, bool split, bool busy) { return {def, split ? (busy ? 2 : 1) : 0}; }
struct Health {
	float health = 0, most = 0, shield = 0, shieldMost = 0;
	bool up = false, idle = false, fuel = false;
	void Add(float hp, float maxHp, bool free, bool low) {
		health += std::clamp(hp, 0.0f, std::max(0.0f, maxHp));
		most += std::max(0.0f, maxHp);
		idle |= free;
		fuel |= low;
	}
	void Shield(float amount, float capacity, bool active) {
		if (capacity <= 0.0f) return;
		if (active) shield += std::clamp(amount, 0.0f, capacity);
		shieldMost += capacity;
		up |= active;
	}
};

// A death updates an open chooser. Adding a unit or removing a living one
// means another selection has taken its place and the chooser must close.
template<class Alive>
bool SameSelection(const std::vector<int>& before, const std::vector<int>& now, Alive alive) {
	if (now.empty()) return false;
	if (before == now) return true;
	if (now.size() > before.size()) return false;
	std::set<int> left(now.begin(), now.end());
	for (int id: before)
		if (!left.erase(id) && alive(id)) return false;
	return left.empty();
}

struct Picks {
	std::set<Type> kinds;
	bool Has(Type type) const { return kinds.contains(type); }
	void Toggle(Type type) { if (!kinds.erase(type)) kinds.insert(type); }
	void Keep(const std::set<Type>& present) {
		std::erase_if(kinds, [&](Type k) { return !present.contains(k); });
	}
};

} // namespace KT1::Core::HudStrip

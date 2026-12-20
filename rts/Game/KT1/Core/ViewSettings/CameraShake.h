/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 19-024: a view has one active shake. A stronger event replaces it outright.
#ifndef KT1_CORE_VIEW_CAMERA_SHAKE_H
#define KT1_CORE_VIEW_CAMERA_SHAKE_H

#include "Game/KT1/Core/FxEvents/FxTypes.h"

#include <cmath>
#include <cstdint>

namespace KT1::Core::ViewSettings {

struct Shake {
	Fx::Vec3 pos;
	float reach = 0.0f, strength = 0.0f, time = 0.0f, born = 0.0f;   // reach and strength in map units
	float floor = 0.0f;       // strength held at and beyond the reach (the original's min-at-radius); 0 falls to nothing
	bool stack = false;       // true: adds to every other live shake, as the original's queued shakes do
	bool Live(float now) const { return now >= born && now < born + time; }
};

// 19-024: a view has one active priority shake, and a stronger event replaces it outright.
// Stacking shakes (multi-phase nukes, weapon fire, footfalls) are kept beside it, and every live one is summed.
class ShakeState {
public:
	static constexpr int MAX = 8;
	ShakeState() = default;
	ShakeState& operator=(const Shake& s) { count = 1; items[0] = s; return *this; }   // replaces them all
	explicit operator bool() const { return count > 0; }
	bool has_value() const { return count > 0; }
	void reset() { count = 0; }
	Shake* operator->() { return &items[0]; }
	const Shake* operator->() const { return &items[0]; }
	Shake& operator*() { return items[0]; }
	const Shake& operator*() const { return items[0]; }
	int Count() const { return count; }
	const Shake& At(int i) const { return items[i]; }
	void Prune(float now) {
		int kept = 0;
		for (int i = 0; i < count; i++)
			if (now < items[i].born + items[i].time) items[kept++] = items[i];
		count = kept;
	}
	void Add(const Shake& s) {
		if (count < MAX) { items[count++] = s; return; }
		int worst = 0;      // full: drop the one with the least time left
		for (int i = 1; i < count; i++)
			if (items[i].born + items[i].time < items[worst].born + items[worst].time) worst = i;
		items[worst] = s;
	}
	Shake* Priority() {
		for (int i = 0; i < count; i++) if (!items[i].stack) return &items[i];
		return nullptr;
	}
private:
	Shake items[MAX];
	int count = 0;
};

inline void StartShake(ShakeState& current, const Shake& next) {
	if (next.reach <= 0.0f || next.strength <= 0.0f || next.time <= 0.0f) return;
	if (next.stack) { current.Add(next); return; }
	Shake* held = current.Priority();
	if (held == nullptr) { current.Add(next); return; }
	if (held->Live(next.born) && held->strength >= next.strength) return;
	*held = next;
}

// Horizontal displacement along the direction to the event and its perpendicular.
// At the epicentre there is no direction, so use the map's x axis.
inline Fx::Vec3 ShakeOffset(float dx, float dz, float distance, float radial, float lateral) {
	const float x = distance > 0.0f ? dx / distance : 1.0f;
	const float z = distance > 0.0f ? dz / distance : 0.0f;
	return {x * radial - z * lateral, 0.0f, z * radial + x * lateral};
}

} // namespace KT1::Core::ViewSettings

#endif

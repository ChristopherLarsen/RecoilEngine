/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: the rules of the fog picture: the ground's level, a ghost's dimming, the circle of a unit, which structures
// are remembered. FogSources.cpp feeds them.

#ifndef KT1_FOG_RULES_H
#define KT1_FOG_RULES_H

#include <map>

namespace KT1::VisionFog {

constexpr float FOG = 0.675f;              // PARITY R1 C16, C18: explored and not visible, a plain multiply

// An unrestricted observer gets fullView from the host. A spectator
// following an army has that army's fog, even with zero emitters.
struct Focus {
	int team = -1, allyTeam = -1;
	bool fullView = false, globalLos = false;
	bool operator==(const Focus&) const = default;
	bool CanReadTeam(int teamAlly) const { return team >= 0 && allyTeam >= 0 && allyTeam == teamAlly; }
	bool FogOn(bool enabled) const { return enabled && !fullView && !globalLos; }
};

inline bool SharesSight(bool own, bool allied, bool reciprocal) { return own || (allied && reciprocal); }

struct Source {
	float x = 0.0f, z = 0.0f, radius = 0.0f;   // elmos
	bool operator==(const Source&) const = default;
};

// One mask instance. Slot zero is the renderer's dummy object while the unit
// has no uniform allocation. Keep its own position instead of lighting the origin.
struct Lit {
	float radius = 0.0f, slot = 0.0f, fallbackX = 0.0f, fallbackZ = 0.0f;
	static Lit From(float r, int index, float x, float z) {
		if (index <= 0) return {r, 0.0f, x, z};
		return {r, static_cast<float>(index), 0.0f, 0.0f};
	}
	bool operator==(const Lit&) const = default;
};

// the ground's level: outside every circle one level, seen before or never
float GroundLevel(bool insideCircle);
// a ghost is darkened as the ground around it, and opaque
float GhostDim(bool insideCircle, bool fogOn);
// a def's circle in elmos: the vision parameter when there is one (map units), else the engine's sight (elmos); a fake: 0
float VisionElmos(bool hasParam, float paramUnits, float sightElmos, bool fake);
// A live radius already includes the layer and landed adjustments. Without one, use the def and landed share.
float CircleElmos(float visionElmos, bool flies, bool landed, float landedShare, float live = -1.0f);

struct GhostFacts {           // of the unit a ghost would be of
	bool immobile = false, canMove = false, fake = false, friendly = false;
};
bool LeavesGhost(const GhostFacts& f);

// the remembered structures, by unit id
template<class Record> class GhostBook {
public:
	void Note(int unit, const GhostFacts& f, const Record& r) { if (LeavesGhost(f)) all[unit] = r; }
	void Left(int unit) { if (const auto it = all.find(unit); it != all.end()) it->second.live = false; }   // kept, where it was seen
	void Drop(int unit) { all.erase(unit); }
	void Clear() { all.clear(); }
	std::map<int, Record>& All() { return all; }

private:
	std::map<int, Record> all;
};

} // namespace KT1::VisionFog

#endif

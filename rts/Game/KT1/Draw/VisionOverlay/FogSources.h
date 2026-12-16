/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: whose vision lights the ground, and the remembered enemy structures (the logic of gfx_vision.lua).

#ifndef KT1_FOG_SOURCES_H
#define KT1_FOG_SOURCES_H

#include <map>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Draw/Common/DrawFeed.h"
#include "Game/KT1/Draw/VisionOverlay/FogRules.h"
#include "Game/KT1/Host/DrawView.h"
#include "System/float3.h"

namespace KT1::VisionFog {

struct Source {
	float x = 0.0f, z = 0.0f, radius = 0.0f;   // elmos
};

struct Lit {                  // one mask instance (FogGL.cpp): radius, the unit's place in the engine's uniform block
	float radius = 0.0f, slot = 0.0f, pad0 = 0.0f, pad1 = 0.0f;
};

struct Ghost {
	int defId = 0, team = 0;
	float3 pos;
	float degrees = 0.0f;
	bool live = false;        // in sight now: the unit itself is drawn
};

class Sources {
public:
	void Init(float landedShare) { landed = landedShare; }
	void Reset();

	// the units that light the ground now: own and allied, unfinished too, carried ones not
	void ReadLit(const DrawView& view, std::vector<Lit>& out);
	void ReadCircles(const DrawView& view);
	const std::vector<Source>& Circles() const { return circles; }
	bool Inside(float x, float z, float margin = 0.0f) const;       // of a circle of the last ReadCircles, less the margin
	void SetRadius(int unit, float radius);                         // dev proofs; below 0: its own again

private:
	float Radius(const DrawView& view, int unit, int defId);        // elmos
	void ReadUnits(const DrawView& view);                           // team by team into `units`

	struct DefFacts {
		float radius = -1.0f;
		bool flies = false;
		bool dynamic = false;
	};
	float landed = 1.0f;
	std::vector<DefFacts> defs;
	std::unordered_map<int, float> overrides;
	std::vector<int> units, teamUnits;
	std::vector<Source> circles;
};

class Ghosts {
public:
	void Apply(const DrawView& view, const DrawFeed::Event& event);
	void Scan(const DrawView& view);                 // from what is seen now
	void Drop(int unit) { book.Drop(unit); }
	void Clear() { book.Clear(); }
	std::map<int, Ghost>& All() { return book.All(); }

private:
	void Note(const DrawView& view, int unit, bool live);
	GhostBook<Ghost> book;
};

} // namespace KT1::VisionFog

#endif

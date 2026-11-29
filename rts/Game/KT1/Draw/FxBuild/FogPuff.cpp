/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: the faint puff where a unit died out of sight (LUA-FREE D15; the unsynced half of gfx_fog_death_puff.lua).

#include "Game/KT1/Draw/FxBuild/FogPuffMesh.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxBuild {

bool OnFogDeath(FogPuffState& s, const FogPuffConfig& c, const Core::Fx::FogDeath& e, bool seen, bool allied,
	bool fullView, float groundHeight, float now) {
	if (fullView || allied || seen) return false;     // in sight: the death's own effects show
	const float radius = std::max(c.min_radius, e.radius * c.size);
	const float y = std::max(e.pos.y, groundHeight) + e.height + c.lift;     // over what is left of the unit
	s.puffs.push_back({{e.pos.x, y, e.pos.z}, radius, now});
	s.shown++;
	return true;
}

void ExpirePuffs(FogPuffState& s, const FogPuffConfig& c, float now) {
	std::erase_if(s.puffs, [&c, now](const Puff& p) { return now - p.born > c.life; });
}

void PuffTriangles(const Puff& puff, const FogPuffConfig& c, std::vector<ReclaimVertex>& out) {
	if (c.segments <= 0) return;
	const float k = c.rise;
	const Core::Fx::Vec3& p = puff.pos;
	const auto put = [&out, &p](float x, float z, float light) {
		out.push_back({{x, p.y, z}, {light, light, light, 1.0f}});
	};
	for (int i = 0; i < c.segments; i++) {
		const float a = static_cast<float>(i) / static_cast<float>(c.segments) * PuffShape::TURN;
		const float b = static_cast<float>(i + 1) / static_cast<float>(c.segments) * PuffShape::TURN;
		const float inner = puff.radius * PuffShape::CORE;
		const float ax = p.x + std::cos(a) * inner, az = p.z + std::sin(a) * inner;
		const float bx = p.x + std::cos(b) * inner, bz = p.z + std::sin(b) * inner;
		const float cx = p.x + std::cos(a) * puff.radius, cz = p.z + std::sin(a) * puff.radius;
		const float dx = p.x + std::cos(b) * puff.radius, dz = p.z + std::sin(b) * puff.radius;
		put(p.x, p.z, k), put(ax, az, k), put(bx, bz, k);
		put(ax, az, k), put(cx, cz, 0.0f), put(bx, bz, k);
		put(bx, bz, k), put(cx, cz, 0.0f), put(dx, dz, 0.0f);
	}
}

} // namespace KT1::FxBuild

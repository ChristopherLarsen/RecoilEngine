/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: PlantFallState.h, as map_plants.lua has it: in float, in its order.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/PlantFall/PlantFallState.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace KT1::Core::PlantFall {

namespace {
float Mod(float a, float b) { return a - std::floor(a / b) * b; }   // DESIGN: Lua's %
constexpr float TOUCH = 1e-3f;         // DESIGN (map_plants.lua): touching at the very centre, elmos
constexpr float PI = 3.14159265358979323846f;
constexpr float HALFPI = PI * 0.5f;
}

ClusterYield InheritYield(float mass, float energy, float maximumMass, float maximumEnergy, float reclaimLeft) {
	// Both resources fade together. Preserve each single's authored values at full scale.
	const float scale = mass > 0 ? maximumMass / mass : (energy > 0 ? maximumEnergy / energy : 0.0f);
	return {scale, std::clamp(reclaimLeft, 0.0f, 1.0f)};
}

void State::Forget(int32_t feature) {
	// A feature id can be reused before the next simulation pass.
	if (fallen.erase(feature)) std::erase(sinking, feature);
	if (!toBreak.empty()) std::erase(toBreak, feature);
	swaying.erase(feature);
	burning.erase(feature);
}

Fall State::TakeSway(int32_t feature) {
	const auto it = swaying.find(feature);
	if (it == swaying.end()) return {};
	const Fall bend = it->second;
	swaying.erase(it);
	return bend;
}

const Def* State::DefOf(int32_t def) const {
	const auto it = defs.find(def);
	return it != defs.end() ? &it->second : nullptr;
}
void State::SetSingles(const std::string& biome, std::vector<int32_t> list) {
	for (Biome& b : singlesOf) {
		if (b.name != biome) continue;
		b.defs = std::move(list);
		return;
	}
	singlesOf.push_back({biome, std::move(list)});
}

const std::vector<int32_t>& State::Singles(const std::string& biome) const {
	for (const Biome& b : singlesOf) if (b.name == biome) return b.defs;
	return anySingles;
}

std::string UnnumberedPiece(const std::string& name) {
	size_t end = name.size();
	while (end > 0 && name[end - 1] >= '0' && name[end - 1] <= '9') --end;
	if (end != name.size() && end > 0 && name[end - 1] == '_') --end;
	return name.substr(0, end);
}

float Draw(int32_t feature, float salt, float low, float high) {
	// DESIGN (map_plants.lua): a multiplicative hash of the id
	const float h = Mod(static_cast<float>(feature) * 2654435761.0f + salt * 40503.0f, 4294967296.0f);
	return low + (high - low) * (Mod(h, 10007.0f) / 10006.0f);   // DESIGN (map_plants.lua): the hash's prime
}

float FellDraw(uint32_t n) {
	uint32_t h = n * 0x9E3779B9u + 0x7F4A7C15u;   // DESIGN: a 32-bit integer mix (lowbias32); any random source (MAP-002-M)
	h ^= h >> 16;
	h *= 0x7FEB352Du;
	h ^= h >> 15;
	h *= 0x846CA68Bu;
	h ^= h >> 16;
	return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);   // DESIGN: 24 bits, exact in float
}

void Direction(float fx, float fz, float x, float z, int32_t feature, float& ux, float& uz) {
	const float dx = fx - x, dz = fz - z;
	const float d = std::sqrt(dx * dx + dz * dz);
	if (d > TOUCH) {
		ux = dx / d;
		uz = dz / d;
		return;
	}
	ux = feature % 2 == 0 ? 1.0f : -1.0f;   // DESIGN: along x, by the id's parity
	uz = 0;
}

void Whack(Fall& f, float nx, float nz, float force, bool breakFlag, float dir) {
	if (!f.broken) {                    // 20-002: until it breaks, a hit (re)aims it and sets the latch; once broken, only the kick adds
		f.fallDir = dir;   // recheck 02-043: the caller passes math::atan2(nx, nz), the engine's own trig
		f.broken = breakFlag;
		f.hit = true;
	}
	f.angVel += force;
}

void TiltUp(float sinA, float cosA, float sinD, float cosD, float& x, float& y, float& z) {
	x = sinA * sinD;   // upright tilted toward the fall: a = 0 stands, a = pi/2 lies along (sin d, cos d)
	y = cosA;
	z = sinA * cosD;
}

void StepFall(Fall& f, const Values& v) {
	if (f.broken) {                     // gravity-like: the further over, the faster it goes
		f.angVel += v.accel * f.fallAngle;
		f.fallAngle += f.angVel;
	} else {                            // a spring brings it back, damped
		f.angVel -= v.spring * f.fallAngle;
		f.fallAngle += f.angVel;
		f.angVel *= (1.0f - v.damp);
	}
	if (f.fallAngle < 0.0f) {           // it swung past upright: fall the other way
		f.fallAngle = -f.fallAngle;
		f.angVel = -f.angVel;
		f.fallDir += PI;
	}
	if (f.fallAngle > HALFPI) {         // lying flat
		f.fallAngle = HALFPI;
		f.angVel = 0.0f;
	}
}

bool Push(Fall& f, float nx, float nz, float force, float dir, float uprootAt) {
	if (f.angVel + force >= uprootAt) return false;   // pushed past what the trunk takes: uprooted
	Whack(f, nx, nz, force, false, dir);
	return true;
}

bool Settled(const Fall& f) {
	return std::fabs(f.fallAngle) < 0.002f && std::fabs(f.angVel) < 0.002f;   // 20-002, DESIGN: close enough to upright and still
}

} // namespace KT1::Core::PlantFall

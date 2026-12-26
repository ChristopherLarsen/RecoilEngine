/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The little of the engine that the functions cut from QuadField.cpp and SupComGroundMoveType.cpp use
// (testCrowdQuadField.cpp, testCrowdGap.cpp).

#ifndef KT1_TEST_CROWD_SHIM_H
#define KT1_TEST_CROWD_SHIM_H

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Move/CrowdCache.h"
#include "Game/KT1/Core/Move/CrowdOutside.h"

#define RECOIL_DETAILED_TRACY_ZONE
#define LOG(...) ((void) 0)
#define LOG_L(...) ((void) 0)

constexpr int SQUARE_SIZE = 8;

struct float3 {
	float x = 0.0f, y = 0.0f, z = 0.0f;
	float3() = default;
	float3(float x, float y, float z): x(x), y(y), z(z) {}
	float3 operator + (const float3& o) const { return {x + o.x, y + o.y, z + o.z}; }
	float3 operator - (const float3& o) const { return {x - o.x, y - o.y, z - o.z}; }
	float3 operator + (float f) const { return {x + f, y + f, z + f}; }
	float3 operator - (float f) const { return {x - f, y - f, z - f}; }
	float3 operator * (float f) const { return {x * f, y * f, z * f}; }
	float3 operator * (const float3& o) const { return {x * o.x, y * o.y, z * o.z}; }
	float3 operator - () const { return {-x, -y, -z}; }
	float3& operator += (const float3& o) { return *this = *this + o; }
	bool same(const float3& o) const { return x == o.x && y == o.y && z == o.z; }
	float3& SafeNormalize() {
		const float l = SqLength();
		if (l > 1e-12f)
			*this = *this * (1.0f / std::sqrt(l));
		return *this;
	}
	float SqLength() const { return dot(*this); }
	float3& SafeNormalize2D() {
		y = 0.0f;
		const float l = SqLength2D();
		if (l > 1e-12f)
			*this = *this * (1.0f / std::sqrt(l));
		return *this;
	}
	float Length2D() const { return std::sqrt(SqLength2D()); }
	float dot(const float3& o) const { return x * o.x + y * o.y + z * o.z; }
	float SqLength2D() const { return x * x + z * z; }
	float SqDistance2D(const float3& o) const { return (*this - o).SqLength2D(); }
	float distance2D(const float3& o) const { return std::sqrt(SqDistance2D(o)); }
	float SqDistance(const float3& o) const { return (*this - o).dot(*this - o); }
	void AssertNaNs() const {}
	void ClampInBounds() { x = std::clamp(x, 0.0f, 4095.0f); z = std::clamp(z, 0.0f, 4095.0f); }
};

inline const float3 XZVector = {1.0f, 0.0f, 1.0f};
inline const float3 OnesVector = {1.0f, 1.0f, 1.0f};
inline float Square(float f) { return f * f; }

struct int2 {
	int x, y;
	int2(int x, int y): x(x), y(y) {}
};

namespace math {
	inline float fabs(float f) { return std::fabs(f); }
	inline float sqrt(float f) { return std::sqrt(f); }
	inline float ceil(float f) { return std::ceil(f); }
}

// the same numbers with every standard library
struct Dice {
	std::mt19937 engine;
	explicit Dice(unsigned seed): engine(seed) {}
	unsigned Roll(unsigned n) { return engine() % n; }
	float In(float low, float high) { return low + (high - low) * (float(engine() >> 8) / float(1 << 24)); }
};

#endif

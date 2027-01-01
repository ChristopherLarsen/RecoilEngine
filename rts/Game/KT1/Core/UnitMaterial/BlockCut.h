/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// A model cut into blocks, for a race whose units come together piece by piece (BuildLook::Blocks, owner 2027-01-01): a grid of
// five by five blocks and as many layers as fit, each with its middle and its turn, from the ground up with some disorder.
// Large faces are cut where they cross from one block into the next, small ones go whole to one of them; nothing of the surface is
// added or lost.
#ifndef KT1_CORE_UNIT_MATERIAL_BLOCK_CUT_H
#define KT1_CORE_UNIT_MATERIAL_BLOCK_CUT_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <span>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::Core::UnitMaterial {

struct BlockCut {
	struct Corner { Fx::Vec3 at; float u = 0.0f, v = 0.0f; };      // u and v: the shares of the face's second and third corner
	struct Face { uint32_t from = 0; int32_t block = 0; uint32_t first = 0, count = 0; };   // a fan of `count` corners, cut out of face `from`
	struct Block { Fx::Vec3 middle; float turn = 0.0f; };          // turn: 0 the first to come, 1 the last
	std::vector<Corner> corners;
	std::vector<Face> faces;
	std::vector<Block> blocks;
	float reach = 0.0f;                                            // the model's farthest side from its middle line
};

namespace BlockCutDetail {
inline float Axis(const Fx::Vec3& p, int axis) { return axis == 0 ? p.x : (axis == 1 ? p.y : p.z); }

using Polygon = std::vector<BlockCut::Corner>;
inline void Split(const Polygon& from, int axis, float at, Polygon& below, Polygon& above) {
	constexpr float NEAR = 1e-4f;   // DESIGN: elmos; a corner on the cut belongs to both sides
	below.clear();
	above.clear();
	for (size_t i = 0; i < from.size(); ++i) {
		const BlockCut::Corner& p = from[i];
		const BlockCut::Corner& q = from[(i + 1) % from.size()];
		const float dp = Axis(p.at, axis) - at, dq = Axis(q.at, axis) - at;
		if (dp <= NEAR) below.push_back(p);
		if (dp >= -NEAR) above.push_back(p);
		if (!((dp < -NEAR && dq > NEAR) || (dp > NEAR && dq < -NEAR))) continue;
		const float k = dp / (dp - dq);
		const auto mix = [k](float a, float b) { return a + (b - a) * k; };
		const BlockCut::Corner m{{mix(p.at.x, q.at.x), mix(p.at.y, q.at.y), mix(p.at.z, q.at.z)}, mix(p.u, q.u), mix(p.v, q.v)};
		below.push_back(m);
		above.push_back(m);
	}
}

inline float Area(const Fx::Vec3& a, const Fx::Vec3& b, const Fx::Vec3& c) {
	const Fx::Vec3 u{b.x - a.x, b.y - a.y, b.z - a.z}, v{c.x - a.x, c.y - a.y, c.z - a.z};
	const float x = u.y * v.z - u.z * v.y, y = u.z * v.x - u.x * v.z, z = u.x * v.y - u.y * v.x;
	return 0.5f * std::sqrt(x * x + y * y + z * z);   // DESIGN: half the parallelogram
}
} // namespace BlockCutDetail

// `corners` holds three to a face, in the model's own space
inline BlockCut CutIntoBlocks(std::span<const Fx::Vec3> corners) {
	using namespace BlockCutDetail;
	BlockCut out;
	float top = 0.0f;
	for (const Fx::Vec3& p : corners) {
		out.reach = std::max({out.reach, std::abs(p.x), std::abs(p.z)});
		top = std::max(top, p.y);
	}
	const size_t count = corners.size() / 3;
	if (count == 0 || !(top > 0.0f) || !(out.reach > 0.0f)) return out;
	const float size[3] = {out.reach / 2.5f, std::max(top, out.reach) / 5.0f, out.reach / 2.5f};   // DESIGN: five each way, one in the middle
	const float shift[3] = {out.reach / 5.0f, 0.0f, out.reach / 5.0f};   // DESIGN: half a block
	constexpr float WHOLE = 0.4f;   // DESIGN: of a block; cutting smaller faces doubled the meshes' size for nothing one sees
	std::map<std::array<int32_t, 3>, int32_t> known;   // ordered, so every run numbers the blocks alike
	std::vector<Polygon> parts, next;
	Polygon below, above, rest;
	for (size_t f = 0; f < count; ++f) {
		const Fx::Vec3* c = &corners[f * 3];
		parts.assign(1, Polygon{{c[0], 0.0f, 0.0f}, {c[1], 1.0f, 0.0f}, {c[2], 0.0f, 1.0f}});
		for (int axis = 0; axis < 3; ++axis) {
			next.clear();
			for (const Polygon& part : parts) {
				float low = Axis(part[0].at, axis), high = low;
				for (const auto& p : part) low = std::min(low, Axis(p.at, axis)), high = std::max(high, Axis(p.at, axis));
				if (high - low < WHOLE * size[axis]) { next.push_back(part); continue; }
				const int32_t from = static_cast<int32_t>(std::floor((low + shift[axis]) / size[axis])) + 1;
				const int32_t to = static_cast<int32_t>(std::ceil((high + shift[axis]) / size[axis]));
				rest = part;
				for (int32_t k = from; k < to && rest.size() > 2; ++k) {
					Split(rest, axis, static_cast<float>(k) * size[axis] - shift[axis], below, above);
					if (below.size() > 2) next.push_back(below);
					rest = above;
				}
				if (rest.size() > 2) next.push_back(rest);
			}
			parts.swap(next);
		}
		for (const Polygon& part : parts) {
			std::array<int32_t, 3> cell{};
			for (int axis = 0; axis < 3; ++axis) {
				float sum = 0.0f;
				for (const auto& p : part) sum += Axis(p.at, axis);
				cell[axis] = static_cast<int32_t>(std::floor((sum / static_cast<float>(part.size()) + shift[axis]) / size[axis]));
			}
			const int32_t block = known.try_emplace(cell, static_cast<int32_t>(known.size())).first->second;
			out.faces.push_back({static_cast<uint32_t>(f), block, static_cast<uint32_t>(out.corners.size()), static_cast<uint32_t>(part.size())});
			out.corners.insert(out.corners.end(), part.begin(), part.end());
		}
	}
	// each block's middle: of its surface
	out.blocks.resize(known.size());
	std::vector<float> weight(known.size(), 0.0f);
	for (const BlockCut::Face& face : out.faces) {
		for (uint32_t i = 1; i + 1 < face.count; ++i) {
			const Fx::Vec3 &a = out.corners[face.first].at, &b = out.corners[face.first + i].at, &c = out.corners[face.first + i + 1].at;
			const float w = Area(a, b, c) + 1e-5f;   // DESIGN: never nothing
			Fx::Vec3& m = out.blocks[face.block].middle;
			m = {m.x + w * (a.x + b.x + c.x) / 3.0f, m.y + w * (a.y + b.y + c.y) / 3.0f, m.z + w * (a.z + b.z + c.z) / 3.0f};
			weight[face.block] += w;
		}
	}
	std::vector<float> key(known.size());
	for (const auto& [cell, i] : known) {
		Fx::Vec3& m = out.blocks[i].middle;
		m = {m.x / weight[i], m.y / weight[i], m.z / weight[i]};
		uint32_t h = static_cast<uint32_t>(cell[0]) * 1597334677u ^ static_cast<uint32_t>(cell[1]) * 3812015801u ^ static_cast<uint32_t>(cell[2]) * 2798796415u;   // DESIGN: a hash
		h = (h ^ (h >> 15u)) * 2246822519u;   // DESIGN: the same
		key[i] = m.y / top + 0.02f * static_cast<float>(cell[1]) + 0.16f * static_cast<float>((h ^ (h >> 13u)) >> 16u) / 65535.0f;   // DESIGN: mostly by height
	}
	std::vector<int32_t> order(known.size());
	std::iota(order.begin(), order.end(), 0);
	std::sort(order.begin(), order.end(), [&key](int32_t a, int32_t b) { return key[a] != key[b] ? key[a] < key[b] : a < b; });
	for (size_t i = 0; i < order.size(); ++i)
		out.blocks[order[i]].turn = order.size() > 1 ? static_cast<float>(i) / static_cast<float>(order.size() - 1) : 0.0f;
	return out;
}

} // namespace KT1::Core::UnitMaterial
#endif

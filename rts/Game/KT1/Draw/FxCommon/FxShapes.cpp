/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 EFFECTS draw: ribbons, bodies, beams and ground quads (LUA-FREE D05; the CPU half of LuaRules/cfx_ribbons_gl4.lua,
// and the plain instance lists the beams and ground quads are written into).

#include "Game/KT1/Draw/FxCommon/FxShapes.h"

#include <algorithm>

namespace KT1::FxDraw {
namespace {
template<class T> void InitList(InstanceList<T>& list, int32_t max) {
	list.max = std::max(max, 0);
	list.items.clear();
	list.items.reserve(static_cast<size_t>(list.max));
}
template<class T> bool Push(InstanceList<T>& list, const T& item) {
	if (static_cast<int32_t>(list.items.size()) >= list.max) return false;
	list.items.push_back(item);
	return true;
}
} // namespace

void InitRibbons(RibbonPool& pool, const RibbonPoolConfig& config) {
	pool.config = config;
	pool.slots.assign(static_cast<size_t>(std::max(config.max, 0)), RibbonSegment{});
	pool.writes = 0;
	ClearRibbons(pool);
}

namespace {
void MarkRibbonDirty(RibbonPool& pool, int32_t slot) {
	if (pool.dirtyHi <= pool.dirtyLo) {
		pool.dirtyLo = slot;
		pool.dirtyHi = slot + 1;
		return;
	}
	pool.dirtyLo = std::min(pool.dirtyLo, slot);
	pool.dirtyHi = std::max(pool.dirtyHi, slot + 1);
}
} // namespace

// KT1 hot
RibbonWrite AddSegment(RibbonPool& pool, const RibbonPoint& from, const RibbonPoint& to, const RibbonStyle& style, float u0) {
	const int32_t size = static_cast<int32_t>(pool.slots.size());
	if (size == 0) return 0;
	const int32_t slot = pool.next;
	// PARITY (faf-re particles/ParticleRenderBuckets.cpp:1128-1171): a living segment keeps its place, the new one is dropped
	if (slot < pool.used && pool.slots[slot].p1t[3] + pool.slots[slot].shape[2] > to.time) return 0;
	pool.slots[slot] = {{from.pos.x, from.pos.y, from.pos.z, from.time}, {to.pos.x, to.pos.y, to.pos.z, to.time},
		{style.width0, style.width1, style.life, u0}, {style.color.r, style.color.g, style.color.b, style.color.a}, 0.0f, style.least};
	MarkRibbonDirty(pool, slot);
	pool.next = (slot + 1) % size;
	pool.used = std::min(pool.used + 1, size);
	pool.lastEnd = std::max(pool.lastEnd, to.time + style.life);
	return ++pool.writes;
}

void SetRibbonContinued(RibbonPool& pool, RibbonWrite write, bool continued) {
	if (write == 0 || write > pool.writes || pool.writes - write >= static_cast<RibbonWrite>(pool.used)) return;
	const size_t capacity = pool.slots.size();
	const size_t age = static_cast<size_t>(pool.writes - write);
	const int32_t slot = static_cast<int32_t>((static_cast<size_t>(pool.next) + capacity - 1 - age) % capacity);
	const float flag = continued ? 1.0f : 0.0f;
	if (pool.slots[slot].continued == flag) return;
	pool.slots[slot].continued = flag;
	MarkRibbonDirty(pool, slot);
}

// Nothing past used is drawn, so transient pools can be refilled without clearing the slot storage.
void ClearRibbons(RibbonPool& pool) {
	pool.next = pool.used = 0;
	pool.dirtyLo = pool.dirtyHi = 0;
	pool.lastEnd = 0.0f;
}

void InitBodies(InstanceList<BodyInstance>& list, int32_t max) { InitList(list, max); }
bool AddBody(InstanceList<BodyInstance>& list, const BodyInstance& body) { return Push(list, body); }

void InitBeams(InstanceList<BeamInstance>& list, int32_t max) { InitList(list, max); }
bool AddBeam(InstanceList<BeamInstance>& list, const Vec3& from, const Vec3& to, float width, const Rgba& color,
	float flow, float orbs, float phase, float form) {
	return Push(list, {{from.x, from.y, from.z, width}, {to.x, to.y, to.z, phase}, {color.r, color.g, color.b, color.a},
		{flow, orbs, form, 0.0f}});
}

void InitQuads(InstanceList<GroundQuad>& list, int32_t max) { InitList(list, max); }
bool AddQuad(InstanceList<GroundQuad>& list, const GroundQuad& quad) { return Push(list, quad); }

} // namespace KT1::FxDraw

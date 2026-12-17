/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace KT1::Core::DrawHost {
	// No camera-only refresh, time extrapolation, or stale geometry qualifies.
	inline bool MeshRefresh(bool terrain, unsigned units, bool valid, bool fixed, float oldPhase, float newPhase) {
		return valid && fixed && terrain && units > 0 && oldPhase >= 0.f && newPhase > oldPhase && newPhase <= 1.f;
	}

	template<class Commands>
	inline bool ValidInstances(const Commands& draws, size_t count) {
		size_t offset = 0;
		for (const auto& cmd: draws) {
			if (!cmd.indexCount || !cmd.instanceCount || cmd.baseInstance != offset || cmd.instanceCount > count - offset)
				return false;
			offset += cmd.instanceCount;
		}
		return offset == count && count > 0;
	}
}

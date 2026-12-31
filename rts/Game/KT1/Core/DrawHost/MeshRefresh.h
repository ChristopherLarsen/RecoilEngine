/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace KT1::Core::DrawHost {
	using ViewMatrix = std::array<float,16>;
	using PanStep = std::array<float,3>;

	// Column-major V' = V * T(-d). This also holds for projection * view.
	inline ViewMatrix ShiftView(ViewMatrix m, const PanStep& d) {
		for (int j=0;j<4;++j)
			m[12+j] -= m[j]*d[0]+m[4+j]*d[1]+m[8+j]*d[2];
		return m;
	}

	// Inverse transform T(d) * inverse(V), including perspective divides.
	inline ViewMatrix ShiftInverse(ViewMatrix m, const PanStep& d) {
		for (int i=0;i<16;i+=4)
			for (int j=0;j<3;++j) m[i+j]+=d[j]*m[i+3];
		return m;
	}

	inline bool SafePan(const PanStep& d) {
		const float r2=d[0]*d[0]+d[1]*d[1]+d[2]*d[2];
		return r2>0.f && r2<=256.f;
	}

	// No time extrapolation or stale geometry qualifies. A camera on its course is reason enough for units that stand.
	inline bool MeshRefresh(bool terrain, unsigned units, bool valid, bool fixed, float oldPhase, float newPhase, bool cameraMoves = false) {
		return valid && fixed && terrain && units > 0 && oldPhase >= 0.f && (newPhase > oldPhase || (cameraMoves && newPhase == oldPhase)) && newPhase <= 1.f;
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

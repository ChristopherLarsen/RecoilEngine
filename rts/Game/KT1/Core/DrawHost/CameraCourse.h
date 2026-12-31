/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

#include "MeshRefresh.h"

namespace KT1::Core::DrawHost {
	// Where the camera goes after a full picture if the player changes nothing: a pan key stays held, a zoom glides on. The camera
	// works it out; the display thread's pictures follow it, and the next full picture starts from where they got to.
	struct CameraPoint {
		PanStep eye{};
		float pitch = 0, heading = 0;   // as CCamera's rot.x and rot.y
		float fov = 45;                 // vertical, degrees
		// what the camera itself keeps, to go on from here
		float x = 0, z = 0, width = 1, elevation = 0;
	};

	inline float Turned(float from, float to) { return std::remainder(to - from, 6.283185307f); }

	struct CameraCourse {
		static constexpr int POINTS = 6;
		static constexpr float STEP_MS = 50;                        // DESIGN: finer than the glides (time constant 220 ms)
		static constexpr float LENGTH_MS = STEP_MS * (POINTS - 1);  // DESIGN: with a longer wait than this the camera stands
		std::array<CameraPoint, POINTS> at{};
		bool on = false;

		CameraPoint At(float ms) const {
			const float place = std::isfinite(ms) ? std::clamp(ms / STEP_MS, 0.f, float(POINTS - 1)) : 0.f;
			const int i = std::min(int(place), POINTS - 2);
			const float t = place - i;
			const CameraPoint &a = at[i], &b = at[i + 1];
			const auto mix = [t](float p, float q) { return p + (q - p) * t; };
			CameraPoint r;
			for (int k = 0; k < 3; ++k) r.eye[k] = mix(a.eye[k], b.eye[k]);
			r.pitch = mix(a.pitch, b.pitch);
			r.heading = a.heading + Turned(a.heading, b.heading) * t;
			r.fov = mix(a.fov, b.fov);
			r.x = mix(a.x, b.x);
			r.z = mix(a.z, b.z);
			r.width = mix(a.width, b.width);
			r.elevation = mix(a.elevation, b.elevation);
			return r;
		}
	};

	// The share of a frame's key hold that the display thread's pictures have not shown yet.
	inline float HoldLeft(float shownMs, float frameMs) {
		return frameMs > 0 ? std::clamp(1.f - shownMs / frameMs, 0.f, 1.f) : 1.f;
	}

	// A view and everything that follows from it, column-major.
	struct CameraView {
		PanStep eye{};
		ViewMatrix view{}, proj{}, vp{}, viewInv{}, projInv{}, vpInv{};
		ViewMatrix reproject{};   // this view's clip space from the recorded view's
	};

	// In double: positions run to tens of thousands, and the result is compared with a picture pixel by pixel.
	using Wide = std::array<double, 16>;
	template<class A, class B>
	inline Wide Times(const A& a, const B& b) {
		Wide r{};
		for (int c = 0; c < 4; ++c)
			for (int k = 0; k < 4; ++k)
				for (int j = 0; j < 4; ++j) r[c*4+j] += double(a[k*4+j]) * double(b[c*4+k]);
		return r;
	}
	inline ViewMatrix Narrow(const Wide& m) {
		ViewMatrix r;
		std::transform(m.begin(), m.end(), r.begin(), [](double v) { return float(v); });
		return r;
	}

	// The camera's own axes for a pitch and heading (CCamera::GetFwdFromRot, GetRgtFromRot, no roll), rows right, up, -forward.
	inline std::array<double, 9> CameraAxes(const CameraPoint& p) {
		const double sp = std::sin(double(p.pitch)), cp = std::cos(double(p.pitch)), sh = std::sin(double(p.heading)), ch = std::cos(double(p.heading));
		return {ch, 0, sh,  -cp*sh, sp, cp*ch,  -sp*sh, -cp, sp*ch};
	}
	inline Wide ViewOf(const CameraPoint& p) {
		const auto a = CameraAxes(p);
		Wide m{};
		for (int j = 0; j < 3; ++j) {
			for (int k = 0; k < 3; ++k) { m[k*4+j] = a[j*3+k]; m[12+j] -= a[j*3+k] * p.eye[k]; }
		}
		m[15] = 1;
		return m;
	}
	inline Wide InverseViewOf(const CameraPoint& p) {
		const auto a = CameraAxes(p);
		Wide m{};
		for (int j = 0; j < 3; ++j) {
			for (int k = 0; k < 3; ++k) m[j*4+k] = a[j*3+k];
			m[12+j] = p.eye[j];
		}
		m[15] = 1;
		return m;
	}

	// The recorded view moved from one point of its course to another. Whatever else the recorded matrices hold (a shake) stays.
	inline CameraView MoveView(const CameraView& recorded, const CameraPoint& from, const CameraPoint& to) {
		CameraView r;
		const Wide step = Times(ViewOf(to), InverseViewOf(from)), back = Times(ViewOf(from), InverseViewOf(to));
		const double zoom = std::tan(double(from.fov) * 0.00872664626) / std::tan(double(to.fov) * 0.00872664626);
		const Wide view = Times(step, recorded.view), viewInv = Times(recorded.viewInv, back);
		Wide proj, projInv;
		std::copy(recorded.proj.begin(), recorded.proj.end(), proj.begin());
		std::copy(recorded.projInv.begin(), recorded.projInv.end(), projInv.begin());
		for (int c = 0; c < 4; ++c) for (int j = 0; j < 2; ++j) { proj[c*4+j] *= zoom; projInv[j*4+c] /= zoom; }
		const Wide vp = Times(proj, view);
		for (int k = 0; k < 3; ++k) r.eye[k] = recorded.eye[k] + (to.eye[k] - from.eye[k]);
		r.view = Narrow(view);
		r.viewInv = Narrow(viewInv);
		r.proj = Narrow(proj);
		r.projInv = Narrow(projInv);
		r.vp = Narrow(vp);
		r.vpInv = Narrow(Times(viewInv, projInv));
		r.reproject = Narrow(Times(Times(proj, step), recorded.projInv));
		return r;
	}
}

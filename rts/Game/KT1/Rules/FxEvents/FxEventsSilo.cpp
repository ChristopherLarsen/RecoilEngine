/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the Silo rule's missiles, interceptors and redirections as the relay's inputs, once a step (the Lua relay
// fx_strategic.lua read them as records). One that ends in the step is reported with its end; its id is its key.

#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"

#include <optional>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Silo/MissilePath.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Game/KT1/Rules/Silo/SiloRule.h"

namespace KT1::Fx {
namespace {

namespace SI = Core::Silo;
using Core::Fx::MissileEnd;

MissileEnd EndOf(int32_t dead) {
	switch (static_cast<SI::Dead>(dead)) {
		case SI::Dead::No: return MissileEnd::Flying;
		case SI::Dead::Hit: return MissileEnd::Hit;
		case SI::Dead::ShotDown: return MissileEnd::ShotDown;
		case SI::Dead::NeverLeft: return MissileEnd::NeverLeft;
		default: return MissileEnd::Ended;
	}
}

Core::Fx::MissileIn Read(int32_t id, const SI::Missile& m, const SI::Def& d, int32_t step, float fps) {
	Core::Fx::MissileIn in;
	in.key = id;
	in.strategic = m.kind == static_cast<int32_t>(SI::Kind::Strategic) ? 1 : 0;
	in.end = EndOf(m.dead);
	in.redirected = m.redirected || m.Drawn() ? 1 : 0;   // a new path from here on: its trail and arc carry on
	in.team = m.team;
	in.allyTeam = m.ally;
	in.owner = m.owner;
	in.sx = m.sx;
	in.sz = m.sz;
	in.sy = m.sy;
	in.hasStart = 1;
	in.left = in.strategic != 0 && !m.waits && step >= m.launchFrame ? 1 : 0;
	in.x = m.x;
	in.z = m.z;
	in.hasPos = m.hasG ? 1 : 0;
	in.gx = m.hasG ? m.gx : 0.0f;
	in.gz = m.hasG ? m.gz : 0.0f;
	if (const std::optional<float> height = SI::HeightAt(m, step, fps)) {   // it flies its own path
		in.hasPath = 1;
		in.way = SI::WayAt(m, step, fps);
		in.height = *height;
	}
	in.orderStep = m.orderFrame;
	in.launchStep = m.launchFrame;
	in.hitStep = m.hitFrame;
	in.endStep = m.dead != 0 ? m.deadFrame : 0;
	in.hasInterceptPos = m.icptFrame != 0 ? 1 : 0;
	in.interceptX = m.icptFrame != 0 ? m.icptX : m.x;
	in.interceptZ = m.icptFrame != 0 ? m.icptZ : m.z;
	in.outerRadiusUnits = d.outer.r.value_or(0.0f);
	in.outerSteps = d.outer.steps;
	in.outerSpreadS = d.outer.spread;
	if (m.shot) {
		in.hasShot = 1;
		in.shotOwner = m.shot->by;
		in.shotX = m.shot->x;
		in.shotZ = m.shot->z;
		in.shotFromX = m.shot->sx;
		in.shotFromZ = m.shot->sz;
	}
	return in;
}

Core::Fx::InterceptorIn Read(const Silo& silo, int32_t id, const SI::Icpt& i, int32_t step, float fps, bool retell) {
	const SI::State& state = silo.state;
	constexpr int32_t HIT = 1;   // DESIGN: the result's code (SiloFlight.cpp)
	Core::Fx::InterceptorIn in;
	in.id = id;
	in.targetKey = i.target;
	in.allyTeam = i.ally;
	in.team = i.team;
	in.owner = i.by;
	in.sx = i.sx;
	in.sz = i.sz;
	in.x = i.x;
	in.z = i.z;
	if (const auto m = state.all.find(i.target); m != state.all.end() && !m->second.way.empty()) {
		const SI::Missile& t = m->second;
		const float way = SI::WayAt(t, step, fps);
		in.hasTarget = 1;
		in.mx = t.sx + (t.x - t.sx) * way;
		in.mz = t.sz + (t.z - t.sz) * way;
	}
	if (float3 tube, way, front; (i.launchFrame == step || retell) && silo.InterceptorTube(i.by, tube, way, front)) {   // told with its launch, and again after a load
		in.hasTube = 1;
		in.tubeX = tube.x;
		in.tubeY = tube.y;
		in.tubeZ = tube.z;
		in.wayX = way.x;
		in.wayY = way.y;
		in.wayZ = way.z;
		in.frontX = front.x;
		in.frontZ = front.z;
	}
	in.launchStep = i.launchFrame;
	in.lastStep = i.lastFrame;
	in.end = i.result == 0 ? MissileEnd::Flying : i.result == HIT ? MissileEnd::Hit : MissileEnd::Ended;
	return in;
}

} // namespace

void ReportSilo(const Silo& silo, int32_t step) {
	const System* live = Live();
	if (live == nullptr) return;
	const bool retell = live->state.strategic.retell;
	const float fps = static_cast<float>(Core::Rate::StepsPerSecond());
	std::vector<Core::Fx::MissileIn> missiles;
	std::vector<Core::Fx::InterceptorIn> interceptors;
	std::vector<Core::Fx::RedirectIn> redirects;
	for (const auto& [id, m]: silo.state.all)
		if (m.Alive() || m.deadFrame == step) missiles.push_back(Read(id, m, silo.state.Of(m.def), step, fps));
	for (const auto& [id, i]: silo.state.allIcpt)
		if (i.result == 0 || i.lastFrame == step) interceptors.push_back(Read(silo, id, i, step, fps, retell));
	for (const Silo::Redirected& r: silo.redirected) {
		Core::Fx::RedirectIn in;
		in.missileKey = r.missile;
		in.redirectorUnit = r.unit;
		in.x = r.x;
		in.z = r.z;
		in.fromX = r.fromX;
		in.fromZ = r.fromZ;
		in.toX = r.toX;
		in.toZ = r.toZ;
		redirects.push_back(in);
	}
	if (!missiles.empty() || !interceptors.empty() || !redirects.empty()) ReportSilo(missiles, interceptors, redirects);
}

} // namespace KT1::Fx

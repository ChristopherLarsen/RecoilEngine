/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: the trail and the flame of a strategic missile in flight (owner 2026-12-31, bug 22: "looks terrible": it was a line a
// few pixels wide, and a flat disc over the whole missile). Now a soft band of smoke that faces the viewer, widens, breaks up and fades
// with age, hot where it is young, and a tapering flame at the tail. Engine-free: it makes triangles, FxPrim draws them.
// Every number is DESIGN.

#ifndef KT1_FLIGHT_PLUME_H
#define KT1_FLIGHT_PLUME_H

#include <span>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::FxFields {

struct FlightClass;

struct PlumeLook {
	float flame[3] = {1.0f, 0.62f, 0.26f};     // the hot colour; its heart is near white
	float smoke[3] = {0.80f, 0.79f, 0.78f};
	float alpha = 0.62f;                       // of young smoke
	float width0 = 3.0f, width1 = 26.0f;       // elmos from the middle to the edge: at the tail, at the end of its life
	float life = 3.0f;                         // seconds
	float hotLife = 0.45f;                     // seconds the smoke glows
	float flameLength = 34.0f, flameWidth = 3.4f;
};

struct PlumePoint { Core::Fx::Vec3 at; float time = 0.0f; };    // time: when the missile was there
struct PlumeVertex { Core::Fx::Vec3 at; float rgba[4] = {0, 0, 0, 0}; };
using PlumeMesh = std::vector<PlumeVertex>;                    // triangles

// the flame's colour of a warhead class: the class's own where it has one, violet for the class without a hot strip, else a rocket's orange
PlumeLook PlumeOf(const FlightClass& c, float life, float scale);
// points: oldest first, those of the future left out; tail: where the missile's drawn tail is now, which ends the band without a gap.
// smoke: alpha blended; hot: added light
void PlumeBand(std::span<const PlumePoint> points, const Core::Fx::Vec3& tail, bool flies, float now, const Core::Fx::Vec3& eye, const PlumeLook& look,
	PlumeMesh& smoke, PlumeMesh& hot);
// the flame behind the tail, away from the way it flies; it flickers with the time
void PlumeFlame(const Core::Fx::Vec3& tail, const Core::Fx::Vec3& way, float now, const Core::Fx::Vec3& eye, const PlumeLook& look, PlumeMesh& hot);

} // namespace KT1::FxFields

#endif

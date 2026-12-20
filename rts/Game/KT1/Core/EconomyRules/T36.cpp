/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: the deferred unit rules (T36.h).

#include "T36.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace KT1::Core::EconomyRules::T36 {

namespace {

constexpr float SQUARE = 8;        // DESIGN (engine fact): elmos per footprint square
constexpr float HALF = 2;          // DESIGN: half a side
constexpr int BACK = 2;            // DESIGN (engine fact): facings between a front and its back
constexpr int AXES = 2;            // DESIGN (engine fact): even facings run along z, odd ones along x
constexpr float MOVED_SQ = 1;      // DESIGN (unit_t36_rules.lua): a scout moved when it is more than one elmo away
constexpr size_t PREFIX = 2;       // DESIGN (unit names): the t and the tier digit
constexpr size_t RALLIED = 2;      // DESIGN (unit_t36_rules.lua): the engine's roll-off and then a rally

bool Starts(std::string_view text, std::string_view with) { return text.substr(0, with.size()) == with; }

} // namespace

Kind KindOf(std::string_view name) {
	if (name.size() < PREFIX || name[0] != 't' || name[1] < '0' || name[1] > '9') return Kind::None;
	const std::string_view rest = name.substr(PREFIX);
	if (Starts(rest, "_land_scout_")) return Kind::Scout;
	if (Starts(rest, "_fac_air_") || Starts(rest, "_sfac_air_")) return Kind::AirFactory;
	if (Starts(rest, "_fac_nav_") || Starts(rest, "_sfac_nav_")) return Kind::Dock;
	return Kind::None;
}

Point FacingDir(int facing) {
	if (facing == 1) return {1, 0};
	if (facing == 2) return {0, -1};            // DESIGN (engine fact): north
	if (facing == 3) return {-1, 0};            // DESIGN (engine fact): west
	return {0, 1};
}

Point LaunchPoint(Point factory, int facing, const Values& v) {
	const Point d = FacingDir(facing);
	return {factory.x + d.x * v.launchDist, factory.z + d.z * v.launchDist};
}

float FloatOffset(float length, const Values& v) { return v.floatBase * (1 + v.floatStep * length); }

Point FloatPoint(Point factory, int facing, float length, const Values& v, float minOffset) {
	const Point d = FacingDir(facing);
	const float offset = std::max(FloatOffset(length, v), minOffset);
	return {factory.x + d.x * offset, factory.z + d.z * offset};
}

Exit ExitPoint(Point factory, int facing, float length, std::optional<Point> rally, const Values& v, float minOffset) {
	const Point front = FloatPoint(factory, facing, length, v, minOffset);
	if (!rally) return {front, facing};
	const int back = (facing + BACK) % FACINGS;
	const Point rear = FloatPoint(factory, back, length, v, minOffset);
	const float rx = rear.x - rally->x;
	const float rz = rear.z - rally->z;
	const float fx = front.x - rally->x;
	const float fz = front.z - rally->z;
	if (rx * rx + rz * rz < fx * fx + fz * fz) return {rear, back};
	return {front, facing};
}

Leg Leave(const Leaver& l, std::span<const Point> moves, const Values& v) {
	Leg leg;
	if (l.factory == Kind::AirFactory && l.flies) {
		leg.move = true;
		leg.to = LaunchPoint(l.at, l.facing, v);
		leg.facing = l.facing;
		return leg;
	}
	if (l.factory != Kind::Dock || l.flies || l.land) return leg;   // DS-000047: one exit owner per product
	if (moves.size() >= RALLIED) {
		leg.hasRally = true;
		leg.rally = moves.back();
	}
	// clear of the dock: its half-length along the facing, the ship's half-length and a margin
	const float along = static_cast<float>(l.facing % AXES == 0 ? l.factoryZ : l.factoryX);
	const float longest = static_cast<float>(std::max(l.unitX, l.unitZ));
	leg.minOffset = along * SQUARE / HALF + longest * SQUARE / HALF + v.exitMargin;
	const std::optional<Point> rally = leg.hasRally ? std::optional<Point>(leg.rally) : std::nullopt;
	const Exit exit = ExitPoint(l.at, l.facing, static_cast<float>(l.unitZ) / HALF, rally, v, leg.minOffset);
	leg.move = true;
	leg.to = exit.at;
	leg.facing = exit.facing;
	leg.turn = exit.facing != l.facing;
	return leg;
}

bool DeployStep(bool deployed, float stillSeconds, bool moveWanted, float idleSeconds) {
	if (moveWanted) return false;
	if (deployed) return true;
	return stillSeconds >= idleSeconds;
}

void Scouts::Reset(int perSecond, int steps) {
	scouts.clear();
	packs.clear();
	stepsPerSecond = perSecond;
	period = steps;
}

void Scouts::Finished(UnitId unit, Point at, World& world) {
	scouts[unit] = {at, 0, false};
	world.Deployed(unit, false);
}

void Scouts::Destroyed(UnitId unit) {
	scouts.erase(unit);
	packs.erase(unit);
}

void Scouts::EndPacks(int frame, World& world) {
	for (auto it = packs.begin(); it != packs.end();) {
		const bool valid = world.Valid(it->first);
		if (frame < it->second && valid) {
			++it;
			continue;
		}
		if (valid) world.Hold(it->first, false);
		it = packs.erase(it);
	}
}

bool Scouts::Step(int frame, UnitId unit, Scout& s, const Values& v, World& world, Seen& out) {
	Point at;
	if (!world.Position(unit, at)) return false;
	const bool wanted = world.MoveWanted(unit);
	const float dx = at.x - s.at.x;
	const float dz = at.z - s.at.z;
	const bool moved = dx * dx + dz * dz > MOVED_SQ;
	s.still = (moved || wanted) ? 0.0f : s.still + static_cast<float>(period) / static_cast<float>(stepsPerSecond);
	s.at = at;
	const bool deployed = DeployStep(s.deployed, s.still, wanted, v.deployIdle);
	if (s.deployed && !deployed && packs.find(unit) == packs.end()) {
		world.Hold(unit, true);
		// the pack hold: a scout that was deployed packs before it moves
		const float hold = std::floor(v.deployPack * static_cast<float>(stepsPerSecond) + 0.5f);   // DESIGN: to the nearest step
		out.until = frame + static_cast<int>(hold);
		packs[unit] = out.until;
	}
	if (deployed != s.deployed) world.Deployed(unit, deployed);
	s.deployed = deployed;
	out.unit = unit;
	out.deployed = deployed;
	out.still = s.still;
	return true;
}

} // namespace KT1::Core::EconomyRules::T36

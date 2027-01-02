/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: parts the descriptor names one by one: engine pods, flaps, fins, and guns that go where another one points
// (Core/UnitScript/MovingParts.h). None of them has a state of its own, so a save needs nothing for them.
#pragma GCC optimize("fp-contract=off")

#include "Sim/Units/Scripts/NullUnitScript.h"
#include "streflop_cond.h"

#include "Game/KT1/Core/UnitScript/MovingParts.h"
#include "Game/KT1/Rules/UnitScript/UnitScript.h"
#include "Game/KT1/Rules/UnitScript/UnitScriptPose.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Units/Unit.h"
#include "System/Log/ILog.h"

namespace US = KT1::Core::UnitScript;
namespace UA = KT1::Core::UnitAnim;
using KT1::UnitScripts::Rad;

void CKT1UnitScript::ReadParts(const US::Desc& D, const std::function<int(const std::string&)>& piece, const std::vector<float>& modelX, Definition& out) {
	out.crawlers = US::CrawlerRuns(piece);
	const auto named = [&](const char* key, const std::string& name) {
		const int p = piece(name);
		if (p < 0) LOG_L(L_WARNING, "[KT1] UnitScript: %s names no piece %s", key, name.c_str());
		return p;
	};
	for (const US::GearLeg& pod : US::ReadGearLegs(D.Str("pods")))
		if (const int p = named("pods", pod.name); p >= 0) out.podParts.push_back({p, pod.axis, Rad(pod.down), Rad(pod.up)});
	for (const US::Flap& flap : US::ReadFlaps(D.Str("flaps"))) {
		const int p = named("flaps", flap.name);
		if (p < 0) continue;
		const float port = modelX[p] >= 0 ? 1.0f : -1.0f;
		out.flapParts.push_back({p, port, {flap.axis[0], port * flap.axis[1], port * flap.axis[2]}});
	}
	int port = 0, starboard = 0;
	for (const US::Fin& fin : US::ReadFins(D.Str("fins")))
		if (const int p = named("fins", fin.name); p >= 0)
			out.finParts.push_back({p, fin.x >= 0 ? port++ : starboard++, fin.x * out.scale, fin.y * out.scale, Rad(fin.degrees)});
	for (const US::Follow& f : US::ReadFollows(D.Str("follow"))) {
		const int p = named("follow", f.name);
		const int yaw = f.yaw.empty() ? -1 : named("follow", f.yaw), pitch = f.pitch.empty() ? -1 : named("follow", f.pitch);
		if (p >= 0 && yaw >= 0) out.followParts.push_back({p, 1, yaw});
		if (p >= 0 && pitch >= 0) out.followParts.push_back({p, 0, pitch});
	}
}

void CKT1UnitScript::FlightParts() {
	const Definition& d = *definition;
	if (d.podParts.empty() && d.flapParts.empty()) return;
	const UA::UnitState& U = state->unit;
	const bool flying = U.inAir && unit->GetTransporter() == nullptr;
	const float share = US::PodShare(flying, U.vs, U.vmax);
	for (const auto& pod : d.podParts) Turn(pod.piece, pod.axis, Rad(US::POD_RATE), pod.hover + share * (pod.forward - pod.hover));
	const float climb = unit->speed.y * GAME_SPEED / std::max(1.0f, U.vmax);
	for (const auto& flap : d.flapParts) {
		const float turn = Rad(US::FlapDegrees(flying, flap.port, U.turn, climb));
		for (int axis = 0; axis < 3; ++axis)   // DESIGN: x, y, z
			if (flap.axis[axis] != 0) Turn(flap.piece, axis, Rad(US::FLAP_RATE) * math::fabs(flap.axis[axis]), turn * flap.axis[axis]);
	}
}

void CKT1UnitScript::Fins() {
	const Definition& d = *definition;
	if (d.finParts.empty()) return;
	struct { float sin(float a) const { return math::sin(a); } float cos(float a) const { return math::cos(a); } } const trig{};
	const UA::UnitState& U = state->unit;
	const float vs = unit->GetTransporter() == nullptr ? U.vs : 0.0f;
	constexpr float AHEAD = 1.2f, LEAST = 0.05f;   // DESIGN: there a little before the next pose, as the walk clips; the least speed
	const float rate = AHEAD / std::max(U.dt, LEAST);
	for (const auto& fin : d.finParts) {
		const US::FinPose to = US::FinAt(trig, fin.x, fin.y, fin.most, fin.order, U.t, vs, U.vmax);
		const LocalModelPiece& piece = unit->localModel.pieces[fin.piece];
		const float3 moved = piece.GetPosition() - piece.original->offset;
		Turn(fin.piece, 2, std::max(LEAST, math::fabs(to.turn - piece.GetRotation().z) * rate), to.turn);
		Move(fin.piece, 0, std::max(LEAST, math::fabs(to.dx - moved.x) * rate), to.dx);
		Move(fin.piece, 1, std::max(LEAST, math::fabs(to.dy - moved.y) * rate), to.dy);
	}
}

// NativeFrame comes before the animations' step: the same turn, begun in the same frame at the same speed, keeps the two together
void CKT1UnitScript::FollowGuns() {
	for (const auto& f : definition->followParts) {
		const auto turn = FindAnim(ATurn, f.lead, f.axis);
		if (turn == anims.end()) continue;
		const float speed = turn->speed, dest = turn->dest;   // Turn may move the list
		Turn(f.piece, f.axis, speed, dest);
	}
}

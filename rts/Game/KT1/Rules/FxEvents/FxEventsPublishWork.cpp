/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the publisher's samples that need a unit's pieces, orders or weapons (FxEventsPublish.h): builders at
// work (gfx_build_fx.lua Collect, Source, Target, NewZap), walkers' feet (gfx_tracks.lua FootPos) and charged weapons'
// barrel tips (gfx_unit_fx.lua EmitCharges). The rules are Core/FxEvents (FxBuildWork.h, FxSamplePlan.h). Synced code,
// outputs only.

#include "Game/KT1/Rules/FxEvents/FxEventsPublish.h"

#include <string_view>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/UnitMaterial/MuzzleScale.h"
#include "Game/KT1/Rules/Carry/CarryGlide.h"
#include "Game/KT1/Rules/FxEvents/FxEventsRuntime.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModel.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandQueue.h"
#include "Sim/Units/CommandAI/FactoryCAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/UnitTypes/Builder.h"
#include "Sim/Units/UnitTypes/Factory.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SpringMath.h"
#include "System/float3.h"

namespace KT1::Fx {

namespace {

namespace CoreFx = Core::Fx;

// the piece's emit point in the world, where it is seen: the Commanders are drawn scaled, and Spring.GetUnitPiecePosDir
// answers for the model's own size (playtest 1290 bug 25). false: no such piece
bool PiecePos(const CUnit& u, int32_t piece, CoreFx::Vec3& out) {
	if (piece < 0 || piece >= static_cast<int32_t>(u.localModel.pieces.size())) return false;
	float3 pos, dir;
	if (!u.localModel.pieces[piece].GetEmitDirPos(pos, dir)) return false;
	out = Core::UnitMaterial::DrawnPoint(ToVec(u.pos), ToVec(u.rightdir), ToVec(u.updir), ToVec(u.frontdir), ToVec(pos),
		u.unitDef->kt1MuzzleScale);
	return true;
}

// what the builder is told to do, as gfx_build_fx.lua Collect asks: the unit it builds, and only without one its command
CoreFx::BuilderOrder OrderOf(const CUnit& u, int32_t idLimit) {
	CoreFx::BuilderOrder order;
	const CCommandAI* ai = u.commandAI;
	// the unit's own queue, a factory's too: where Builder.cpp and Factory.cpp look for the pause
	order.paused = ai != nullptr && !ai->commandQue.empty() && ai->commandQue.front().GetID() == CMD_WAIT;
	const CUnit* building = nullptr;
	if (const CBuilder* builder = dynamic_cast<const CBuilder*>(&u)) building = builder->curBuild;
	if (building == nullptr) {
		if (const CFactory* factory = dynamic_cast<const CFactory*>(&u)) building = factory->curBuild;
	}
	if (building != nullptr) {
		order.building = building->id;
		return order;
	}
	const CFactoryCAI* factoryAi = dynamic_cast<const CFactoryCAI*>(ai);
	const CCommandQueue& queue = (factoryAi == nullptr) ? ai->commandQue : factoryAi->newUnitCommands;
	if (queue.empty()) return order;
	const Command& command = queue.front();
	order.command = command.GetID();
	order.parameters = static_cast<int32_t>(command.GetNumParams());
	if (order.parameters > 0) {
		const float first = command.GetParam(0);
		if (first >= 0.0f && first < static_cast<float>(idLimit)) order.parameter = static_cast<int32_t>(first);
	}
	return order;
}

} // namespace

void Publisher::PieceNames(const CUnit& u) {
	pieceNames.clear();
	for (const LocalModelPiece& piece : u.localModel.pieces)
		pieceNames.emplace_back(piece.original->name);
}

// where a builder's beams start: each of its nano pieces by name, else near its top
void Publisher::Sources(const CUnit& u, CoreFx::BuildSample& out) {
	UnitPieces& known = pieces[u.unitDef->id];
	if (!known.nanoKnown) {
		PieceNames(u);
		known.nanos = static_cast<uint8_t>(CoreFx::NanoPieces(work, pieceNames, known.nano));
		known.nanoKnown = true;
	}
	out.moreSources = 0;
	bool first = true;
	for (uint8_t i = 0; i < known.nanos; ++i) {
		CoreFx::Vec3 at;
		if (!PiecePos(u, known.nano[i], at)) continue;
		if (first) out.source = at;
		else out.more[out.moreSources++] = at;
		first = false;
	}
	if (first) out.source = CoreFx::BuilderTop(ToVec(u.pos), u.height);
}

// the target's fields; false: it is gone
bool Publisher::Aim(const CoreFx::BuildTarget& t, CoreFx::BuildSample& out) const {
	if (t.feature) {
		const CFeature* f = featureHandler.GetFeature(t.target);
		if (f == nullptr) return false;
		out.targetMid = CoreFx::FeatureAim(ToVec(f->pos));
		out.targetBase = f->pos.y;
		out.targetRadius = f->radius;
		out.targetHeight = f->height;
		out.targetBuild = f->reclaimLeft;
		return true;
	}
	const CUnit* u = unitHandler.GetUnit(t.target);
	if (u == nullptr) return false;
	out.targetMid = ToVec(u->midPos);
	out.targetBase = u->pos.y;
	out.targetRadius = u->radius;
	out.targetHeight = u->height;
	out.targetBuild = u->buildProgress;
	return true;
}

// Read only the current external boarding pair, after the parallel pass. QueryTransport returns
// indices into the local model in KT1. As in UpdateTransportees, use the pivot, not a mesh emitter.
void Publisher::Boarding(const CUnit& rider) {
	const CUnit* host = rider.GetTransporter();
	if (host == nullptr || host->isDead || rider.isDead || !host->unitDef->canfly ||
		!CarryGlide::LiftActive(rider.id, host->unitDef->id)) return;
	if (std::string_view(host->unitDef->name).find("_air_trans_") == std::string_view::npos) return;
	for (const auto& link : host->transportedUnits) {
		if (link.unit != &rider) continue;
		if (link.piece <= 0 || static_cast<size_t>(link.piece) >= host->localModel.pieces.size()) return;
		const auto& socket = host->localModel.pieces[link.piece];
		if (socket.original == nullptr || !std::string_view(socket.original->name).starts_with("attach_point")) return;
		const float3 from = host->GetObjectSpacePos(socket.GetAbsolutePos());
		Put(boarding, boardingRows, rider.id, unitSerial[rider.id], CoreFx::BoardingSample{host->id, unitSerial[host->id], ToVec(from - host->pos)});
		return;
	}
}

// KT1 hot
void Publisher::Build(const CUnit& u, const CoreFx::UnitNeed& need, int step) {
	const int32_t maxUnits = static_cast<int32_t>(unitHandler.MaxUnits());
	const CoreFx::BuilderOrder order = OrderOf(u, maxUnits + MAX_FEATURES);
	const CoreFx::BuildTarget t = CoreFx::TargetOf(order, maxUnits);
	CoreFx::BuildSample s;
	if (!t.working || !Aim(t, s)) return;
	if (order.building < 0) {   // under an order it is at work only within reach
		const float dx = s.targetMid.x - u.pos.x, dz = s.targetMid.z - u.pos.z;
		// a capture goes on up to 10 map units off, whatever the build distance
		const auto* builder = dynamic_cast<const CBuilder*>(&u);
		const bool takes = builder != nullptr && (builder->curCapture != nullptr || builder->curReclaim != nullptr);
		if (!takes && !CoreFx::InReach(work, math::sqrt(dx * dx + dz * dz), need.buildDistance, s.targetRadius)) return;
	}
	s.kind = t.kind;
	s.targetIsFeature = t.feature;
	s.target = t.target;
	s.builderMoving = CoreFx::BuilderMoving(u.speed.x, u.speed.z, Core::Rate::StepSeconds());
	Sources(u, s);
	if (CoreFx::WantsTargetPieces(t.kind, t.feature)) {
		const CUnit& target = *unitHandler.GetUnit(t.target);   // Aim found it
		std::array<int32_t, CoreFx::BUILD_POINTS> picks{};
		const auto& all = target.localModel.pieces;
		s.targetHull = target.moveDef != nullptr && target.moveDef->speedModClass == MoveDef::Ship;
		// a ship's bow, stern and wake sockets have no mesh and stand at its ends: no plate to weld there
		std::array<int32_t, 64> plates;   // DESIGN: more pieces than any ship has
		int32_t used = 0;
		if (s.targetHull != 0) {
			for (int32_t i = 0; i < static_cast<int32_t>(all.size()) && used < static_cast<int32_t>(plates.size()); ++i)
				if (all[i].original->HasGeometryData()) plates[used++] = i;
		}
		const int32_t n = CoreFx::SpreadPieces(used > 0 ? used : static_cast<int32_t>(all.size()), step, picks);
		for (int32_t i = 0; i < n; ++i)
			if (PiecePos(target, used > 0 ? plates[picks[i]] : picks[i], s.targetPieces[s.points])) ++s.points;
	}
	Put(builds, buildRows, u.id, unitSerial[u.id], s);
}

void Publisher::FindFeet(const CUnit& u) {
	UnitPieces& known = pieces[u.unitDef->id];
	if (!known.feetKnown) {
		PieceNames(u);
		known.feet = static_cast<uint8_t>(CoreFx::FootPieces(pieceNames, needs[u.unitDef->id].legs, known.foot));
		known.feetKnown = true;
	}
}

// KT1 hot: reads and fills the caches of this unit's own pieces only, so each unit may have its own thread
CoreFx::TrackSample Publisher::TrackOf(const CUnit& u) const {
	const UnitPieces& known = pieces[u.unitDef->id];
	CoreFx::TrackSample s;
	for (int32_t leg = 0; leg < known.feet; ++leg) {
		CoreFx::Vec3 at;
		if (!PiecePos(u, known.foot[leg], at)) break;
		s.footX[leg] = at.x;
		s.footZ[leg] = at.z;
		s.feet = static_cast<uint8_t>(leg + 1);
	}
	return s;
}

// KT1 hot
void Publisher::Track(const CUnit& u) {
	FindFeet(u);
	tracks.Put(u.id, unitSerial[u.id], TrackOf(u));
}

// KT1 hot
void Publisher::Muzzle(const CUnit& u) {
	CoreFx::MuzzleSample s;
	for (size_t i = 0; i < u.weapons.size(); ++i) {
		const CWeapon* w = u.weapons[i];
		const size_t def = static_cast<size_t>(w->weaponDef->id);
		if (def >= chargedWeapon.size() || chargedWeapon[def] == 0) continue;
		if (!CoreFx::AddMuzzle(s, static_cast<int32_t>(i), ToVec(w->weaponMuzzlePos))) break;
	}
	if (s.count > 0) Put(muzzles, muzzleRows, u.id, unitSerial[u.id], s);
}

// KT1 hot
void Publisher::Contrail(const CUnit& u) {
	constexpr uint8_t WINGTIPS = 2; // DESIGN: one left and one right socket, or a single hull fallback
	UnitPieces& known = pieces[u.unitDef->id];
	if (!known.contrailKnown) {
		PieceNames(u);
		known.contrails = static_cast<uint8_t>(CoreFx::ContrailPieces(pieceNames, known.contrail));
		if (known.contrails == 0) {
			const auto* def = unitDefs.Current(u.unitDef->id);
			known.wingPair = def != nullptr && CoreFx::FighterWingPair(*def, pieceNames, known.contrail);
			if (known.wingPair) known.contrails = WINGTIPS;
		}
		known.contrailKnown = true;
	}
	if (known.contrails == 0) return;
	CoreFx::ContrailSample s;
	for (int32_t i = 0; i < known.contrails; ++i)
		if (PiecePos(u, known.contrail[i], s.point[s.count])) ++s.count;
	// An incomplete pair falls back to the single hull trail. Keep authored contrails independent.
	if (known.wingPair && s.count != WINGTIPS) return;
	if (s.count > 0) Put(contrails, contrailRows, u.id, unitSerial[u.id], s);
}

} // namespace KT1::Fx

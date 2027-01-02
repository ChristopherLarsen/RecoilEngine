/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 rule Abilities: the teleport pads (T4-TELE, the owner 2027-01-02). A pad takes the commander's teleport order, charges by its formula
// from the distance alone, and at full charge sends every unit on its disc, whosever it is. Nothing is held: a unit may leave at any time.
// A pad is a building whose def has customParams.tele_pad_radius, with tele_pad_top and tele_pad_clear (elmos).
#pragma GCC optimize("fp-contract=off")

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

#include "Game/KT1/Core/Abilities/TeleportPad.h"
#include "Game/KT1/Core/Abilities/TeleportPay.h"
#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/FxEvents/FxEventsApi.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/MoveTypes/MoveDefHandler.h"
#include "Sim/MoveTypes/MoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/CommandAI/CommandDescription.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace {
constexpr const char* CHARGE = "tele_charge";   // 0 to 1: whoever sees the pad sees its lights
constexpr const char* GOAL_X = "tele_x";        // its owner's alone: where it sends to, -1 while it does not charge
constexpr const char* GOAL_Z = "tele_z";

// What the rift at both ends shows; the effect's silence is a cancel, so a charge tells it every step. This is all an opponent ever gets of the
// destination, and only where he sees it (the owner 2027-01-02): no cue, order line or parameter.
void Tell(Core::Fx::TeleportPadKind kind, const CUnit& pad, const AB::Pad& p, float charge) {
	constexpr std::string_view RACES = "axyz";   // DESIGN: Core::Fx::Faction's order, by the last letter of the def's name
	const size_t race = RACES.find(pad.unitDef->name.back());
	Fx::TeleportPad(kind, pad.id, pad.allyteam, race == std::string_view::npos ? Core::Fx::Faction::Human : static_cast<Core::Fx::Faction>(race),
		pad.pos, float3(p.task->x, 0.0f, p.task->z), p.radius, charge);
}

void Show(CUnit& u, int32_t lit) {
	const S3DModel* model = u.unitDef->LoadModel();
	for (size_t i = 0; model != nullptr && i < AB::PAD_LIGHTS.size(); ++i) {
		const size_t piece = model->FindPieceOffset("charge" + std::to_string(i + 1));
		if (piece == size_t(-1) || !u.localModel.HasPiece(static_cast<unsigned>(piece))) continue;
		u.localModel.GetPiece(static_cast<unsigned>(piece))->SetScriptVisible(static_cast<int32_t>(i) < lit);
	}
}

// an aircraft standing on the disc has no move class to ask: dry ground without a structure or a rock
bool AirStands(const CUnit& u, float x, float z) {
	if (CGround::GetHeightReal(x, z) < 0.0f) return false;
	const int cx = static_cast<int>(x / SQUARE_SIZE), cz = static_cast<int>(z / SQUARE_SIZE);
	for (int i = cx - u.xsize / 2; i < cx + (u.xsize + 1) / 2; ++i)   // DESIGN: half its footprint to each side
		for (int j = cz - u.zsize / 2; j < cz + (u.zsize + 1) / 2; ++j)   // DESIGN: as above
			if (const CSolidObject* o = groundBlockingObjectMap.GroundBlocked(i, j); o != nullptr && o->immobile) return false;
	return true;
}
} // namespace

void Abilities::PadCreated(int32_t id, const UnitDef& ud) {
	CUnit* u = Doors::Unit(id);
	const std::optional<float> radius = DefParams::Num(ud, "tele_pad_radius");
	if (u == nullptr || !radius) return;
	AB::Pad p;
	p.radius = *radius;
	p.top = DefParams::Num(ud, "tele_pad_top").value_or(0.0f);
	p.clear = DefParams::Num(ud, "tele_pad_clear").value_or(0.0f);
	state.pads[id] = p;
	SCommandDescription d;
	d.id = TELEPORT;
	d.type = CMDTYPE_ICON_MAP;
	d.name = "Teleport";
	d.action = "cmd_teleport";
	d.tooltip = "Teleport everything on the pad";
	Doors::InsertDesc(*u, std::move(d));
	PadShow(id, 0.0f);
}

void Abilities::PadGone(int32_t id) {
	const auto it = state.pads.find(id);
	if (it == state.pads.end()) return;
	if (it->second.task) PadCancel(id, it->second, "pad gone");   // what it has paid is lost
	state.pads.erase(id);
	padLights.erase(id);
}

// The lights follow the charge. What is lit is not saved: the first step after a load lights them again.
void Abilities::PadShow(int32_t id, float charge) {
	CUnit* u = Doors::Unit(id);
	if (u == nullptr) return;
	const int32_t lit = AB::LightsOn(charge);
	const auto [it, first] = padLights.try_emplace(id, lit);
	if (first || it->second != lit) Show(*u, lit);
	it->second = lit;
	if (Doors::ParamOf(*u, CHARGE, -1.0f) != charge) Doors::Param(*u, CHARGE, charge, Doors::INLOS);   // DESIGN: -1 not yet set
}

void Abilities::PadBegin(int32_t id, AB::Pad& p, int32_t tag, float x, float z) {
	CUnit* u = Doors::Unit(id);
	if (!AB::GoalInPlay(Core::TerrainTypes::PathBounds(), x, z, mapDims.mapx * SQUARE_SIZE, mapDims.mapy * SQUARE_SIZE, MU)) {
		LOG("[M1] teleport of pad %d to %.0f, %.0f refused: off the map", id, x, z);
		Doors::Order(*u, CMD_REMOVE, {static_cast<float>(tag)});
		return;
	}
	const AB::Values& v = state.values;
	TaskNow t;
	t.tag = tag;
	t.kind = static_cast<int32_t>(AB::Task::Teleport);
	t.serial = state.nextSerial++;
	t.x = x; t.z = z; t.placed = true;
	const float d = AB::JumpDistance(u->pos.x, u->pos.y, u->pos.z, x, CGround::GetHeightReal(x, z), z) / MU;
	t.energy = std::min(v.flat + v.kE * math::pow(d, v.exponent), v.capE);
	t.time = std::min(v.delay + v.kT * math::pow(d, v.exponent), v.capT);
	p.task = t;
	Doors::Param(*u, GOAL_X, x);
	Doors::Param(*u, GOAL_Z, z);
	LOG("[M1J] {\"tag\":\"pad_start\",\"unit\":%d,\"frame\":%d,\"d_mu\":%.3f,\"energy\":%.3f,\"time\":%.3f}", id, gs->GetLuaSimFrame(), d, t.energy, t.time);
}

void Abilities::PadIdle(int32_t id, AB::Pad& p) {
	p.task.reset();
	PadShow(id, 0.0f);
	if (CUnit* u = Doors::Unit(id)) {
		Doors::Param(*u, GOAL_X, -1.0f);   // DESIGN: no goal
		Doors::Param(*u, GOAL_Z, -1.0f);
	}
}

void Abilities::PadCancel(int32_t id, AB::Pad& p, const char* reason) {   // no refund, as the commander's
	LOG("[M1J] {\"tag\":\"pad_cancelled\",\"unit\":%d,\"frame\":%d,\"progress\":%.6f,\"spent_energy\":%.3f,\"why\":\"%s\"}",
		id, gs->GetLuaSimFrame(), p.task->progress, p.task->spentE, reason);
	if (const CUnit* u = Doors::Unit(id)) Tell(Core::Fx::TeleportPadKind::Cancel, *u, p, p.task->progress);
	PadIdle(id, p);
}

void Abilities::PadFire(int32_t id, AB::Pad& p) {
	CUnit* pad = Doors::Unit(id);
	const TaskNow t = *p.task;
	const float3 at = pad->pos;
	std::vector<AB::PadUnit> riders;
	{
		QuadFieldQuery q;
		quadField.GetUnitsExact(q, float3(at.x - p.radius, 0.0f, at.z - p.radius), float3(at.x + p.radius, 0.0f, at.z + p.radius));
		for (const CUnit* u : *q.units) {
			if (u->id == id || u->isDead || u->beingBuilt || u->unitDef->IsImmobileUnit() || u->IsFlying()) continue;
			if (u->GetTransporter() != nullptr || u->UsingScriptMoveType()) continue;                     // it goes with its carrier, or is on its way down
			if (state.droneOwner.contains(u->id) || state.cmdDroneOwner.contains(u->id)) continue;        // a docked drone follows its host
			const auto* drive = dynamic_cast<const CSupComGroundMoveType*>(u->moveType);
			const float cushion = drive != nullptr ? drive->GetHoverHeight() : 0.0f;                      // a hovering unit stands on its air cushion
			if (!AB::OnDisc(p, u->pos.x - at.x, u->pos.z - at.z, u->pos.y - cushion - at.y)) continue;
			riders.push_back({u->id, u->pos.x - at.x, u->pos.z - at.z, static_cast<float>(std::max(u->xsize, u->zsize) * SQUARE_SIZE) / 2});   // DESIGN: half
		}
	}
	const size_t asked = riders.size();
	const auto lands = AB::PadLandings(std::move(riders), t.x, t.z, [](int32_t rider, float x, float z) {
		const CUnit& u = *Doors::Unit(rider);
		return CanLand(u, x, z) && (u.moveDef != nullptr || AirStands(u, x, z));
	});
	Tell(Core::Fx::TeleportPadKind::Fire, *pad, p, 1.0f);   // DESIGN: full
	for (const AB::PadLanding& l : lands) {
		CUnit* u = Doors::Living(l.id);
		if (u == nullptr) continue;
		u->moveType->StopMoving();   // KT1 lint: allow direct-write the path it was on starts at the pad; an order that still stands finds a new one
		const float ground = CGround::GetHeightReal(l.x, l.z);
		Doors::PlaceAt(*u, l.x, u->FloatOnWater() ? std::max(ground, 0.0f) : ground, l.z);
		// the order that brought it onto the pad is done, or it would walk back
		const CCommandQueue& q = Doors::Queue(*u);
		if (!q.empty() && q.front().GetID() == CMD_MOVE && q.front().GetNumParams() >= 3) {   // DESIGN: x, y, z
			const float3 goal = q.front().GetPos(0);
			if (goal.SqDistance2D(at) <= 2 * Square(static_cast<float>(pad->xsize * SQUARE_SIZE) / 2))   // DESIGN: the circle round its site
				Doors::Order(*u, CMD_REMOVE, {static_cast<float>(q.front().GetTag())});
		}
		LOG("[M1J] {\"tag\":\"pad_moved\",\"pad\":%d,\"unit\":%d,\"frame\":%d,\"x\":%.1f,\"z\":%.1f}", id, l.id, gs->GetLuaSimFrame(), l.x, l.z);
	}
	LOG("[M1J] {\"tag\":\"pad_fired\",\"unit\":%d,\"frame\":%d,\"on_pad\":%d,\"moved\":%d,\"spent_energy\":%.3f}",
		id, gs->GetLuaSimFrame(), static_cast<int>(asked), static_cast<int>(lands.size()), t.spentE);
	// its callbacks may have changed the table
	const auto it = state.pads.find(id);
	if (it == state.pads.end()) return;
	PadIdle(id, it->second);
	if (CUnit* live = Doors::Living(id)) Doors::Order(*live, CMD_REMOVE, {static_cast<float>(t.tag)});
}

void Abilities::PadProgress(int32_t id, int32_t serial, float part, float share) {   // the economy's answer
	const auto it = state.pads.find(id);
	if (it == state.pads.end() || !it->second.task || it->second.task->serial != serial) return;
	TaskNow& t = *it->second.task;
	const float counted = AB::TeleportGrant(t, part, share);
	if (Doors::Living(id) == nullptr) return;
	t.spentE += t.energy * part * share;
	t.progress = std::min(1.0f, t.progress + counted);
	PadShow(id, t.progress);
	if (t.progress >= 1 - AB::DONE) PadFire(id, it->second);
}

// the front order decides, as it does for a commander; a wait in front of it keeps the charge
void Abilities::PadsFrame(const std::map<int32_t, float>& fixedTeams) {
	std::vector<int32_t> ids;
	for (const auto& [id, p] : state.pads) ids.push_back(id);
	for (const int32_t id : ids) {
		const auto it = state.pads.find(id);
		CUnit* u = Doors::Living(id);
		if (it == state.pads.end() || u == nullptr) continue;
		AB::Pad& p = it->second;
		PadShow(id, p.task ? p.task->progress : 0.0f);
		const CCommandQueue& q = Doors::Queue(*u);
		const bool first = !q.empty() && q.front().GetID() == TELEPORT;
		const bool paused = !first && q.size() > 1 && q.front().GetID() == CMD_WAIT && q.at(1).GetID() == TELEPORT;
		const Command* c = first ? &q.front() : paused ? &q.at(1) : nullptr;
		const int32_t tag = c != nullptr ? static_cast<int32_t>(c->GetTag()) : 0;
		const float3 goal = c != nullptr && c->GetNumParams() >= 3 ? c->GetPos(0) : float3(NAN, 0.0f, NAN);   // DESIGN: no place given
		const auto plan = AB::PlanTask(p.task.has_value(), first, paused, p.task && tag == p.task->tag, u->beingBuilt);
		if (plan.cancel) PadCancel(id, p, "order replaced");
		if (plan.begin) {
			if (!std::isfinite(goal.x) || !std::isfinite(goal.z)) {
				Doors::Order(*u, CMD_REMOVE, {static_cast<float>(tag)});
				continue;
			}
			PadBegin(id, p, tag, goal.x, goal.z);
		}
		if (p.task) Tell(Core::Fx::TeleportPadKind::Charge, *u, p, p.task->progress);   // a paused one too
		if (!plan.step || !p.task) continue;
		const float part = AB::TeleportAsk(*p.task, FPS);
		if (!(part > AB::LEAST)) continue;
		p.task->pend += part;
		const bool free = fixedTeams.contains(u->team);   // a fixed-time army pays nothing
		Request({static_cast<int32_t>(AB::AskKind::Pad), id, p.task->serial, 0, part}, u->team, 0.0f, free ? 0.0f : p.task->energy * part);
	}
}

} // namespace KT1

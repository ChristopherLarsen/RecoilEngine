/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: draws the flames of the commanders' carrier ships (CarrierFlames.h) at the engines of their models.
//
// Where they burn: the model's own empty pieces thrust1, thrust2 and on, else the def's customParams fx_thrust_points
// "piece,x,y,z;..." (elmos, in the piece's own space, moving and turning with it). fx_thrust_dir "x,y,z": the way they blow in that
// space (default down); fx_thrust_width: a nozzle's half width, elmos.
// fx_thrust_colour "r,g,b" (0 to 1): the colour of its flames and of their light on the ground; without it, its race's.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Game/KT1/Draw/FxBuild/FxBuildGl.h"
#include "Game/KT1/Draw/FxFields/CarrierFlames.h"
#include "Game/KT1/Draw/FxFields/StrategicSystem.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModel.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Sim/Units/Unit.h"           // KT1 lint: allow draw-sim-include model piece positions, read only
#include "Sim/Units/UnitDef.h"        // KT1 lint: allow draw-sim-include the ship's nozzle places, read only
#include "Sim/Units/UnitHandler.h"    // KT1 lint: allow draw-sim-include model piece positions, read only

namespace KT1::FxFields {
namespace {

constexpr float WIDTH = 4.0f;          // DESIGN: elmos, a def without fx_thrust_width
constexpr int PIECES_MAX = 16;         // DESIGN: thrust1 to thrust16

const LocalModelPiece* PieceOf(const CUnit& u, const std::string& name) {
	for (const LocalModelPiece& p: u.localModel.pieces)
		if (p.original != nullptr && p.original->name == name) return &p;
	return nullptr;
}

std::string Param(const CUnit& u, const char* key) {
	const auto it = u.unitDef->customParams.find(key);
	return it != u.unitDef->customParams.end() ? it->second : std::string();
}

Nozzle NozzleAt(const CUnit& u, const LocalModelPiece& p, const float3& offset, const float3& dir, const float3& drawPos) {
	const auto world = [&](const float3& v) { return u.GetObjectSpacePos((p.GetModelSpaceTransform() * v) * WORLD_TO_OBJECT_SPACE); };
	const float3 at = world(offset), way = (world(offset + dir) - at).SafeNormalize();
	const float3 drawn = at + (drawPos - u.pos);
	return {{drawn.x, drawn.y, drawn.z}, {way.x, way.y, way.z}};
}

void NozzlesOf(const CUnit& u, const float3& drawPos, std::vector<Nozzle>& out) {
	out.clear();
	float3 dir(0.0f, -1.0f, 0.0f);
	if (const std::string d = Param(u, "fx_thrust_dir"); !d.empty() && std::sscanf(d.c_str(), "%f,%f,%f", &dir.x, &dir.y, &dir.z) != 3) dir = float3(0.0f, -1.0f, 0.0f);
	for (int k = 1; k <= PIECES_MAX; ++k) {
		const LocalModelPiece* p = PieceOf(u, "thrust" + std::to_string(k));
		if (p == nullptr) break;
		out.push_back(NozzleAt(u, *p, float3(0.0f, 0.0f, 0.0f), dir, drawPos));
	}
	if (!out.empty()) return;
	const std::string list = Param(u, "fx_thrust_points");
	for (size_t from = 0; from < list.size();) {
		const size_t to = std::min(list.find(';', from), list.size());
		const std::string item = list.substr(from, to - from);
		from = to + 1;
		const size_t comma = item.find(',');
		float3 offset;
		if (comma == std::string::npos || std::sscanf(item.c_str() + comma + 1, "%f,%f,%f", &offset.x, &offset.y, &offset.z) != 3) continue;
		if (const LocalModelPiece* p = PieceOf(u, item.substr(0, comma))) out.push_back(NozzleAt(u, *p, offset, dir, drawPos));
	}
}

} // namespace

// inside DrawWorld's state: added light, no depth written
void StrategicRule::DrawCarriers(const DrawContext& ctx) {
	const auto* ships = ctx.view.Snapshots<Core::Commander::Carrier>();
	if (ships == nullptr || !ships->Ready() || ships->Ids().empty()) return;
	const float3& cam = ctx.facts.Camera().pos;
	const Vec3 eye{cam.x, cam.y, cam.z};
	const int ally = view->Viewer().allyTeam;
	std::vector<Nozzle> nozzles;
	plumeHot.clear();
	for (const int id: ships->Ids()) {
		const Core::Commander::Carrier& c = *ships->Current(id);
		UnitView seen;
		const CUnit* u = c.thrust > 0.0f || c.heat > 0.02f ? (view->Unit(c.unit, seen) ? unitHandler.GetUnit(c.unit) : nullptr) : nullptr;
		if (u == nullptr || u->unitDef == nullptr || seen.hidden || !(seen.inLos || seen.allyTeam == ally)) continue;
		const CarrierLook look = CarrierLookOf(c.faction, Param(*u, "fx_thrust_colour"));
		const std::string wide = Param(*u, "fx_thrust_width");
		const float width = wide.empty() ? WIDTH : std::max(0.0f, std::strtof(wide.c_str(), nullptr));
		NozzlesOf(*u, seen.drawPos, nozzles);
		Blend(true);
		const float near = Core::Commander::WashOf(c), flicker = 0.92f + 0.08f * std::sin(now * 47.0f);                            // DESIGN
		if (near > 0.0f)
			GroundDisc(Ground(), c.ground.x, c.ground.z, c.span * (1.5f + 0.9f * (1.0f - near)), {look.flame[0], look.flame[1], look.flame[2], 0.5f * near * flicker}, 0.0f, 3.0f);   // DESIGN
		for (const Nozzle& n: nozzles) {
			const float under = view->GroundHeight(n.at.x, n.at.z);
			CarrierFlame(n, width, c.thrust, under, now, eye, look, plumeHot);
			if (c.heat * look.heat > 0.02f && c.height <= 0.0f)                                                                        // DESIGN: the ground glows where the flames stood
				GroundDisc(Ground(), n.at.x, n.at.z, width * 4.0f, {look.flame[0], look.flame[1], look.flame[2], 0.8f * c.heat * look.heat}, 0.0f, 2.5f);   // DESIGN
		}
	}
	Mesh(plumeHot);
}

} // namespace KT1::FxFields

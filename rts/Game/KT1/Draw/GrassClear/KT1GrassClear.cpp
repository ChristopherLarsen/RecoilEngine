/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: GrassClear (version 2). The non-blocking ground props under a structure are hidden until the last
// structure over them is gone. Draw state only: nothing in the simulation reads it. Version 2 (owner 2026-12-09: no engine
// grass on any map) drops the grass clearing: no map has a grass layer, so there is nothing to clear; the name stays.
// Replaces:   LuaRules/Gadgets/gfx_grass_clear.lua
// Switch:     mod option kt1_grassclear (unset: kt1_fam_worlddraw, else off); mod option grass_clear = 0: off
// Reads:      the live units (which exist, their place), unit and feature definitions
// Writes:     CFeature::noDraw of the props
// Draws:      nothing
// Timer:      KT1::GrassClear
// Doc:        game-build docs/engine/rules/grassclear.md

#include "Game/GameSetup.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/ViewerRules.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Features/Feature.h"          // KT1 lint: allow draw-sim-include hides the prop itself
#include "Sim/Features/FeatureDef.h"       // KT1 lint: allow draw-sim-include the prop's class
#include "Sim/Features/FeatureHandler.h"   // KT1 lint: allow draw-sim-include the props by id
#include "Sim/Misc/GlobalSynced.h"         // KT1 lint: allow draw-sim-include the frame, read only
#include "Sim/Misc/LosHandler.h"           // KT1 lint: allow draw-sim-include what the viewer sees
#include "Sim/Misc/QuadField.h"            // KT1 lint: allow draw-sim-include the features in a rectangle
#include "Sim/Misc/TeamHandler.h"          // KT1 lint: allow draw-sim-include the viewer's side
#include "Sim/Units/Unit.h"                // KT1 lint: allow draw-sim-include the structure's place
#include "Sim/Units/UnitDef.h"             // KT1 lint: allow draw-sim-include the structure's size
#include "Sim/Units/UnitHandler.h"         // KT1 lint: allow draw-sim-include the units that exist

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

namespace KT1 {
namespace GrassClear {
namespace {

constexpr const char* NAME = "GrassClear";
constexpr float MARGIN = 12.0f;   // DESIGN: beyond the footprint
constexpr float HALF_FOOT = 4.0f; // DESIGN: half of a footprint square, elmos

struct Held { const CUnit* unit = nullptr; float3 pos; std::vector<int> props; bool seen = false; };

class GrassClearRule: public Rule, public DrawSystem {
public:
	GrassClearRule(): Rule({NAME, 2, false, "LuaRules/Gadgets/gfx_grass_clear.lua", false}) {}

	void Start() override {
		const auto& options = CGameSetup::GetModOptions();
		const auto it = options.find("grass_clear");
		if (!Looks::FrontEnd() && (it == options.end() || it->second != "0")) DrawPhases::Add(this);
	}

	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Update); }
	int Order() const override { return 3; }   // DESIGN
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }

	void Draw(const DrawContext&) override {
		if (gs->frameNum == lastFrame) return;
		lastFrame = gs->frameNum;
		for (const CUnit* u: unitHandler.GetActiveUnits()) {
			const UnitDef* ud = u->unitDef;
			if (!(ud->IsBuildingUnit() || ud->IsImmobileUnit()) || ud->canfly) continue;
			if (!ViewerRules::Typed(*u)) continue;   // the viewer has not seen it: the rocks would tell where it stands
			Held& h = held[u->id];
			if (h.unit != u || h.pos.SqDistance2D(u->pos) > 1.0f) {
				Give(h);
				Take(h, *u);
			}
			h.seen = true;
		}
		for (auto it = held.begin(); it != held.end();) {
			if (it->second.seen) {
				it->second.seen = false;
				++it;
				continue;
			}
			if (!PlaceInSight(it->second.pos)) { ++it; continue; }   // gone, or no longer known: the ground stays as last seen
			Give(it->second);
			it = held.erase(it);
		}
	}
	// the game ends: the props go with it
	void Kill() override {
		held.clear();
		hidden.clear();
		lastFrame = -1;
	}

private:
	static bool PlaceInSight(const float3& pos) {
		return gu->spectatingFullView || (teamHandler.IsValidAllyTeam(gu->myAllyTeam) && losHandler->InLos(pos, gu->myAllyTeam));
	}
	void Take(Held& h, const CUnit& u) {
		h.unit = &u;
		h.pos = u.pos;
		const UnitDef& ud = *u.unitDef;
		float hx = static_cast<float>(ud.xsize) * HALF_FOOT, hz = static_cast<float>(ud.zsize) * HALF_FOOT;
		if (const S3DModel* m = ud.LoadModel()) {   // the skirt can reach past the footprint
			hx = std::max({hx, std::fabs(m->mins.x), std::fabs(m->maxs.x)});
			hz = std::max({hz, std::fabs(m->mins.z), std::fabs(m->maxs.z)});
		}
		if (u.buildFacing % 2 == 1) std::swap(hx, hz);   // DESIGN: a quarter turn
		const float x0 = u.pos.x - hx - MARGIN, x1 = u.pos.x + hx + MARGIN, z0 = u.pos.z - hz - MARGIN, z1 = u.pos.z + hz + MARGIN;
		QuadFieldQuery found;
		quadField.GetFeaturesExact(found, float3(x0, 0.0f, z0).cClampInBounds(), float3(x1, 0.0f, z1).cClampInBounds());
		for (CFeature* f: *found.features) {
			if (f->def->collidable || f->def->customParams.count("prop_class") == 0) continue;
			if (hidden[f->id]++ == 0) f->noDraw = true;
			h.props.push_back(f->id);
		}
	}
	void Give(Held& h) {
		for (const int id: h.props) {
			const auto it = hidden.find(id);
			if (it == hidden.end() || --it->second > 0) continue;
			hidden.erase(it);
			if (CFeature* f = featureHandler.GetFeature(id)) f->noDraw = false;
		}
		h = {};
	}
	std::unordered_map<int, Held> held;
	std::unordered_map<int, int> hidden;
	int lastFrame = -1;
};

} // namespace
} // namespace GrassClear

using GrassClearSystem = GrassClear::GrassClearRule;
KT1_REGISTER_SYSTEM(GrassClear, 7330, GrassClearSystem)

} // namespace KT1

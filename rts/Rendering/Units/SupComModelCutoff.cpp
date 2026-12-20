/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "SupComModelCutoff.h"

#include <atomic>
#include <cstdlib>
#include <memory>
#include <string>

#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Game/KT1/Core/UnitMaterial/BuildLayer.h"
#include "Game/Camera.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/ModelsMemStorage.h"
#include "Rendering/SupComZoomLevel.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Config/ConfigHandler.h"

CONFIG(int, SupComModelCutoff).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models are hidden once the view's zoom width passes the def's model cutoff (custom parameter "
	"model_cutoff_zoom, map units; default by size). 0: the stock icon test. Presentation only.");

CONFIG(int, SupComModelCutoffDepth).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: the model cut-off and dissolve use each unit's own camera depth, as the original (1), or the "
	"view's single zoom width (0). Presentation only.");

CONFIG(int, SupComMeshDissolve).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models fade out over a zoom band below their model cutoff instead of popping (ren_MeshDissolve).");
CONFIG(float, SupComMeshDissolveBand).defaultValue(20.0f).minimumValue(0.0f).description(
	"Kardashev: zoom width band (map units) below a unit's model cutoff over which its model fades out (ren_MeshDissolve).");

namespace SupComModelCutoff {
	static bool dissolveOn = true;
	static float dissolveBand = KT1::Core::MeshDissolve::BAND;  // PARITY: ren_MeshDissolve 20, map units

	static bool on = true;
	static float width = 0.0f;
	static bool byDepth = true;
	static float eye[3] = {0, 0, 0}, dir[3] = {0, 0, 1};   // set per frame on the main thread, read by workers
	// by def id; < 0: not read yet. Sized on the main thread in Update(); HideModel runs on the unit drawer's worker
	// threads (for_mt_chunk), so a lookup never resizes and an entry is a relaxed atomic (every writer stores the
	// same value for a def).
	static std::unique_ptr<std::atomic<float>[]> cutoffs;
	static size_t numCutoffs = 0;

	static void SizeCutoffs() {
		const size_t n = (unitDefHandler != nullptr) ? unitDefHandler->NumUnitDefs() + 1 : 0;
		if (n == numCutoffs) return;
		cutoffs = std::make_unique<std::atomic<float>[]>(n);
		for (size_t i = 0; i < n; ++i) cutoffs[i].store(-1.0f, std::memory_order_relaxed);
		numCutoffs = n;
	}

	// by def, read once: the custom parameter, or the size of the first unit of the def seen
	static float CutoffOf(const CUnit* unit) {
		const UnitDef* def = unit->unitDef;
		const size_t id = static_cast<size_t>(def->id);
		const bool cached = id < numCutoffs;
		if (cached) {
			const float known = cutoffs[id].load(std::memory_order_relaxed);
			if (known >= 0.0f) return known;
		}
		// by size (bug-model-icon-zoom): the model's diameter in map units, like the original's blueprint SizeX/Z
		float value = KT1::Core::MeshDissolve::CutoffForSize(unit->radius * 2.0f / float(SQUARE_SIZE));
		const auto it = def->customParams.find("model_cutoff_zoom");
		if (it != def->customParams.end()) {
			const float read = std::strtof(it->second.c_str(), nullptr);
			if (read > 0.0f) value = read;
		}
		if (cached) cutoffs[id].store(value, std::memory_order_relaxed);
		return value;
	}

	bool Enabled() { return on; }

	void Update() {
		on = configHandler->GetInt("SupComModelCutoff") != 0;
		width = SupComZoomLevel::ViewWidth();
		byDepth = configHandler->GetInt("SupComModelCutoffDepth") != 0 && camera != nullptr;
		if (byDepth) {
			const float3 p = camera->GetPos(), f = camera->GetDir();
			eye[0] = p.x; eye[1] = p.y; eye[2] = p.z;
			dir[0] = f.x; dir[1] = f.y; dir[2] = f.z;
		}
		SizeCutoffs();
		dissolveOn = configHandler->GetInt("SupComMeshDissolve") != 0;
		dissolveBand = configHandler->GetFloat("SupComMeshDissolveBand");
	}

	bool HideModel(const CUnit* unit) {
		return DissolveAlpha(unit) <= 0.0f;   // keep the icon handoff in lockstep with the shader
	}

	float DissolveAlpha(const CUnit* unit) {
		if (unit->unitDef == nullptr || !on) return 1.0f;
		float w = width;
		if (byDepth) {
			const float3& q = unit->drawMidPos;
			const float pos[3] = {q.x, q.y, q.z};
			w = KT1::Core::MeshDissolve::DepthWidth(eye, dir, pos, float(SQUARE_SIZE));
		}
		return KT1::Core::MeshDissolve::Alpha(w, CutoffOf(unit), dissolveOn ? dissolveBand : 0.0f);
	}

	void WriteDissolve(const CUnit* unit) {
		auto& values = modelUniformsStorage.GetObjUniformsArray(unit).userDefined;
		values[DISSOLVE_SLOT] = 1.0f - DissolveAlpha(unit);
		// The rest of v[6] carries the construction front. Clear it on completion and slot reuse.
		const auto* model = unit->model;
		const auto layer = unit->beingBuilt && model
			? KT1::Core::UnitMaterial::ConstructionLayer(unit->buildProgress, model->mins.y, model->CalcDrawHeight())
			: KT1::Core::UnitMaterial::BuildLayer{};
		values[DISSOLVE_SLOT + 1] = layer.remaining;
		values[DISSOLVE_SLOT + 2] = layer.base;
		values[DISSOLVE_SLOT + 3] = layer.inverseHeight;
	}
}

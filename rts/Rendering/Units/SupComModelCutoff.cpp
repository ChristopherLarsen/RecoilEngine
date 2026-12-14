/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "SupComModelCutoff.h"

#include <atomic>
#include <cstdlib>
#include <memory>
#include <string>

#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Rendering/Models/ModelsMemStorage.h"
#include "Rendering/SupComZoomLevel.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Config/ConfigHandler.h"

CONFIG(int, SupComModelCutoff).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models are hidden once the view's zoom width passes the def's model cutoff (custom parameter "
	"model_cutoff_zoom, map units; default by size). 0: the stock icon test. Presentation only.");

CONFIG(int, SupComMeshDissolve).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models fade out over a zoom band below their model cutoff instead of popping (ren_MeshDissolve).");
CONFIG(float, SupComMeshDissolveBand).defaultValue(20.0f).minimumValue(0.0f).description(
	"Kardashev: zoom width band (map units) below a unit's model cutoff over which its model fades out (ren_MeshDissolve).");

namespace SupComModelCutoff {
	static bool dissolveOn = true;
	static float dissolveBand = KT1::Core::MeshDissolve::BAND;  // PARITY: ren_MeshDissolve 20, map units
	// PARITY (icons I-10): near the original's last mesh LOD cutoffs plus their dissolve band (small units about 235,
	// factories and large units about 520)
	static constexpr float SMALL_CUTOFF = 230.0f;
	static constexpr float LARGE_CUTOFF = 500.0f;
	static constexpr float LARGE_RADIUS = 32.0f;   // DESIGN: elmos; a unit this large or larger uses LARGE_CUTOFF

	static bool on = true;
	static float width = 0.0f;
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
		float value = unit->radius >= LARGE_RADIUS ? LARGE_CUTOFF : SMALL_CUTOFF;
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
		SizeCutoffs();
		dissolveOn = configHandler->GetInt("SupComMeshDissolve") != 0;
		dissolveBand = configHandler->GetFloat("SupComMeshDissolveBand");
	}

	bool HideModel(const CUnit* unit) {
		if (unit->unitDef == nullptr) return false;
		if (!dissolveOn) return width > CutoffOf(unit);
		return KT1::Core::MeshDissolve::Alpha(width, CutoffOf(unit), dissolveBand) <= 0.0f;   // 20-037: below 0.2 skipped
	}

	float DissolveAlpha(const CUnit* unit) {
		if (unit->unitDef == nullptr || !on) return 1.0f;
		const float cutoff = CutoffOf(unit);
		if (width > cutoff) return 0.0f;
		if (!dissolveOn) return 1.0f;
		return KT1::Core::MeshDissolve::Alpha(width, cutoff, dissolveBand);
	}

	void WriteDissolve(const CUnit* unit) {
		modelUniformsStorage.GetObjUniformsArray(unit).userDefined[DISSOLVE_SLOT] = 1.0f - DissolveAlpha(unit);
	}
}

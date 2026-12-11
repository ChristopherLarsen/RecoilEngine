/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "SupComModelCutoff.h"

#include <cstdlib>
#include <string>
#include <vector>

#include "Rendering/SupComZoomLevel.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Config/ConfigHandler.h"

CONFIG(int, SupComModelCutoff).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models are hidden once the view's zoom width passes the def's model cutoff (custom parameter "
	"model_cutoff_zoom, map units; default by size). 0: the stock icon test. Presentation only.");

namespace SupComModelCutoff {
	// PARITY (icons I-10): near the original's last mesh LOD cutoffs plus their dissolve band (small units about 235,
	// factories and large units about 520)
	static constexpr float SMALL_CUTOFF = 230.0f;
	static constexpr float LARGE_CUTOFF = 500.0f;
	static constexpr float LARGE_RADIUS = 32.0f;   // DESIGN: elmos; a unit this large or larger uses LARGE_CUTOFF

	static bool on = true;
	static float width = 0.0f;
	static std::vector<float> cutoffs;   // by def id; < 0: not read yet

	// by def, read once: the custom parameter, or the size of the first unit of the def seen
	static float CutoffOf(const CUnit* unit) {
		const UnitDef* def = unit->unitDef;
		const int id = def->id;
		if (id >= static_cast<int>(cutoffs.size())) cutoffs.resize(id + 1, -1.0f);
		if (cutoffs[id] >= 0.0f) return cutoffs[id];
		float value = unit->radius >= LARGE_RADIUS ? LARGE_CUTOFF : SMALL_CUTOFF;
		const auto it = def->customParams.find("model_cutoff_zoom");
		if (it != def->customParams.end()) {
			const float read = std::strtof(it->second.c_str(), nullptr);
			if (read > 0.0f) value = read;
		}
		cutoffs[id] = value;
		return value;
	}

	bool Enabled() { return on; }

	void Update() {
		on = configHandler->GetInt("SupComModelCutoff") != 0;
		width = SupComZoomLevel::ViewWidth();
	}

	bool HideModel(const CUnit* unit) {
		return unit->unitDef != nullptr && width > CutoffOf(unit);
	}
}

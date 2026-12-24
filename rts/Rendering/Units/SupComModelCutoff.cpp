/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "SupComModelCutoff.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/MeshDissolve/CutoffTable.h"
#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Game/KT1/Core/ModelLod/ModelLod.h"
#include "Game/KT1/Core/UnitMaterial/BuildLayer.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/Camera.h"
#include "Game/GameVersion.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Models/ModelsMemStorage.h"
#include "Rendering/SupComZoomLevel.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Config/ConfigHandler.h"

CONFIG(int, SupComModelCutoff).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models are hidden once the view's zoom width passes the def's model cutoff (custom parameter "
	"model_cutoff_zoom, map units; default by size). 0: the stock icon test. Presentation only.");

CONFIG(int, KT1ModelCutoffBySize).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: a unit's model cutoff comes from data/kt1/modelcutoff.json, the community-patched original's size rule (1), "
	"or from the def's model_cutoff_zoom, the value in the original's unit files (0). Presentation only.");

CONFIG(int, SupComModelCutoffDepth).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: the model cut-off, dissolve and LOD mesh use the view width at each unit's own depth, as the "
	"original (1), or the view's single zoom measure (0). Presentation only.");

CONFIG(int, SupComMeshDissolve).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models fade out over a zoom band below their model cutoff instead of popping (ren_MeshDissolve).");
CONFIG(float, SupComMeshDissolveBand).defaultValue(20.0f).minimumValue(0.0f).description(
	"Kardashev: zoom width band (map units) below a unit's model cutoff over which its model fades out (ren_MeshDissolve).");

CONFIG(int, SupComModelLod).defaultValue(1).minimumValue(0).maximumValue(1).description(
	"Kardashev: unit models switch along their LOD mesh chain (custom parameters lod_models, lod_cutoffs) with the "
	"view width at the unit (SupComModelCutoffDepth), in the draw and the shadow pass. 0: always the full mesh. Presentation only.");

namespace SupComModelCutoff {
	static bool dissolveOn = true;
	static float dissolveBand = KT1::Core::MeshDissolve::BAND;  // PARITY: ren_MeshDissolve 20, map units

	static bool on = true;
	static float width = 0.0f;
	static bool byDepth = true;
	static KT1::Core::MeshDissolve::WidthRow widthRow;   // set per frame on the main thread, read by workers
	// by def id; < 0: not read yet. Sized on the main thread in Update(); HideModel runs on the unit drawer's worker
	// threads (for_mt_chunk), so a lookup never resizes and an entry is a relaxed atomic (every writer stores the
	// same value for a def).
	static std::unique_ptr<std::atomic<float>[]> cutoffs;
	static size_t numCutoffs = 0;
	static bool bySizeRule = true;                        // KT1ModelCutoffBySize
	static KT1::Core::MeshDissolve::CutoffTable table;    // written in SizeCutoffs only, before the workers read

	struct LodChain {
		std::vector<const S3DModel*> meshes;  // 0: the def's own model
		std::vector<float> cutoffs;           // one per mesh
	};
	static bool lodOn = true;
	static std::vector<LodChain> lodChains;  // by def id; sized and filled on the main thread only (Update)
	static std::vector<LodChain> featureLodChains;  // the same for wrecks and props; empty when no feature def has a chain
	static bool lodLoaded = false;

	// the view width that decides this object's LOD mesh, dissolve and cut-off, map units
	static float WidthAt(const float3& p) { return byDepth ? KT1::Core::MeshDissolve::WidthAt(widthRow, p.x, p.y, p.z) : width; }
	static float WidthOf(const CSolidObject* object) { return WidthAt(object->drawPos); }   // PARITY: the interpolated unit position, not the model's middle

	// a def's chain from its lod_models and lod_cutoffs; no meshes: the def has none, or one that cannot be used
	static LodChain ReadLodChain(const SolidObjectDef* def) {
		LodChain chain;
		const auto mi = def->customParams.find("lod_models");
		const auto ci = def->customParams.find("lod_cutoffs");
		if (mi == def->customParams.end() || ci == def->customParams.end()) return chain;
		const std::vector<std::string> names = KT1::Core::ModelLod::SplitList(mi->second);
		std::vector<float> cuts = KT1::Core::ModelLod::ParseCutoffs(ci->second);
		if (names.empty() || cuts.size() != names.size() + 1) return chain;
		const S3DModel* base = def->LoadModel();
		if (base == nullptr) return chain;
		chain.meshes.push_back(base);
		for (const std::string& name: names) {
			const S3DModel* m = modelLoader.LoadModel(name);
			if (m == nullptr || m->numPieces != base->numPieces) return LodChain{};
			chain.meshes.push_back(m);
		}
		chain.cutoffs = std::move(cuts);
		return chain;
	}

	static void LoadLodChains() {
		if (lodLoaded || unitDefHandler == nullptr || featureDefHandler == nullptr) return;
		lodLoaded = true;
		lodChains.assign(unitDefHandler->NumUnitDefs() + 1, LodChain{});
		for (size_t id = 1; id < lodChains.size(); ++id) {
			const UnitDef* def = unitDefHandler->GetUnitDefByID(static_cast<int>(id));
			if (def != nullptr) lodChains[id] = ReadLodChain(def);
		}
		// PARITY (RND-003 R5, R11): a wreck and a prop switch meshes as a unit does
		bool any = false;
		std::vector<LodChain> chains(featureDefHandler->NumFeatureDefs() + 1);
		for (size_t id = 1; id < chains.size(); ++id) {
			const FeatureDef* def = featureDefHandler->GetFeatureDefByID(static_cast<int>(id));
			if (def == nullptr) continue;
			chains[id] = ReadLodChain(def);
			any |= !chains[id].meshes.empty();
		}
		if (any) featureLodChains = std::move(chains);
	}

	// the chain's mesh index for the object; -1: no chain that fits its model
	static int PickMesh(const std::vector<LodChain>& chains, int defId, const CSolidObject* object) {
		const size_t id = static_cast<size_t>(defId);
		if (!lodOn || id >= chains.size()) return -1;
		const LodChain& chain = chains[id];
		if (chain.meshes.empty() || chain.meshes[0] != object->model) return -1;
		return KT1::Core::ModelLod::Pick(WidthOf(object), chain.cutoffs.data(), static_cast<int>(chain.cutoffs.size()));
	}

	int LodMesh(const CUnit* unit) { return std::max(0, PickMesh(lodChains, unit->unitDef->id, unit)); }
	int LodMesh(const CFeature* feature) { return std::max(0, PickMesh(featureLodChains, feature->def->id, feature)); }

	const S3DModel* LodModel(const CUnit* unit) {
		const int i = PickMesh(lodChains, unit->unitDef->id, unit);
		return i < 0 ? unit->model : lodChains[static_cast<size_t>(unit->unitDef->id)].meshes[static_cast<size_t>(i)];
	}

	const S3DModel* LodModel(const CFeature* feature) {
		if (featureLodChains.empty()) return feature->model;
		const int i = PickMesh(featureLodChains, feature->def->id, feature);
		return i < 0 ? feature->model : featureLodChains[static_cast<size_t>(feature->def->id)].meshes[static_cast<size_t>(i)];
	}

	static void SizeCutoffs() {
		const size_t n = (unitDefHandler != nullptr) ? unitDefHandler->NumUnitDefs() + 1 : 0;
		const bool rule = configHandler->GetInt("KT1ModelCutoffBySize") != 0;
		if (n == numCutoffs && rule == bySizeRule) return;
		if (n != numCutoffs) table = KT1::Data::Load<KT1::Core::MeshDissolve::CutoffTable>("modelcutoff");
		bySizeRule = rule;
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
		const float bySize = KT1::Core::MeshDissolve::CutoffForSize(unit->radius * 2.0f / float(SQUARE_SIZE));
		const auto it = def->customParams.find("model_cutoff_zoom");
		const float own = (it != def->customParams.end()) ? std::strtof(it->second.c_str(), nullptr) : 0.0f;
		const auto code = def->customParams.find("eco_code");
		const float listed = (code != def->customParams.end()) ? table.GoneAt(code->second) : 0.0f;
		const float value = KT1::Core::MeshDissolve::PickCutoff(bySizeRule, listed, own, bySize);
		if (cached) cutoffs[id].store(value, std::memory_order_relaxed);
		return value;
	}

	bool Enabled() { return on; }

	void Update() {
		on = configHandler->GetInt("SupComModelCutoff") != 0;
		const float cutScale = KT1::ZoomGates::DetailFactor("models");   // the level-of-detail option, RND-006 R14
		width = SupComZoomLevel::ViewWidth() / cutScale;
		byDepth = configHandler->GetInt("SupComModelCutoffDepth") != 0 && camera != nullptr;
		if (byDepth) {
			const float3 p = camera->GetPos(), f = camera->GetDir();
			const float eye[3] = {p.x, p.y, p.z}, dir[3] = {f.x, f.y, f.z};
			const float tanHalfHFov = camera->GetTanHalfFov() * camera->GetAspectRatio();   // the camera's fov is vertical
			widthRow = KT1::Core::MeshDissolve::Scaled(KT1::Core::MeshDissolve::WidthRowOf(eye, dir, tanHalfHFov, float(SQUARE_SIZE)), cutScale);
		}
		SizeCutoffs();
		dissolveOn = configHandler->GetInt("SupComMeshDissolve") != 0;
		dissolveBand = configHandler->GetFloat("SupComMeshDissolveBand");
		lodOn = configHandler->GetInt("SupComModelLod") != 0;
		if (lodOn && !SpringVersion::IsHeadless()) LoadLodChains();   // nothing is drawn there: the far meshes cost 0.5 GB
	}

	// a match started in the same process (globalReload) has new defs and, unless they are kept, new models; Update reads
	// them again. Main thread, with no drawer running. Every static filled per def belongs here
	void Reset() {
		lodChains.clear();
		featureLodChains.clear();
		lodLoaded = false;
		cutoffs.reset();
		numCutoffs = 0;   // also makes SizeCutoffs read the table again
	}

	static float AlphaAt(const CUnit* unit, const float3& at) {
		if (unit->unitDef == nullptr || !on) return 1.0f;
		return KT1::Core::MeshDissolve::Alpha(WidthAt(at), CutoffOf(unit), dissolveOn ? dissolveBand : 0.0f);
	}

	bool HideModel(const CUnit* unit) {
		return DissolveAlpha(unit) <= 0.0f;   // keep the icon handoff in lockstep with the shader
	}
	bool HideModel(const CUnit* unit, const float3& at) { return AlphaAt(unit, at) <= 0.0f; }

	float DissolveAlpha(const CUnit* unit) { return AlphaAt(unit, unit->drawPos); }

	void WriteDissolve(const CUnit* unit) {
		// The rest of v[6] carries the construction front. Clear it on completion and slot reuse.
		const auto* model = unit->model;
		const auto layer = unit->beingBuilt && model
			? KT1::Core::UnitMaterial::ConstructionLayer(unit->buildProgress, model->mins.y, model->CalcDrawHeight())
			: KT1::Core::UnitMaterial::BuildLayer{};
		modelUniformsStorage.ChangeObjUniforms(unit, [&, faded = 1.0f - DissolveAlpha(unit)](ModelUniformData& uni) {
			auto& values = uni.userDefined;
			values[DISSOLVE_SLOT] = faded;
			values[DISSOLVE_SLOT + 1] = layer.remaining;
			values[DISSOLVE_SLOT + 2] = layer.base;
			values[DISSOLVE_SLOT + 3] = layer.inverseHeight;
		});
	}
}

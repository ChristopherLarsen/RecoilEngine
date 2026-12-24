/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Model removal (CAM-003 v4 R3), wrecks (RND-006 R6a) and shadows by zoom (RND-002 v4 R8) on the draw masks; the camera zoom
// and the structure plates' cut-offs for the ground decals (RND-006 v4 R3, R5).

#include "ViewObjects.h"
#include "GoneGate.h"
#include "Game/KT1/Draw/Decals/StructurePlate.h"

#include "Rendering/Env/Decals/SupComDecalCut.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

namespace KT1::ViewSet {

namespace View = Core::View;

namespace {

constexpr float NOT_LISTED = -1;
// RND-006 R5: a plate's cut-off is a share of the model's detail-level cut-offs. Our models have one level, whose cut-off is the
// model removal zoom of CAM-003 R3 (unitZoom; no per-model LOD distances exist), so the single-level factors apply.
constexpr float PLATE_COLOUR_SINGLE = FxDecals::Plate::COLOUR;

} // namespace

void ViewObjects::Init(const ViewOptions& o) {
	opt = o;
	const View::ViewSettingsConfig& c = Shared().config;
	defs = ViewDoor::UnitDefs();
	// the prop scale takes the detail option at load only: a changed option applies from the next game
	propScale = (opt.propScale >= 0 ? opt.propScale : c.props.lod_scale) * View::DetailFactor(c.detail, "plants", Shared().view.detail);
	longestCut = c.props.last_plant * propScale * c.props.elmos_per_map_unit;
}

void ViewObjects::BuildZooms() {
	View::ViewSettingsConfig c = Shared().config;
	c.model_cull.early = c.model_cull.early && opt.cullEarly;
	detail = Shared().view.detail;
	unitZoom.clear();
	wreckZoom.clear();
	for (const ViewDoor::UnitDefFacts& d : defs) {
		const View::ModelDefFacts facts = {d.name, d.xsize, d.zsize, d.commandIcon};
		const View::ModelClass cls = View::ClassOf(c.model_cull, facts);
		const float zoom = View::CullZoom(c, cls, detail);
		// model_cull_early=0 is the units' alone: the wreck widget kept its own copy of the cap
		const float wreckAt = View::CullZoom(Shared().config, cls, detail);
		if (d.defId >= static_cast<int>(unitZoom.size())) unitZoom.resize(d.defId + 1, NOT_LISTED);
		unitZoom[d.defId] = zoom;
		// an experimental's wreck is never cut
		const bool never = d.tier >= c.model_cull.experimental_tier;
		const auto put = [this, wreckAt, never](const std::string& name) {
			const int id = name.empty() ? -1 : ViewDoor::FeatureDefId(name);
			if (id >= 0) View::MergeWreckZoom(wreckZoom[id], wreckAt, never);
		};
		if (!d.model.empty()) put("pmu_" + d.model);
		put(d.wreck);
	}
	// the engine's plate (colour with its normal map) takes the colour plate's cut-off; elmos, as the removal zoom. The option is
	// taken out here: DecalMeasure applies it to the zoom the plate is compared with
	const float plateScale = PLATE_COLOUR_SINGLE / View::DetailFactor(c.detail, "effects", detail);
	SupComDecalCut::plateCut.assign(unitZoom.size(), 0.0f);
	for (size_t i = 0; i < unitZoom.size(); ++i)
		if (unitZoom[i] != NOT_LISTED && unitZoom[i] > 0.0f) SupComDecalCut::plateCut[i] = plateScale * unitZoom[i];
}

namespace {

// the shadow and decal cut's camera distance: the zoom distance, else the camera's own height (gfx_shadow_zoom)
float ShadowCameraDist(const ViewNow& now) { return now.zoomDist >= 0.0f ? now.zoomDist : now.pos.y; }

} // namespace

namespace {
const ViewObjects* running = nullptr;
} // namespace

const ViewObjects* ViewObjects::Current() { return running; }

View::FeatureGate GateOf(int feature) { return running != nullptr ? running->GateOf(feature) : View::FeatureGate{}; }
bool GateHides(const View::FeatureGate& gate, float cameraDist) { return running != nullptr && running->GateHides(gate, cameraDist); }
bool ShadowsFar() { return running != nullptr && Shared().shadow.far; }

int ViewObjects::LodLevel(bool feature, int id) const {
	if (feature) {
		const Core::DenseIndex::Slot w = wrecks.index.SlotOf(id);
		if (w != Core::DenseIndex::NONE || props.index.Has(id)) return View::FeatureHidden(wrecks, props, id) ? 1 : 0;
		return features.count(id) != 0 ? 0 : -1;
	}
	const Core::DenseIndex::Slot m = models.index.SlotOf(id);
	if (m != Core::DenseIndex::NONE) return models.hidden[m] != 0 ? 1 : 0;
	return units.count(id) != 0 ? 0 : -1;
}

bool ViewObjects::PropFade(int id, float& alpha, const char*& by) const {
	const Core::DenseIndex::Slot p = props.index.SlotOf(id);
	if (p == Core::DenseIndex::NONE) return false;
	const uint8_t h = props.hiddenBy[p];
	const bool hidden = View::FeatureHidden(wrecks, props, id);
	alpha = hidden ? 0.0f : 1.0f;     // DESIGN: a pop, no fade (RND-003 R5)
	by = (h & View::HIDDEN_BY_DISTANCE) != 0 ? "kind" : hidden ? "zoom" : "none";
	return true;
}

void ViewObjects::Begin(const ViewNow& now) {
	running = this;
	ViewShared& s = Shared();
	units.clear();
	features.clear();
	models.Init(ViewDoor::MaxUnits());
	wrecks.Init(ViewDoor::MaxFeatures());
	props.Init(ViewDoor::MaxFeatures());
	propsPassed = false;
	SupComDecalCut::plateLandOnly = !opt.frontend;     // PARITY:G0-DRAWZOOM-v4 structure_plate.land_layer_only
	BuildZooms();
	s.shadow = View::ShadowState{};
	const View::ShadowCutConfig& sc = s.config.shadow_cut;
	s.shadow.far = !opt.frontend &&
		View::ShadowNext(false, ShadowCameraDist(now) / sc.elmos_per_map_unit, ShadowCut(), sc.hysteresis);
	ViewDoor::Listen();
}

void ViewObjects::WriteCull(View::CullState& state, bool feature) {
	const View::ViewSettingsConfig& c = Shared().config;
	for (const View::MaskWrite& w : writes) {
		const Core::DenseIndex::Slot slot = state.index.SlotOf(w.id);
		if (slot == Core::DenseIndex::NONE) continue;
		uint8_t m = 0;
		if (!ViewDoor::Mask(feature, w.id, m)) continue;
		if (feature) {
			ViewDoor::SetMask(true, w.id, View::FeatureMask(wrecks, props, w.id, m, c, Shared().shadow.far, opt.frontend));
		} else if (w.hide) {
			state.savedMask[slot] = m;
			ViewDoor::SetMask(feature, w.id, 0);
		} else {
			const uint8_t saved = state.savedMask[slot];
			ViewDoor::SetMask(feature, w.id, View::ShadowMask(c.shadow_cut, saved, Shared().shadow.far));
		}
	}
	writes.clear();
}

void ViewObjects::UnitArrived(int id) {
	const int def = ViewDoor::UnitDefOf(id);
	if (def < 0) return;
	units.insert(id);
	if (opt.cullModels && def < static_cast<int>(unitZoom.size()) && unitZoom[def] != NOT_LISTED) {
		View::AddCullable(models, id, unitZoom[def], writes);
		WriteCull(models, false);
	}
	// always set to the current state: a unit seen again near must get its shadow back
	if (!opt.frontend) ShadowOne(false, id);
}

void ViewObjects::FeatureArrived(int id, bool atStart) {
	ViewDoor::FeatureFacts f;
	if (!ViewDoor::Feature(id, f)) return;
	features.insert(id);
	if (atStart) startFeatures.insert(id);
	if (opt.cullProps && f.seen) AddProp(id, f, startFeatures.count(id) != 0);
	if (!opt.frontend) ShadowOne(true, id);
	if (!opt.wreckCull) return;
	const auto it = wreckZoom.find(f.defId);
	if (it == wreckZoom.end() || it->second.never) return;
	View::AddCullable(wrecks, id, it->second.zoom, writes);
	WriteCull(wrecks, true);
}

void ViewObjects::FeatureGone(int id) {
	features.erase(id);
	startFeatures.erase(id);
	View::RemoveCullable(wrecks, id);
	View::RemoveProp(props, id);
}

void ViewObjects::Apply(const ViewDoor::Change& c) {
	if (c.kind == ViewDoor::Change::Arrived) {
		if (c.feature) FeatureArrived(c.id, c.atStart);
		else UnitArrived(c.id);
		return;
	}
	if (c.feature) {
		FeatureGone(c.id);
		return;
	}
	units.erase(c.id);
	View::RemoveCullable(models, c.id);
}

float ViewObjects::ShadowCut() const {
	const View::ShadowCutConfig& c = Shared().config.shadow_cut;
	const int set = configHandler->IsSet(c.setting) ? configHandler->GetInt(c.setting) : c.setting_default;
	Shared().shadow.setting = View::ShadowClamp(c, static_cast<float>(set));
	return View::ShadowCutZoom(c, Shared().shadow.setting, opt.shadowCap);
}

void ViewObjects::ShadowOne(bool feature, int id) {
	uint8_t m = 0;
	if (ViewDoor::Mask(feature, id, m))
		ViewDoor::SetMask(feature, id, View::ShadowMask(Shared().config.shadow_cut, m, Shared().shadow.far));
}

// a crossing is spread over frames; a newer one replaces an unfinished sweep
void ViewObjects::StartShadowSweeps() {
	View::ShadowState& s = Shared().shadow;
	const std::vector<int32_t> unitIds(units.begin(), units.end()), featureIds(features.begin(), features.end());
	View::StartSweep(s.units, unitIds, s.far);
	View::StartSweep(s.features, featureIds, s.far);
}

void ViewObjects::StepShadowSweeps() {
	View::ShadowState& s = Shared().shadow;
	const int batch = Shared().config.shadow_cut.batch;
	swept.clear();
	View::StepSweep(s.units, batch, swept);
	for (const int32_t id : swept) ShadowOne(false, id);
	swept.clear();
	View::StepSweep(s.features, batch, swept);
	for (const int32_t id : swept) ShadowOne(true, id);
}

void ViewObjects::UpdateShadows(const ViewNow& now) {
	if (opt.frontend) return;
	View::ShadowState& s = Shared().shadow;
	const View::ShadowCutConfig& c = Shared().config.shadow_cut;
	StepShadowSweeps();
	const float zoom = ShadowCameraDist(now) / c.elmos_per_map_unit;
	// RND-006 R3 (owner 2026-12-06): every decal fades by its own cut-off against this zoom; the single gate only on request
	SupComDecalCut::zoom = (opt.frontend || now.zoomDist < 0.0f) ? -1.0f : View::DecalMeasure(Shared().config.detail, now.zoomDist, Shared().view.detail);
	if (opt.shadowCap && opt.decalGate) {
		const bool far = View::ShadowNext(s.decalsFar, zoom, c.decal_cap_elmos / c.elmos_per_map_unit, c.hysteresis);
		if (far != s.decalsFar) {
			s.decalsFar = far;
			SupComDecalCut::hidden = far;
		}
	}
	const float cut = ShadowCut();
	const bool far = View::ShadowNext(s.far, zoom, cut, c.hysteresis);
	if (far == s.far) return;
	s.far = far;
	StartShadowSweeps();
	if (opt.shadowLog) LOG("[SHADOWZOOM] %s at zoom %.0f (setting %d, cut %.1f)", far ? "off" : "on", zoom, s.setting, cut);
}

void ViewObjects::UpdateCulls(const ViewNow& now) {
	if (Shared().view.detail != detail) {        // the detail option changed: new removal zooms, the sets rebuilt
		View::RestoreCull(models, writes);
		WriteCull(models, false);
		View::RestoreCull(wrecks, writes);
		WriteCull(wrecks, true);
		models.Clear();
		wrecks.Clear();
		BuildZooms();
		const std::set<int32_t> unitsNow = units, featuresNow = features;
		for (const int32_t id : unitsNow) UnitArrived(id);
		for (const int32_t id : featuresNow) FeatureArrived(id, false);
	}
	// a camera mode with no zoom distance: nothing is judged by it, everything is shown
	const bool zoomed = now.zoomDist >= 0.0f;
	if (zoomed) View::StepCull(models, now.zoomDist, writes);
	else View::RestoreCull(models, writes);
	WriteCull(models, false);
	if (zoomed) View::StepCull(wrecks, now.zoomDist, writes);
	else View::RestoreCull(wrecks, writes);
	WriteCull(wrecks, true);
}

void ViewObjects::Update(const ViewNow& now) {
	ViewDoor::Take(changes);
	for (const ViewDoor::Change& c : changes) Apply(c);
	UpdateCulls(now);
	if (opt.cullProps) UpdateProps(now);
	UpdateShadows(now);
}

void ViewObjects::Release() {
	if (running == this) running = nullptr;
	ViewDoor::Stop();
	View::ShadowState& s = Shared().shadow;
	s.far = false;                               // the masks given back below take their shadows with them
	View::RestoreCull(models, writes);
	WriteCull(models, false);
	View::RestoreCull(wrecks, writes);
	WriteCull(wrecks, true);
	View::RestoreProps(props, writes);
	WriteProps();
	for (const int32_t id : units) ShadowOne(false, id);
	for (const int32_t id : features) ShadowOne(true, id);
	s.units = {};
	s.features = {};
	if (s.decalsFar) SupComDecalCut::hidden = false;
	SupComDecalCut::zoom = -1.0f;
	SupComDecalCut::plateLandOnly = false;
	SupComDecalCut::plateCut.clear();
	s.decalsFar = false;
}

} // namespace KT1::ViewSet

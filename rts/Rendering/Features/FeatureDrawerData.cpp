#include "FeatureDrawerData.h"
#include "Game/KT1/Host/AsyncView.h" // KT1 hook: AsyncView
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"  // KT1 hook: live playable area
#include "Game/KT1/Host/ShadowCull.h" // KT1 hook: shadows out of sight
#include "Game/KT1/Draw/ViewSettings/GoneGate.h" // KT1 hook: gone features
#include "Game/KT1/Draw/WorldLooks/GoneFeaturePictures.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/GameVersion.h"
#include "Sim/Misc/TeamHandler.h"
#include "SupComFeatureDrawSkip.h"

#include "System/Config/ConfigHandler.h"
#include "System/StringHash.h"
#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/GlobalUnsynced.h"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Rendering/LuaObjectDrawer.h"
#include "Rendering/ShadowHandler.h"
#include "Rendering/Common/ModelDrawerHelpers.h"

#include "System/Misc/TracyDefs.h"

CONFIG(float, FeatureDrawDistance)
.defaultValue(6000.0f)
.minimumValue(0.0f)
.description("Maximum distance at which features will be drawn.");

CONFIG(float, FeatureFadeDistance)
.defaultValue(4500.0f)
.minimumValue(0.0f)
.description("Distance at which features will begin to fade from view.");


void CFeatureDrawerData::RenderFeaturePreCreated(const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	if (feature->def->drawType != DRAWTYPE_MODEL)
		return;

	UpdateObject(feature, true);
}

//TODO remove
void CFeatureDrawerData::RenderFeatureCreated(const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	assert(
		feature->def->drawType != DRAWTYPE_MODEL ||
		std::find(unsortedObjects.begin(), unsortedObjects.end(), feature) != unsortedObjects.end()
	);
}

void CFeatureDrawerData::RenderFeatureDestroyed(const CFeature* feature)
{
	RECOIL_DETAILED_TRACY_ZONE;
	KeepGone(feature); // KT1 hook: gone features
	DelObject(feature, feature->def->drawType == DRAWTYPE_MODEL);
	LuaObjectDrawer::SetObjectLOD(const_cast<CFeature*>(feature), LUAOBJ_FEATURE, 0);
}

CFeatureDrawerData::CFeatureDrawerData(bool& mtModelDrawer_)
	: CFeatureDrawerDataBase("[CFeatureDrawerData]", 313373, mtModelDrawer_)
	, gone(std::make_unique<KT1::GoneFeatureLists>()) // KT1 hook: gone features
{
	RECOIL_DETAILED_TRACY_ZONE;
	eventHandler.AddClient(this); //cannot be done in CModelRenderDataConcept, because object is not fully constructed
	configHandler->NotifyOnChange(this, { "FeatureDrawDistance", "FeatureFadeDistance" });

	featureDrawDistance = configHandler->GetFloat("FeatureDrawDistance");
	featureFadeDistance = std::min(configHandler->GetFloat("FeatureFadeDistance"), featureDrawDistance);
}

CFeatureDrawerData::~CFeatureDrawerData()
{
	RECOIL_DETAILED_TRACY_ZONE;
	configHandler->RemoveObserver(this);
}

void CFeatureDrawerData::ConfigNotify(const std::string& key, const std::string& value)
{
	RECOIL_DETAILED_TRACY_ZONE;
	switch (hashStringLower(key.c_str())) {
	case hashStringLower("FeatureDrawDistance"): {
		featureDrawDistance = std::strtof(value.c_str(), nullptr);
	} break;
	case hashStringLower("FeatureFadeDistance"): {
		featureFadeDistance = std::strtof(value.c_str(), nullptr);
	} break;
	default: {} break;
	}

	featureDrawDistance = std::max(0.0f, featureDrawDistance);
	featureFadeDistance = std::max(0.0f, featureFadeDistance);
	featureFadeDistance = std::min(featureFadeDistance, featureDrawDistance);

	LOG_L(L_INFO, "[FeatureDrawer::%s] {draw,fade}distance set to {%f,%f}", __func__, featureDrawDistance, featureFadeDistance);
}

void CFeatureDrawerData::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;
	KT1::ShadowCull::Begin(); // KT1 hook: shadows out of sight
	UpdateGone(); // KT1 hook: gone features
	if (mtModelDrawer) {
		for_mt_chunk(0, unsortedObjects.size(), [this](const int k) {
			CFeature* f = unsortedObjects[k];
			if (SupComFeatureDrawSkip(f, featureDrawDistance)) { if (f->engineDrawMask == 0) f->drawFlag = 0; return; }
			UpdateDrawPos(f);
			UpdateCommon(f);
		}, CModelDrawerDataConcept::MT_CHUNK_OR_MIN_CHUNK_SIZE_UPDT);
	}
	else {
		for (CFeature* f : unsortedObjects) {
			if (SupComFeatureDrawSkip(f, featureDrawDistance)) { if (f->engineDrawMask == 0) f->drawFlag = 0; continue; }
			UpdateDrawPos(f);
			UpdateCommon(f);
		}
	}
}

bool CFeatureDrawerData::IsAlpha(const CFeature* co) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	return (co->drawAlpha < 1.0f);
}

void CFeatureDrawerData::UpdateObjectDrawFlags(CSolidObject* o) const
{
	RECOIL_DETAILED_TRACY_ZONE;

	CFeature* f = static_cast<CFeature*>(o);
	f->ResetDrawFlag();
	if (!KT1::Core::TerrainTypes::PathBounds().Contains(f->pos.x, f->pos.z)) return;

	for (uint32_t camType = CCamera::CAMTYPE_PLAYER; camType < CCamera::CAMTYPE_ENVMAP; ++camType) {
		if (camType == CCamera::CAMTYPE_UWREFL && !IWater::GetWater()->CanDrawReflectionPass())
			continue;

		if (camType == CCamera::CAMTYPE_SHADOW && ((shadowHandler.shadowGenBits & CShadowHandler::SHADOWGEN_BIT_MODEL) == 0))
			continue;

		const CCamera* cam = CCameraHandler::GetCamera(camType);

		if (f->noDraw)
			continue;

		if (f->IsInVoid())
			continue;

		if (!f->IsInLosForAllyTeam(gu->myAllyTeam) && !gu->spectatingFullView)
			continue;

		if (!cam->InView(f->drawMidPos, f->GetDrawRadius()) && !(camType == CCamera::CAMTYPE_PLAYER && KT1::AsyncView::ComesIntoView(f->drawMidPos, f->GetDrawRadius()))) // KT1 hook: AsyncView
			continue;

		switch (camType)
			{
			case CCamera::CAMTYPE_PLAYER: {
				const float camDist = (f->drawPos - cam->GetPos()).Length();

				// special case for non-fading features
				if (!f->alphaFade) {
					f->SetDrawFlag(DrawFlags::SO_OPAQUE_FLAG);
					f->drawAlpha = 1.0f;
					continue;
				}

				// too far, don't draw at all
				if (camDist > featureDrawDistance) {
					f->drawAlpha = 0.0f;
					continue;
				}

				// close enough to draw solid
				if (camDist < featureFadeDistance) {
					f->drawAlpha = 1.0f;
					f->SetDrawFlag(DrawFlags::SO_OPAQUE_FLAG);
					if (f->IsInWater())
						f->AddDrawFlag(DrawFlags::SO_REFRAC_FLAG);

					continue;
				}

				// fading is disabled, just don't draw
				if (featureDrawDistance == featureFadeDistance) {
					f->drawAlpha = 0.0f;
					continue;
				}

				f->drawAlpha = std::max(0.0f, 1.0f - (camDist - featureFadeDistance) / (featureDrawDistance - featureFadeDistance));
				f->SetDrawFlag(DrawFlags::SO_ALPHAF_FLAG);
				if (f->IsInWater())
					f->AddDrawFlag(DrawFlags::SO_REFRAC_FLAG);
			} break;

			case CCamera::CAMTYPE_UWREFL: {
				if (f->drawAlpha <= 0.0f)
					continue;

				if (!f->HasDrawFlag(DrawFlags::SO_OPAQUE_FLAG) && !f->HasDrawFlag(DrawFlags::SO_ALPHAF_FLAG))
					continue;

				if (CModelDrawerHelper::ObjectVisibleReflection(f->drawMidPos, cam->GetPos(), f->GetDrawRadius()))
					f->AddDrawFlag(DrawFlags::SO_REFLEC_FLAG);
			} break;

			case CCamera::CAMTYPE_SHADOW: {
				if (f->drawAlpha <= 0.0f)
					continue;

				if (KT1::ShadowCull::Skip(f->drawMidPos, f->GetDrawRadius())) // KT1 hook: shadows out of sight
					continue;

				if unlikely(IsAlpha(f))
					f->AddDrawFlag(DrawFlags::SO_SHTRAN_FLAG);
				else
					f->AddDrawFlag(DrawFlags::SO_SHOPAQ_FLAG);
			} break;

			default: { assert(false); } break;
		}
	}

	if (f->alwaysUpdateMat || (f->drawFlag > DrawFlags::SO_NODRAW_FLAG && f->drawFlag < DrawFlags::SO_DRICON_FLAG)) {
		f->UpdateTransform(f->drawPos, false);
	}
}

void CFeatureDrawerData::UpdateDrawPos(CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	f->drawPos    = f->GetDrawPos(globalRendering->timeOffset);
	f->drawMidPos = f->GetMdlDrawMidPos();
}

// KT1 hook: gone features (Game/KT1/Core/DrawHost/GoneFeatures.h)
static bool GoneSpotSeen(const float3& pos)
{
	return gu->spectatingFullView || !teamHandler.IsValidAllyTeam(gu->myAllyTeam) ||
		KT1::IntelCoverageApi::OrdinarySeen(gu->myAllyTeam, pos.x, pos.y, pos.z);
}

void CFeatureDrawerData::KeepGone(const CFeature* f)
{
	RECOIL_DETAILED_TRACY_ZONE;
	// headless: Update does not run, so nothing would ever leave the list
	if (f->def->drawType != DRAWTYPE_MODEL || f->model == nullptr || SpringVersion::IsHeadless())
		return;

	const auto transforms = scTransMemAllocMap.find(f);
	const auto uploaded = lastSyncedFrameUpload.find(f);
	if (transforms == scTransMemAllocMap.end() || uploaded == lastSyncedFrameUpload.end() || !transforms->second.Valid())
		return;

	KT1::Core::DrawHost::FeatureGoing going;
	going.shown = !f->noDraw && !f->IsInVoid() && f->IsInLosForAllyTeam(gu->myAllyTeam);
	going.seen = GoneSpotSeen(f->pos);
	going.madeOnSeaBed = f->madeOnSeaBed;
	going.step = gs->frameNum;
	if (!KT1::Core::DrawHost::Lingers(going))
		return;

	// out of view its transforms were not kept up to date: write them once more, at rest (nothing to interpolate)
	uploaded->second = std::numeric_limits<int32_t>::lowest();
	UpdateObjectTrasform(f);
	ScopedTransformMemAlloc& alloc = transforms->second;
	for (int i = 0; i <= f->model->numPieces; ++i) {
		const Transform now = alloc[2 * i + 1];
		alloc.UpdateIfChanged(2 * i, now);
	}

	KT1::GoneFeaturePicture p;
	p.model = f->model;
	p.texture = f->model->textureType;
	p.transforms = std::move(alloc);
	p.uniforms = modelUniformsStorage.AddSlot(std::as_const(modelUniformsStorage).GetObjUniformsArray(f));
	p.palette = f->paletteIndex;
	p.fades = f->alphaFade;
	p.inWater = f->IsInWater();
	p.radius = f->GetDrawRadius();
	p.pos = f->pos;
	// GetMdlDrawMidPos goes by drawPos, which is not kept up for a feature far from the camera or masked (SupComFeatureDrawSkip)
	p.midPos = f->GetMdlDrawMidPos() + (f->pos - f->drawPos);
	p.gate = KT1::ViewSet::GateOf(f->id);
	gone->of[MDL_TYPE(f)].Keep(std::move(p));
}

bool CFeatureDrawerData::NothingOf(int modelType) const
{
	return gone->of[modelType].Empty() && CFeatureDrawerDataBase::NothingOf(modelType);
}

void CFeatureDrawerData::UpdateGone()
{
	RECOIL_DETAILED_TRACY_ZONE;
	const int viewer = gu->spectatingFullView ? -1 : gu->myAllyTeam;
	const bool look = (gone->step != gs->frameNum || gone->viewer != viewer);
	gone->step = gs->frameNum;
	gone->viewer = viewer;

	for (auto& pictures : gone->of) {
		if (look) pictures.Sweep(
			[](const KT1::GoneFeaturePicture& p) { return GoneSpotSeen(p.pos); },
			[](const KT1::GoneFeaturePicture& p) { modelUniformsStorage.DelSlot(p.uniforms); });
		for (KT1::GoneFeaturePicture& p : pictures.All()) UpdateGoneDrawFlag(p);
	}
}

// as UpdateObjectDrawFlags, for a feature the viewer may see
void CFeatureDrawerData::UpdateGoneDrawFlag(KT1::GoneFeaturePicture& p) const
{
	p.drawFlag = DrawFlags::SO_NODRAW_FLAG;
	if (!KT1::Core::TerrainTypes::PathBounds().Contains(p.pos.x, p.pos.z))
		return;

	const CCamera* cam = CCameraHandler::GetCamera(CCamera::CAMTYPE_PLAYER);
	const float camDist = (p.pos - cam->GetPos()).Length();
	const bool faded = p.fades && camDist >= featureFadeDistance;
	if (p.fades && (camDist > featureDrawDistance || (faded && featureDrawDistance == featureFadeDistance)))
		return;
	if (KT1::ViewSet::GateHides(p.gate, camDist))
		return;

	if (cam->InView(p.midPos, p.radius)) {
		p.drawFlag = faded ? DrawFlags::SO_ALPHAF_FLAG : DrawFlags::SO_OPAQUE_FLAG;

		if (p.inWater)
			p.drawFlag |= DrawFlags::SO_REFRAC_FLAG;

		const CCamera* refl = CCameraHandler::GetCamera(CCamera::CAMTYPE_UWREFL);
		if (IWater::GetWater()->CanDrawReflectionPass() && refl->InView(p.midPos, p.radius) &&
			CModelDrawerHelper::ObjectVisibleReflection(p.midPos, refl->GetPos(), p.radius))
			p.drawFlag |= DrawFlags::SO_REFLEC_FLAG;
	}

	if (faded || KT1::ViewSet::ShadowsFar() || (shadowHandler.shadowGenBits & CShadowHandler::SHADOWGEN_BIT_MODEL) == 0)
		return;
	if (CCameraHandler::GetCamera(CCamera::CAMTYPE_SHADOW)->InView(p.midPos, p.radius) && !KT1::ShadowCull::Skip(p.midPos, p.radius))
		p.drawFlag |= DrawFlags::SO_SHOPAQ_FLAG;
}

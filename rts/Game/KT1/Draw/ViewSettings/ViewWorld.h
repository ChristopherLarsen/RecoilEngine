/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ViewSettings: the parts that set engine settings: the rows of the view table (the pass gates), the effect cull
// scale, the unused deferred pass, the feature draw distance, water reflections and renderer, and the ground look.

#ifndef KT1_DRAW_VIEW_WORLD_H
#define KT1_DRAW_VIEW_WORLD_H

#include <vector>

#include "ViewNow.h"
#include "ViewShared.h"

#include "Game/KT1/Core/ViewSettings/WaveGen.h"
#include "Game/KT1/Draw/FxCommon/FxRender.h"

#include "System/Misc/SpringTime.h"

namespace KT1::ViewSet {

class ViewWorld {
public:
	void Init(const ViewOptions& o);
	// once per switch-on: every row with a target, the feature distance (longest in elmos), the water texture check
	void Begin(float longestPropCut, int propCount);
	void Update(const ViewNow& now);
	void Release();
	// the game ends: only what outlives it goes back (the water's reflection values and the saved water setting)
	void EndGame();

public:
	void DrawWaves(const FrameFacts& facts);     // the WorldPreUnit phase: the wave quads gathered in UpdateWater
private:
	void WriteRow(int row);
	void ApplyFeatureDistance(float longest, int propCount);
	void CheckWaterTextures();
	void UpdateEffects();
	void UpdateDeferred();
	void UpdateReflection(const ViewNow& now);
	void SetReflection(float s);
	void UpdateWater(const ViewNow& now);
	void ResetWaves();
	void RestoreWater();                     // the player's mode back after the far cut
	void UpdateLook(const ViewNow& now);
	void WriteLook(float far, float near);

	ViewOptions opt;
	float cegScale = -1.0f;
	bool deferredOff = false;
	bool haveWaterBase = false;
	bool reflected = false;                  // the reflection strength was changed in this game, at reflectedAt
	spring_time reflectedAt;
	float fresnelMin = 0, fresnelMax = 0;
	bool lookOn = true;
	bool haveLookBase = false;
	Core::View::GroundLook lookBase;
	std::vector<int> rows;
	Core::View::WaveGenState waves;              // 05-044: the map's wave generators, from the first frame
	std::vector<Core::View::LiveWave> liveWaves;
	FxDraw::InstanceList<FxDraw::GroundQuad> waveQuads;
	FxDraw::GroundQuadRenderer waveRenderer;
	bool wavesInit = false;
	bool wavesDrawable = false;
	bool haveWaveBase = false;
	spring_time waveBase;
	float wavesNow = 0.0f;
	int waveFrame = 0;
};

} // namespace KT1::ViewSet

#endif

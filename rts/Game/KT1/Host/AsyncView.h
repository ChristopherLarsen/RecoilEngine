/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

class CCamera;
struct SDrawElementsIndirectCommand;
struct SInstanceData;
class float3;

namespace KT1::Core::IconLexicon { struct IconState; struct IconConfig; struct IconInstance; }
namespace KT1::AsyncView {
	const Core::IconLexicon::IconInstance* BeginIcons(const Core::IconLexicon::IconState&, const Core::IconLexicon::IconConfig&);
	void EndIcons();
	void InvalidateIcons();
	float ModelPhase(int tick, float normal);
	void SceneStart();
	void Terrain(int count);
	void AfterGround();
	void Opaque(bool active);
	void Models(const SDrawElementsIndirectCommand*,unsigned,const SInstanceData*,unsigned);
	void Target(const float3& pos, float remainingMs, float exponent, bool translation);
	void World(const CCamera& view, int tick);
	void Overlay(int x, int y);
	void SoftwareCursor();
	void Complete();
	bool HasGeometry();
	int StepsWanted();    // the setting KT1StepsPerPicture, live
	void BeginStep();
	void EndStep();       // waits for nothing
	void SceneOpen();     // first thing in a drawn frame: the last scene is no longer read
	void WindowOpen();    // before anything is drawn to the window: the display thread's swap is over
	void Presented();
	void Shutdown();
}

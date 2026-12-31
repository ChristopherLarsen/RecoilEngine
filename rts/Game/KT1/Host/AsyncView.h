/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

class CCamera;
struct SDrawElementsIndirectCommand;
struct SInstanceData;
class float3;
struct AABB;

namespace KT1::Core::IconLexicon { struct IconState; struct IconConfig; struct IconInstance; }
namespace KT1::Core::DrawHost { struct CameraCourse; }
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
	// The camera's own movement in the display thread's pictures (setting KT1LocalMotionCamera)
	float TakeShown();    // how far along the last full picture's course they got, in ms; 0 the second time
	bool WantsCourse();
	void Course(const Core::DrawHost::CameraCourse& course, const CCamera& view);   // of the view about to be drawn
	bool ComesIntoView(const float3& middle, float radius);   // by the end of that course
	bool ComesIntoView(const AABB& box);
	const CCamera* Ahead();   // the view at the end of that course; none while the camera stays
	void Effects();       // the world and the effects over it are painted, the interface is not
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

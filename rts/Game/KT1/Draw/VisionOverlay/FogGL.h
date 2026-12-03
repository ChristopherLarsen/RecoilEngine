/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 VisionFog: the GL half: the world mask, the minimap's mask and tint, the off-map black, the ghosts.

#ifndef KT1_FOG_GL_H
#define KT1_FOG_GL_H

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "FogSources.h"

#include "Game/KT1/Draw/Common/DrawTarget.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"

namespace KT1::VisionFog {

struct Tint {
	float r = 1.0f, g = 1.0f, b = 1.0f;
};

class Renderer {
public:
	bool Init(float mapX, float mapZ);               // false: no fog can be drawn (logged)
	bool Ready() const { return mask != nullptr; }
	GLuint Mask() const { return world.Texture(); }
	void Upload(const std::vector<Lit>& lit);
	void PaintMask(int count);                       // signed elmos to the nearest circle's edge, + inside
	void PaintMinimap(const std::vector<Source>& circles, float softElmos);
	void DrawMinimap(float w, float h, const Tint& outside);
	void BlackOffMap();                              // full view: what lies off the map, below the horizon
	void DrawGhosts(const DrawView& view, const std::vector<const Ghost*>& list, const std::vector<bool>& lit, float fog);
	void Kill();

private:
	bool GhostProgram();
	void CopyDepth(int w, int h);
	const std::string& NormalMap(const DrawView& view, int defId);   // "": it has none

	float mapW = 1.0f, mapH = 1.0f;
	std::unique_ptr<FxDraw::FxGl> mask;
	DrawTarget world, mini, flat;
	Shader::IProgramObject* circle = nullptr;
	Shader::IProgramObject* tint = nullptr;
	Shader::IProgramObject* voidBlack = nullptr;
	Shader::IProgramObject* ghost = nullptr;
	bool ghostTried = false, ghostShadows = false, voidTried = false;
	GLuint depth = 0;
	int depthW = 0, depthH = 0;
	std::unordered_map<int, std::string> normals;
};

} // namespace KT1::VisionFog

#endif

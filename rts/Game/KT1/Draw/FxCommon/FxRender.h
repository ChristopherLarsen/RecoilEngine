/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the GL halves of the family's pools (FxParticles.h, FxShapes.h). One renderer per pool: Init once
// with a GL context, Draw in the system's draw phase, Kill when the game ends. Each uploads only what changed, sets the
// blending and depth state its look needs and puts the state back. `now` is FxTime::now.

#ifndef KT1_FX_RENDER_H
#define KT1_FX_RENDER_H

#include <array>
#include <memory>
#include <string>

#include "Game/KT1/Draw/FxCommon/FxShapes.h"

namespace KT1 {

class FrameFacts;

namespace FxDraw {

struct FxGl;                    // programs, buffers and the texture of one renderer (FxRender.cpp)

class ParticleRenderer {
public:
	ParticleRenderer();
	~ParticleRenderer();
	bool Init(const char* name, const ParticlePoolConfig& config, bool requireTexture = false);
	void Draw(ParticlePool& pool, const FrameFacts& facts, float now);
	void Kill();
private:
	std::unique_ptr<FxGl> gl;
};

class RibbonRenderer {
public:
	RibbonRenderer();
	~RibbonRenderer();
	bool Init(const char* name, const RibbonPoolConfig& config, bool requireTexture = false);
	// simNow: the current step's time; a segment laid in it is the newest
	void Draw(RibbonPool& pool, const FrameFacts& facts, float now, float simNow);
	void Kill();
private:
	std::unique_ptr<FxGl> gl;
};

class BodyRenderer {
public:
	BodyRenderer();
	~BodyRenderer();
	bool Init(const char* name, BodyLook look, const std::string& texture, int32_t max, bool requireTexture = false);
	// since: seconds since the bodies were written; each is carried along its velocity by it
	void Draw(const InstanceList<BodyInstance>& list, const FrameFacts& facts, float now, float pulseHz, float since);
	void Kill();
private:
	std::unique_ptr<FxGl> gl;
};

class BeamRenderer {
public:
	BeamRenderer();
	~BeamRenderer();
	static constexpr int TEXTURES = 8;   // the shader's tex0 .. tex7 (FxBeamShaders.h)
	bool Init(const char* name, int32_t max);
	// the textured forms' textures, after Init; false: one cannot be loaded, and the textured forms must not be drawn
	bool SetTextures(const std::array<std::string, TEXTURES>& paths);
	void Draw(const InstanceList<BeamInstance>& list, const FrameFacts& facts, float now);
	void Kill();
private:
	std::unique_ptr<FxGl> gl;
	std::array<std::string, TEXTURES> textures;
};

class GroundQuadRenderer {
public:
	GroundQuadRenderer();
	~GroundQuadRenderer();
	bool Init(const char* name, GroundLook look, int32_t max, float lift);
	void Draw(const InstanceList<GroundQuad>& list, const FrameFacts& facts, float now);
	void Kill();
private:
	std::unique_ptr<FxGl> gl;
};

} // namespace FxDraw
} // namespace KT1

#endif

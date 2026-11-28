/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: the GL half: the shader, the terrain mesh (a display list, as the widget's), the scorch and glow
// textures and the calls that paint and draw them. The calls, their values and their order are those the widget made
// through gl.*, so the pictures are the same.
//
// `alone`: no widget hosts the draw, so the script's world state is not set up: the camera matrices are loaded and the
// states the widget took as given are set for the call. Hosted, everything the widget inherited is inherited.
// Every call leaves the GL state as it found it, but for the current colour, normal and texture coordinate after Draw.

#ifndef KT1_SHADE_RENDERER_H
#define KT1_SHADE_RENDERER_H

#include <vector>

#include "Game/KT1/Draw/GroundShade/ShadeLayers.h"
#include "Rendering/GL/myGL.h"

namespace Shader { struct IProgramObject; }

namespace KT1 {

class DrawView;

namespace GroundShade {

class Renderer {
public:
	bool BuildShader(const ShadeConfig& config);                    // false: logged
	bool HasShader() const { return shader != nullptr; }
	void BuildMesh(const ShadeConfig& config, const DrawView& view);
	bool Ready() const { return shader != nullptr && mesh != 0; }
	bool BuildTextures(const ShadeConfig& config);                  // both, cleared; false: neither
	bool HasTextures() const { return scorch.texture != 0 && glow.texture != 0; }

	// the queued blobs added to the scorch texture, after it is multiplied by the decay when `decay`
	void PaintScorch(const ShadeConfig& config, const std::vector<Blob>& blobs, bool decay, bool alone,
		std::vector<DiscVertex>& scratch);
	void PaintGlow(const ShadeConfig& config, const std::vector<GlowDisc>& glows, bool alone, std::vector<DiscVertex>& scratch);
	void Draw(const ShadeUniforms& uniforms, bool alone);

	void Kill();

private:
	struct Target {
		GLuint texture = 0, fbo = 0;
		int size = 0;
	};
	static bool MakeTarget(Target& target, int size);
	static void KillTarget(Target& target);
	template<class Paint> void Into(const Target& target, bool alone, Paint paint) const;

	Shader::IProgramObject* shader = nullptr;
	GLuint mesh = 0;
	Target scorch, glow;
	float mapX = 0.0f, mapZ = 0.0f;     // elmos, as of the mesh
};

} // namespace GroundShade
} // namespace KT1

#endif

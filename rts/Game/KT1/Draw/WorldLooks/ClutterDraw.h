/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SceneDress: the GL half of the ground clutter: small models (Core/TerrainTypes/Clutter.h), one instanced draw for each.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/TerrainTypes/Clutter.h"
#include "Rendering/GL/myGL.h"

namespace Shader { struct IProgramObject; }

namespace KT1 {

class ClutterDraw {
public:
	// true: at least one model and the texture of this map setting are there. Loads once; without them nothing is drawn.
	bool Ready(const std::string& biome);
	bool Has(int model) const { return parts[model].count > 0; }
	void Begin() { for (auto& list: items) list.clear(); }
	void Add(const Core::Clutter::Item& item, float y);
	// opaque with cut-out leaves; both faces of a card take the same light. Leaves the GL state as it was.
	void Draw();
	void Kill();

private:
	struct Vertex { float pos[3], normal[3], uv[2]; };
	struct Instance { float place[4], turn[3]; };         // x, y, z, scale; sine, cosine, brightness
	struct Part { int first = 0, count = 0; };            // vertices in the shared buffer

	void Load(const std::string& biome);

	std::array<Part, Core::Clutter::MODELS> parts;
	std::array<std::vector<Instance>, Core::Clutter::MODELS> items;
	std::vector<Instance> all;
	Shader::IProgramObject* shader = nullptr;
	GLuint mesh = 0, instances = 0, texture = 0;
	bool tried = false;
};

} // namespace KT1

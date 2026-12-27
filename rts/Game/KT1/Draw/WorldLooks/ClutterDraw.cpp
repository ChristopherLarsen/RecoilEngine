/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SceneDress: draws the ground clutter (ClutterDraw.h).

#include "ClutterDraw.h"

#include <cmath>
#include <cstddef>

#include "Game/KT1/Draw/Common/DrawTarget.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/SkyLight.h"
#include "Rendering/Env/SunLighting.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "Rendering/Textures/Bitmap.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

namespace KT1 {
namespace {

namespace CL = Core::Clutter;

constexpr const char* PROGRAM = "KT1 Clutter";

const std::string VERTEX = R"(#version 130
in vec3 pos;
in vec3 normal;
in vec2 uv;
in vec4 place;
in vec3 turn;
uniform vec4 sun;
uniform vec4 ambient;
uniform vec4 diffuse;
out vec2 tc;
out vec3 light;
vec3 Turned(vec3 v) { return vec3(v.x * turn.y + v.z * turn.x, v.y, v.z * turn.y - v.x * turn.x); }
void main() {
	// lit by the vertex's own normal, whichever face shows: a card is not dark from behind
	light = (ambient.rgb + diffuse.rgb * max(dot(Turned(normal), sun.xyz), 0.0)) * turn.z;
	tc = uv;
	gl_Position = gl_ModelViewProjectionMatrix * vec4(place.xyz + Turned(pos) * place.w, 1.0);
}
)";

const std::string FRAGMENT = R"(#version 130
in vec2 tc;
in vec3 light;
uniform sampler2D tex;
void main() {
	vec4 c = texture(tex, tc);
	if (c.a < 0.5) discard;
	gl_FragColor = vec4(c.rgb * light, 1.0);
}
)";

constexpr const char* ATTRIBS[] = {"pos", "normal", "uv", "place", "turn"};   // in the order of their locations
constexpr int PLACE = 3, TURN = 4;                                             // the instance's own

void Point(int at, int components, size_t stride, size_t offset, int divisor) {
	glEnableVertexAttribArray(at);
	glVertexAttribPointer(at, components, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(stride), reinterpret_cast<const void*>(offset));
	glVertexAttribDivisor(at, divisor);
}

} // namespace

bool ClutterDraw::Ready(const std::string& biome) {
	if (!tried) {
		tried = true;
		Load(biome);
	}
	return shader != nullptr;
}

void ClutterDraw::Load(const std::string& biome) {
	const std::string picture = CL::TextureFile(biome);
	std::vector<Vertex> vertices;
	int found = 0;
	for (int i = 0; i < CL::MODELS; ++i) {
		parts[i] = {};
		const std::string name = CL::ModelFile(i);
		// the loader gives an empty model for a missing file and ends the game over it later (as ShotMesh.cpp)
		if (!CFileHandler::FileExists(modelLoader.FindModelPath(name), SPRING_VFS_ZIP)) continue;
		++found;
		const S3DModel* m = modelLoader.LoadModel(name);
		if (m == nullptr || m->numPieces != 1 || m->type != MODELTYPE_S3O) {
			LOG_L(L_WARNING, "[KT1] SceneDress: %s is not an .s3o of one piece: not drawn", name.c_str());
			continue;
		}
		const S3DModelPiece* piece = m->GetPiece(0);
		const auto& from = piece->GetVerticesVec();
		const auto& order = piece->GetIndicesVec();
		const int most = CL::MAX_TRIANGLES[i / CL::SHAPES] * 3;
		if (order.empty() || order.size() % 3 != 0 || static_cast<int>(order.size()) > most) {
			LOG_L(L_WARNING, "[KT1] SceneDress: %s has %d corners, at most %d: not drawn", name.c_str(), static_cast<int>(order.size()), most);
			continue;
		}
		const bool tuft = i / CL::SHAPES == 0;
		if (tuft && !CL::Grows(biome)) continue;
		parts[i] = {static_cast<int>(vertices.size()), static_cast<int>(order.size())};
		for (const uint32_t k: order) {
			const SVertexData& v = from[k];
			// a tuft is lit as the ground it stands in: a leaf that faces the sun glowed on the grass
			const float3 up = tuft ? float3(0.0f, 1.0f, 0.0f) : v.normal;
			vertices.push_back({{v.pos.x, v.pos.y, v.pos.z}, {up.x, up.y, up.z}, {v.texCoords[0].x, v.texCoords[0].y}});
		}
	}
	if (vertices.empty()) return;   // not shipped yet, or none for this map setting
	CBitmap bitmap;
	if (!CFileHandler::FileExists(picture, SPRING_VFS_ZIP) || !bitmap.Load(picture)) {
		LOG_L(L_WARNING, "[KT1] SceneDress: %s is missing: no ground clutter", picture.c_str());
		return;
	}
	texture = bitmap.CreateMipMapTexture();   // the file's own mip levels, which keep the leaves' coverage
	if (texture == 0) return;

	shader = shaderHandler->CreateProgramObject("[KT1]", PROGRAM);
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(VERTEX, "", GL_VERTEX_SHADER));
	shader->AttachShaderObject(shaderHandler->CreateShaderObject(FRAGMENT, "", GL_FRAGMENT_SHADER));
	for (int i = 0; i <= TURN; ++i) shader->BindAttribLocation(ATTRIBS[i], i);
	shader->Link();
	if (!shader->IsValid()) {
		LOG_L(L_WARNING, "[KT1] SceneDress: clutter shader: %s", shader->GetLog().c_str());
		DrawGl::Release(PROGRAM, shader);
		return;
	}
	shader->Enable();
	shader->SetUniform("tex", 0);
	shader->Disable();

	glGenBuffers(1, &mesh);
	glBindBuffer(GL_ARRAY_BUFFER, mesh);
	glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
	glGenBuffers(1, &instances);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	LOG("[KT1] SceneDress: ground clutter: %d models, %d triangles, %s", found, static_cast<int>(vertices.size()) / 3, picture.c_str());
}

void ClutterDraw::Add(const Core::Clutter::Item& item, float y) {
	items[item.model].push_back({{item.x, y, item.z, item.scale}, {std::sin(item.turn), std::cos(item.turn), item.shade}});
}

void ClutterDraw::Draw() {
	all.clear();
	for (const auto& list: items) all.insert(all.end(), list.begin(), list.end());
	if (all.empty() || shader == nullptr) return;

	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_TEXTURE_BIT);
	glDisable(GL_BLEND);
	glDisable(GL_CULL_FACE);
	glDisable(GL_POLYGON_OFFSET_FILL);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);   // the leaves are not sorted
	DrawGl::Texture(0, texture);

	const float4& sun = ISky::GetSky()->GetLight()->GetLightDir();
	// the ground's own light and strength, as the terrain shader takes them
	const float4 ambient = sunLighting->groundAmbientColor * CGlobalRendering::SMF_INTENSITY_MULT;
	const float4 diffuse = sunLighting->groundDiffuseColor * CGlobalRendering::SMF_INTENSITY_MULT;
	shader->Enable();
	shader->SetUniform("sun", sun.x, sun.y, sun.z, 0.0f);
	shader->SetUniform("ambient", ambient.x, ambient.y, ambient.z, 0.0f);
	shader->SetUniform("diffuse", diffuse.x, diffuse.y, diffuse.z, 0.0f);

	glBindBuffer(GL_ARRAY_BUFFER, mesh);
	Point(0, 3, sizeof(Vertex), offsetof(Vertex, pos), 0);
	Point(1, 3, sizeof(Vertex), offsetof(Vertex, normal), 0);
	Point(2, 2, sizeof(Vertex), offsetof(Vertex, uv), 0);
	glBindBuffer(GL_ARRAY_BUFFER, instances);
	glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(all.size() * sizeof(Instance)), all.data(), GL_STREAM_DRAW);
	size_t first = 0;
	for (int i = 0; i < CL::MODELS; ++i) {
		if (items[i].empty()) continue;
		const size_t base = first * sizeof(Instance);
		Point(PLACE, 4, sizeof(Instance), base + offsetof(Instance, place), 1);
		Point(TURN, 3, sizeof(Instance), base + offsetof(Instance, turn), 1);
		glDrawArraysInstanced(GL_TRIANGLES, parts[i].first, parts[i].count, static_cast<GLsizei>(items[i].size()));
		first += items[i].size();
	}
	for (int i = 0; i <= TURN; ++i) {
		glVertexAttribDivisor(i, 0);
		glDisableVertexAttribArray(i);
	}
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	shader->Disable();
	glPopAttrib();
}

void ClutterDraw::Kill() {
	if (shader != nullptr) DrawGl::Release(PROGRAM, shader);
	if (mesh != 0) glDeleteBuffers(1, &mesh);
	if (instances != 0) glDeleteBuffers(1, &instances);
	if (texture != 0) glDeleteTextures(1, &texture);
	mesh = instances = texture = 0;
	parts = {};
	for (auto& list: items) list.clear();
	tried = false;
}

} // namespace KT1

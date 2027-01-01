/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Draw/TerrainStack/HillShadeDraw.h"

#include <vector>

#include "Game/KT1/Core/TerrainTypes/HillShade.h"
#include "Map/ReadMap.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/SkyLight.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Shaders/Shader.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"
#include "System/Rectangle.h"
#include "System/float4.h"

CONFIG(bool, KT1HillShade).defaultValue(true).description("The hills' own shade is worked out once from the map and stays at every zoom step and with shadows off. Off: hills cast live shadows like units.");

namespace KT1::HillShade {
namespace {

constexpr int RECTS_A_FRAME = 8;            // DESIGN: changed pieces of ground refreshed in one drawn frame; the rest wait
constexpr float SHADING_S = 1.0f;           // DESIGN: seconds between two renewals of the picture under the minimap

Core::HillShade::Field field;
std::vector<Core::HillShade::Rect> waiting;
GLuint texture = 0;
bool groundReads = false, wanted = true, made = false, shadingDue = false;
float4 sunMade;
spring_time shadingAt;

void Free() {
	if (texture != 0) glDeleteTextures(1, &texture);
	texture = 0;
	made = false;
	waiting.clear();
}

void Make(const float4& sun) {
	Free();
	made = true;                            // also when there is nothing to show: try again only for a new sun
	sunMade = sun;
	const spring_time start = spring_gettime();
	if (!field.Full(readMap->GetCornerHeightMapUnsynced(), mapDims.mapxp1, mapDims.mapyp1, sun.x, sun.y, sun.z)) return;
	glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16, field.Width(), field.Height(), 0, GL_RG, GL_UNSIGNED_SHORT, field.Texels().data());
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);
	shadingDue = true;
	LOG("[HILLSHADE] %dx%d, %.0f elmos a texel, %.1f MiB, %.1f ms", field.Width(), field.Height(), field.Cell(),
	    field.Texels().size() * 2.0 * 4.0 / 3.0 / (1024.0 * 1024.0), (spring_gettime() - start).toMilliSecsf());   // DESIGN: 2 bytes a value, a third more for the mip chain, MiB
}

void RefreshWaiting() {
	Core::HillShade::Rect all;
	const size_t n = std::min<size_t>(waiting.size(), RECTS_A_FRAME);
	for (size_t i = 0; i < n; ++i) {
		const auto r = field.Refresh(readMap->GetCornerHeightMapUnsynced(), waiting[i]);
		if (r.Empty()) continue;
		glBindTexture(GL_TEXTURE_2D, texture);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, field.Width());
		glTexSubImage2D(GL_TEXTURE_2D, 0, r.x0, r.z0, r.x1 - r.x0 + 1, r.z1 - r.z0 + 1, GL_RG, GL_UNSIGNED_SHORT,
		                field.Texels().data() + (static_cast<size_t>(r.z0) * field.Width() + r.x0) * 2);   // DESIGN: two channels
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		all.Add(r.x0, r.z0);
	}
	waiting.erase(waiting.begin(), waiting.begin() + n);
	if (all.Empty()) return;
	glBindTexture(GL_TEXTURE_2D, texture);
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, 0);
	shadingDue = true;
}

} // namespace

void GroundReady(bool ready) { groundReads = ready; }

bool On() { return groundReads && wanted && texture != 0; }

void Changed(const SRectangle& c) {
	if (texture != 0) waiting.push_back({c.x1, c.z1, c.x2, c.z2});
}

void Update() {
	if (!groundReads || readMap == nullptr || ISky::GetSky() == nullptr) return;
	const bool was = On();
	wanted = configHandler->GetBool("KT1HillShade");
	const float4& sun = ISky::GetSky()->GetLight()->GetLightDir();
	if (!made || sun.x != sunMade.x || sun.y != sunMade.y || sun.z != sunMade.z) Make(sun);
	else if (!waiting.empty()) RefreshWaiting();
	if (On() != was) shadingDue = true;
	if (shadingDue && (On() != was || (spring_gettime() - shadingAt).toSecsf() >= SHADING_S)) {
		shadingDue = false;
		shadingAt = spring_gettime();
		readMap->UpdateShadingTexture();
	}
}

void Kill() {
	Free();
	groundReads = false;
	shadingDue = false;
}

void Bind(Shader::IProgramObject* program, float density) {
	const bool on = On();
	program->SetUniform("kt1HillTex", UNIT);
	// 1 / elmos a texel, lowest height, height range (0: off), density
	program->SetUniform("kt1Hill", 1.0f / (on ? field.Cell() : 1.0f), field.Low(), on ? field.Range() : 0.0f, density);
	glActiveTexture(GL_TEXTURE0 + UNIT);
	glBindTexture(GL_TEXTURE_2D, on ? texture : 0);
	glActiveTexture(GL_TEXTURE0);
}

} // namespace KT1::HillShade

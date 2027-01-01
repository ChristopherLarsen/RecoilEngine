/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
#include "Game/KT1/Draw/WorldLooks/FarSigns.h"

#include <cmath>

#include "Rendering/GL/SubState.h"
#include "Rendering/Shaders/Shader.h"

namespace KT1::Looks {
namespace {

constexpr float HALF = 0.5f;     // DESIGN: of a size
constexpr int CAPACITY = 8192;   // DESIGN: signs and lines a frame, as the squares before them

constexpr const char* VS = R"(#version 330
layout (location = 0) in vec2 quad;   // -1..1
layout (location = 1) in vec4 place;  // x, y, direction
layout (location = 2) in vec4 shape;  // half length, half width, sign
layout (location = 3) in vec4 rgb;
uniform vec2 viewSize;
out vec2 at;                          // pixels from the centre, along and across
flat out vec4 vshape;
flat out vec4 vrgb;
void main() {
	at = quad * (shape.xy + 1.0);     // a pixel of room for the edge
	vec2 p = place.xy + place.zw * at.x + vec2(-place.w, place.z) * at.y;
	gl_Position = vec4(p / viewSize * 2.0 - 1.0, 0.0, 1.0);
	vshape = shape;
	vrgb = rgb;
}
)";

// Each edge pixel takes the share the shape covers: its distance to the nearest edge, half a pixel either way.
constexpr const char* FS = R"(#version 330
in vec2 at;
flat in vec4 vshape;
flat in vec4 vrgb;
out vec4 frag;
// the side from a to b of a shape that is the same above and below; positive outside
float side(vec2 p, vec2 a, vec2 b) { vec2 d = normalize(b - a); return dot(p - a, vec2(-d.y, d.x)); }
void main() {
	float l = vshape.x, w = vshape.y, d;
	vec2 p = vec2(at.x, abs(at.y));
	if (vshape.z < 0.5) d = max(abs(p.x) - l, p.y - w);                                        // dash
	else if (vshape.z < 1.5) d = max(-l - p.x, side(p, vec2(-l, w), vec2(l, 0.0)));            // wedge
	else if (vshape.z < 2.5) d = max(side(p, vec2(-l, 0.0), vec2(l * 0.4, w)), side(p, vec2(l * 0.4, w), vec2(l, 0.0)));   // dart
	else d = length(p) - l;                                                                    // dot
	float a = clamp(0.5 - d, 0.0, 1.0) * vrgb.a;
	if (a <= 0.0) discard;
	frag = vec4(vrgb.rgb * a, a);
}
)";

} // namespace

bool FarSigns::Init() {
	if (gl != nullptr) return true;
	if (failed) return false;
	gl = FxDraw::MakeFxGl("FarSigns", VS, FS, CAPACITY, sizeof(Item), FxDraw::FX_QUAD);
	failed = gl == nullptr;
	return !failed;
}

void FarSigns::Kill() {
	FxDraw::KillFxGl(gl);
	items.clear();
	failed = false;
}

void FarSigns::Add(Core::FarShots::Sign sign, float x, float y, float dx, float dy, float length, float width, const float (&rgb)[3], float alpha) {
	if (items.size() >= static_cast<size_t>(CAPACITY)) return;
	const float n = std::hypot(dx, dy);
	const bool turned = n > 1e-4f;   // DESIGN: flying straight at the eye it points up
	items.push_back({{x, y, turned ? dx / n : 0.0f, turned ? dy / n : 1.0f},
		{HALF * length, HALF * width, static_cast<float>(sign), 0.0f}, {rgb[0], rgb[1], rgb[2], alpha}});
}

void FarSigns::Draw(float viewW, float viewH) {
	if (items.empty() || !Init()) return;
	using namespace GL::State;
	auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_FALSE),
		DepthMask(GL_FALSE), Culling(GL_FALSE));
	FxDraw::UploadFx(*gl, items.data(), 0, static_cast<int32_t>(items.size()));
	gl->shader->Enable();
	gl->shader->SetUniform("viewSize", viewW, viewH);
	FxDraw::DrawFx(*gl, static_cast<int32_t>(items.size()));
	gl->shader->Disable();
}

} // namespace KT1::Looks

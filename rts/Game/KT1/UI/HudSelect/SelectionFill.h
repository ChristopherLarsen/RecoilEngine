/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// A single translucent fill under the existing world selection outline.
#pragma once

#include "Game/KT1/Core/HudSelect/SelectionFill.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Rendering/GL/RenderBuffers.h"
#include "Rendering/GL/SubState.h"

namespace KT1 {

inline void DrawSelectionFill(TypedRenderBuffer<VA_TYPE_C>& rb, const float* line,
		const float3& bl, const float3& br, const float3& tr, const float3& tl) {
	const float alpha = Core::HudSelect::FillAlpha(line[3], HudUnits::PressHeld(), HudUnits::ActiveId().value_or(0) != 0);
	if (alpha <= 0.0f) return;

	const SColor tint(line[0], line[1], line[2], alpha);
	rb.AddVertices({{bl, tint}, {br, tint}, {tr, tint}, {tl, tint}});
	using namespace GL::State;
	auto state = GL::SubState(DepthTest(GL_FALSE), Culling(GL_FALSE), Blending(GL_TRUE),
		BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));
	auto& shader = rb.GetShader();
	shader.Enable();
	rb.DrawArrays(GL_TRIANGLE_FAN);
	shader.Disable();
}

} // namespace KT1

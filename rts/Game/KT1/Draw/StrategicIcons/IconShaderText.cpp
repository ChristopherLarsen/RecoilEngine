/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw: the icon shaders' text (see IconShaderText.h).

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "IconShader.h"
#include "IconShaderText.h"

#include "System/creg/creg_cond.h"

#include "Game/KT1/Core/IconLexicon/IconClass.h"
#include "Rendering/Models/ModelsMemStorageDefs.h"   // after creg_cond: it declares a creg struct

namespace KT1::Icons {

namespace IL = Core::IconLexicon;

namespace {

constexpr float HALF = 0.5f;   // DESIGN: a half size
constexpr int NUMBER = 32;     // DESIGN: room for one number's text

std::string Body(IL::Shape shape, const IL::IconConfig& config) {
	float body[2] = {0.0f, 0.0f};
	IL::BodyOf(shape, config, body);
	return "vec2(" + Literal(body[0]) + ", " + Literal(body[1]) + ")";
}

// the body size by shape number, the diamond last (icon_lex ShaderText)
std::string BodyChain(const IL::IconConfig& config) {
	std::string chain;
	for (int i = 1; i < static_cast<int>(IL::Shape::Count); ++i)
		chain += "sh == " + std::to_string(i) + " ? " + Body(static_cast<IL::Shape>(i), config) + " : ";
	return chain + Body(IL::Shape::Diamond, config);
}

} // namespace

std::string Literal(float value) {
	char text[NUMBER];
	std::snprintf(text, sizeof(text), "%.6f", value);
	return text;
}

void Replace(std::string& source, const std::string& mark, const std::string& with) {
	for (size_t at = source.find(mark); at != std::string::npos; at = source.find(mark, at + with.size()))
		source.replace(at, mark.size(), with);
}

// the engine's per-unit uniform block as an array: its members become a struct (LuaUI/Include/gl4_units.lua); empty:
// the engine's definition is not the expected one
std::string UnitBlock() {
	const std::string& def = ModelUniformData::GetGLSLDefinition();
	const size_t buffer = def.find("buffer");
	const size_t open = buffer == std::string::npos ? buffer : def.find('{', buffer);
	const size_t close = def.rfind('}');
	if (open == std::string::npos || close == std::string::npos || close < open) return {};
	const std::string members = def.substr(open, close - open + 1);
	if (members.find("drawPos") == std::string::npos) return {};
	return "struct UnitUniforms " + members
	       + ";\nlayout (std140, binding = 1) readonly buffer UnitUniformsBuffer { UnitUniforms uni[]; };\n";
}

std::string VertexSource(const IL::IconConfig& config) {
	const std::string units = UnitBlock();
	if (units.empty()) return {};
	std::string vertex = ICON_VS;
	Replace(vertex, "@UNITS@", units);
	Replace(vertex, "@HALO@", Literal(config.style.halo_px));
	// room above the box for a badge: its top less half the box, rounded up, plus 1 px
	const float badgeTop = config.style.badge_rise + 0.5f * std::max(config.style.badge_px[1], config.style.stun_px[1]);
	Replace(vertex, "@BADGE_PAD@", Literal(std::ceil(std::max(0.0f, badgeTop - 6.0f)) + 1.0f));
	// room outside the box for an underlay ring: its farthest edge past the box at scale one, rounded up, plus 1 px
	float underlayPad = 0.0f;
	const float expand = config.style.underlay_expand * config.style.underlay_scale;
	for (int i = 0; i < static_cast<int>(IL::Shape::Count); ++i) {
		const IL::Shape shape = static_cast<IL::Shape>(i);
		float body[2] = {0.0f, 0.0f};
		IL::BodyOf(shape, config, body);
		const IL::IconBox box = IL::BoxFor(shape, 1.0f, config);
		const float cy = box.h * 0.5f - config.sizes.selected_rim_px - body[1] * 0.5f;   // the body's centre in the box (FS)
		const float ox = body[0] * 0.5f * expand, oy = body[1] * 0.5f * expand;
		underlayPad = std::max({underlayPad, ox - box.w * 0.5f, cy + oy - box.h * 0.5f, oy - cy - box.h * 0.5f});
	}
	Replace(vertex, "@UNDERLAY_PAD@", Literal(std::ceil(std::max(0.0f, underlayPad)) + 1.0f));
	return vertex;
}

std::string FragmentSource(const IL::IconConfig& config, const std::string& decl, const std::string& branch) {
	const IL::IconStyleConfig& style = config.style;
	std::string source = ICON_FS;
	Replace(source, "@DECL@", decl);
	Replace(source, "@BRANCH@", branch);
	Replace(source, "@BODY@", BodyChain(config));
	Replace(source, "@RIM@", Literal(config.sizes.selected_rim_px));
	Replace(source, "@HOVER@", Literal(style.hover_lighten));
	Replace(source, "@MARK@", Literal(style.mark_radius));
	Replace(source, "@BARS@", std::to_string(style.bars));
	Replace(source, "@PITCH@", Literal(style.bar_pitch));
	Replace(source, "@BAR_HALF_W@", Literal(style.bar_size[0] * HALF));
	Replace(source, "@BAR_HALF_H@", Literal(style.bar_size[1] * HALF));
	Replace(source, "@RISE@", Literal(style.badge_rise));
	Replace(source, "@PAUSE_W@", Literal(style.badge_px[0]));
	Replace(source, "@PAUSE_H@", Literal(style.badge_px[1]));
	Replace(source, "@STUN_W@", Literal(style.stun_px[0]));
	Replace(source, "@STUN_H@", Literal(style.stun_px[1]));
	Replace(source, "@PAUSE_RGB@", "vec3(" + Literal(style.pause_colour[0]) + ", " + Literal(style.pause_colour[1]) + ", "
	                                   + Literal(style.pause_colour[2]) + ")");
	Replace(source, "@STUN_RGB@", "vec3(" + Literal(style.stun_colour[0]) + ", " + Literal(style.stun_colour[1]) + ", "
	                                  + Literal(style.stun_colour[2]) + ")");
	Replace(source, "@UNDERLAY_EXPAND@", Literal(style.underlay_expand));
	Replace(source, "@UNDERLAY_SCALE@", Literal(style.underlay_scale));
	Replace(source, "@UNDERLAY_RING@", Literal(style.underlay_ring_px));
	Replace(source, "@UNDERLAY_PRIMARY_RGB@", "vec3(" + Literal(style.underlay_primary[0]) + ", " + Literal(style.underlay_primary[1]) + ", "
	                                   + Literal(style.underlay_primary[2]) + ")");
	Replace(source, "@UNDERLAY_SECONDARY_RGB@", "vec3(" + Literal(style.underlay_secondary[0]) + ", " + Literal(style.underlay_secondary[1]) + ", "
	                                   + Literal(style.underlay_secondary[2]) + ")");
	Replace(source, "@UNDERLAY_BONUS_RGB@", "vec3(" + Literal(style.underlay_bonus[0]) + ", " + Literal(style.underlay_bonus[1]) + ", "
	                                   + Literal(style.underlay_bonus[2]) + ")");
	return source;
}

} // namespace KT1::Icons

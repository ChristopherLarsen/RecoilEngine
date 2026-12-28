/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Prof/KT1FrameBench.h" // KT1 hook: FrameBench
#include "HudDraw.h"

#include "Rendering/Fonts/glFont.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Textures/NamedTextures.h"
#include "System/TimeProfiler.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1::HudDraw {
namespace {

void Textured(const Box& b) {             // the engine's images are stored flipped
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	glBegin(GL_QUADS);
	glTexCoord2f(0.0f, 1.0f); glVertex2f(b.x0, b.y0);
	glTexCoord2f(1.0f, 1.0f); glVertex2f(b.x1, b.y0);
	glTexCoord2f(1.0f, 0.0f); glVertex2f(b.x1, b.y1);
	glTexCoord2f(0.0f, 0.0f); glVertex2f(b.x0, b.y1);
	glEnd();
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}

} // namespace

void Rect(const Rgba& c, const Box& b) {
	FrameBench::PaintOf("hud", c, b);
	glColor4f(c.r, c.g, c.b, c.a);
	glRectf(b.x0, b.y0, b.x1, b.y1);
}
void Text(const std::string& text, float x, float y, float size, const Rgba& c, Align align) {
	if (FrameBench::Counting()) FrameBench::Paint("hud", text.data(), text.size());
	FrameBench::PaintOf("hud", x, y, size, c, align);
	int options = FONT_NEAREST | FONT_OUTLINE;
	if (align == Align::Right) options |= FONT_RIGHT;
	if (align == Align::Centre || align == Align::Middle) options |= FONT_CENTER;
	if (align == Align::Middle) options |= FONT_VCENTER;
	font->SetOutlineColor(0.15f, 0.15f, 0.15f, 0.8f);   // DESIGN: gl.Text's dark outline
	font->SetTextColor(c.r, c.g, c.b, c.a);
	font->glPrint(x, y, size, options, text);
}
float TextWidth(const std::string& text) { return font->GetTextWidth(text); }
void Image(const std::string& file, const Box& box) {
	if (FrameBench::Counting()) FrameBench::Paint("hud", file.data(), file.size());
	FrameBench::PaintOf("hud", box);
	glEnable(GL_TEXTURE_2D);
	CNamedTextures::Bind(file);
	Textured(box);
}
void BuildPicture(int def, const Box& box) {
	const auto* d = unitDefHandler->GetUnitDefByID(def);
	if (d == nullptr) return;
	FrameBench::PaintOf("hud", def, box);
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, CUnitDrawer::GetUnitDefImage(d));
	Textured(box);
}
void End() { glColor4f(1.0f, 1.0f, 1.0f, 1.0f); }

} // namespace KT1::HudDraw

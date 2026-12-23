/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "LaunchPaint.h"

#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Host/HudData.h"
#include "Rendering/Fonts/glFont.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Textures/NamedTextures.h"
#include "System/FileSystem/VFSModes.h"

#include "System/Log/ILog.h"
#include <sstream>

namespace KT1::Front {

namespace B = Boxes;

namespace {
constexpr const char* FILES[] = {"fonts/rajdhani/Rajdhani-SemiBold.ttf", "fonts/rajdhani/Rajdhani-Medium.ttf", "fonts/barlowsemicondensed/BarlowSemiCondensed-Regular.ttf"};
constexpr const char* NEBULA = "LuaUI/frontend/theme/img/nebula.png";
constexpr const char* STARS = "LuaUI/frontend/theme/img/stars.png";
constexpr const char* HATCH = "LuaUI/frontend/theme/img/hatch.png";
constexpr const char* LOGO = "LuaUI/frontend/theme/img/recoil/recoil_logo.png";
// On a cache miss Bind uploads a PNG and then unbinds it. Resolve the actual ID
// on that first draw too. Keep this local to launch art, including the hatch.
bool BindArt(const char* file) {
	if (const auto* tex = CNamedTextures::GetInfo(file)) {
		if (!tex->id) return false;
		glBindTexture(GL_TEXTURE_2D, tex->id);
		return true;
	}
	if (!CNamedTextures::Bind(file)) return false;
	const auto* tex = CNamedTextures::GetInfo(file);
	if (tex == nullptr || !tex->id) return false;
	GLint bound = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
	LOG("[KT1 launch] first bind %s returned %d, image %u", file, bound, tex->id);
	glBindTexture(GL_TEXTURE_2D, tex->id);
	return true;
}
} // namespace

LaunchPaint::LaunchPaint(bool themeAvailable) {
	if (!themeAvailable) return;
	const auto* t = HudData::Table("ui/tokens");
	if (t == nullptr) return;
	const auto text = [t](const char* key) {
		const auto* v = t->Find(key);
		return v == nullptr ? std::string() : v->text;
	};
	const std::pair<const char*, Colour*> colours[] = {{"space", &theme.space}, {"scrim", &theme.scrim}, {"glass", &theme.glass}, {"sunken", &theme.sunken},
		{"edge", &theme.edge}, {"edgeDim", &theme.edgeDim}, {"ink", &theme.ink}, {"inkDim", &theme.inkDim}, {"live", &theme.live}, {"warn", &theme.warn}, {"ok", &theme.ok}};
	for (const auto& [key, colour]: colours) *colour = B::Hex(text(key), *colour);
	theme.cut = B::CUT;
	if (KT1::Data::ReadNumber(text("cut"), theme.cut) != KT1::Data::NumberError::Ok) theme.cut = B::CUT;
}

void LaunchPaint::Begin(float a) {
	alpha = a;
	width = static_cast<float>(globalRendering->viewSizeX);
	height = static_cast<float>(globalRendering->viewSizeY);
	unit = height / B::FRAME_H;
	glPushAttrib(GL_ALL_ATTRIB_BITS);
	globalRendering->LoadViewport();
	glUseProgram(0);
	glActiveTexture(GL_TEXTURE0);
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_ALPHA_TEST);
	glDisable(GL_LIGHTING);
	glDisable(GL_CULL_FACE);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_FOG);
	glDepthMask(GL_FALSE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glMatrixMode(GL_TEXTURE);
	glPushMatrix();
	glLoadIdentity();
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadIdentity();
	glOrtho(0.0f, width, 0.0f, height, -1.0f, 1.0f);
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadIdentity();
}
void LaunchPaint::End() {
	for (const auto mode: {GL_TEXTURE, GL_PROJECTION, GL_MODELVIEW}) {
		glMatrixMode(mode);
		glPopMatrix();
	}
	glPopAttrib();
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
}

// a font print leaves its own blending and program
void LaunchPaint::Use(const Colour& c) const {
	glUseProgram(0);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDisable(GL_TEXTURE_2D);
	glColor4f(c.r, c.g, c.b, c.a * alpha);
}
void LaunchPaint::Rect(float x1, float y1, float x2, float y2, const Colour& c) const {
	Use(c);
	glRectf(x1, y1, x2, y2);
}
// s, t: the texture coordinates right and bottom
void LaunchPaint::Image(const char* file, float x1, float y1, float x2, float y2, float s, float t) const {
	Use({1.0f, 1.0f, 1.0f, 1.0f});
	glEnable(GL_TEXTURE_2D);
	if (BindArt(file)) {
		const float top = t > 0.0f ? 0.0f : -t;     // below 0: a tiled image, not flipped
		const float bottom = t > 0.0f ? t : 0.0f;
		glBegin(GL_QUADS);
		glTexCoord2f(0.0f, bottom); glVertex2f(x1, y1);
		glTexCoord2f(s, bottom); glVertex2f(x2, y1);
		glTexCoord2f(s, top); glVertex2f(x2, y2);
		glTexCoord2f(0.0f, top); glVertex2f(x1, y2);
		glEnd();
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}
void LaunchPaint::Fill(const std::vector<Point>& points, const Colour& c, float tile) const {
	Use(c);
	if (tile > 0.0f) {
		glEnable(GL_TEXTURE_2D);
		if (!BindArt(HATCH)) return glDisable(GL_TEXTURE_2D);
	}
	glBegin(GL_TRIANGLE_FAN);
	for (const auto& p: points) {
		if (tile > 0.0f) glTexCoord2f(p.x / tile, p.y / tile);
		glVertex2f(p.x, p.y);
	}
	glEnd();
	if (tile <= 0.0f) return;
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}
// a hairline along the inside of a clockwise outline: quads, as line widths above a pixel are not portable
void LaunchPaint::Edge(const std::vector<Point>& points, const Colour& c) const {
	Use(c);
	const float w = Hair();
	glBegin(GL_QUADS);
	for (size_t i = 0; i < points.size(); ++i) {
		const auto& a = points[i];
		const auto& b = points[(i + 1) % points.size()];
		const float dx = b.x - a.x, dy = b.y - a.y, length = std::sqrt(dx * dx + dy * dy);
		if (length <= 0.0f) continue;
		const float nx = dy / length * w, ny = -dx / length * w;
		glVertex2f(a.x, a.y);
		glVertex2f(b.x, b.y);
		glVertex2f(b.x + nx, b.y + ny);
		glVertex2f(a.x + nx, a.y + ny);
	}
	glEnd();
}
void LaunchPaint::Well(float x1, float y1, float x2, float y2, const Colour& edge) const {
	Rect(x1, y1, x2, y2, theme.sunken);
	Edge({{x1, y2}, {x2, y2}, {x2, y1}, {x1, y1}}, edge);
}

CglFont* LaunchPaint::Font(Face face) {
	if (!loaded) {
		loaded = true;
		const int size = static_cast<int>(std::clamp(std::floor(B::FACE * unit), B::FACE_MIN, B::FACE_MAX));
		for (int i = 0; i < FACES; ++i) fonts[i] = CglFont::LoadFont(FILES[i], size, 0, 0.0f);
	}
	return fonts[face] ? fonts[face].get() : font.get();
}
float LaunchPaint::Width(Face face, const std::string& s, float size) { return Font(face)->GetTextWidth(s) * size * unit; }
// the line's middle at y
void LaunchPaint::Text(Face face, const std::string& s, float x, float y, float size, const Colour& c, Align align, float track) {
	if (s.empty()) return;
	const auto chars = track > 0.0f ? B::Chars(s) : std::vector<std::string>{s};
	const float space = track * unit, w = Width(face, s, size) + space * static_cast<float>(chars.size() - 1);
	if (align != Align::Left) x -= align == Align::Centre ? w / 2.0f : w;   // DESIGN: half
	auto* f = Font(face);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	f->SetTextColor(c.r, c.g, c.b, c.a * alpha);
	for (const auto& ch: chars) {
		f->glPrint(x, y, size * unit, FONT_NEAREST | FONT_VCENTER, ch);
		x += Width(face, ch, size) + space;
	}
}
std::string LaunchPaint::Fit(Face face, std::string s, float size, float room) {
	if (Width(face, s, size) <= room) return s;
	while (s.size() > 1 && Width(face, s + "...", size) > room) s.pop_back();
	return s + "...";
}
void LaunchPaint::Paragraph(const std::string& s, float x, float y, float room) {
	std::istringstream words(s);
	std::string line, word;
	int lines = 0;
	while (words >> word) {
		const auto longer = line.empty() ? word : line + " " + word;
		if (line.empty() || Width(BODY, longer, B::TIP_TEXT_SIZE) <= room) {
			line = longer;
			continue;
		}
		if (++lines >= B::TIP_LINES) return Text(BODY, Fit(BODY, line + " ...", B::TIP_TEXT_SIZE, room), x, y, B::TIP_TEXT_SIZE, theme.ink);
		Text(BODY, line, x, y, B::TIP_TEXT_SIZE, theme.ink);
		y -= B::TIP_LINE * unit;
		line = word;
	}
	Text(BODY, line, x, y, B::TIP_TEXT_SIZE, theme.ink);
}

void LaunchPaint::Dim(const Colour& c) { Rect(0.0f, 0.0f, width, height, c); }
// Before the archive is mounted, use only the external splash or a retained,
// bottom-up image of our own last fully covered frame.
void LaunchPaint::Backdrop(unsigned texture, const std::string& path) {
	Dim(theme.space);
	if (!texture) {
		if (!path.empty()) Image(path.c_str(), 0, 0, width, height, 1, 1);
		return;
	}
	Use({1, 1, 1, 1});
	glDisable(GL_BLEND);
	glEnable(GL_TEXTURE_2D);
	glBindTexture(GL_TEXTURE_2D, texture);
	glBegin(GL_QUADS);
	glTexCoord2f(0, 0); glVertex2f(0, 0);
	glTexCoord2f(1, 0); glVertex2f(width, 0);
	glTexCoord2f(1, 1); glVertex2f(width, height);
	glTexCoord2f(0, 1); glVertex2f(0, height);
	glEnd();
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}
void LaunchPaint::Ground() {
	Dim(theme.space);
	Image(NEBULA, 0.0f, 0.0f, width, height, 1.0f, 1.0f);
	Image(STARS, 0.0f, 0.0f, width, height, width / B::STARS, -height / B::STARS);   // at the tile's own size
}
void LaunchPaint::Title() { Text(STRONG, B::Upper(HudData::T("skirmish.brand")), X(0.0f), Y(B::TITLE_Y), B::TITLE_SIZE, theme.ink, Align::Centre, B::TITLE_TRACK); }
void LaunchPaint::Map(const std::string& name) { Text(DISPLAY, B::Upper(name), X(0.0f), Y(B::MAP_Y), B::MAP_SIZE, theme.inkDim, Align::Centre, B::MAP_TRACK); }
void LaunchPaint::Line(const std::string& text, const Colour& c) { Text(BODY, text, X(0.0f), Y(B::LINE_Y), B::LINE_SIZE, c, Align::Centre); }
void LaunchPaint::Row(const Boxes::Row& row) {
	for (int i = 0; i < static_cast<int>(row.size()); ++i) {
		const float x = B::BoxX(i);
		Well(X(x), Y(B::BAR_BOTTOM), X(x + B::BOX_W), Y(B::BAR_TOP), theme.edgeDim);
		if (row[i].state != B::State::Waiting)
			Rect(X(x + B::BAR_INSET), Y(B::BAR_BOTTOM - B::BAR_INSET), X(x + B::BOX_W - B::BAR_INSET), Y(B::BAR_TOP + B::BAR_INSET), row[i].state == B::State::Done ? theme.ok : theme.live);
		Text(DISPLAY, B::Upper(HudData::T(row[i].label)), X(x), Y(B::LABEL_Y), B::LABEL_SIZE, row[i].state == B::State::Waiting ? theme.inkDim : theme.ink, Align::Left, B::LABEL_TRACK);
	}
}
void LaunchPaint::Panel(float x1, float y1, float x2, float y2) const {
	const float cut = theme.cut * unit;
	const std::vector<Point> outline = {{x1, y2 - cut}, {x1 + cut, y2}, {x2, y2}, {x2, y1 + cut}, {x2 - cut, y1}, {x1, y1}};
	Fill(outline, theme.scrim, 0.0f);
	Fill(outline, theme.glass, 0.0f);
	Fill(outline, {1.0f, 1.0f, 1.0f, 1.0f}, B::HATCH);
	Edge(outline, theme.edge);
}
void LaunchPaint::Notice(const std::string& text) {
	const float half = std::max(B::NOTICE_HALF * unit, Width(BODY, text, B::LINE_SIZE) / 2.0f + B::NOTICE_PAD * unit);   // DESIGN: half
	Panel(X(0.0f) - half, Y(B::NOTICE_Y + B::NOTICE_HALF_H), X(0.0f) + half, Y(B::NOTICE_Y - B::NOTICE_HALF_H));
	Text(BODY, text, X(0.0f), Y(B::NOTICE_Y), B::LINE_SIZE, theme.ink, Align::Centre);
}
void LaunchPaint::Tip(const std::string& text) {
	if (text.empty()) return;
	const float x1 = X(-B::TIP_HALF), x2 = X(B::TIP_HALF), pad = B::TIP_PAD * unit;
	Panel(x1, Y(B::TIP_BOTTOM), x2, Y(B::TIP_TOP));
	Text(DISPLAY, B::Upper(HudData::T("loading.tip_label")), x1 + pad, Y(B::TIP_TOP + B::TIP_LABEL_Y), B::TIP_LABEL_SIZE, theme.inkDim, Align::Left, B::TIP_LABEL_TRACK);
	Paragraph(text, x1 + pad, Y(B::TIP_TOP + B::TIP_TEXT_Y), x2 - x1 - pad - pad);
}
// the engine's credit and its logo left of it
void LaunchPaint::Credit() {
	const auto text = HudData::T("launch.powered_by");
	const float right = X(B::CREDIT_X), y = Y(B::CREDIT_Y);
	Text(BODY, text, right, y, B::CREDIT_SIZE, theme.inkDim, Align::Right);
	const float x = right - Width(BODY, text, B::CREDIT_SIZE) - B::LOGO_GAP * unit, h = B::LOGO_H * unit;
	Image(LOGO, x - h * B::LOGO_ASPECT, y - h / 2.0f, x, y + h / 2.0f, 1.0f, 1.0f);   // DESIGN: half
}
void LaunchPaint::Cards(const std::vector<Card>& cards, float scale) {
	const B::Cards layout(static_cast<int>(cards.size()), scale);
	for (int i = 0; i < layout.shown; ++i) {
		const auto& card = cards[i];
		const float x1 = X(-layout.w / 2.0f), x2 = X(layout.w / 2.0f), top = layout.Y(i);   // DESIGN: half
		const float middle = Y(top + layout.h / 2.0f), x = x1 + B::CARD_PAD * unit;         // DESIGN: half
		const float swatch = std::min(B::CARD_SWATCH, layout.h * B::CARD_SWATCH_SHARE) * unit;
		const auto& ink = card.me ? theme.live : theme.ink;
		Well(x1, Y(top + layout.h), x2, Y(top), card.me ? theme.live : theme.edgeDim);
		Rect(x, middle - swatch / 2.0f, x + swatch, middle + swatch / 2.0f, card.team);   // DESIGN: half
		Text(DISPLAY, Fit(DISPLAY, card.name, layout.name, (layout.w - B::CARD_STATE_ROOM) * unit), x1 + B::CARD_NAME_X * unit, middle, layout.name, ink, Align::Left, B::CARD_NAME_TRACK);
		Text(DISPLAY, B::Upper(card.state), x2 - B::CARD_PAD * unit, middle, layout.state, card.stateInk, Align::Right, B::CARD_STATE_TRACK);
	}
	if (layout.more > 0) Text(BODY, "+" + std::to_string(layout.more), X(0.0f), Y(layout.Y(layout.shown) + layout.h / 2.0f), layout.name, theme.inkDim, Align::Centre);   // DESIGN: half
}
void LaunchPaint::Stamp(const std::string& stamp, const std::string& build) {
	Text(DISPLAY, stamp, X(B::CREDIT_X), Y(B::STAMP_Y), B::STAMP_SIZE, theme.warn, Align::Right);
	Text(BODY, build, X(B::CREDIT_X), Y(B::BUILD_Y), B::BUILD_SIZE, theme.inkDim, Align::Right);
}

} // namespace KT1::Front

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: draws the one launch screen (Core/Front/Boxes.h) in plain GL: the loading screen, the cover before a restart
// and over a match's first frames, the fade into play. No offscreen layers, masks or filters (owner bug 2026-10-28: full-width
// blue bands from them on one card at 5120x2880).

#ifndef KT1_UI_FRONT_LAUNCH_PAINT_H
#define KT1_UI_FRONT_LAUNCH_PAINT_H

#include "Game/KT1/Core/Front/Boxes.h"

#include <memory>

class CglFont;

namespace KT1::Front {

namespace Boxes = Core::Front::Boxes;

class LaunchPaint {
public:
	using Colour = Boxes::Colour;
	struct Theme {
		Colour space{0.02f, 0.035f, 0.05f, 1.0f}, scrim{0.02f, 0.035f, 0.05f, 0.62f}, glass{0.77f, 0.82f, 0.85f, 0.1f}, sunken{0.0f, 0.0f, 0.0f, 0.3f};
		Colour edge{0.91f, 0.94f, 0.95f, 0.62f}, edgeDim{0.91f, 0.94f, 0.95f, 0.22f}, ink{0.91f, 0.94f, 0.95f, 1.0f}, inkDim{0.73f, 0.78f, 0.8f, 1.0f};
		Colour live{0.75f, 0.9f, 0.94f, 1.0f}, warn{0.96f, 0.8f, 0.49f, 1.0f}, ok{0.62f, 0.86f, 0.71f, 1.0f};
		float cut = Boxes::CUT;
	};
	struct Card { std::string name, state; Colour team, stateInk; bool me = false; };

	explicit LaunchPaint(bool themeAvailable = true);                              // reads the theme's colours
	Theme theme;

	void Begin(float alpha);                    // the GL state and the window's size; everything is drawn at this alpha
	void End();

	void Backdrop(unsigned texture, const std::string& path);
	void Ground();                              // deep space, the nebula over it, the star field
	void Title();
	void Map(const std::string& name);
	void Row(const Boxes::Row& row);
	void Line(const std::string& text, const Colour& c);
	void Tip(const std::string& text);
	void Notice(const std::string& text);       // one line in a panel in the middle of the window
	void Credit();
	void Cards(const std::vector<Card>& cards, float scale);
	void Stamp(const std::string& stamp, const std::string& build);
	void Dim(const Colour& c);                  // one colour over the whole window

private:
	enum Face { STRONG, DISPLAY, BODY, FACES };
	enum class Align { Left, Centre, Right };
	struct Point { float x, y; };

	float X(float dp) const { return width / 2.0f + dp * unit; }
	float Y(float dp) const { return height - dp * unit; }
	float Hair() const { return std::max(1.0f, std::floor(unit + 0.5f)); }
	void Use(const Colour& c) const;
	void Rect(float x1, float y1, float x2, float y2, const Colour& c) const;
	void Image(const char* file, float x1, float y1, float x2, float y2, float s, float t) const;
	void Fill(const std::vector<Point>& points, const Colour& c, float tile) const;
	void Edge(const std::vector<Point>& points, const Colour& c) const;
	void Well(float x1, float y1, float x2, float y2, const Colour& edge) const;   // px
	CglFont* Font(Face face);
	float Width(Face face, const std::string& s, float size);                       // px, of a dp size
	void Text(Face face, const std::string& s, float x, float y, float size, const Colour& c, Align align = Align::Left, float track = 0.0f);
	std::string Fit(Face face, std::string s, float size, float room);
	void Panel(float x1, float y1, float x2, float y2) const;                       // px: the tip's cut panel
	void Paragraph(const std::string& s, float x, float y, float room);

	std::shared_ptr<CglFont> fonts[FACES];
	bool loaded = false;
	float width = 1.0f, height = 1.0f, unit = 1.0f, alpha = 1.0f;
};

} // namespace KT1::Front

#endif

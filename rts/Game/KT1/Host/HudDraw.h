/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: flat drawing of the native HUD panels inside Lua's DrawScreen (GL pixels, origin bottom left), as gl.Rect, gl.Text and
// gl.TexRect draw it.

#ifndef KT1_HOST_HUD_DRAW_H
#define KT1_HOST_HUD_DRAW_H

#include <string>

namespace KT1::HudDraw {

struct Rgba { float r, g, b, a; };
struct Box { float x0, y0, x1, y1; };
enum class Align { Left, Right, Centre, Middle };               // Middle: centred both ways

void Rect(const Rgba& colour, const Box& box);
void Text(const std::string& text, float x, float y, float size, const Rgba& colour, Align align = Align::Left);   // outlined
class Texts {                                                   // while it lives, Text gathers; all of them are drawn at its end
public:
	Texts();
	~Texts();
	Texts(const Texts&) = delete;
	Texts& operator=(const Texts&) = delete;
};
float TextWidth(const std::string& text);                       // at size 1
void Image(const std::string& file, const Box& box);            // gl.Texture(file)
void BuildPicture(int def, const Box& box);                     // gl.Texture("#id")
void End();                                                     // the colour the widgets leave

} // namespace KT1::HudDraw

#endif

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Shared world and minimap icon shaders. Dimensions are framebuffer pixels at the chosen icon scale.

#ifndef KT1_DRAW_ICON_SHADER_H
#define KT1_DRAW_ICON_SHADER_H

namespace KT1::Icons {

// @UNITS@ is the engine's per-unit uniform block
constexpr const char* ICON_VS = R"(#version 430
layout (location = 0) in vec2 quad;
layout (location = 1) in vec4 rect;      // lift (px the box sits above the unit), unit slot, w, h
layout (location = 2) in vec4 uvr;       // shape, tier bars, flags, scale
layout (location = 3) in vec4 col;
layout (location = 4) in vec4 wpos;      // a radar contact's world position and w = 1; 0: the unit's drawn position
layout (location = 5) in vec4 par;       // angle, fade, underlay kind, spare
@UNITS@
uniform mat4 camView;
uniform mat4 camProj;
uniform vec2 viewSize;
out vec4 vcol;
flat out float vfade;
out vec2 lp;
flat out vec4 vshape;
flat out vec2 vbox;
flat out float vunder;
const float HALO = @HALO@;
const float BADGE_PAD = @BADGE_PAD@;
const float UNDERLAY_PAD = @UNDERLAY_PAD@;
void main() {
	vec2 corner = vec2(0.5 - 0.5 * quad.x, 0.5 + 0.5 * quad.y);
	int fl = int(uvr.z + 0.5);
	// The box has the rim's room on every side. Selected, the ring and the points it gives a diamond or triangle need more;
	// unselected, the border needs less, and the empty margin is not drawn.
	int shape = int(uvr.x + 0.5);
	bool pointed = shape == 0 || shape == 4 || shape >= 6 && shape <= 8;
	float pad = (fl & 1) != 0 ? HALO + 2.0 * uvr.w + 3.0 : pointed ? 1.5 - 0.4 * uvr.w : 1.5 - uvr.w;
	if ((fl & 16) != 0) pad = max(pad, BADGE_PAD * uvr.w);          // a stun badge sits above the icon
	if ((fl & 64) != 0) pad = max(pad, UNDERLAY_PAD * uvr.w);       // the underlay ring sits outside the body
	vec2 l = (corner - 0.5) * (rect.zw + 2.0 * pad);
	lp = l; vshape = uvr; vbox = rect.zw; vcol = col; vfade = par.y; vunder = par.z;
	vec4 cp = camProj * camView * vec4(wpos.w > 0.5 ? wpos.xyz : uni[uint(rect.y + 0.5)].drawPos.xyz, 1.0);
	if (cp.w <= 0.0 || rect.z <= 0.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }   // behind the camera, or hidden
	vec2 c = floor((cp.xy / cp.w * 0.5 + 0.5) * viewSize) + 0.5 - vec2(0.0, rect.x);   // on a pixel centre: straight edges fall on whole pixels on every side
	float cs = cos(par.x), sn = sin(par.x);
	vec2 p = c + vec2(cs * l.x - sn * l.y, sn * l.x + cs * l.y);
	gl_Position = vec4(p / viewSize * 2.0 - 1.0, 0.0, 1.0);
}
)";

// @BODY@ is the chain of body sizes by shape number
constexpr const char* ICON_FS = R"(#version 430
in vec4 vcol;
flat in float vfade;
in vec2 lp;
flat in vec4 vshape;
flat in vec2 vbox;
flat in float vunder;
out vec4 frag;
@DECL@
// Signed distance (px, < 0 inside) of the body shape about its centre, true across every straight edge, so a border of any
// width is equally wide on every side. h: half the body, px.
float body(vec2 p, int sh, vec2 h) {
	vec2 a = abs(p);
	if (sh == 3 || sh == 5) return length(p) - h.x;                                         // circle
	if (sh == 0) return (a.x * h.y + a.y * h.x - h.x * h.y) / length(h);                    // diamond
	if (sh == 8) {                                                                          // naval: a flat diamond with blunt ends
		float blunt = h.y * 0.125, rise = h.y - blunt;
		return max((a.x * rise + (a.y - blunt) * h.x - h.x * rise) / length(vec2(h.x, rise)), a.x - h.x);
	}
	if (sh == 4 || sh == 6 || sh == 7) {                                                    // fighter, bomber, gunship
		float side = (a.x * 2.0 * h.y - h.x * (h.y - p.y)) / length(vec2(2.0 * h.y, h.x));
		float tips = max(a.x - h.x, p.y - h.y) * 0.625;                                     // blunts the border's sharp points
		return max(max(-h.y - p.y, side), tips);
	}
	return max(a.x - h.x, a.y - h.y);                                                       // square, wide rectangle, wall
}
// how much of this pixel lies inside a distance
float cover(float d) { return clamp(0.5 - d, 0.0, 1.0); }
// a width in whole pixels, never below one
float whole(float px) { return max(1.0, floor(px + 0.5)); }
void main() {
	float o = 1.0 - vfade;                           // premultiplied: scale all four
@BRANCH@
	float sc = vshape.w;
	int sh = int(vshape.x + 0.5);
	int tier = int(vshape.y + 0.5);
	int fl = int(vshape.z + 0.5);
	vec2 bsz = @BODY@;
	// The anchor is a pixel centre, so a half size of n + 0.5 px puts straight edges between pixels: they stay sharp at every
	// scale, and round and slanted edges are smoothed over one pixel.
	float rim = @RIM@;
	vec2 c = vec2(0.0, vbox.y * 0.5 - (rim + bsz.y * 0.5) * sc);
	vec2 p = lp - c;
	vec2 h = floor(bsz * sc * 0.5) + 0.5;
	float border = whole(@BORDER@ * sc);
	bool selected = (fl & 1) != 0;
	bool hovered = (fl & 2) != 0;
	vec3 rgb = vcol.rgb;
	if (hovered) rgb = mix(rgb, vec3(1.0), @HOVER@);              // hovered: lighter body (0: off)
	float d = body(p, sh, h);
	// The tier pips: one row below the border, white squares in a thin black frame that neighbours share.
	float pips = 1e6;                                             // distance of the row's frame
	bool white = false;
	if (tier > 0) {
		float pip = max(2.0, whole(@PIP@ * sc)), frame = whole(@PIP_BORDER@ * sc);
		float pitch = pip + frame;
		vec2 size = vec2(float(tier) * pitch + frame, pitch + frame);
		vec2 q = vec2(p.x - floor(0.5 - 0.5 * size.x) + 0.5, frame - h.y - border - p.y);   // px from the row's top left corner
		vec2 e = abs(q - 0.5 * size) - 0.5 * size;
		pips = max(e.x, e.y);
		white = pips < -frame && mod(q.x, pitch) > frame;
	}
	vec4 col = vec4(0.0);
	if ((fl & 64) != 0) {                                 // DESIGN: the script-set underlay, first and untinted
		int uk = int(vunder + 0.5);
		if (uk >= 1 && uk <= 3) {
			vec3 urg = uk == 1 ? @UNDERLAY_PRIMARY_RGB@ : uk == 2 ? @UNDERLAY_SECONDARY_RGB@ : @UNDERLAY_BONUS_RGB@;
			float ud = body(p, sh, bsz * (0.5 * sc * @UNDERLAY_EXPAND@ * @UNDERLAY_SCALE@));
			float uband = @UNDERLAY_RING@ * sc;
			float uring = clamp(0.5 - ud, 0.0, 1.0) * (1.0 - clamp(0.5 - (ud + uband), 0.0, 1.0));
			col = mix(col, vec4(urg, 1.0), uring);
		}
	}
	vec3 ring = hovered ? rgb : vec3(1.0);                        // PARITY (UI-424): the selection rim is white; hovered too, it takes the body colour
	if (selected) col = mix(col, vec4(ring, 1.0), cover(min(d - border, pips) - whole(@RING@ * sc)));
	vec3 edge = (hovered || selected) ? rgb : vec3(0.0);          // PARITY (icons I-5): hovered or selected, the outline takes the fill
	col = mix(col, vec4(edge, 1.0), cover(d - border));           // the outline (and under the fill)
	float inside = cover(d);
	col = mix(col, vec4(rgb * vcol.a, vcol.a), inside);           // the team colour body (faded when cloaked)
	vec4 ink = vec4(hovered ? vec3(1.0) : vec3(0.0), 1.0);        // PARITY: the original's hovered art has a white mark
	if (sh == 5) {                                                // DESIGN (ICON-04, owner 2026-12-18): an experimental has a double frame
		float from = whole(@FRAME_IN@ * sc);
		col = mix(col, ink, cover(d + from) - cover(d + from + whole(@FRAME@ * sc)));
	}
	if ((fl & 4) != 0) col = mix(col, ink, cover(length(p) - @MARK@ * sc) * inside);   // the role mark: a small dot
	if ((fl & 8) != 0) {                                          // DESIGN: a builder's cross, so an engineer is no plain tank
		vec2 a = abs(p);
		float arm = floor(@CROSS@ * sc) + 0.5, thick = floor(@CROSS_HALF@ * sc) + 0.5;
		col = mix(col, ink, cover(max(max(a.x, a.y) - arm, min(a.x, a.y) - thick)) * inside);
	}
	if (tier > 0) col = mix(col, vec4(white ? vec3(1.0) : vec3(0.0), 1.0), cover(pips));   // PARITY (CAM-003 R7): white marks on black, never tinted
	// PARITY (icons I-7): the stun badge (our own yellow) above the icon, in a 1 px black frame. No pause badge (owner)
	bool stunned = (fl & 16) != 0;
	if (stunned) {
		vec2 q = p - vec2(0.0, @RISE@ * sc);
		vec2 e = abs(q) - vec2(@STUN_W@, @STUN_H@) * 0.5 * sc;
		float frame = clamp(0.5 - max(e.x, e.y), 0.0, 1.0);
		float inner = clamp(0.5 - (max(e.x, e.y) + sc), 0.0, 1.0);
		col = mix(col, vec4(0.0, 0.0, 0.0, 1.0), frame);
		col = mix(col, vec4(@STUN_RGB@, 1.0), inner);
	}
	if (col.a < 0.02) discard;                    // nothing outside the shape, whatever the blend state
	frag = vec4(col.rgb, col.a) * o;
}
)";

} // namespace KT1::Icons

#endif

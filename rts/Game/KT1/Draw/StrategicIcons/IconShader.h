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
	float pad = ((fl & 1) != 0) ? HALO + uvr.w + 1.0 : 0.0;         // selected: outline beyond the body and pixel snapping
	if ((fl & 24) != 0) pad = max(pad, BADGE_PAD * uvr.w);          // a pause or stun badge sits above the icon
	if ((fl & 64) != 0) pad = max(pad, UNDERLAY_PAD * uvr.w);       // the underlay ring sits outside the body
	vec2 l = (corner - 0.5) * (rect.zw + 2.0 * pad);
	lp = l; vshape = uvr; vbox = rect.zw; vcol = col; vfade = par.y; vunder = par.z;
	vec4 cp = camProj * camView * vec4(wpos.w > 0.5 ? wpos.xyz : uni[uint(rect.y + 0.5)].drawPos.xyz, 1.0);
	if (cp.w <= 0.0 || rect.z <= 0.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }   // behind the camera, or hidden
	vec2 c = floor((cp.xy / cp.w * 0.5 + 0.5) * viewSize) + 0.5 - vec2(0.0, rect.x);   // on a pixel centre: the 1 px outline and rim fall on whole pixels on every side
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
// signed distance (px, < 0 inside) of the body shape about its centre
float body(vec2 p, int sh, vec2 b) {
	vec2 h = b * 0.5;
	if (sh == 8) {   // naval: flat ends where the two centre rows meet
		return abs(p.x) / h.x + max(0.0, abs(p.y) - 0.5) / (h.y - 0.5) - 1.0;
	}
	if (sh == 0) return (abs(p.x) / h.x + abs(p.y) / h.y - 1.0) * min(h.x, h.y) * 0.7071;   // diamond
	if (sh == 3 || sh == 5) return length(p) - h.x;                                                    // circle
	if (sh == 4 || sh == 6 || sh == 7) {   // fighter, bomber, gunship: the base spans the last pixel row
		float halfWidth = h.x * clamp((h.y - 0.5 - p.y) / max(1.0, b.y - 1.0), 0.0, 1.0);
		return max(abs(p.y) - h.y, abs(p.x) - max(0.5, halfWidth));
	}
	vec2 d = abs(p) - h; return max(d.x, d.y);                                               // square, wide rectangle
}
void main() {
	float o = 1.0 - vfade;                           // premultiplied: scale all four
@BRANCH@
	float sc = vshape.w;
	int sh = int(vshape.x + 0.5);
	int tier = int(vshape.y + 0.5);
	int fl = int(vshape.z + 0.5);
	vec2 bsz = @BODY@;
	// Sample one logical pixel lattice at every scale. Even spans straddle the anchor pixel.
	float rim = @RIM@;
	vec2 c = vec2(0.0, vbox.y * 0.5 - (rim + bsz.y * 0.5) * sc);
	vec2 parity = 0.5 * mod(bsz, 2.0);
	vec2 p = floor((lp - c) / sc + parity + 0.001) + (0.5 - parity);
	bool selected = (fl & 1) != 0;
	bool fighter = sh == 4;
	vec2 outline = bsz + vec2(2.0);
	// Fighters have one additional row at the base of the outline.
	vec2 edgeP = p;
	if (fighter) { outline.y += 1.0; edgeP.y += 0.5; }
	vec3 rgb = vcol.rgb;
	bool hovered = (fl & 2) != 0;
	if (hovered) rgb = mix(rgb, vec3(1.0), @HOVER@);              // hovered: lighter body (0: off)
	bool base = (fl & 32) == 0;                                   // PARITY (icons I-7): 32: the badge alone
	float aIn = base && body(p, sh, bsz) < 0.0 ? 1.0 : 0.0;
	float aShape = base && body(edgeP, sh, outline) < 0.0 ? 1.0 : 0.0;
	vec4 col = vec4(0.0);
	if (base && (fl & 64) != 0) {                                 // DESIGN: the script-set underlay, first and untinted
		int uk = int(vunder + 0.5);
		if (uk >= 1 && uk <= 3) {
			vec3 urg = uk == 1 ? @UNDERLAY_PRIMARY_RGB@ : uk == 2 ? @UNDERLAY_SECONDARY_RGB@ : @UNDERLAY_BONUS_RGB@;
			float ud = body(lp - c, sh, bsz * (sc * @UNDERLAY_EXPAND@ * @UNDERLAY_SCALE@));
			float uband = @UNDERLAY_RING@ * sc;
			float uring = clamp(0.5 - ud, 0.0, 1.0) * (1.0 - clamp(0.5 - (ud + uband), 0.0, 1.0));
			col = mix(col, vec4(urg, 1.0), uring);
		}
	}
	vec3 edge = (hovered || selected) ? rgb : vec3(0.0);          // PARITY (icons I-5): hovered or selected, the outline takes the fill
	col = mix(col, vec4(edge, 1.0), aShape);                      // the outline (and under the fill)
	col = mix(col, vec4(rgb * vcol.a, vcol.a), aIn);              // the team colour body (faded when cloaked)
	if (base && (fl & 4) != 0) {                                  // the role mark: a small black dot
		float m = clamp(0.5 - (length(p) - @MARK@), 0.0, 1.0);
		col = mix(col, vec4(hovered ? vec3(1.0) : vec3(0.0), 1.0), m * aIn);   // PARITY: the original's over art has a white mark
	}
	vec3 ring = hovered ? rgb : vec3(1.0);                        // PARITY (UI-424): the selection rim is white; hovered too, it takes the body colour
	// A wider copy of the outline gives pointed shapes the same outside dimensions as rectangles.
	float band = sh == 3 ? 0.5 * rim : rim;
	if (base && selected && aShape == 0.0 && body(edgeP, sh, outline + 2.0 * band) < 0.0)
		col = vec4(ring, 1.0);

	// One row of tier marks below the outline, so tier count cannot make the icon taller.
	if (base && tier > 0) {
		float below = -edgeP.y - outline.y * 0.5;
		float depth = sh == 0 && tier == 2 ? 2.0 : 3.0;
		float halfWidth = @BAR_HALF_W@;
		if (selected && below >= 0.0 && below < 3.0 + (fighter ? rim : 0.5 * rim) && abs(p.x) < halfWidth + band)
			col = vec4(ring, 1.0);
		if (below >= 0.0 && below < depth && abs(p.x) < halfWidth) {
			col = vec4(0.0, 0.0, 0.0, 1.0);
			for (int i = 0; i < @BARS@; i++) {
				if (i >= tier) break;
				float x = (float(i) - 0.5 * float(tier - 1)) * @PITCH@;
				if (abs(p.x - x) < @BAR_HALF_H@ && abs(below - 1.5) < @BAR_HALF_H@)
					col = vec4(1.0);   // PARITY (CAM-003 R7): the original's marks are white on black; its shader tints only the grey body
			}
		}
	}
	// PARITY (icons I-7): the pause badge (our own red with two white strokes) and the stun badge (our own yellow) above
	// the icon, each in a 1 px black frame; side by side when both show
	bool paused = (fl & 8) != 0, stunned = (fl & 16) != 0;
	float shift = (paused && stunned) ? @STUN_W@ * 0.5 + 1.0 : 0.0;
	if (paused) {
		vec2 q = lp - (c + vec2(-shift * sc, @RISE@ * sc));
		vec2 e = abs(q) - vec2(@PAUSE_W@, @PAUSE_H@) * 0.5 * sc;
		float frame = clamp(0.5 - max(e.x, e.y), 0.0, 1.0);
		float inner = clamp(0.5 - (max(e.x, e.y) + sc), 0.0, 1.0);
		col = mix(col, vec4(0.0, 0.0, 0.0, 1.0), frame);
		col = mix(col, vec4(@PAUSE_RGB@, 1.0), inner);
		vec2 s = abs(vec2(abs(q.x) - 1.5 * sc, q.y)) - vec2(0.5, 2.0) * sc;
		col = mix(col, vec4(1.0), clamp(0.5 - max(s.x, s.y), 0.0, 1.0) * inner);
	}
	if (stunned) {
		vec2 q = lp - (c + vec2(shift * sc, @RISE@ * sc));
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

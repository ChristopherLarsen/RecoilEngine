/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13: the order ribbons' GLSL, hud_orderribbons.lua's VS and FS as the widget builds them (Konst
// LINE_CAP_PX = 4.000; with Shadows on, its shadow-sampling variant). %UBO% and //UNIT_DATA are filled in at link time.
// Generated from game-build code/LuaUI/Widgets/hud_orderribbons.lua: change the widget's shader, then this text.

#include "Game/KT1/Draw/OrderLines/RibbonShader.h"

namespace KT1 {
namespace OrderLinesRibbons {

namespace {
const char* const VS_PLAIN = R"GLSL(#version 430 core
%UBO%
//UNIT_DATA
layout(location = 0) in vec2 corner;  // the helper's unit quad: x along 0..1, y 0..1 (across, mapped to -1..1 below)
layout(location = 1) in vec4 p0;      // xyz, u0
layout(location = 2) in vec4 p1;      // xyz, u1
layout(location = 3) in vec4 col;
layout(location = 4) in vec4 par;     // width, kind, anim, follow
layout(location = 5) in vec4 ext;     // born (unused: no age fade), shape, style (1 ferry), key (+-(slot + 1): selected +)
layout(location = 6) in uvec4 instData;   // added by the helper's unitData
uniform vec4 params;                  // time, style (0 path, 1 ribbon), glow half width (x the strip's), hovered leg (R8)
uniform vec4 zoom;                    // least half width in elmos (1.5 screen pixels at the camera's zoom), base half width
uniform vec4 tune;                    // Options: width, opacity, animation speed (x 1)
uniform vec4 look;                    // hovered key, elmos per pixel (0: unknown), least and most marker half size (px)
uniform vec4 lineI;                   // line opacity: normal, selected, hovered (item 6: the only thing that changes it)
uniform vec4 glowI;                   // glow opacity: normal, selected, hovered (item 5)
uniform vec4 markI;                   // marker opacity: normal, selected, hovered (item 7)
uniform vec4 moveL;                   // UI-153 v10 R18 move line: body half width, total half width (elmos), opacity normal, selected
uniform vec4 moveC;                   // UI-153 v10 R18 move line: colour
out vec4 vCol;
out vec4 vUV;
flat out vec4 vPar;
flat out vec4 vShape;                 // shape, style (1 ferry), glow opacity, glow half width
flat out vec2 vHead;                  // move waypoint decal: the path heading in the marker's own uv frame
const float EAT_R = 64.0;             // elmos: a unit this close to a piece's line eats the part it has passed
void main() {
	vec2 cn = vec2(corner.x, corner.y * 2.0 - 1.0);
	float ribbon = params.y;
	float grow = max(1.0, zoom.x / zoom.y);   // zoomed out: arrowheads keep a readable screen size
	// item 8: the least on-screen width scales with the line's own (group) width: a heavy line stays heavier far out
	float w = max(par.x * mix(0.4, 1.0, ribbon) * tune.x, zoom.x * max(1.0, par.x / zoom.y));
	if (look.y > 0.0 && par.y < 0.5) w = min(w, 4.000 * look.y);   // owner review 2026-11-13: a line strip is at most 4 px half width on screen, DESIGN
	// UI-153 v10 R18: a move leg's piece (ext.y 100) is a ground strip of the pack's width (no glow, no cap, no group growth), not under 1.5 px
	// UI-153 v11 R21, R22 (owner 2026-12-09: look like the original): every ribbon line piece of every kind (not the ferry, not a
	// marker) is the ground strip: a fixed ground width plus a few screen pixels of edge (PARITY:G0-ORDLINE order_lines.cg08.width_px_2160
	// fits 1272 / zoom + 2.4 px at 2160 lines: ground half moveL.x elmos, edge half moveL.y px at 2160 lines)
	bool mv = par.y < 0.5 && ext.z < 0.5 && (ribbon > 0.5 || abs(ext.y - 100.0) < 0.5);
	float lines2160 = (zoom.z > 0.0 ? zoom.z : 0.5) * (1440.0 / 2160.0);
	float eppNow = look.y > 0.0 ? look.y : zoom.x / 1.5;
	if (mv) w = max((moveL.x + moveL.y * lines2160 * eppNow) * tune.x, zoom.x);
	vec3 a = p0.xyz, b = p1.xyz;
	float u0 = p0.w;
	vec3 pos;
	vec2 uv;
	float key = abs(ext.w);
	float hov = (key > 0.5 && abs(key - look.x) < 0.5) ? 1.0 : 0.0;
	// UI-153 v5 R8: a hovered waypoint (params.w: its leg index, 0 = the unit hovered, whole line) lights the legs up to
	// it (ext.x: the leg index) and only its own marker; the rest keep their state
	if (hov > 0.5 && params.w > 0.5) {
		bool mark = abs(par.y - 1.0) < 0.5 || par.y > 2.5;
		hov = mark ? ((abs(ext.x - params.w) < 0.5 || ext.x < -0.5) ? 1.0 : 0.0) : (ext.x < params.w + 0.5 ? 1.0 : 0.0);
	}
	int state = hov > 0.5 ? 2 : (ext.w > 0.5 ? 1 : 0);
	float glowW = 1.0;
	if (abs(par.y - 1.0) < 0.5) {       // marker: a square of half side w round p0, flat on the ground, look.z to look.w px (UI-151)
		uv = vec2(cn.x * 2.0 - 1.0, cn.y);
		w = par.x * tune.x;              // item 8 / UI-153 R1: neither the state nor the unit count resizes a marker
		// Reference measurement 2026-11-13 (UI-153 v7): the icon is about 160 x 126 px at near zoom, 90-100 at mid, a dot at strategic (4K, UI scale 2;
		// half of that at UI scale 1), between a least and a most size. Our quad is about 1.8 x the visible art, so its half side in pixels at
		// 1440 lines is 47 * (0.207 / elmos per pixel) ^ 0.45: 47 near, 33 mid, 25 far (the mid shot read 20 px visible at ^0.75, target 30), scaled by lines / 1440, clamped to MARK_PX. DESIGN fit.
		if (look.y > 0.0) {
			float hs = (zoom.z > 0.0 ? zoom.z : 1.0);
			w = clamp(47.0 * hs * pow(0.207 / look.y, 0.45), look.z, look.w) * look.y;
		}
		// owner 2026-11-15: reclaim target markers (shape 106) at half size; the queue-head reclaim marker riding the unit is
		// not drawn (it showed as a yellow ring round the reclaimer and tinted the white reticle)
		if (abs(ext.y - 106.0) < 0.5) { w *= 0.5; if (par.w > 0.5) w = 0.0; }
		// path-decals item 1: the glyph faces the screen (camera right and up), standing on its point; texture v runs down
		// UI-153 v7 R14 (Reference answer 2026-11-13): the icon lies flat on the terrain like the line, upright on screen (its up is the
		// camera's up projected on the ground), so a tilted camera shows it shorter in depth
		vec3 camR = cameraViewInv[0].xyz, camU = cameraViewInv[1].xyz;
		vec2 gR = normalize(camR.xz + vec2(1e-5, 0.0)), gU = normalize(camU.xz + vec2(0.0, -1e-5));
		vec3 base = a;
		if (par.w > 0.5) {                 // the queue-head node of a single unit's chain rides the unit (path-lines-4 item 4)
			vec3 U = uni[instData.y].drawPos.xyz;
			base = vec3(U.x, a.y, U.z);
		}
		pos = base + vec3(gR.x * uv.x * w - gU.x * uv.y * w, 0.0, gR.y * uv.x * w - gU.y * uv.y * w);
		vec2 hd = b.xz - a.xz;             // a move marker carries its heading in p1 (owner 2026-11-15 waypoint decal)
		vHead = dot(hd, hd) > 1e-6 ? normalize(vec2(dot(hd, gR), -dot(hd, gU))) : vec2(1.0, 0.0);
	} else if (par.y > 2.5) {           // aircraft tick: a thin upright quad from p0 (ground) up to p1, across x or z (shape)
		uv = vec2(cn.x, cn.y);
		w = max(par.x, zoom.x * 0.5);
		pos = mix(a, b, cn.x);
		if (ext.y > 0.5) pos.z += w * cn.y; else pos.x += w * cn.y;
	} else {                            // ribbon piece or arrowhead: a to b, w to each side, in the ground plane
		if (par.y > 1.5) { w = par.x * grow * tune.x; a = b - (b - a) * grow; }   // arrowhead: grown about its tip
		else if (!mv && (ribbon > 0.5 || ext.z > 0.5)) glowW = params.z;          // item 5: room for the glow
		vec2 d = b.xz - a.xz;
		float len = max(length(d), 0.001);
		d /= len;
		bool eaten = false;
		if (par.w > 0.5) {              // eaten by its unit: the part behind it goes, the line starts at the unit
			vec3 U = uni[instData.y].drawPos.xyz;
			vec2 r = U.xz - a.xz;
			float s = dot(r, d);
			if (abs(r.x * d.y - r.y * d.x) < EAT_R && s > 0.0) {
				if (s >= len) { w = 0.0; }
				else { a = vec3(U.x, mix(a.y, b.y, s / len), U.z); u0 += s; eaten = true; d = normalize(b.xz - a.xz + 1e-4); }
			}
		}
		// path-lines-4 item 3: each ribbon piece reaches w past its ends, so a bend is a round join (no gap, no pinch)
		float reach = (!mv && ribbon > 0.5 && par.y < 0.5 && ext.z < 0.5) ? w : 0.0;   // R18: the translucent move line's pieces never overlap
		vec3 dd = vec3(d.x, 0.0, d.y) * reach;
		pos = mix(eaten ? a : a - dd, b + dd, cn.x);
		pos.xz += vec2(-d.y, d.x) * w * glowW * cn.y;
		uv = vec2(mix(u0, p1.w, cn.x), cn.y);
	}
	// path-decals item 2: the state sets the opacity (line 0.20 / 0.87 / 1, waypoint 0.267 / 0.533 / 1); waypoint glyphs are
	// white (item 1: no family tint)
	float I = (abs(par.y - 1.0) < 0.5 || par.y > 2.5) ? markI[state] : lineI[state];
	bool glyph = abs(par.y - 1.0) < 0.5 && ext.y > 99.5;
	// cr-lines A: the final alpha. A transport line (col.a < 1) is drawn at col.a (0.67) when normal and at the state's own
	// 0.87 / 1.0 when selected or hovered; every other line at the state's value (0.20 / 0.87 / 1.0)
	float A = (col.a < 0.999 && state == 0) ? col.a : I;
	if (abs(col.a - 0.5) < 0.01) A = I * 0.55;            // UI-153 v7 R16: a build leg is translucent (alpha 0.5 marks it), the ground shows through
	if (mv && abs(ext.y - 100.0) < 0.5) A = state == 2 ? lineI[2] : (state == 1 ? moveL.w : moveL.z);   // UI-153 v10 R18: the move line's selected and normal opacity
	vCol = vec4((mv && abs(ext.y - 100.0) < 0.5) ? moveC.rgb : col.rgb, A * tune.y);   // UI-153 v7 R14: the icon takes its line's family hue, not white; R18 the move line's colour
	vUV = vec4(uv, cn);
	// R21: the line pieces carry the moving arrow pulse (tune.z: the animation speed option; 0 stops it) and the ferry its chevrons
	vPar = vec4(w, par.y, ((mv || ext.z > 0.5) ? 1.0 : par.z * max(ribbon, step(0.5, ext.z))) * tune.z, ribbon);
	// R22: the bright edge, PARITY:G0-ORDLINE order_lines.cg08.edge_px_middle 2 to 3 px each side at 2160 lines, as a share of the half width
	float edgeShare = clamp(2.5 * lines2160 * eppNow / max(w, 1e-4), 0.05, 0.45);
	vShape = vec4(mv ? 100.0 : ext.y, ext.z, glowI[state] * tune.y, mv ? edgeShare : glowW);
	gl_Position = cameraViewProj * vec4(pos, 1.0);
}
)GLSL";

const char* const FS_PLAIN = R"GLSL(#version 430 core
uniform vec4 params;
uniform sampler2D icons;              // the HUD icon atlas (item 7: the order's own button symbol)
uniform vec4 atlas;                   // atlas width, height, cell (px)
uniform vec4 moveL;                   // UI-153 v10 R18 move line: body half width, total half width (elmos), opacity normal, selected
in vec4 vCol;
in vec4 vUV;
flat in vec4 vPar;
flat in vec4 vShape;
flat in vec2 vHead;
out vec4 fragColor;
// atlas origins (px) of the button icons, by marker shape - 100 (the Lua ICON_ORDER): move, fight, attack, patrol,
// guard, repair, reclaim, capture
const vec2 ICON_O[8] = vec2[8](vec2(2.0, 2.0), vec2(102.0, 2.0), vec2(202.0, 2.0), vec2(302.0, 2.0),
	vec2(102.0, 52.0), vec2(2.0, 102.0), vec2(102.0, 102.0), vec2(202.0, 102.0));
// kinds with no button symbol keep a drawn shape: outlines LINE thick
const float LINE = 0.16;
float Band(float d, float at) { return 1.0 - smoothstep(LINE * 0.5, LINE * 0.5 + 0.08, abs(d - at)); }
float Shape(float s, vec2 p) {
	float r = length(p);
	vec2 q = abs(p);
	if (s < 0.5) return Band(r, 0.75);                                                        // 0 ring (ferry beacon)
	if (s < 1.5) return Band(q.x + q.y, 0.8);                                                 // 1 diamond (rally)
	if (s < 2.5) return 1.0 - smoothstep(0.55, 0.75, r);                                      // 2 dot
	if (s < 6.5) return Band(max(q.x * 0.866 - p.y * 0.5, p.y), 0.45);                       // 6 triangle down: load
	if (s < 8.5) { float a = atan(p.y, p.x); return Band(r, 0.6 + 0.25 * cos(5.0 * a)); }    // 8 star: sacrifice
	return Band(max(q.x * 0.866 + p.y * 0.5, -p.y), 0.45);                                    // 12 triangle up: unload
}
float Fill(float d) { return 1.0 - smoothstep(-0.03, 0.04, d); }
float SegD(vec2 p, vec2 a, vec2 b) { vec2 e = b - a; return length(p - a - e * clamp(dot(p - a, e) / dot(e, e), 0.0, 1.0)); }
// a chevron pointing along +x of q: tip at cf + rise / 2, arms back to cf - rise / 2, +-half across; w the stroke width; the result is the signed distance to the stroke
float Chev(vec2 q, float cf, float rise, float hw, float w) {
	vec2 T = vec2(cf + rise * 0.5, 0.0), A = vec2(cf - rise * 0.5, hw), B = vec2(cf - rise * 0.5, -hw);
	return min(SegD(q, A, T), SegD(q, T, B)) - w * 0.5;
}
// path-decals item 1: command glyphs without an atlas cell, in the order panel's symbol language; p in -1..1, +y down
float Glyph(float s, vec2 p) {
	float r = length(p);
	vec2 q = abs(p);
	if (s < 108.5) {                                                                          // 108 nuke: trefoil
		float a = atan(p.y, p.x);
		float ring = Fill(max(0.2 - r, r - 0.85));
		return max(ring * step(0.0, cos(3.0 * a)), Fill(r - 0.17));
	}
	if (s < 109.5) { float a = atan(p.y, p.x); return Fill(r - (0.5 + 0.3 * cos(5.0 * a))); }  // 109 sacrifice: star
	if (s < 111.5) {                                                                          // 110 load (arrow down), 111 unload (up), onto a tray
		float dir = s < 110.5 ? 1.0 : -1.0;
		vec2 t = vec2(p.x, dir * p.y - 0.15);
		float head = max(q.x * 0.866 + (-t.y) * 0.5 - 0.1, t.y - 0.3);
		float shaft = max(q.x - 0.15, max(-0.6 - t.y, t.y - 0.0));
		return max(max(Fill(head), Fill(shaft)), Fill(max(abs(p.y - 0.8) - 0.1, q.x - 0.7)));
	}
	if (s < 112.5) {                                                                          // 112 ferry: two-way arrow
		return max(Fill(max(q.y - 0.1, q.x - 0.7)), Fill(max(q.y - (1.0 - q.x) * 0.9, 0.4 - q.x)));
	}
	return max(max(Fill(abs(r - 0.78) - 0.09), Fill(abs(r - 0.4) - 0.08)), Fill(r - 0.1));   // 113 teleport: two rings and a dot
}
void main() {
	gl_FragDepth = gl_FragCoord.z;
	float kind = vPar.y;
	vec3 c = vCol.rgb;
	float a = vCol.a;
	if (kind < 0.5) {
		float v = abs(vUV.y);
		if (abs(vShape.x - 100.0) < 0.5) {   // UI-153 v11 R21: every line kind is one flat translucent ribbon with brighter edges and an
			// arrow-shaped pulse running along it toward the next point (DESIGN: the edge, pulse and fringe shapes)
			float px = max(fwidth(v), 1e-4);
			float outer = clamp((1.0 - v) / px + 0.5, 0.0, 1.0);                     // one pixel of edge to nothing
			float edge = smoothstep(1.0 - vShape.w - px, 1.0 - vShape.w, v);        // the bright edge band, vShape.w of the half width
			float pulse = 0.0;
			if (vPar.z > 0.0) {
				const float PERIOD = 48.0, SPEED = 24.0, SWEEP = 0.14, BAND = 0.05;   // DESIGN: elmos between pulses, elmos a second, chevron sweep, band
				float f = fract((vUV.x - params.x * SPEED * vPar.z) / PERIOD);
				pulse = 1.0 - smoothstep(BAND, BAND + 0.03, abs(f - 0.5 - SWEEP * (1.0 - v)));   // a chevron, its point ahead at the centre line
			}
			float al = a * outer * (1.0 + 1.3 * edge + 1.1 * pulse);              // DESIGN: edges and pulse more opaque
			if (al < 0.004) discard;
			vec3 mc = mix(c, vec3(1.0), 0.35 * edge + 0.45 * pulse);               // DESIGN: and lighter
			fragColor = vec4(mc, min(al, 1.0));
			return;
		}
		if (vShape.y > 0.5 && vPar.w > 0.5) {   // R20, R21: the ferry is drawn as separate chevrons along its route (DESIGN: size and spacing)
			const float PERIOD = 40.0, SPEED = 10.0, SWEEP = 0.3, BAND = 0.12;
			float f = fract((vUV.x - params.x * SPEED * vPar.z) / PERIOD);
			float ch = 1.0 - smoothstep(BAND, BAND + 0.05, abs(f - 0.5 - SWEEP * (1.0 - v)));
			float al = a * ch * (1.0 - smoothstep(0.85, 1.0, v));
			if (al < 0.004) discard;
			fragColor = vec4(c, al);
			return;
		}
		if (vPar.w < 0.5 && vShape.y < 0.5) {   // path style: a plain line with a dark rim (as before)
			float edge = 1.0 - smoothstep(0.82, 1.0, v);
			fragColor = vec4(mix(c, c * 0.3, smoothstep(0.5, 0.9, v)), 0.8 * a * edge);
			return;
		}
		// ribbon (items 4, 5): a static soft-edged strip with a wide faint glow under it; patrol and attack-move a moving
		// arrow pattern, a ferry route larger and slower arrows (UI-153 v3 R4); nothing else animates
		float gw = vShape.w;
		float vc = v * gw;                                   // across, in strip half widths (1 = the strip's edge)
		float core = clamp((1.0 - vc) / max(fwidth(vc), 1e-4) + 0.5, 0.0, 1.0);   // item 1: solid, one pixel of edge
		float glow = 1.0 - smoothstep(1.0, gw, vc);
		glow *= glow;
		float shade = 0.0;   // no arrow pattern: every line body is solid
		float al = a * core + vShape.z * glow * (1.0 - core);
		if (al < 0.004) discard;
		// path-decals item 3: a soft band with a bright centreline; the arrow pattern lightens the colour
		float centre = 1.0 - smoothstep(0.0, 0.3, vc);
		vec3 lit = mix(c, vec3(1.0), 0.18 * centre + 0.4 * shade);
		fragColor = vec4(mix(c, lit, core), al);
	} else if (kind < 1.5) {            // marker: the order kind's button symbol (or a drawn shape), flat on the ground
		vec2 p = vUV.xy;
		float s = vShape.x;
		if (s > 119.5) {                     // owner 2026-11-18 (ORDER-DECALS.md): move 120, patrol 121, attack-move 122, ferry 123: a medium ring round bold chevrons
			// p in -1..1; f runs along the heading (the last leg arriving at the marker), l across it; the ferry never turns: its f is screen-up (texture v runs down)
			vec2 q = s > 122.5 ? vec2(-p.y, p.x) : vec2(dot(p, vHead), dot(p, vec2(-vHead.y, vHead.x)));
			float d = abs(length(p) - 0.81) - 0.085;
			if (s < 120.5) d = min(d, Chev(q, 0.0, 0.45, 0.48, 0.30));
			else if (s < 121.5) d = min(d, min(Chev(q, 0.34, 0.28, 0.41, 0.23), Chev(vec2(-q.x, q.y), 0.34, 0.28, 0.41, 0.23)));
			else if (s < 122.5) d = min(d, Chev(q, 0.0, 0.45, 0.48, 0.30));
			else d = min(d, min(Chev(q, 0.20, 0.34, 0.42, 0.25), Chev(q, -0.20, 0.34, 0.42, 0.25)));
			float m = Fill(d);
			float key = Fill(d - 0.045);
			if (key < 0.01) discard;
			gl_FragDepth = 0.0;
			fragColor = vec4(mix(vec3(0.03), c, m), a * key);
			return;
		}
		if (s > 107.5) {                     // the six glyphs the atlas lacks: drawn, white, no halo
			float m = clamp(Glyph(s, p), 0.0, 1.0);
			if (m < 0.01) discard;
			gl_FragDepth = 0.0;                  // cr-lines C: a waypoint glyph ignores the depth test, terrain never cuts it
			fragColor = vec4(c, a * m);
			return;
		}
		if (s > 99.5 && s < 100.5) {         // owner 2026-11-15: a queued move waypoint is a ring with a chevron along the path
			// reference geometry (units of 48 = the quad half side): ring radius 36; chevron (-11,-16) (11,0) (-11,16), turned to the
			// heading; stroke 1.5 x the reticle's (its stroke is 0.1 of its half size): 0.15 x the ring radius, full width
			vec2 q = vec2(dot(p, vHead), dot(p, vec2(-vHead.y, vHead.x))) * 48.0;
			float T = 0.15 * 36.0 * 0.5;
			float dr = abs(length(q) - 36.0);
			vec2 A = vec2(-11.0, -16.0), B = vec2(11.0, 0.0), C = vec2(-11.0, 16.0);
			vec2 e1 = B - A, e2 = C - B;
			float d1 = length(q - A - e1 * clamp(dot(q - A, e1) / dot(e1, e1), 0.0, 1.0));
			float d2 = length(q - B - e2 * clamp(dot(q - B, e2) / dot(e2, e2), 0.0, 1.0));
			float d = min(dr, min(d1, d2));
			float m = 1.0 - smoothstep(T - 0.8, T + 0.8, d);
			if (m < 0.01) discard;
			gl_FragDepth = 0.0;
			fragColor = vec4(c, a * m);
			return;
		}
		if (s > 99.5) {
			int i = clamp(int(s - 100.0 + 0.5), 0, 7);
			vec2 t = (ICON_O[i] + (p * 0.5 + 0.5) * atlas.z) / atlas.xy;
			vec4 tx = texture(icons, t);
			float m = tx.a * max(max(tx.r, tx.g), tx.b);
			if (m < 0.01) discard;               // item 1: white glyph, no halo
			gl_FragDepth = 0.0;                  // cr-lines C
			fragColor = vec4(c, a * m);
			return;
		}
		float m = clamp(Shape(s, p), 0.0, 1.0);
		float halo = clamp(Shape(s, p * 0.92), 0.0, 1.0) * 0.5;
		if (max(m, halo) < 0.01) discard;
		fragColor = vec4(mix(c * 0.2, c, m), a * max(m, halo));
	} else if (kind > 2.5) {            // aircraft tick: thin, fading towards the line above
		fragColor = vec4(c, a * 0.7 * (1.0 - 0.6 * vUV.x));
	} else {                            // arrowhead: full width at its base, a point at its tip
		float m = 1.0 - smoothstep((1.0 - vUV.z) - 0.1, 1.0 - vUV.z, abs(vUV.y));
		if (m < 0.01) discard;
		fragColor = vec4(c, a * m);
	}
}
)GLSL";

const char* const VS_SHADOW = R"GLSL(#version 430 core
%UBO%
//UNIT_DATA
layout(location = 0) in vec2 corner;  // the helper's unit quad: x along 0..1, y 0..1 (across, mapped to -1..1 below)
layout(location = 1) in vec4 p0;      // xyz, u0
layout(location = 2) in vec4 p1;      // xyz, u1
layout(location = 3) in vec4 col;
layout(location = 4) in vec4 par;     // width, kind, anim, follow
layout(location = 5) in vec4 ext;     // born (unused: no age fade), shape, style (1 ferry), key (+-(slot + 1): selected +)
layout(location = 6) in uvec4 instData;   // added by the helper's unitData
uniform vec4 params;                  // time, style (0 path, 1 ribbon), glow half width (x the strip's), hovered leg (R8)
uniform vec4 zoom;                    // least half width in elmos (1.5 screen pixels at the camera's zoom), base half width
uniform vec4 tune;                    // Options: width, opacity, animation speed (x 1)
uniform vec4 look;                    // hovered key, elmos per pixel (0: unknown), least and most marker half size (px)
uniform vec4 lineI;                   // line opacity: normal, selected, hovered (item 6: the only thing that changes it)
uniform vec4 glowI;                   // glow opacity: normal, selected, hovered (item 5)
uniform vec4 markI;                   // marker opacity: normal, selected, hovered (item 7)
uniform vec4 moveL;                   // UI-153 v10 R18 move line: body half width, total half width (elmos), opacity normal, selected
uniform vec4 moveC;                   // UI-153 v10 R18 move line: colour
out vec4 vCol;
out vec4 vShadow;
out vec4 vUV;
flat out vec4 vPar;
flat out vec4 vShape;                 // shape, style (1 ferry), glow opacity, glow half width
flat out vec2 vHead;                  // move waypoint decal: the path heading in the marker's own uv frame
const float EAT_R = 64.0;             // elmos: a unit this close to a piece's line eats the part it has passed
void main() {
	vec2 cn = vec2(corner.x, corner.y * 2.0 - 1.0);
	float ribbon = params.y;
	float grow = max(1.0, zoom.x / zoom.y);   // zoomed out: arrowheads keep a readable screen size
	// item 8: the least on-screen width scales with the line's own (group) width: a heavy line stays heavier far out
	float w = max(par.x * mix(0.4, 1.0, ribbon) * tune.x, zoom.x * max(1.0, par.x / zoom.y));
	if (look.y > 0.0 && par.y < 0.5) w = min(w, 4.000 * look.y);   // owner review 2026-11-13: a line strip is at most 4 px half width on screen, DESIGN
	// UI-153 v10 R18: a move leg's piece (ext.y 100) is a ground strip of the pack's width (no glow, no cap, no group growth), not under 1.5 px
	// UI-153 v11 R21, R22 (owner 2026-12-09: look like the original): every ribbon line piece of every kind (not the ferry, not a
	// marker) is the ground strip: a fixed ground width plus a few screen pixels of edge (PARITY:G0-ORDLINE order_lines.cg08.width_px_2160
	// fits 1272 / zoom + 2.4 px at 2160 lines: ground half moveL.x elmos, edge half moveL.y px at 2160 lines)
	bool mv = par.y < 0.5 && ext.z < 0.5 && (ribbon > 0.5 || abs(ext.y - 100.0) < 0.5);
	float lines2160 = (zoom.z > 0.0 ? zoom.z : 0.5) * (1440.0 / 2160.0);
	float eppNow = look.y > 0.0 ? look.y : zoom.x / 1.5;
	if (mv) w = max((moveL.x + moveL.y * lines2160 * eppNow) * tune.x, zoom.x);
	vec3 a = p0.xyz, b = p1.xyz;
	float u0 = p0.w;
	vec3 pos;
	vec2 uv;
	float key = abs(ext.w);
	float hov = (key > 0.5 && abs(key - look.x) < 0.5) ? 1.0 : 0.0;
	// UI-153 v5 R8: a hovered waypoint (params.w: its leg index, 0 = the unit hovered, whole line) lights the legs up to
	// it (ext.x: the leg index) and only its own marker; the rest keep their state
	if (hov > 0.5 && params.w > 0.5) {
		bool mark = abs(par.y - 1.0) < 0.5 || par.y > 2.5;
		hov = mark ? ((abs(ext.x - params.w) < 0.5 || ext.x < -0.5) ? 1.0 : 0.0) : (ext.x < params.w + 0.5 ? 1.0 : 0.0);
	}
	int state = hov > 0.5 ? 2 : (ext.w > 0.5 ? 1 : 0);
	float glowW = 1.0;
	if (abs(par.y - 1.0) < 0.5) {       // marker: a square of half side w round p0, flat on the ground, look.z to look.w px (UI-151)
		uv = vec2(cn.x * 2.0 - 1.0, cn.y);
		w = par.x * tune.x;              // item 8 / UI-153 R1: neither the state nor the unit count resizes a marker
		// Reference measurement 2026-11-13 (UI-153 v7): the icon is about 160 x 126 px at near zoom, 90-100 at mid, a dot at strategic (4K, UI scale 2;
		// half of that at UI scale 1), between a least and a most size. Our quad is about 1.8 x the visible art, so its half side in pixels at
		// 1440 lines is 47 * (0.207 / elmos per pixel) ^ 0.45: 47 near, 33 mid, 25 far (the mid shot read 20 px visible at ^0.75, target 30), scaled by lines / 1440, clamped to MARK_PX. DESIGN fit.
		if (look.y > 0.0) {
			float hs = (zoom.z > 0.0 ? zoom.z : 1.0);
			w = clamp(47.0 * hs * pow(0.207 / look.y, 0.45), look.z, look.w) * look.y;
		}
		// owner 2026-11-15: reclaim target markers (shape 106) at half size; the queue-head reclaim marker riding the unit is
		// not drawn (it showed as a yellow ring round the reclaimer and tinted the white reticle)
		if (abs(ext.y - 106.0) < 0.5) { w *= 0.5; if (par.w > 0.5) w = 0.0; }
		// path-decals item 1: the glyph faces the screen (camera right and up), standing on its point; texture v runs down
		// UI-153 v7 R14 (Reference answer 2026-11-13): the icon lies flat on the terrain like the line, upright on screen (its up is the
		// camera's up projected on the ground), so a tilted camera shows it shorter in depth
		vec3 camR = cameraViewInv[0].xyz, camU = cameraViewInv[1].xyz;
		vec2 gR = normalize(camR.xz + vec2(1e-5, 0.0)), gU = normalize(camU.xz + vec2(0.0, -1e-5));
		vec3 base = a;
		if (par.w > 0.5) {                 // the queue-head node of a single unit's chain rides the unit (path-lines-4 item 4)
			vec3 U = uni[instData.y].drawPos.xyz;
			base = vec3(U.x, a.y, U.z);
		}
		pos = base + vec3(gR.x * uv.x * w - gU.x * uv.y * w, 0.0, gR.y * uv.x * w - gU.y * uv.y * w);
		vec2 hd = b.xz - a.xz;             // a move marker carries its heading in p1 (owner 2026-11-15 waypoint decal)
		vHead = dot(hd, hd) > 1e-6 ? normalize(vec2(dot(hd, gR), -dot(hd, gU))) : vec2(1.0, 0.0);
	} else if (par.y > 2.5) {           // aircraft tick: a thin upright quad from p0 (ground) up to p1, across x or z (shape)
		uv = vec2(cn.x, cn.y);
		w = max(par.x, zoom.x * 0.5);
		pos = mix(a, b, cn.x);
		if (ext.y > 0.5) pos.z += w * cn.y; else pos.x += w * cn.y;
	} else {                            // ribbon piece or arrowhead: a to b, w to each side, in the ground plane
		if (par.y > 1.5) { w = par.x * grow * tune.x; a = b - (b - a) * grow; }   // arrowhead: grown about its tip
		else if (!mv && (ribbon > 0.5 || ext.z > 0.5)) glowW = params.z;          // item 5: room for the glow
		vec2 d = b.xz - a.xz;
		float len = max(length(d), 0.001);
		d /= len;
		bool eaten = false;
		if (par.w > 0.5) {              // eaten by its unit: the part behind it goes, the line starts at the unit
			vec3 U = uni[instData.y].drawPos.xyz;
			vec2 r = U.xz - a.xz;
			float s = dot(r, d);
			if (abs(r.x * d.y - r.y * d.x) < EAT_R && s > 0.0) {
				if (s >= len) { w = 0.0; }
				else { a = vec3(U.x, mix(a.y, b.y, s / len), U.z); u0 += s; eaten = true; d = normalize(b.xz - a.xz + 1e-4); }
			}
		}
		// path-lines-4 item 3: each ribbon piece reaches w past its ends, so a bend is a round join (no gap, no pinch)
		float reach = (!mv && ribbon > 0.5 && par.y < 0.5 && ext.z < 0.5) ? w : 0.0;   // R18: the translucent move line's pieces never overlap
		vec3 dd = vec3(d.x, 0.0, d.y) * reach;
		pos = mix(eaten ? a : a - dd, b + dd, cn.x);
		pos.xz += vec2(-d.y, d.x) * w * glowW * cn.y;
		uv = vec2(mix(u0, p1.w, cn.x), cn.y);
	}
	// path-decals item 2: the state sets the opacity (line 0.20 / 0.87 / 1, waypoint 0.267 / 0.533 / 1); waypoint glyphs are
	// white (item 1: no family tint)
	float I = (abs(par.y - 1.0) < 0.5 || par.y > 2.5) ? markI[state] : lineI[state];
	bool glyph = abs(par.y - 1.0) < 0.5 && ext.y > 99.5;
	// cr-lines A: the final alpha. A transport line (col.a < 1) is drawn at col.a (0.67) when normal and at the state's own
	// 0.87 / 1.0 when selected or hovered; every other line at the state's value (0.20 / 0.87 / 1.0)
	float A = (col.a < 0.999 && state == 0) ? col.a : I;
	if (abs(col.a - 0.5) < 0.01) A = I * 0.55;            // UI-153 v7 R16: a build leg is translucent (alpha 0.5 marks it), the ground shows through
	if (mv && abs(ext.y - 100.0) < 0.5) A = state == 2 ? lineI[2] : (state == 1 ? moveL.w : moveL.z);   // UI-153 v10 R18: the move line's selected and normal opacity
	vCol = vec4((mv && abs(ext.y - 100.0) < 0.5) ? moveC.rgb : col.rgb, A * tune.y);   // UI-153 v7 R14: the icon takes its line's family hue, not white; R18 the move line's colour
	vUV = vec4(uv, cn);
	// R21: the line pieces carry the moving arrow pulse (tune.z: the animation speed option; 0 stops it) and the ferry its chevrons
	vPar = vec4(w, par.y, ((mv || ext.z > 0.5) ? 1.0 : par.z * max(ribbon, step(0.5, ext.z))) * tune.z, ribbon);
	// R22: the bright edge, PARITY:G0-ORDLINE order_lines.cg08.edge_px_middle 2 to 3 px each side at 2160 lines, as a share of the half width
	float edgeShare = clamp(2.5 * lines2160 * eppNow / max(w, 1e-4), 0.05, 0.45);
	vShape = vec4(mv ? 100.0 : ext.y, ext.z, glowI[state] * tune.y, mv ? edgeShare : glowW);
	vShadow = shadowViewProj * vec4(pos, 1.0);
	gl_Position = cameraViewProj * vec4(pos, 1.0);
}
)GLSL";

const char* const FS_SHADOW = R"GLSL(#version 430 core
uniform vec4 params;
uniform sampler2D icons;              // the HUD icon atlas (item 7: the order's own button symbol)
uniform vec4 atlas;                   // atlas width, height, cell (px)
uniform vec4 moveL;                   // UI-153 v10 R18 move line: body half width, total half width (elmos), opacity normal, selected
in vec4 vCol;
in vec4 vShadow;
uniform sampler2DShadow shadowTex;
in vec4 vUV;
flat in vec4 vPar;
flat in vec4 vShape;
flat in vec2 vHead;
out vec4 fragColor;
const float SHADOW_DARK = 0.55;   // DESIGN: the share of the colour left inside terrain shadow
// atlas origins (px) of the button icons, by marker shape - 100 (the Lua ICON_ORDER): move, fight, attack, patrol,
// guard, repair, reclaim, capture
const vec2 ICON_O[8] = vec2[8](vec2(2.0, 2.0), vec2(102.0, 2.0), vec2(202.0, 2.0), vec2(302.0, 2.0),
	vec2(102.0, 52.0), vec2(2.0, 102.0), vec2(102.0, 102.0), vec2(202.0, 102.0));
// kinds with no button symbol keep a drawn shape: outlines LINE thick
const float LINE = 0.16;
float Band(float d, float at) { return 1.0 - smoothstep(LINE * 0.5, LINE * 0.5 + 0.08, abs(d - at)); }
float Shape(float s, vec2 p) {
	float r = length(p);
	vec2 q = abs(p);
	if (s < 0.5) return Band(r, 0.75);                                                        // 0 ring (ferry beacon)
	if (s < 1.5) return Band(q.x + q.y, 0.8);                                                 // 1 diamond (rally)
	if (s < 2.5) return 1.0 - smoothstep(0.55, 0.75, r);                                      // 2 dot
	if (s < 6.5) return Band(max(q.x * 0.866 - p.y * 0.5, p.y), 0.45);                       // 6 triangle down: load
	if (s < 8.5) { float a = atan(p.y, p.x); return Band(r, 0.6 + 0.25 * cos(5.0 * a)); }    // 8 star: sacrifice
	return Band(max(q.x * 0.866 + p.y * 0.5, -p.y), 0.45);                                    // 12 triangle up: unload
}
float Fill(float d) { return 1.0 - smoothstep(-0.03, 0.04, d); }
float SegD(vec2 p, vec2 a, vec2 b) { vec2 e = b - a; return length(p - a - e * clamp(dot(p - a, e) / dot(e, e), 0.0, 1.0)); }
// a chevron pointing along +x of q: tip at cf + rise / 2, arms back to cf - rise / 2, +-half across; w the stroke width; the result is the signed distance to the stroke
float Chev(vec2 q, float cf, float rise, float hw, float w) {
	vec2 T = vec2(cf + rise * 0.5, 0.0), A = vec2(cf - rise * 0.5, hw), B = vec2(cf - rise * 0.5, -hw);
	return min(SegD(q, A, T), SegD(q, T, B)) - w * 0.5;
}
// path-decals item 1: command glyphs without an atlas cell, in the order panel's symbol language; p in -1..1, +y down
float Glyph(float s, vec2 p) {
	float r = length(p);
	vec2 q = abs(p);
	if (s < 108.5) {                                                                          // 108 nuke: trefoil
		float a = atan(p.y, p.x);
		float ring = Fill(max(0.2 - r, r - 0.85));
		return max(ring * step(0.0, cos(3.0 * a)), Fill(r - 0.17));
	}
	if (s < 109.5) { float a = atan(p.y, p.x); return Fill(r - (0.5 + 0.3 * cos(5.0 * a))); }  // 109 sacrifice: star
	if (s < 111.5) {                                                                          // 110 load (arrow down), 111 unload (up), onto a tray
		float dir = s < 110.5 ? 1.0 : -1.0;
		vec2 t = vec2(p.x, dir * p.y - 0.15);
		float head = max(q.x * 0.866 + (-t.y) * 0.5 - 0.1, t.y - 0.3);
		float shaft = max(q.x - 0.15, max(-0.6 - t.y, t.y - 0.0));
		return max(max(Fill(head), Fill(shaft)), Fill(max(abs(p.y - 0.8) - 0.1, q.x - 0.7)));
	}
	if (s < 112.5) {                                                                          // 112 ferry: two-way arrow
		return max(Fill(max(q.y - 0.1, q.x - 0.7)), Fill(max(q.y - (1.0 - q.x) * 0.9, 0.4 - q.x)));
	}
	return max(max(Fill(abs(r - 0.78) - 0.09), Fill(abs(r - 0.4) - 0.08)), Fill(r - 0.1));   // 113 teleport: two rings and a dot
}
void main() {
	gl_FragDepth = gl_FragCoord.z;
	float kind = vPar.y;
	vec3 c = vCol.rgb;
	float a = vCol.a;
	if (kind < 0.5) {
		float v = abs(vUV.y);
		if (abs(vShape.x - 100.0) < 0.5) {   // UI-153 v11 R21: every line kind is one flat translucent ribbon with brighter edges and an
			// arrow-shaped pulse running along it toward the next point (DESIGN: the edge, pulse and fringe shapes)
			float px = max(fwidth(v), 1e-4);
			float outer = clamp((1.0 - v) / px + 0.5, 0.0, 1.0);                     // one pixel of edge to nothing
			float edge = smoothstep(1.0 - vShape.w - px, 1.0 - vShape.w, v);        // the bright edge band, vShape.w of the half width
			float pulse = 0.0;
			if (vPar.z > 0.0) {
				const float PERIOD = 48.0, SPEED = 24.0, SWEEP = 0.14, BAND = 0.05;   // DESIGN: elmos between pulses, elmos a second, chevron sweep, band
				float f = fract((vUV.x - params.x * SPEED * vPar.z) / PERIOD);
				pulse = 1.0 - smoothstep(BAND, BAND + 0.03, abs(f - 0.5 - SWEEP * (1.0 - v)));   // a chevron, its point ahead at the centre line
			}
			float al = a * outer * (1.0 + 1.3 * edge + 1.1 * pulse);              // DESIGN: edges and pulse more opaque
			if (al < 0.004) discard;
			vec3 mc = mix(c, vec3(1.0), 0.35 * edge + 0.45 * pulse);               // DESIGN: and lighter
			vec3 msc = vShadow.xyz / vShadow.w * 0.5 + 0.5;
			float msl = (msc.x > 0.0 && msc.x < 1.0 && msc.y > 0.0 && msc.y < 1.0) ? texture(shadowTex, msc) : 1.0;
			fragColor = vec4(mc * mix(SHADOW_DARK, 1.0, msl), min(al, 1.0));   // R10: it takes the ground's shadow
			return;
		}
		if (vShape.y > 0.5 && vPar.w > 0.5) {   // R20, R21: the ferry is drawn as separate chevrons along its route (DESIGN: size and spacing)
			const float PERIOD = 40.0, SPEED = 10.0, SWEEP = 0.3, BAND = 0.12;
			float f = fract((vUV.x - params.x * SPEED * vPar.z) / PERIOD);
			float ch = 1.0 - smoothstep(BAND, BAND + 0.05, abs(f - 0.5 - SWEEP * (1.0 - v)));
			float al = a * ch * (1.0 - smoothstep(0.85, 1.0, v));
			if (al < 0.004) discard;
			fragColor = vec4(c, al);
			return;
		}
		if (vPar.w < 0.5 && vShape.y < 0.5) {   // path style: a plain line with a dark rim (as before)
			float edge = 1.0 - smoothstep(0.82, 1.0, v);
			fragColor = vec4(mix(c, c * 0.3, smoothstep(0.5, 0.9, v)), 0.8 * a * edge);
			return;
		}
		// ribbon (items 4, 5): a static soft-edged strip with a wide faint glow under it; patrol and attack-move a moving
		// arrow pattern, a ferry route larger and slower arrows (UI-153 v3 R4); nothing else animates
		float gw = vShape.w;
		float vc = v * gw;                                   // across, in strip half widths (1 = the strip's edge)
		float core = clamp((1.0 - vc) / max(fwidth(vc), 1e-4) + 0.5, 0.0, 1.0);   // item 1: solid, one pixel of edge
		float glow = 1.0 - smoothstep(1.0, gw, vc);
		glow *= glow;
		float shade = 0.0;   // no arrow pattern: every line body is solid
		float al = a * core + vShape.z * glow * (1.0 - core);
		if (al < 0.004) discard;
		// path-decals item 3: a soft band with a bright centreline; the arrow pattern lightens the colour
		float centre = 1.0 - smoothstep(0.0, 0.3, vc);
		vec3 lit = mix(c, vec3(1.0), 0.18 * centre + 0.4 * shade);
		vec3 sc = vShadow.xyz / vShadow.w * 0.5 + 0.5;
		float sl = (sc.x > 0.0 && sc.x < 1.0 && sc.y > 0.0 && sc.y < 1.0) ? texture(shadowTex, sc) : 1.0;
		fragColor = vec4(mix(c, lit, core) * mix(SHADOW_DARK, 1.0, sl), al);
	} else if (kind < 1.5) {            // marker: the order kind's button symbol (or a drawn shape), flat on the ground
		vec2 p = vUV.xy;
		float s = vShape.x;
		if (s > 119.5) {                     // owner 2026-11-18 (ORDER-DECALS.md): move 120, patrol 121, attack-move 122, ferry 123: a medium ring round bold chevrons
			// p in -1..1; f runs along the heading (the last leg arriving at the marker), l across it; the ferry never turns: its f is screen-up (texture v runs down)
			vec2 q = s > 122.5 ? vec2(-p.y, p.x) : vec2(dot(p, vHead), dot(p, vec2(-vHead.y, vHead.x)));
			float d = abs(length(p) - 0.81) - 0.085;
			if (s < 120.5) d = min(d, Chev(q, 0.0, 0.45, 0.48, 0.30));
			else if (s < 121.5) d = min(d, min(Chev(q, 0.34, 0.28, 0.41, 0.23), Chev(vec2(-q.x, q.y), 0.34, 0.28, 0.41, 0.23)));
			else if (s < 122.5) d = min(d, Chev(q, 0.0, 0.45, 0.48, 0.30));
			else d = min(d, min(Chev(q, 0.20, 0.34, 0.42, 0.25), Chev(q, -0.20, 0.34, 0.42, 0.25)));
			float m = Fill(d);
			float key = Fill(d - 0.045);
			if (key < 0.01) discard;
			gl_FragDepth = 0.0;
			fragColor = vec4(mix(vec3(0.03), c, m), a * key);
			return;
		}
		if (s > 107.5) {                     // the six glyphs the atlas lacks: drawn, white, no halo
			float m = clamp(Glyph(s, p), 0.0, 1.0);
			if (m < 0.01) discard;
			gl_FragDepth = 0.0;                  // cr-lines C: a waypoint glyph ignores the depth test, terrain never cuts it
			fragColor = vec4(c, a * m);
			return;
		}
		if (s > 99.5 && s < 100.5) {         // owner 2026-11-15: a queued move waypoint is a ring with a chevron along the path
			// reference geometry (units of 48 = the quad half side): ring radius 36; chevron (-11,-16) (11,0) (-11,16), turned to the
			// heading; stroke 1.5 x the reticle's (its stroke is 0.1 of its half size): 0.15 x the ring radius, full width
			vec2 q = vec2(dot(p, vHead), dot(p, vec2(-vHead.y, vHead.x))) * 48.0;
			float T = 0.15 * 36.0 * 0.5;
			float dr = abs(length(q) - 36.0);
			vec2 A = vec2(-11.0, -16.0), B = vec2(11.0, 0.0), C = vec2(-11.0, 16.0);
			vec2 e1 = B - A, e2 = C - B;
			float d1 = length(q - A - e1 * clamp(dot(q - A, e1) / dot(e1, e1), 0.0, 1.0));
			float d2 = length(q - B - e2 * clamp(dot(q - B, e2) / dot(e2, e2), 0.0, 1.0));
			float d = min(dr, min(d1, d2));
			float m = 1.0 - smoothstep(T - 0.8, T + 0.8, d);
			if (m < 0.01) discard;
			gl_FragDepth = 0.0;
			fragColor = vec4(c, a * m);
			return;
		}
		if (s > 99.5) {
			int i = clamp(int(s - 100.0 + 0.5), 0, 7);
			vec2 t = (ICON_O[i] + (p * 0.5 + 0.5) * atlas.z) / atlas.xy;
			vec4 tx = texture(icons, t);
			float m = tx.a * max(max(tx.r, tx.g), tx.b);
			if (m < 0.01) discard;               // item 1: white glyph, no halo
			gl_FragDepth = 0.0;                  // cr-lines C
			fragColor = vec4(c, a * m);
			return;
		}
		float m = clamp(Shape(s, p), 0.0, 1.0);
		float halo = clamp(Shape(s, p * 0.92), 0.0, 1.0) * 0.5;
		if (max(m, halo) < 0.01) discard;
		fragColor = vec4(mix(c * 0.2, c, m), a * max(m, halo));
	} else if (kind > 2.5) {            // aircraft tick: thin, fading towards the line above
		fragColor = vec4(c, a * 0.7 * (1.0 - 0.6 * vUV.x));
	} else {                            // arrowhead: full width at its base, a point at its tip
		float m = 1.0 - smoothstep((1.0 - vUV.z) - 0.1, 1.0 - vUV.z, abs(vUV.y));
		if (m < 0.01) discard;
		fragColor = vec4(c, a * m);
	}
}
)GLSL";

} // namespace

const char* RibbonVS(bool shadow) { return shadow ? VS_SHADOW : VS_PLAIN; }
const char* RibbonFS(bool shadow) { return shadow ? FS_SHADOW : FS_PLAIN; }

} // namespace OrderLinesRibbons
} // namespace KT1

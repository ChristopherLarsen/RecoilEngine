/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the ribbon and body shaders, as the project's LuaRules/cfx_ribbons_gl4.lua has them (LUA-FREE D03;
// the step rate, a literal there, is the uniform simFps). Included by FxRender.cpp only.

#ifndef KT1_FX_SHAPE_SHADERS_H
#define KT1_FX_SHAPE_SHADERS_H

namespace KT1::FxDraw {

inline constexpr const char* RIBBON_VS = R"(#version 330
layout (location = 0) in vec2 corner;      // x: 0 at p0, 1 at p1; y: -1..1 across
layout (location = 1) in vec4 p0t;         // p0, its time (s)
layout (location = 2) in vec4 p1t;         // p1, its time
layout (location = 3) in vec4 shape;       // width at birth, width at the end of life, life (s), u at p0 (elmos)
layout (location = 4) in vec4 color;
layout (location = 5) in vec2 extra;       // x: length of the head drawn on from this history segment (elmos); y: the segment's own least width (reference pixels)
uniform float simFps;
uniform mat4 viewProj;
uniform vec3 camPos;
uniform float now;
uniform float tile;
uniform float pxWorld;                     // elmos per screen pixel at one elmo from the eye (2 tan(fov/2) / view height)
uniform float minPx;                       // the pool's minimum on-screen width in pixels (1: a line; a look may ask for more)
uniform float refPixel;                    // elmos per pixel of a 1080-line view at one elmo from the eye
uniform float cap;                         // > 0: a soft front end (the newest stretch narrows and fades to the shot); 0: a square end
uniform float simT;                        // the current sim frame's time (s): a segment laid in it is the newest
uniform float head;                        // 1: a heads pool (each ribbon's stretch from its last point to the shot): its end is the tip
out vec2 vUV;
out vec4 vColor;
out float vAge;
out vec2 vTip;                             // distance to the ribbon's tip, length of the front taper (0: none), elmos
void main() {
	float life = max(shape.z, 0.001);
	if (now - p1t.w >= life) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
	vec3 a = p0t.xyz, b = p1t.xyz;
	// The tail ends where the ribbon's life does, inside the segment: a segment (a sim frame of flight, longer than a short ribbon)
	// no longer vanishes whole at once, which left a square back end (owner 2026-11-26: "chopped in half"; L11517).
	float dt = p1t.w - p0t.w;
	float f0 = dt > 1e-5 ? clamp((now - life - p0t.w) / dt, 0.0, 1.0) : 0.0;
	float len0 = length(b - a);
	float spd = dt > 1e-5 ? len0 / dt : 0.0;   // elmos per second along this segment
	a = mix(a, b, f0);
	float t0 = mix(p0t.w, p1t.w, f0);
	float t = mix(t0, p1t.w, corner.x);
	float age = clamp((now - t) / life, 0.0, 1.0);
	vec3 p = mix(a, b, corner.x);
	vec3 d = b - a;
	float len = length(d);
	vec3 dir = len > 0.001 ? d / len : vec3(0.0, 1.0, 0.0);
	vec3 side = cross(dir, camPos - p);
	side = length(side) > 0.0001 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	float w = mix(shape.x, shape.y, sqrt(age));
	// at least one pixel wide on screen: a thinner ribbon is drawn one pixel wide and fainter by the same share (it stays a line, not
	// a flicker; 200 thin streaks still read as separate shots)
	float wOne = 0.5 * pxWorld * length(camPos - p);
	float wDraw = max(w, wOne);
	vUV = vec2((shape.w + f0 * len0 + corner.x * len) / tile, corner.y * 0.5 + 0.5);
	// fainter by that share, but never below 0.6 of the colour (DESIGN 2026-11-24): the original draws its thinnest tracers (pack T1D class B,
	// 0.04 elmo) as a solid line at the middle band (P2 sheet); at the old full share they were 2 % bright, i.e. gone
	vColor = vec4(color.rgb, color.a * max(0.6, w / max(wDraw, 1e-4)));
	w = max(max(wDraw, wOne * minPx), 0.5 * extra.y * refPixel * length(camPos - p));   // a look's or a part's minimum on-screen size (VFX pilot 2026-11-25): wider, not fainter
	// The front taper goes by the distance to the ribbon's tip and is worked out per fragment, so it is the same point whether the tip is
	// on the head (the stretch drawn since the last step) or that head is still too short and the taper reaches back into the history.
	bool newest = p1t.w > simT - 0.5 / simFps;
	vTip = cap > 0.0 && (head > 0.5 || newest || extra.x > 0.0) ? vec2(extra.x + (1.0 - corner.x) * len, max(cap * w, 1e-5)) : vec2(1.0, 0.0);
	if (cap > 0.0 && spd > 0.0) {              // the back end likewise: narrow and faint over cap x w before the ribbon's life ends
		float k = smoothstep(0.0, max(cap * w, 1e-5), (life - (now - t)) * spd);
		w *= mix(0.3, 1.0, k);
		vColor.a *= mix(0.15, 1.0, k);
	}
	vAge = age;
	gl_Position = viewProj * vec4(p + side * corner.y * w, 1.0);
}
)";

inline constexpr const char* RIBBON_HOT_FS = R"(#version 330
uniform sampler2D tex;
uniform int strip;
uniform float fade;                        // the pool's fade over life
in vec2 vUV;
in vec4 vColor;
in float vAge;
in vec2 vTip;
float Tip() { return vTip.y > 0.0 ? smoothstep(0.0, vTip.y, vTip.x) : 1.0; }     // 0 at the shot, 1 where the strip is whole
out vec4 frag;
void main() {
	float tip = Tip(), across = (vUV.y - 0.5) / mix(0.3, 1.0, tip) + 0.5;
	if (across < 0.0 || across > 1.0) discard;
	vec2 coord = vec2(fract(vUV.x), across);
	vec4 ink = textureLod(tex, strip == 0 ? coord : coord.yx, 0.0);
	// Additive artwork has opaque black margins. Use its intensity, never the rectangle's alpha.
	float s = strip == 2 ? max(ink.r, max(ink.g, ink.b)) : ink.a;
	if (strip != 0) s *= 1.0 - smoothstep(0.55, 1.0, abs(across * 2.0 - 1.0));
	float a = s * vColor.a * mix(0.15, 1.0, tip) * pow(max(1.0 - vAge, 0.0), fade);
	if (a < 0.003) discard;
	vec3 c = mix(vColor.rgb, vec3(1.0, 0.97, 0.9), s * s * (1.0 - vAge) * (strip == 0 ? 0.6 : 0.18));   // white-hot along the centre line, near the shot
	frag = vec4(c * a, a);
}
)";

inline constexpr const char* RIBBON_SMOKE_FS = R"(#version 330
uniform sampler2D tex;
in vec2 vUV;
in vec4 vColor;
in float vAge;
in vec2 vTip;
float Tip() { return vTip.y > 0.0 ? smoothstep(0.0, vTip.y, vTip.x) : 1.0; }     // 0 at the shot, 1 where the strip is whole
out vec4 frag;
void main() {
	float tip = Tip(), across = (vUV.y - 0.5) / mix(0.3, 1.0, tip) + 0.5;
	if (across < 0.0 || across > 1.0) discard;
	float s = textureLod(tex, vec2(fract(vUV.x - vAge * 0.15), across), 0.0).a;    // the noise drifts a little as the smoke ages
	float a = s * vColor.a * mix(0.15, 1.0, tip) * pow(1.0 - vAge, 1.2) * min(vAge * 12.0 + 0.15, 1.0);  // thin at the motor, then full, then gone
	if (a < 0.004) discard;
	frag = vec4(vColor.rgb * (0.8 + 0.35 * s) * (1.0 - 0.2 * vAge), a);
}
)";

inline constexpr const char* BODY_VS = R"(#version 330
layout (location = 0) in vec2 corner;
layout (location = 1) in vec4 posLen;      // position, length
layout (location = 2) in vec4 dirWid;      // direction, width
layout (location = 3) in vec4 pulse;       // phase (0..1), amplitude, rate (per second; 0: the pool's), speed (elmos per frame)
layout (location = 4) in vec4 color;
uniform float simFps;
uniform mat4 viewProj;
uniform vec3 camPos;
uniform vec3 camRight;
uniform vec3 camUp;
uniform float now;
uniform float pulseHz;
uniform float since;                      // seconds since the bodies were written (a game frame): each is carried along its velocity
uniform int facing;                       // 0: along the velocity (capsule), 1: camera-facing (glow)
out vec2 vUV;
out vec4 vColor;
void main() {
	vec3 p = posLen.xyz + dirWid.xyz * pulse.w * since * simFps;
	float k = 1.0 + pulse.y * sin(6.2832 * (now * (pulse.z > 0.0 ? pulse.z : pulseHz) + pulse.x));
	vec3 off;
	if (facing == 1) {
		off = (camRight * corner.x + camUp * corner.y) * dirWid.w * 0.5 * k;
	} else {
		vec3 dir = dirWid.xyz;
		vec3 side = cross(dir, camPos - p);
		side = length(side) > 0.0001 ? normalize(side) : camRight;
		off = dir * corner.x * posLen.w * 0.5 + side * corner.y * dirWid.w * 0.5;
	}
	vUV = corner * 0.5 + 0.5;
	vColor = vec4(color.rgb, color.a * (facing == 1 ? (0.85 + 0.15 * k) : 1.0));
	gl_Position = viewProj * vec4(p + off, 1.0);
}
)";

inline constexpr const char* BODY_CAPSULE_FS = R"(#version 330
uniform sampler2D tex;
in vec2 vUV;
in vec4 vColor;
out vec4 frag;
void main() {
	float a = texture(tex, vUV).a * vColor.a;
	if (a < 0.02) discard;
	float rim = smoothstep(0.25, 0.5, abs(vUV.y - 0.5));                          // a lighter edge, so the body reads against dark ground
	frag = vec4(vColor.rgb * (1.0 + 1.2 * rim), a);
}
)";

inline constexpr const char* BODY_GLOW_FS = R"(#version 330
uniform sampler2D tex;
in vec2 vUV;
in vec4 vColor;
out vec4 frag;
void main() {
	float s = texture(tex, vUV).a;
	float a = s * vColor.a;
	if (a < 0.003) discard;
	vec3 c = mix(vColor.rgb, vec3(1.0, 0.98, 0.92), smoothstep(0.55, 1.0, s));
	frag = vec4(c * a, a);
}
)";

} // namespace KT1::FxDraw

#endif

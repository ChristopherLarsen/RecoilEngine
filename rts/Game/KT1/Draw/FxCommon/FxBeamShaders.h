/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the beam shaders, as the project's LuaRules/cfx_beams_gl4.lua has them (LUA-FREE D15). Included by
// FxBeamRender.cpp only.

#ifndef KT1_FX_BEAM_SHADERS_H
#define KT1_FX_BEAM_SHADERS_H

namespace KT1::FxDraw {

inline constexpr const char* BEAM_VS = R"(#version 330
layout (location = 0) in vec2 corner;    // x: 0..1 along, y: -1..1 across
layout (location = 1) in vec4 startW;    // start xyz, width
layout (location = 2) in vec4 endPhase;  // end xyz, phase
layout (location = 3) in vec4 color;
layout (location = 4) in vec4 params;    // flow, orbs (textured: which texture), form, unused
uniform mat4 viewProj;
uniform vec3 camPos;
uniform vec3 camRight;
uniform vec3 camUp;
uniform float now;
out vec2 vTex;
out vec2 vUV;
flat out vec4 vColor;
flat out vec4 vParams;
flat out float vPhase;
void main() {
	vec3 s = startW.xyz, e = endPhase.xyz;
	vec3 p = mix(s, e, corner.x);
	vec3 axis = e - s;
	vec3 toCam = camPos - p;
	vec3 side = cross(axis, toCam);
	side = length(side) > 0.0001 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	float w = startW.w;
	int form = int(params.z + 0.5);
	if (form == 2) w *= mix(0.35, 2.8, corner.x);                     // grey spray: a cone from the build arm
	vec3 at = p + side * corner.y * w;
	float across = corner.y * 0.5 + 0.5;
	float cell = floor(endPhase.w * 4.0 + 0.5);
	vec2 slot = vec2(mod(cell, 2.0), floor(cell / 2.0));
	vTex = vec2(corner.x, across);
	if (form == 5) vTex.x = corner.x * length(axis) / (16.0 * max(w, 0.01)) - now * params.x + endPhase.w;   // tiles of 8 to 1
	if (form == 6) vTex = (slot + vec2(corner.x, across)) * 0.5;
	if (form == 7) {                                                   // a square facing the camera, a little toward it
		at = s + camRight * (corner.x * 2.0 - 1.0) * w + camUp * corner.y * w + normalize(camPos - s) * w * 0.5;
		vTex = vec2(corner.x, 1.0 - across);
		if (params.y > 1.5) vTex = (slot + vTex) * 0.5;                  // the plasma sheet
	}
	gl_Position = viewProj * vec4(at, 1.0);
	vUV = corner;
	vColor = color;
	vParams = vec4(params.x, params.y, max(length(axis), 1.0), params.z);
	vPhase = endPhase.w;
}
)";

// Forms (params.z): 0 plain line (the rising band), 1 lattice (Human), 2 spray (The Grey), 3 silk (Arachnid), 4 flow
// (Hadean); gamedata/fx_build_logic.lua L.FORMS. The colour, the flow direction and the orbs are the task's in every form.
// Textured (the textures are white with their brightness in alpha): 5 a faction's construction beam, 6 a spark, 7 a sprite
// (params.y: 0 glow, 1 ring, 2 plasma).
inline constexpr const char* BEAM_FS = R"(#version 330
in vec2 vUV;
flat in vec4 vColor;
flat in vec4 vParams;
flat in float vPhase;
uniform float now;
uniform sampler2D tex0;
uniform sampler2D tex1;
uniform sampler2D tex2;
uniform sampler2D tex3;
uniform sampler2D tex4;
uniform sampler2D tex5;
uniform sampler2D tex6;
uniform sampler2D tex7;
in vec2 vTex;
out vec4 frag;
float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float line(float v, float at, float k) { float d = v - at; return exp(-d * d * k); }
void main() {
	float x = vUV.x, v = vUV.y;
	float flow = vParams.x, len = vParams.z;
	int form = int(vParams.w + 0.5);
	if (form >= 5) {
		int which = form == 5 ? int(vParams.y + 0.5) : (form == 6 ? 4 : 5 + int(vParams.y + 0.5));
		// One mask per fragment. Each primitive has a flat texture selector.
		float m;
		if      (which == 0) m = texture(tex0, vTex).a;
		else if (which == 1) m = texture(tex1, vTex).a;
		else if (which == 2) m = texture(tex2, vTex).a;
		else if (which == 3) m = texture(tex3, vTex).a;
		else if (which == 4) m = texture(tex4, vTex).a;
		else if (which == 5) m = texture(tex5, vTex).a;
		else if (which == 6) m = texture(tex6, vTex).a;
		else                 m = texture(tex7, vTex).a;
		// DESIGN: preserve the faction mask. A travelling concentration of
		// energy runs along it, with a fine continuous filament for Human welds.
		float white = 0.18;
		if (form == 5) {
			float wave = fract(vTex.x);
			float packet = 1.0 - smoothstep(0.0, 0.21, abs(wave - 0.5));
			float thread = which == 0 ? line(v, 0.0, 75.0) : 0.0;
			m = (m * (0.60 + 0.21 * packet) + 0.12 * thread) * smoothstep(0.0, 0.03, x);
			white = 0.10 + 0.18 * packet;
		} else if (form == 6) {
			m *= mix(0.35, 1.0, x);   // tip brighter than the trailing end
		}
		vec3 lit = mix(vColor.rgb, vec3(1.0), white * smoothstep(0.6, 1.0, m));
		frag = vec4(lit * m * vColor.a, m * vColor.a);
		return;
	}
	float along = x * len;                                              // elmos from the start
	float t = now * flow;
	float core, a;
	if (form == 1) {                                                    // lattice: two rails, cross bars, stepped pulses
		core = max(line(v, -0.6, 60.0), line(v, 0.6, 60.0));
		float bar = step(fract(along / 12.0 + vPhase), 0.12) * step(abs(v), 0.62);
		float d = fract(along / 24.0 - t * 1.6 + vPhase);
		float pulse = step(d, 0.25);                                      // hard-edged: a block of light steps along
		a = 0.4 * core + 0.35 * bar + 0.6 * pulse * max(core, bar);
	} else if (form == 2) {                                             // spray: a soft cone, specks of material, rings
		core = exp(-v * v * 2.5);
		vec2 cell = vec2(floor(along / 3.0 - t * 9.0), floor(v * 6.0));
		float speck = step(0.82, hash(cell + vec2(floor(vPhase * 97.0), 0.0)));
		float ring = 1.0 - smoothstep(0.0, 0.12, abs(fract(along / 18.0 - t * 1.4 + vPhase) - 0.5));
		a = 0.25 * core + 0.9 * speck * core + 0.45 * ring * core;
		core = max(core, speck);
	} else if (form == 3) {                                             // silk: three fine threads that sag and sway
		float sway = 0.15 * sin(now * 1.3 + vPhase * 6.2831) * sin(3.14159 * x);
		float sag = 0.25 * sin(3.14159 * x);
		core = max(line(v, -0.55 + sag + sway, 140.0), max(line(v, sag * 0.6 - sway, 140.0), line(v, 0.55 + sag * 0.3 + sway, 140.0)));
		float bead = 1.0 - smoothstep(0.0, 0.08, abs(fract(along / 16.0 - t * 2.0 + vPhase) - 0.5));
		a = 0.55 * core + 0.7 * bead * core;
	} else if (form == 4) {                                             // flow: a lumpy molten ribbon, globs
		float wob = 0.3 * sin(along / 14.0 - now * 2.0 + vPhase * 6.2831);
		float thick = 0.75 + 0.25 * sin(along / 9.0 + vPhase * 4.0);
		float dv = (v - wob) / thick;
		core = exp(-dv * dv * 3.0);
		float g = fract(along / 30.0 - t * 1.1 + vPhase) - 0.5;
		float glob = exp(-g * g * 90.0 - dv * dv * 1.5);
		a = 0.5 * core + 0.8 * glob;
		core = max(core, glob);
	} else {                                                            // plain line, pulses streaming (0: the band)
		core = exp(-v * v * 5.0);
		a = 0.45 * core;
		if (flow != 0.0) {
			float d = fract(along / 22.0 - t * 2.2 + vPhase);
			float pulse = smoothstep(0.0, 0.2, d) * (1.0 - smoothstep(0.35, 0.6, d));
			a += 0.75 * core * pulse;
		}
	}
	// a near-white core inside the task colour, and a flare where the beam meets the target and a smaller one at the emitter
	float whiteCore = exp(-v * v * 18.0) * 0.55 * a;
	float fe = (x - 0.97) * len / 14.0, fs = x * len / 8.0;
	float flare = exp(-fe * fe - v * v * 1.2) + 0.5 * exp(-fs * fs - v * v * 1.5);
	vec3 c = mix(vColor.rgb, vec3(1.0), 0.65) * whiteCore + vColor.rgb * (a + 0.6 * flare);
	a = a + 0.4 * flare;
	if (vParams.y > 0.5) {                                              // resource orbs flowing home (reclaim), every form
		float o = fract(along / 48.0 - now * flow * 0.9 + vPhase * 1.7);
		float dx = (o - 0.5) * 48.0 / 3.0;
		float orb = exp(-dx * dx - v * v * 2.5);
		c += vec3(1.0, 0.9, 0.6) * orb;
		a += orb;
	}
	float ends = smoothstep(0.0, 0.04, x) * (1.0 - smoothstep(0.96, 1.0, x));
	frag = vec4(c * vColor.a * ends, a * vColor.a * ends);
}
)";

} // namespace KT1::FxDraw

#endif

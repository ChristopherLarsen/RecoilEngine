/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the shaders of SiteFloor.cpp, the only file that includes them beside their test.

#ifndef KT1_SITE_FLOOR_SHADERS_H
#define KT1_SITE_FLOOR_SHADERS_H

namespace KT1::FxBuild {

inline constexpr const char* SITE_FLOOR_VS = R"(#version 330
layout (location = 0) in vec2 corner;
layout (location = 1) in vec4 place;    // x, z, half sizes
layout (location = 2) in vec4 state;    // height of the fire, the model's height, built, look
layout (location = 3) in vec4 turn;     // sine, cosine, round, seed
layout (location = 4) in vec4 ink;      // the line's colour, race
uniform mat4 viewProj;
uniform sampler2D heightTex;
uniform vec2 mapSize;
uniform vec4 eye;                       // the camera; w: how far to it the ground may hide the pattern, a share of the way
out vec2 at;                            // from the middle, in the site's own axes, elmos
flat out vec4 vPlace, vState, vTurn, vInk;
out vec4 depths;                        // z and w of the point, and of the one that much nearer
void main() {
	vec2 reach = place.zw * 1.3 + 2.0;
	at = corner * reach;
	vec2 xz = place.xy + vec2(turn.y * at.x + turn.x * at.y, turn.y * at.y - turn.x * at.x);
	vec2 hs = vec2(textureSize(heightTex, 0));
	vec2 huv = clamp(xz / mapSize, 0.0, 1.0) * (hs - 1.0) / hs + 0.5 / hs;
	// a pool is level, and the ground shows where it is higher; on a factory's pad the unit's own height counts
	float y = turn.z > 0.5 ? state.x : max(texture(heightTex, huv).r, state.x);
	vec3 p = vec3(xz.x, y + 0.3, xz.y);
	gl_Position = viewProj * vec4(p, 1.0);
	depths = vec4(gl_Position.zw, (viewProj * vec4(mix(p, eye.xyz, eye.w), 1.0)).zw);
	vPlace = place, vState = state, vTurn = turn, vInk = ink;
}
)";

inline constexpr const char* SITE_FLOOR_FS = R"(#version 330
in vec2 at;
flat in vec4 vPlace, vState, vTurn, vInk;
in vec4 depths;
uniform float now;
uniform sampler2D groundDepth;          // the ground alone, as it was drawn
uniform vec4 window;                    // the view's corner; window depth of one clip depth; 1: groundDepth is there
out vec4 frag;
float cell(ivec3 p) {
	uint h = (uint(p.x) * 1597334677u) ^ (uint(p.y) * 3812015801u) ^ (uint(p.z) * 2798796415u);
	h = (h ^ (h >> 15u)) * 2246822519u;
	return float((h ^ (h >> 13u)) >> 16u) / 65535.0;
}
float value(vec3 p) {
	ivec3 i = ivec3(floor(p)) + 64;
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	vec4 x = mix(vec4(cell(i), cell(i + ivec3(0, 1, 0)), cell(i + ivec3(0, 0, 1)), cell(i + ivec3(0, 1, 1))),
		vec4(cell(i + ivec3(1, 0, 0)), cell(i + ivec3(1, 1, 0)), cell(i + ivec3(1, 0, 1)), cell(i + ivec3(1, 1, 1))), f.x);
	vec2 y = mix(x.xz, x.yw, f.y);
	return mix(y.x, y.y, f.z);
}
float noise(vec3 p, float width) {      // an octave too fine to see is left out
	float sum = 0.5 * value(p);
	sum += 0.3 * (width * 2.1 < 1.0 ? value(p * 2.1 + 7.0) : 0.5);
	return sum + 0.2 * (width * 4.3 < 1.0 ? value(p * 4.3 + 13.0) : 0.5);
}
const vec3 INK[4] = vec3[4](vec3(1.0, 0.03, 0.01), vec3(1.0, 0.40, 0.014), vec3(0.03, 0.68, 0.62), vec3(1.0, 0.155, 0.012));
const vec3 PALE[4] = vec3[4](vec3(1.0, 0.45, 0.35), vec3(1.0, 0.80, 0.35), vec3(0.45, 1.0, 0.95), vec3(1.0, 0.55, 0.16));
vec3 heat(float h) {
	int f = clamp(int(vInk.w + 0.5), 0, 3);
	h = clamp(h, 0.0, 1.0);
	return INK[f] * 2.9 * h * h + PALE[f] * 2.6 * pow(h, 6.0);
}
// The ground is drawn from fewer corners the farther it is, and may so stand a little over its true height: the pattern lies on
// the ground that is seen. What stands in front of the ground still hides it
float depth() {
	float own = gl_FragCoord.z, slope = fwidth(own);
	if (window.w < 0.5 || vTurn.z > 0.5) return own;
	float seen = texelFetch(groundDepth, ivec2(gl_FragCoord.xy - window.xy), 0).r - 2.0 * slope;
	float least = own + (depths.z / depths.w - depths.x / depths.y) * window.z;
	return seen < own && seen >= least ? seen : own;
}
void main() {
	gl_FragDepth = depth();
	float built = vState.z, px = max(fwidth(at.x), fwidth(at.y));
	vec2 half_ = vPlace.zw, q = abs(at);
	float least = min(half_.x, half_.y);
	bool circle = vTurn.z > 0.5;
	// how far out of the site's edge, elmos
	float edge = circle ? (length(at / half_) - 1.0) * least : max(q.x - half_.x, q.y - half_.y);
	float live = (1.0 - smoothstep(0.95, 1.0, built)) * smoothstep(0.0, 0.01, built);
	vec3 light = vec3(0.0);             // linear
	float hides = 0.0;

	if (int(vState.w + 0.5) == 1) {     // a pool of fire
		float cells = 9.0 / clamp(vState.y, 10.0, 40.0), width = px * cells, t = mod(now, 512.0);
		vec3 p = vec3(at * cells + vTurn.w, t * 0.25);
		float lump = width < 1.0 ? noise(p, width) : 0.5;
		float d = edge + least * smoothstep(0.86, 1.0, built) * 0.55 + (lump - 0.5) * least * 0.30 + least * (circle ? 0.0 : 0.05);
		float inside = smoothstep(least * 0.05, -least * 0.05, d) * smoothstep(0.0, 0.05, built) * (1.0 - smoothstep(0.90, 1.0, built));
		if (inside > 0.0) {
			float c = width < 1.0 ? noise(vec3(at * cells + lump * 1.5 + vTurn.w, t * 0.16 + 31.0), width) : 0.5;
			// far off the veins are as wide as a pixel: their mean light in place of a shimmer
			float vein = mix(smoothstep(0.11, 0.0, abs(c - 0.5)), 0.45, smoothstep(0.35, 1.0, width));
			light += heat(0.20 + 0.70 * vein) * inside;
			hides = 0.97 * inside;
		}
		float scorch = smoothstep(least * 0.30, 0.0, d) * (1.0 - inside) * live;
		hides = max(hides, 0.6 * scorch);
		light += heat(0.5) * smoothstep(least * 0.10, 0.0, abs(d)) * live * 0.6;
	}
	if (int(vState.w + 0.5) == 2) {     // poured: the ground under it is hot at first, then only dark
		float lump = px * 0.4 < 1.0 ? noise(vec3(at * 9.0 / clamp(vState.y, 10.0, 40.0) + vTurn.w, 1.0), px * 0.4) - 0.5 : 0.0;
		float d = edge + lump * least * 0.25, inside = smoothstep(least * 0.12, -least * 0.05, d);
		hides = inside * 0.6 * live;
		light += heat(0.75 * smoothstep(least * 0.10, 0.0, abs(d)) + 0.25 * inside) * exp(-built * 3.5) * live * smoothstep(0.0, 0.03, built);
	}
	if (int(vState.w + 0.5) == 3) {     // blocks come out of the ground: broken earth with light in the cracks
		vec2 h = at / least, w = h + 0.25 * vec2(value(vec3(h * 5.0 + vTurn.w, 1.0)), value(vec3(h * 5.0 + vTurn.w, 9.0)));
		float r = 1.0 + edge / least + 0.25 * (value(vec3(h * 4.0 + vTurn.w, 4.0)) - 0.5);
		float zone = (1.0 - smoothstep(0.95, circle ? 1.12 : 1.28, r)) * live;
		if (zone > 0.0) {
			vec2 p = w * 2.3 + vTurn.w, i = floor(p);
			float a = 9.0, b = 9.0;     // how far the two nearest middles are
			for (int x = -1; x < 2; x++) for (int z = -1; z < 2; z++) {
				vec2 c = i + vec2(x, z);
				float d = length(c + 0.9 * vec2(cell(ivec3(c, 3) + 64), cell(ivec3(c, 11) + 64)) - p);
				if (d < a) { b = a; a = d; } else if (d < b) b = d;
			}
			float crack = (1.0 - smoothstep(0.01, 0.01 + 0.09 * zone + px / least * 2.3, b - a)) * zone;
			hides = max((1.0 - smoothstep(0.03, 0.03 + 0.16 * zone, b - a)) * 0.9, 0.5) * zone;
			light += heat(0.62 + 0.15 * sin(mod(now, 512.0) * 2.0 + w.x * 4.0)) * crack;
		}
	}
	if (!circle) {                      // the line around the footprint, filled clockwise from the north
		float wide = max(0.45, 0.75 * px), d = abs(edge - 0.9);
		float line = 1.0 - smoothstep(wide * 0.7, wide + 0.5 * px, d), halo = 0.35 * pow(max(1.0 - d / (wide * 5.0), 0.0), 3.0);
		float turned = fract(atan(at.x / half_.x, -at.y / half_.y) / 6.2831853 + 1.0), on = step(turned, built);
		float ahead = (turned - built) * 26.0, head = exp(-ahead * ahead);   // no pow: undefined below 0
		vec3 ink = pow(vInk.rgb, vec3(2.7));   // a little deeper: the bright line would turn pale
		hides = max(hides, (1.0 - smoothstep(wide, wide * 2.2, d)) * 0.55 * live);
		light += ink * (line * mix(0.10, 2.0, on) + halo * on + 1.5 * head * line) * live;
	}
	if (hides + light.r + light.g + light.b < 0.004) discard;
	frag = vec4(pow(1.0 - exp(-0.8 * light), vec3(1.0 / 2.2)), hides);
}
)";

} // namespace KT1::FxBuild

#endif

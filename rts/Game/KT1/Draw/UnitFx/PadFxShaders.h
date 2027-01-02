/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the shaders of the teleport pad's whirlwind (PadFx.h): a hollow funnel of streaks, and dust, wisps, sparks,
// flash, ground ring and debris whose paths are worked out here from the phase. Output is premultiplied: alpha 0 adds light.
// Included by PadFxRender.cpp (and by the offscreen preview). Every number is DESIGN.

#ifndef KT1_UNIT_FX_PAD_SHADERS_H
#define KT1_UNIT_FX_PAD_SHADERS_H

namespace KT1::UnitFx {

// the funnel's mesh: x round 0..1, y up 0..1, z layer. The pieces' mesh: x, y corner, z piece number
constexpr int PAD_SECTORS = 48, PAD_RINGS = 10, PAD_LAYERS = 3;
constexpr int PAD_DUST = 90, PAD_WISPS = 46, PAD_SPARKS = 60, PAD_PULL = 26, PAD_DEBRIS = 56;
constexpr int PAD_BENDS = 5;               // a wisp is a bent strip of so many quads

#define KT1_PAD_COMMON R"(#version 330
layout (location = 0) in vec3 mesh;
layout (location = 1) in vec4 place;     // x, y, z, disc radius
layout (location = 2) in vec4 motion;    // phase, rise, height, fade
layout (location = 3) in vec4 amount;    // wind, dust, sparks, pull
layout (location = 4) in vec4 burst;     // age (-1: not fired), snap, seed, detail
layout (location = 5) in vec4 colour;    // rgb, brightness
uniform mat4 viewProj;
uniform vec3 camPos;
const float TAU = 6.2831853;
float out01(float x) { x = clamp(x, 0.0, 1.0); return 1.0 - (1.0 - x) * (1.0 - x) * (1.0 - x); }
// the funnel's radius at a share of its height; it stays round the disc's edge, so the units on it stay in view
float shape(float v) {
	float tall = clamp(motion.z / (place.w * 3.4), 0.0, 1.0);
	float r = place.w * (1.0 - 0.10 * amount.w * sin(v * 3.1416) + 0.55 * tall * v * v);
	float squeeze = 1.0 - 0.62 * burst.y * burst.y;
	if (burst.x >= 0.0) squeeze = mix(0.38, 2.5, out01(burst.x / 0.55));
	return r * squeeze;
}
vec2 sway(float v) { return vec2(sin(motion.x * 0.31 + v * 2.6), cos(motion.x * 0.27 + v * 2.1)) * v * v * place.w * 0.10; }
)"

inline constexpr const char* PAD_FUNNEL_VS = KT1_PAD_COMMON R"(
out vec3 vNormal, vWorld;
out vec3 vAt;                            // angle, share of the height, elmos up
flat out float vLayer;
flat out vec4 vAmount, vBurst;
flat out float vFade, vPhase, vBright;
void main() {
	float a = mesh.x * TAU, v = mesh.y;
	float h = motion.z * (1.0 + 0.10 * mesh.z);
	if (burst.x >= 0.0) h *= 1.0 - 0.55 * out01(burst.x / 0.5);
	float r = shape(v) * (0.95 + 0.085 * mesh.z);
	vec2 s = sway(v);
	vec3 w = place.xyz + vec3(cos(a) * r + s.x, 0.35 + v * h, sin(a) * r + s.y);
	gl_Position = viewProj * vec4(w, 1.0);
	vNormal = vec3(cos(a), -0.35, sin(a));
	vWorld = w;
	vAt = vec3(a, v, v * h);
	vLayer = mesh.z;
	vAmount = amount; vBurst = burst; vFade = motion.w; vPhase = motion.x; vBright = colour.w;
}
)";

inline constexpr const char* PAD_FUNNEL_FS = R"(#version 330
in vec3 vNormal, vWorld;
in vec3 vAt;
flat in float vLayer;
flat in vec4 vAmount, vBurst;
flat in float vFade, vPhase, vBright;
uniform vec3 camPos;
out vec4 frag;
float hash(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float noise(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
	           mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
void main() {
	if (vLayer > 0.5 && vBurst.w < 0.3 * vLayer) discard;      // fewer layers at low detail
	float a = vAt.x - vPhase * (1.0 - 0.16 * vLayer) + vAt.y * (1.1 + 0.5 * vLayer);
	vec2 c = vec2(cos(a), sin(a));
	float up = vAt.z;
	float wide = noise(vec3(c * 1.5 + 20.0, up * 0.30 + vLayer * 9.0 + vBurst.z * 40.0));
	float fine = noise(vec3(c * 3.1 + 50.0, up * 1.05 + vLayer * 5.0 + vBurst.z * 70.0));
	float streak = smoothstep(0.44, 0.98, wide * 0.62 + fine * 0.55);
	float facing = abs(dot(normalize(vNormal), normalize(camPos - vWorld)));
	float edge = smoothstep(0.0, 0.10, vAt.y) * (1.0 - smoothstep(0.55, 1.0, vAt.y));
	float side = gl_FrontFacing ? 1.0 : 0.40;                     // set by the mesh's winding: the far wall is the stronger one
	float alpha = vAmount.x * edge * side * vFade * (0.13 + 0.85 * streak) * mix(0.95, 0.42, facing);
	alpha *= 1.0 + 0.5 * vBurst.y;
	if (vBurst.x >= 0.0) alpha *= pow(1.0 - clamp(vBurst.x / 0.5, 0.0, 1.0), 1.6);
	vec3 col = mix(vec3(0.62, 0.59, 0.54), vec3(0.93, 0.95, 0.98), streak * vBright);
	alpha = min(alpha, 0.85);
	if (alpha < 0.004) discard;
	frag = vec4(col * alpha, alpha * 0.78);
}
)";

inline constexpr const char* PAD_PIECES_VS = KT1_PAD_COMMON R"(
uniform vec3 camRight, camUp;
uniform vec4 counts;                     // dust, wisps, sparks, pulled: the piece numbers run in this order, then flash, ring, debris
out vec2 vUV;
out vec4 vColor;                         // rgb, alpha
flat out int vKind;                      // 0 puff, 1 streak, 2 spark, 3 flash, 4 ring
float h1(float n) { return fract(sin(n * 12.9898 + burst.z * 78.233) * 43758.5453); }
void gone() { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); vUV = vec2(0.0); vColor = vec4(0.0); vKind = 0; }
// a quad along `dir`, turned to the camera
vec3 along(vec3 at, vec3 dir, float len, float width) {
	vec3 side = normalize(cross(dir, camPos - at) + vec3(1e-5));
	return at + dir * mesh.x * len + side * mesh.y * width;
}
void main() {
	float id = floor(mesh.z + 0.5);
	float R = place.w, age = burst.x, fade = motion.w, H = max(motion.z, 1.0);
	float burstFade = age >= 0.0 ? pow(1.0 - clamp(age / 0.6, 0.0, 1.0), 1.5) : 1.0;
	float a = h1(id + 1.0) * TAU, q1 = h1(id + 101.0), q2 = h1(id + 211.0), q3 = h1(id + 307.0);
	vec3 base = place.xyz + vec3(0.0, 0.5, 0.0);
	float scale = R / 11.6;
	vUV = mesh.xy;
	vec3 w;
	if (id < counts.x) {                                                  // dust carried round and up
		if (id / counts.x >= amount.y * burst.w) { gone(); return; }
		float v = fract(q1 + motion.y * (0.55 + 0.6 * q2));
		float turn = a + motion.x * (0.62 + 0.42 * q3);
		float r = shape(v) * (0.90 + 0.28 * q2);
		vec3 dir = vec3(-sin(turn), 0.12, cos(turn));
		vec2 s = sway(v);
		float size = scale * (0.8 + 1.3 * q3) * (1.0 + 1.0 * v);
		w = along(base + vec3(cos(turn) * r + s.x, v * H, sin(turn) * r + s.y), dir, size * 1.9, size);
		vKind = 0;
		vColor = vec4(mix(vec3(0.50, 0.46, 0.40), vec3(0.72, 0.69, 0.64), q2), 0.50 * fade * burstFade * smoothstep(0.0, 0.12, v) * (1.0 - smoothstep(0.7, 1.0, v)));
	} else if ((id -= counts.x) < counts.y) {                             // wisps: bent streaks of wind, the first thing seen
		if (id / counts.y >= (0.25 + 0.75 * amount.x) * max(burst.w, 0.5)) { gone(); return; }
		float v = fract(q1 + motion.y * (0.35 + 0.4 * q2));
		float turn = a + motion.x * (0.80 + 0.35 * q3);
		float ring = mix(0.95 + 0.34 * q2, 0.98 + 0.12 * q2, clamp(amount.x * 1.6, 0.0, 1.0));
		float r = shape(v) * ring;
		float half_ = (0.26 + 0.34 * q3) * (1.0 + 0.5 * amount.x);          // radians each way
		turn += mesh.x * half_;
		vec2 s = sway(v);
		vec3 at = base + vec3(cos(turn) * r + s.x, v * H * 0.95 + mesh.x * 0.5, sin(turn) * r + s.y);
		vec3 dir = vec3(-sin(turn), 0.05, cos(turn));
		vec3 side = normalize(cross(dir, camPos - at) + vec3(1e-5));
		w = at + side * mesh.y * scale * (0.30 + 0.45 * q2) * (1.0 + 0.5 * amount.x);
		// the near side is thinner, so the units on the disc stay in view
		vec2 eye = normalize(camPos.xz - place.xz + vec2(1e-3));
		float near = smoothstep(0.1, 0.9, dot(vec2(cos(turn), sin(turn)), eye)) * clamp(amount.x * 1.6 - 0.4, 0.0, 1.0);
		vKind = 1;
		vColor = vec4(vec3(0.90, 0.92, 0.95), (0.44 + 0.10 * amount.x) * (1.0 - 0.6 * near) * fade * burstFade * smoothstep(0.0, 0.15, v) * (1.0 - smoothstep(0.75, 1.0, v)));
	} else if ((id -= counts.y) < counts.z) {                             // sparks in the faction's light
		if (id / counts.z >= amount.z * burst.w) { gone(); return; }
		float v = fract(q1 + motion.y * (0.9 + 0.9 * q2));
		float turn = a + motion.x * (0.95 + 0.5 * q3);
		float r = shape(v) * (0.96 + 0.16 * q2);
		vec2 s = sway(v);
		vec3 dir = normalize(vec3(-sin(turn), 0.22, cos(turn)));
		w = along(base + vec3(cos(turn) * r + s.x, v * H, sin(turn) * r + s.y), dir, scale * (1.2 + 1.9 * amount.z), scale * (0.34 + 0.26 * q3));
		vKind = 2;
		float blink = 0.55 + 0.45 * sin(motion.x * 3.0 + q1 * 40.0);
		vColor = vec4(colour.rgb, 1.7 * blink * colour.w * fade * burstFade * smoothstep(0.0, 0.1, v) * (1.0 - smoothstep(0.8, 1.0, v)));
	} else if ((id -= counts.z) < counts.w) {                             // drawn in over the ground from outside
		if (id / counts.w >= amount.w * burst.w || age >= 0.0) { gone(); return; }
		float v = fract(q1 + motion.y * (0.8 + 0.5 * q2));
		float r = R * mix(2.0 + 0.5 * q3, 1.0, v * v);
		float turn = a + motion.x * 0.25 + v * v * 2.2;
		vec3 dir = normalize(vec3(-sin(turn) * (0.3 + v) - cos(turn), 0.04, cos(turn) * (0.3 + v) - sin(turn)));
		w = along(base + vec3(cos(turn) * r, 0.3 + 1.2 * q3, sin(turn) * r), dir, scale * (1.6 + 1.6 * v), scale * 0.28);
		vKind = 1;
		vColor = vec4(vec3(0.80, 0.78, 0.74), 0.55 * fade * smoothstep(0.0, 0.3, v) * (1.0 - smoothstep(0.9, 1.0, v)));
	} else if ((id -= counts.w) < 0.5) {                                  // the flash, and the glow that gathers before it
		float k = age >= 0.0 ? exp(-age * 8.5) : 0.30 * burst.y * burst.y;
		if (k < 0.01) { gone(); return; }
		float size = R * (age >= 0.0 ? 1.5 + 1.5 * out01(age / 0.18) : 0.9);
		w = base + vec3(0.0, R * 0.45, 0.0) + (camRight * mesh.x + camUp * mesh.y) * size;
		w += normalize(camPos - w) * R * 0.9;
		vKind = 3;
		vColor = vec4(mix(colour.rgb, vec3(1.0), 0.45), 1.5 * k * fade);
	} else if (id < 1.5) {                                                // a ring of wind that runs out over the ground
		if (age < 0.0) { gone(); return; }
		float t = clamp(age / 0.6, 0.0, 1.0);
		float size = R * mix(0.5, 3.1, out01(t));
		w = base + vec3(mesh.x, 0.0, mesh.y) * size;
		vKind = 4;
		vColor = vec4(mix(vec3(0.93, 0.95, 0.98), colour.rgb, 0.25), 0.85 * (1.0 - t) * (1.0 - t) * fade);
	} else {                                                              // thrown out
		if (age < 0.0 || h1(id + 401.0) > burst.w) { gone(); return; }
		bool spark = q3 > 0.5;
		float life = 0.45 + 0.45 * q2, t = age / life;
		if (t >= 1.0) { gone(); return; }
		float go = R * (0.9 + 2.4 * q1) * (1.0 - exp(-5.0 * age));
		float lift = (18.0 + 34.0 * q2) * scale * age - 46.0 * scale * age * age;
		vec3 dir = normalize(vec3(cos(a), 0.35 - 0.6 * t, sin(a)));
		vec3 at = base + vec3(cos(a) * (R * 0.5 + go), max(lift, 0.2), sin(a) * (R * 0.5 + go));
		float quick = exp(-4.0 * age);
		w = spark ? along(at, dir, scale * (0.7 + 3.4 * quick), scale * 0.28) : along(at, dir, scale * (1.4 + 2.2 * t), scale * (1.0 + 1.9 * t));
		vKind = spark ? 2 : 0;
		vColor = spark ? vec4(colour.rgb, 1.5 * (1.0 - t) * fade) : vec4(vec3(0.66, 0.63, 0.58), 0.42 * (1.0 - t) * fade);
	}
	gl_Position = viewProj * vec4(w, 1.0);
}
)";

inline constexpr const char* PAD_PIECES_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
flat in int vKind;
out vec4 frag;
void main() {
	float d = length(vUV);
	if (vKind == 1) {                                          // a streak: thin, pointed at both ends
		float a = vColor.a * (1.0 - vUV.x * vUV.x) * (1.0 - smoothstep(0.1, 1.0, abs(vUV.y)));
		frag = vec4(vColor.rgb * a, a * 0.75);
	} else if (vKind == 2) {
		float core = (1.0 - smoothstep(0.0, 1.0, abs(vUV.y))) * (1.0 - vUV.x * vUV.x);
		frag = vec4(mix(vColor.rgb, vec3(1.0), 0.55 * core * core) * core * vColor.a, 0.0);
	} else if (vKind == 3) {
		float g = max(1.0 - d, 0.0);
		frag = vec4(vColor.rgb * (g * g * 0.55 + pow(g, 6.0) * 1.3) * vColor.a, 0.0);
	} else if (vKind == 4) {
		float a = smoothstep(0.66, 0.93, d) * (1.0 - smoothstep(0.93, 1.0, d)) * vColor.a;
		frag = vec4(vColor.rgb * a, a * 0.45);
	} else {
		float a = vColor.a * (1.0 - smoothstep(0.15, 1.0, d));
		frag = vec4(vColor.rgb * a, a);
	}
	if (max(frag.a, max(frag.r, max(frag.g, frag.b))) < 0.003) discard;
}
)";

#undef KT1_PAD_COMMON

} // namespace KT1::UnitFx

#endif

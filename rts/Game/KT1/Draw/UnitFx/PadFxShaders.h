/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the shaders of the teleport pad's rift (PadFx.h): a cage of thin plasma lines, and the tear, filaments, arcs, sparks,
// flash, ground ring and thrown sparks, whose paths are worked out here from the phase. Output is premultiplied: alpha 0 adds light.
// Included by PadFxRender.cpp (and by the offscreen preview). Every number is DESIGN.

#ifndef KT1_UNIT_FX_PAD_SHADERS_H
#define KT1_UNIT_FX_PAD_SHADERS_H

namespace KT1::UnitFx {

// the cage's mesh: x round 0..1, y up 0..1, z layer. The pieces' mesh: x, y corner, z piece number
constexpr int PAD_SECTORS = 48, PAD_RINGS = 12, PAD_LAYERS = 2;
constexpr int PAD_FILAMENTS = 15, PAD_ARCS = 12, PAD_SPARKS = 60, PAD_PULL = 30, PAD_SINGLES = 4, PAD_DEBRIS = 56;   // singles: glow, tear, flash, ring
constexpr int PAD_BENDS = 18;              // a filament or an arc is a bent strip of so many quads

#define KT1_PAD_COMMON R"(#version 330
layout (location = 0) in vec3 mesh;
layout (location = 1) in vec4 place;     // x, y, z, radius of the orbits
layout (location = 2) in vec4 motion;    // phase, rise, height, fade
layout (location = 3) in vec4 amount;    // energy, height of the tear, sparks, pull
layout (location = 4) in vec4 burst;     // age (-1: not fired), snap, seed, detail
layout (location = 5) in vec4 colour;    // rgb, brightness
uniform mat4 viewProj;
uniform vec3 camPos;
const float TAU = 6.2831853;
const float LIFT = 0.25;                 // PadFx.h TEAR_LIFT
float out01(float x) { x = clamp(x, 0.0, 1.0); return 1.0 - (1.0 - x) * (1.0 - x) * (1.0 - x); }
// pulled inwards before the shot, thrown outwards after it
float squeeze() { return burst.x >= 0.0 ? mix(0.38, 2.5, out01(burst.x / 0.55)) : 1.0 - 0.62 * burst.y * burst.y; }
// the cage's radius at a share of its height: it stands on the disc's edge and closes over the tear
float shape(float v) { return place.w * (1.0 + 0.10 * sin(v * 3.1416) - 0.74 * v * v * v) * squeeze(); }
)"

#define KT1_PAD_NOISE R"(
float hash(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float noise(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
	           mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
)"

inline constexpr const char* PAD_CAGE_VS = KT1_PAD_COMMON R"(
out vec3 vNormal, vWorld;
out vec2 vAt;                            // angle, share of the height
flat out float vLayer;
flat out vec4 vAmount, vBurst, vColour;
flat out float vFade, vPhase, vRise;
void main() {
	float a = mesh.x * TAU, v = mesh.y, h = motion.z;
	if (burst.x >= 0.0) h *= 1.0 - 0.55 * out01(burst.x / 0.5);
	float r = shape(v) * (1.0 - 0.13 * mesh.z);
	vec3 w = place.xyz + vec3(cos(a) * r, 0.35 + v * h, sin(a) * r);
	gl_Position = viewProj * vec4(w, 1.0);
	vNormal = vec3(cos(a), 0.9 * v, sin(a));
	vWorld = w;
	vAt = vec2(a, v);
	vLayer = mesh.z;
	vAmount = amount; vBurst = burst; vColour = colour; vFade = motion.w; vPhase = motion.x; vRise = motion.y;
}
)";

inline constexpr const char* PAD_CAGE_FS = R"(#version 330
in vec3 vNormal, vWorld;
in vec2 vAt;
flat in float vLayer;
flat in vec4 vAmount, vBurst, vColour;
flat in float vFade, vPhase, vRise;
uniform vec3 camPos;
out vec4 frag;
)" KT1_PAD_NOISE R"(
// a net of thin bright lines: where the noise crosses its middle
float web(vec3 p, float thin) { float n = abs(noise(p) * 2.0 - 1.0); float w = max(fwidth(n), 0.001); return thin / (thin + n + w * 0.5) * (1.0 - smoothstep(0.0, 0.55, n)); }
void main() {
	if (vLayer > 0.5 && vBurst.w < 0.5) discard;
	float a = vAt.x - vPhase * (0.80 - 0.25 * vLayer) + vAt.y * 1.7;          // the lines climb as they turn
	vec2 c = vec2(cos(a), sin(a));
	float s = vBurst.z * 40.0 + vLayer * 9.0;
	float line = web(vec3(c * 2.3 + 20.0, vAt.y * 1.5 + s + vRise * 0.5), 0.030) + 0.6 * web(vec3(c * 4.3 + 50.0, vAt.y * 3.4 + s - vRise * 0.9), 0.016);
	float edge = smoothstep(0.0, 0.04, vAt.y) * (1.0 - smoothstep(0.72, 1.0, vAt.y));
	float side = gl_FrontFacing ? 1.0 : 0.50;                     // set by the mesh's winding: the far wall is the stronger one
	float glow = 0.55 * vAmount.x * vAmount.x * edge * side * vFade * line * (1.0 + 0.8 * vBurst.y);
	if (vBurst.x >= 0.0) glow *= pow(1.0 - clamp(vBurst.x / 0.45, 0.0, 1.0), 1.6);
	if (glow < 0.004) discard;
	vec3 col = mix(vColour.rgb, vec3(1.0), clamp(line * line * 0.7, 0.0, 0.75));
	frag = vec4(col * glow * 1.15, min(glow, 1.0) * 0.20);
}
)";

inline constexpr const char* PAD_PIECES_VS = KT1_PAD_COMMON R"(
uniform vec3 camRight, camUp;
uniform vec4 counts;                     // filaments, arcs, sparks, pulled: the piece numbers run in this order, then glow, tear, flash, ring, debris
uniform float bends, slitHeight;
out vec2 vUV;
out vec4 vColor;                         // rgb, alpha
flat out vec4 vMore;                     // of the tear: rise, seed, closing 0..1, energy
flat out int vKind;                      // 0 ground glow, 1 plasma strip, 2 spark, 3 flash, 4 ring, 5 tear
float h1(float n) { return fract(sin(n * 12.9898 + burst.z * 78.233) * 43758.5453); }
void gone() { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); vUV = vec2(0.0); vColor = vec4(0.0); vKind = 0; }
float thin = 1.0;                        // a strip narrower than a pixel is drawn a pixel wide and dimmer
float wide(vec3 at, float width) { float least = length(camPos - at) * 0.0006; thin = min(width / least, 1.0); return max(width, least); }
// a quad along `dir`, turned to the camera
vec3 along(vec3 at, vec3 dir, float len, float width) {
	return at + dir * mesh.x * len + normalize(cross(dir, camPos - at) + vec3(1e-5)) * mesh.y * wide(at, width);
}
vec3 middle;                             // of the tear
// one of three tilted rings round the tear, never under the ground: few and clean, so the eye can follow the spin
vec3 orbit(float id, float th) {
	float ring = mod(id, 3.0), node = ring * 2.25 + burst.z * TAU + motion.y * 0.35;
	float tilt = 0.16 + 0.34 * ring;
	float r = place.w * (1.04 + 0.11 * ring + 0.07 * (h1(id + 503.0) - 0.5)) * squeeze();
	r *= 1.0 + 0.022 * sin(th * 4.0 + motion.x * 1.3 + id * 2.0) + 0.012 * sin(th * 7.0 - motion.x * 2.1 + id);
	vec3 p = vec3(cos(th), sin(th) * sin(tilt), sin(th) * cos(tilt));
	float mid = mix(0.5, 0.42, amount.x) * motion.z;
	vec3 c = vec3(place.x, place.y + 0.8 + mid, place.z);
	vec3 w = c + vec3(p.x * cos(node) - p.z * sin(node), 0.0, p.x * sin(node) + p.z * cos(node)) * r;
	w.y = max(w.y + p.y * mid * 1.15, place.y + 0.5);
	return w;
}
void main() {
	float id = floor(mesh.z + 0.5);
	float R = place.w, age = burst.x, fade = motion.w, T = amount.y, scale = R / 11.6;
	float burstFade = age >= 0.0 ? pow(1.0 - clamp(age / 0.6, 0.0, 1.0), 1.5) : 1.0;
	float pulse = 0.5 + 0.5 * sin(motion.y * TAU * 2.0);                 // quickens with the charge
	float a = h1(id + 1.0) * TAU, q1 = h1(id + 101.0), q2 = h1(id + 211.0), q3 = h1(id + 307.0);
	vec3 base = place.xyz + vec3(0.0, 0.5, 0.0);
	vec3 hot = mix(colour.rgb, vec3(1.0), 0.35);
	middle = place.xyz + vec3(0.0, LIFT * R + 0.5 * T, 0.0);
	vUV = mesh.xy;
	vMore = vec4(motion.y, burst.z, burst.y, amount.x);
	vec3 w;
	if (id < counts.x) {                                                  // filaments: plasma on tilted orbits, a bright head and a long tail
		if (id / counts.x >= (0.20 + 0.80 * amount.x) * max(burst.w, 0.45)) { gone(); return; }
		float ring = mod(id, 3.0), turns = 0.90 + 0.14 * ring;       // the gaps between those of a ring stay: they show that it turns
		float span = 0.30 + 0.20 * amount.x + 0.08 * q1;
		float th = floor(id / 3.0) / 5.0 * TAU + motion.x * turns + mesh.x * span;
		vec3 at = orbit(id, th);
		vec3 dir = normalize(orbit(id, th + 0.03) - at + vec3(1e-5));
		float width = scale * (0.75 + 0.45 * q2) * (0.30 + 0.65 * smoothstep(-1.0, 0.8, mesh.x));
		w = at + normalize(cross(dir, camPos - at) + vec3(1e-5)) * mesh.y * wide(at, width);
		vKind = 1;
		// the near side is thinner, so the units on the disc stay in view
		vec2 eye = normalize(camPos.xz - place.xz + vec2(1e-3));
		float near = smoothstep(0.1, 0.9, dot(normalize(at.xz - place.xz + vec2(1e-3)), eye));
		vColor = vec4(colour.rgb, (0.75 + 0.55 * amount.x) * (1.0 - 0.45 * near) * fade * burstFade * thin);
	} else if ((id -= counts.x) < counts.y) {                             // arcs: short-lived lightning from the disc's edge to the tear
		float slot = floor(motion.y * 9.0 + q1 * 7.0), life = fract(motion.y * 9.0 + q1 * 7.0);
		if (age >= 0.0 || h1(id * 7.0 + slot) >= amount.x * amount.x * 0.75 * burst.w) { gone(); return; }
		float turn = h1(id * 3.0 + slot + 17.0) * TAU;
		vec3 from = base + vec3(cos(turn), 0.0, sin(turn)) * R * 1.03 * squeeze();
		vec3 to = middle + vec3(0.0, (h1(id + slot + 31.0) - 0.5) * 0.6 * T, 0.0);
		float t = mesh.x * 0.5 + 0.5, k = floor(t * bends + 0.5);
		vec3 dir = to - from;
		float len = length(dir), loose = len * 0.11 * sin(t * 3.1416);
		vec3 at = from + dir * t + vec3(0.0, len * 0.20 * sin(t * 3.1416), 0.0);
		at += (vec3(h1(k + slot * 5.0), h1(k + slot * 11.0 + 3.0), h1(k + slot * 13.0 + 5.0)) - 0.5) * 2.0 * loose;
		w = at + normalize(cross(dir, camPos - at) + vec3(1e-5)) * mesh.y * wide(at, scale * 0.34);
		vUV.x *= 0.6;
		vKind = 1;
		vColor = vec4(hot, 1.5 * (1.0 - life) * fade * thin);
	} else if ((id -= counts.y) < counts.z) {                             // sparks that orbit with the filaments
		if (id / counts.z >= amount.z * burst.w) { gone(); return; }
		float th = a + motion.x * (0.95 + 0.5 * q3);
		vec3 at = orbit(id + 60.0, th), dir = normalize(orbit(id + 60.0, th + 0.05) - at + vec3(1e-5));
		w = along(at, dir, scale * (0.7 + 0.9 * amount.z), scale * (0.30 + 0.22 * q3));
		vKind = 2;
		vColor = vec4(colour.rgb, 1.5 * (0.55 + 0.45 * sin(motion.x * 3.0 + q1 * 40.0)) * colour.w * fade * burstFade);
	} else if ((id -= counts.z) < counts.w) {                             // light drawn in over the ground and up into the tear
		if (id / counts.w >= amount.w * burst.w || age >= 0.0) { gone(); return; }
		float v = fract(q1 + motion.y * (0.8 + 0.5 * q2)), in_ = v * v;
		vec3 path[2];
		for (int i = 0; i < 2; i++) {
			float u = clamp(v + 0.03 * float(i), 0.0, 1.0), turn = a + motion.x * 0.25 + u * u * 2.6, r = R * mix(2.1 + 0.5 * q3, 0.05, u * u);
			path[i] = vec3(place.x + cos(turn) * r, mix(place.y + 0.6 + 1.2 * q3, middle.y, u * u * u), place.z + sin(turn) * r);
		}
		w = along(path[0], normalize(path[1] - path[0] + vec3(1e-5)), scale * (1.0 + 1.8 * v), scale * 0.24);
		vKind = 2;
		vColor = vec4(colour.rgb, 1.2 * fade * smoothstep(0.0, 0.3, v) * (1.0 - smoothstep(0.9, 1.0, v)));
	} else if ((id -= counts.w) < 0.5) {                                  // the tear's light on the ground
		if (age >= 0.0) { gone(); return; }
		w = base + vec3(mesh.x, 0.0, mesh.y) * T * 0.75;
		vKind = 0;
		vColor = vec4(colour.rgb, (0.20 + 0.14 * pulse) * fade * (1.0 - burst.y));
	} else if (id < 1.5) {                                                // the tear: upright, turned to the camera
		if (age >= 0.14) { gone(); return; }
		vec3 up = normalize(vec3(0.0, 1.0, 0.0) + camUp * 0.55);
		float shut = age >= 0.0 ? 1.0 - age / 0.14 : 1.0;
		vec3 side = normalize(cross(up, camPos - middle));
		w = middle + (side * mesh.x * 0.62 + up * mesh.y * slitHeight) * T;
		vKind = 5;
		vColor = vec4(colour.rgb, (0.80 + 0.45 * pulse) * fade * shut);
	} else if (id < 2.5) {                                                // the flash, and the glow that gathers before it
		float k = age >= 0.0 ? exp(-age * 8.5) : 0.30 * burst.y * burst.y;
		if (k < 0.01) { gone(); return; }
		float size = R * (age >= 0.0 ? 1.5 + 1.5 * out01(age / 0.18) : 0.9);
		w = base + vec3(0.0, R * 0.45, 0.0) + (camRight * mesh.x + camUp * mesh.y) * size;
		w += normalize(camPos - w) * R * 0.9;
		vKind = 3;
		vColor = vec4(mix(colour.rgb, vec3(1.0), 0.45), 1.5 * k * fade);
	} else if (id < 3.5) {                                                // a ring of light that runs out over the ground
		if (age < 0.0) { gone(); return; }
		float t = clamp(age / 0.6, 0.0, 1.0);
		w = base + vec3(mesh.x, 0.0, mesh.y) * R * mix(0.5, 3.1, out01(t));
		vKind = 4;
		vColor = vec4(hot, 1.1 * (1.0 - t) * (1.0 - t) * fade);
	} else {                                                              // thrown out
		if (age < 0.0 || h1(id + 401.0) > burst.w) { gone(); return; }
		float life = 0.45 + 0.45 * q2, t = age / life;
		if (t >= 1.0) { gone(); return; }
		float go = R * (0.9 + 2.4 * q1) * (1.0 - exp(-5.0 * age));
		float lift = (18.0 + 34.0 * q2) * scale * age - 46.0 * scale * age * age;
		vec3 dir = normalize(vec3(cos(a), 0.35 - 0.6 * t, sin(a)));
		w = along(base + vec3(cos(a) * (R * 0.5 + go), max(lift, 0.2), sin(a) * (R * 0.5 + go)), dir, scale * (0.7 + 3.4 * exp(-4.0 * age)), scale * 0.28);
		vKind = 2;
		vColor = vec4(colour.rgb, 1.5 * (1.0 - t) * fade);
	}
	gl_Position = viewProj * vec4(w, 1.0);
}
)";

inline constexpr const char* PAD_PIECES_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
flat in vec4 vMore;
flat in int vKind;
uniform vec4 slit;                       // PadLook: width, vary, rough, opacity
out vec4 frag;
)" KT1_PAD_NOISE R"(
float h(float n) { return hash(vec3(n, vMore.y * 91.0, 7.0)); }   // of this tear
void main() {
	float d = length(vUV);
	if (vKind == 1) {                                          // plasma: a white-hot thread in the faction's light
		float y = abs(vUV.y), ends = (1.0 - vUV.x * vUV.x) * mix(0.35, 1.0, smoothstep(-1.0, 0.9, vUV.x));
		float core = 1.0 - smoothstep(0.10, 0.42, y), halo = (1.0 - y) * (1.0 - y);
		float a = ends * vColor.a;
		frag = vec4((vColor.rgb * halo * 0.9 + vec3(1.0) * core * 0.75) * a, min(a * halo, 1.0) * 0.25);
	} else if (vKind == 2) {
		float core = (1.0 - smoothstep(0.0, 1.0, abs(vUV.y))) * (1.0 - vUV.x * vUV.x);
		frag = vec4(mix(vColor.rgb, vec3(1.0), 0.55 * core * core) * core * vColor.a, 0.0);
	} else if (vKind == 3) {
		float g = max(1.0 - d, 0.0);
		frag = vec4(vColor.rgb * (g * g * 0.55 + pow(g, 6.0) * 1.3) * vColor.a, 0.0);
	} else if (vKind == 4) {
		float a = smoothstep(0.80, 0.95, d) * (1.0 - smoothstep(0.95, 1.0, d)) * vColor.a;
		frag = vec4(vColor.rgb * a, a * 0.15);
	} else if (vKind == 5) {                                   // the tear: an upright slit with pointed ends, no two alike, its edges alive
		float y = vUV.y * 1.32, x = vUV.x * 1.24, t = vMore.x, s = vMore.y * 50.0;
		float in01 = max(1.0 - y * y, 0.0);
		float u = y + (h(1.0) - 0.5) * 0.9 * in01;                 // where it is widest: above or below the middle
		float taper = pow(max(1.0 - u * u, 0.0), 1.1 + 0.7 * h(2.0));
		float mid = ((h(3.0) - 0.5) * 0.10 + 0.05 * (noise(vec3(y * 1.6, s, t * 0.35)) - 0.5) + 0.025 * (noise(vec3(y * 5.0, s + 2.0, t * 0.5)) - 0.5)) * in01;
		float rough = slit.z * (0.35 + 0.55 * h(4.0)), wide = (slit.x + slit.y * h(5.0)) * (1.0 - 0.8 * vMore.z);
		float half_ = x > mid ? noise(vec3(y * 3.0, s + 9.0, t * 0.8)) * 0.78 + noise(vec3(y * 11.0, s + 3.0, t * 1.3)) * 0.22
			: noise(vec3(y * 3.0, s + 19.0, t * 0.8)) * 0.78 + noise(vec3(y * 11.0, s + 13.0, t * 1.3)) * 0.22;       // each side has its own edge
		half_ = wide * taper * max(1.0 + rough * (half_ * 2.0 - 1.0), 0.15);
		float e = abs(x - mid) - half_, past = max(abs(y) - 1.0, 0.0);
		e = length(vec2(max(e, 0.0), past)) + min(e, 0.0);
		for (int i = 0; i < 2; i++) {                              // upright splinters beside it, on some tears
			float k = 10.0 + 7.0 * float(i), len = (0.10 + 0.20 * h(k)) * vMore.w * (1.0 - vMore.z) * step(0.35, h(k + 1.0));
			vec2 q = vec2(x - mid - (h(k + 2.0) > 0.5 ? 1.0 : -1.0) * (0.15 + 0.07 * h(k + 3.0)), y - (h(k + 4.0) - 0.5) * 0.9);
			if (len > 0.03) e = min(e, length(vec2(q.x + 0.03 * (noise(vec3(y * 8.0, s, k)) - 0.5), max(abs(q.y) - len, 0.0))) + 0.012 * abs(q.y) / len);
		}
		float rim = exp(-abs(e) * (e < 0.0 ? 32.0 : 34.0)), halo = e > 0.0 ? exp(-e * 8.0) : 1.0;
		float square = 1.0 - smoothstep(0.72, 1.0, max(abs(vUV.x), abs(vUV.y)));
		float inside = smoothstep(0.0, 0.03, -e);
		float deep = noise(vec3(vUV * vec2(7.0, 3.0) + vec2(t * 0.2, -t * 0.9), s));
		vec3 fill = vColor.rgb * (0.22 + 0.45 * deep);               // see-through: the ground and the units show in it
		vec3 light = (mix(vColor.rgb, vec3(1.0), rim * rim * 0.85) * rim * 1.5 + vColor.rgb * halo * 0.34 * (1.0 - inside)) * vColor.a * square;
		float cover = inside * slit.w * min(vColor.a * 1.3, 1.0);
		frag = vec4(fill * cover + light, max(cover, min(rim + halo * 0.35, 1.0) * 0.30 * square * min(vColor.a, 1.0) * (1.0 - inside)));
	} else {
		float g = max(1.0 - d, 0.0);
		frag = vec4(vColor.rgb * g * g * vColor.a, 0.0);
	}
	if (max(frag.a, max(frag.r, max(frag.g, frag.b))) < 0.003) discard;
}
)";

#undef KT1_PAD_COMMON
#undef KT1_PAD_NOISE

} // namespace KT1::UnitFx

#endif

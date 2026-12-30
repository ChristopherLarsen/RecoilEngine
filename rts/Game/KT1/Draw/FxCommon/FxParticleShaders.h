/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the particle shaders, as the project's LuaRules/cfx_particles_gl4.lua has them (LUA-FREE D03).
// Included by FxParticleRender.cpp only.

#ifndef KT1_FX_PARTICLE_SHADERS_H
#define KT1_FX_PARTICLE_SHADERS_H

namespace KT1::FxDraw {

inline constexpr const char* PARTICLE_VS = R"(#version 330
layout (location = 0) in vec2 corner;
layout (location = 1) in vec4 posBirth;  // x, y, z, birth
layout (location = 2) in vec4 velLife;   // vx, vy, vz, life
layout (location = 3) in vec4 shape;     // size0, size1, gravity (y per s^2), drag (per s)
layout (location = 4) in vec4 color;
uniform mat4 viewProj;
uniform vec3 camRight;
uniform vec3 camUp;
uniform float now;
uniform int stretch;
uniform vec3 camPos;
uniform float pull;       // pull the quad towards the camera by pull x its size (depth-tested without the ground slicing it)
uniform float lift;       // raise the quad by this many elmos (flat squares on the ground)
uniform float grow;       // size over life: age to this power; 0.5 or not above 0: the square root (GrowthAt)
uniform float elong;      // > 0: a camera-facing glow drawn this many elmos longer each way along its motion (a trail's glows join up)
uniform int heading;      // 1: a flat square turned along its velocity (xz); corner.y = -1, the image's top, forward
out vec2 vUV;
out vec4 vColor;
out float vAge;
out vec3 vWorld;          // the fragment's world position (smoke: the soft fade where it meets the ground)
out float vBase;          // the particle's birth height
out float vSize;
flat out float vSeed;     // per slot: the smoke's own rotation and noise
void main() {
	float t = now - posBirth.w;
	float life = max(velLife.w, 0.001);
	float age = t / life;
	vUV = corner;
	vColor = color;
	vAge = age;
	vBase = posBirth.y;
	vSeed = fract(float(gl_InstanceID) * 0.6180339);
	if (t < 0.0 || age >= 1.0) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
	float k = shape.w;
	float disp = k > 0.0 ? (1.0 - exp(-k * t)) / k : t;
	vec3 p = posBirth.xyz + velLife.xyz * disp + vec3(0.0, 0.5 * shape.z * t * t, 0.0);
	float size = mix(shape.x, shape.y, grow == 0.5 || !(grow > 0.0) ? sqrt(age) : pow(age, grow));
	vec3 off;
	if (heading == 1) {
		vec2 d = length(velLife.xz) > 0.0001 ? normalize(velLife.xz) : vec2(0.0, 1.0);
		off = (vec3(-d.y, 0.0, d.x) * corner.x - vec3(d.x, 0.0, d.y) * corner.y) * size;
	} else if (stretch == 1) {
		vec3 v = velLife.xyz * exp(-k * t) + vec3(0.0, shape.z * t, 0.0);
		float sp = length(v);
		vec3 dir = sp > 0.01 ? v / sp : camUp;
		vec3 fwd = cross(camUp, camRight);
		vec3 side = cross(dir, fwd);
		side = length(side) > 0.001 ? normalize(side) : camRight;
		float len = size * (1.0 + min(sp * 0.03, 3.0));
		off = dir * corner.y * len + side * corner.x * size * 0.35;
	} else if (elong > 0.0) {
		vec3 v = velLife.xyz;
		vec3 view = normalize(p - camPos);
		vec3 dir = length(v) > 0.001 ? normalize(v) : camUp;
		vec3 side = cross(dir, view);
		if (length(side) < 0.001) { off = camRight * corner.x * size + camUp * corner.y * size; }
		else { off = dir * corner.y * (size + elong) + normalize(side) * corner.x * size; }
	} else {
		off = camRight * corner.x * size + camUp * corner.y * size;
	}
	vSize = size;
	vWorld = p + off;
	vec3 wp = p + off + vec3(0.0, lift, 0.0);
	if (pull > 0.0) {
		vec3 toCam = camPos - wp;
		float d = length(toCam);
		wp += toCam / max(d, 1.0) * min(pull * size, d * 0.5);
	}
	gl_Position = viewProj * vec4(wp, 1.0);
}
)";

inline constexpr const char* PARTICLE_SPRITE_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vAge;
flat in float vSeed;
uniform sampler2D tex;
uniform float frames;
uniform int stretch;
uniform int additive;
uniform vec2 grid;        // atlas columns, rows (a strip: frames, 1); frame 0 at the top left, row-major (as the engine's animParams)
uniform int premul;       // 1: the texture is premultiplied (game/bitmaps/fx_lib); 0: straight alpha
uniform float energy;     // premultiplied additive only: the share of its alpha that also dims what is behind (0: pure add)
uniform int useRamp;      // 1: colour x ramp over life (five keys at life 0, .25, .5, .75, 1; rgb and alpha multipliers)
uniform int rampOnly;     // 1: the ramp alone fades a one-frame sprite (pack layers: their ramp is their whole life curve)
uniform vec4 ramp0; uniform vec4 ramp1; uniform vec4 ramp2; uniform vec4 ramp3; uniform vec4 ramp4;
uniform float soft;       // 0..1: a soft radial edge and noise eroding the texture's coverage (smoke that reads as volume, not a cut-out)
uniform float spin;       // turns per life, signed per particle (billowing)
uniform int heading;      // the square is turned by the vertex shader: no turn and no round cut here
uniform int variants;     // the atlas cells are variants: one per particle
uniform int grade;        // 1: colour from the texture's whiteness: edge -> mid -> hot (a white-hot core, orange-red edges)
uniform vec3 gradeEdge; uniform vec3 gradeMid; uniform vec3 gradeHot;
out vec4 frag;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
	vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
vec4 rampAt(float t) {
	float x = clamp(t, 0.0, 1.0) * 4.0;
	if (x < 1.0) return mix(ramp0, ramp1, x);
	if (x < 2.0) return mix(ramp1, ramp2, x - 1.0);
	if (x < 3.0) return mix(ramp2, ramp3, x - 2.0);
	return mix(ramp3, ramp4, x - 3.0);
}
vec4 frameAt(vec2 uv, float f) {
	float col = mod(f, grid.x), row = floor(f / grid.x);     // the engine loads PNGs with the top row at v = 0 (Bitmap.cpp IL_ORIGIN_UPPER_LEFT)
	return texture(tex, vec2((col + uv.x) / grid.x, (row + uv.y) / grid.y));
}
void main() {
	if (vAge >= 1.0) discard;
	vec2 q = vUV;
	if (stretch == 1) { q = vec2(vUV.y, vUV.x); }
	else if (heading == 0) { float ang = vSeed * 6.2832 + spin * vAge * 6.2832 * (vSeed < 0.5 ? -1.0 : 1.0); q = mat2(cos(ang), -sin(ang), sin(ang), cos(ang)) * vUV; if (length(q) >= 1.0) discard; }
	vec2 uv = clamp(q * 0.5 + 0.5, 0.001, 0.999);
	float fa = vAge * frames;
	float f0 = min(floor(fa), frames - 1.0);
	float f1 = min(f0 + 1.0, frames - 1.0);
	if (variants == 1) { f0 = floor(vSeed * grid.x * grid.y); f1 = f0; }
	vec4 s = mix(frameAt(uv, f0), frameAt(uv, f1), fract(fa));
	// A sheet of independent variants has no animated final frame to fade it out.
	float fade = min(vAge * 12.0, 1.0);
	if (rampOnly == 0 && (frames <= 1.0 || variants == 1)) fade *= pow(1.0 - vAge, 1.2);
	vec4 rk = useRamp == 1 ? rampAt(vAge) : vec4(1.0);
	if (soft > 0.0) {                     // soft edge and noise: coverage falls off towards the rim and is eroded in drifting lumps
		float r = length(q);
		float n = vnoise(q * 3.0 + vSeed * 17.0 + vAge * 1.5) * 0.65 + vnoise(q * 7.0 - vSeed * 11.0) * 0.35;
		float e = mix(1.0, (1.0 - smoothstep(0.15, 1.0, r)) * smoothstep(0.15, 0.75, n + 0.35 * (1.0 - r)), soft);
		s *= e;
	}
	float a = s.a * vColor.a * fade * rk.a;
	if (a < 0.004) discard;
	vec3 c = s.rgb * vColor.rgb * rk.rgb;
	if (grade == 1) {                     // brightness of the texel (premultiplied: divided by its coverage) picks the colour
		// The fire atlas has its warm gradient baked in and is bright almost everywhere, so brightness put every texel at white-hot (clips
		// L11207/L11213: all tan). Its whiteness does follow the gradient: blue against red (white core ~1, orange edge ~0.2).
		float l = clamp(s.b / max(s.r, 0.02), 0.0, 1.0);
		l = smoothstep(0.0, 0.3, l);
		vec3 g = l < 0.5 ? mix(gradeEdge, gradeMid, l * 2.0) : mix(gradeMid, gradeHot, (l - 0.5) * 2.0);
		c = g * (premul == 1 ? s.a : 1.0) * dot(vColor.rgb * rk.rgb, vec3(0.3, 0.5, 0.2));   // tint and ramp: brightness only, the grade gives the hue
	}
	if (premul == 1) {                    // blend ONE, ONE_MINUS_SRC_ALPHA: colour already weighted by its coverage
		float k = vColor.a * fade * rk.a;
		frag = additive == 1 ? vec4(c * k, a * energy) : vec4(c * k, a);
	}
	else if (additive == 1) frag = vec4(c * a, a); else frag = vec4(c, a);
}
)";

inline constexpr const char* PARTICLE_SMOKE_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vAge;
in vec3 vWorld;
in float vBase;
in float vSize;
flat in float vSeed;
out vec4 frag;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
void main() {
	if (vAge >= 1.0) discard;
	float r = length(vUV);
	if (r >= 1.0) discard;
	// a round puff that always reaches zero at the quad's edge (no square cut), its density broken up by value noise turned and
	// offset per particle, churning slowly with age
	float ang = vSeed * 6.2832;
	vec2 q = mat2(cos(ang), -sin(ang), sin(ang), cos(ang)) * vUV;
	vec2 o = vec2(vSeed * 37.0, vSeed * 91.0) + vec2(0.0, vAge * 0.6);
	float n = 0.55 * vnoise(q * 2.2 + o) + 0.3 * vnoise(q * 4.6 + o * 1.7) + 0.15 * vnoise(q * 9.5 + o * 2.3);
	float edge = 1.0 - smoothstep(0.35 + 0.3 * n, 1.0, r);
	float dens = edge * smoothstep(0.15, 0.55, n + 0.35 * (1.0 - r));
	// soft where it meets the ground instead of a straight cut along the terrain
	float ground = smoothstep(0.0, max(0.35 * vSize, 1e-5), vWorld.y - vBase + 0.1 * vSize);
	float a = dens * ground * vColor.a * pow(1.0 - vAge, 1.5) * min(vAge * 10.0, 1.0);
	if (a < 0.004) discard;
	float lit = 0.82 + 0.22 * (vUV.y * 0.5 + 0.5) + 0.08 * (n - 0.5);
	frag = vec4(vColor.rgb * lit * (1.0 - 0.25 * vAge), a);
}
)";

inline constexpr const char* PARTICLE_SPARK_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vAge;
out vec4 frag;
void main() {
	if (vAge >= 1.0) discard;
	float r2 = dot(vUV, vUV);
	float a = max(1.0 - r2, 0.0) * vColor.a * (1.0 - vAge);
	vec3 c = mix(vec3(1.0, 0.95, 0.8), vColor.rgb, clamp(vAge * 1.6, 0.0, 1.0));
	frag = vec4(c * a, a);
}
)";

inline constexpr const char* PARTICLE_GLOW_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vAge;
out vec4 frag;
void main() {
	if (vAge >= 1.0) discard;
	float r = length(vUV);
	if (r >= 1.0) discard;
	float core = pow(1.0 - r, 2.0);
	// Analytic trail lights are already burning when the shot passes. The sign carries
	// that flag without widening the instance. Ordinary glow particles still fade in.
	float rise = vColor.a < 0.0 ? 1.0 : smoothstep(0.0, 0.06, vAge);
	float fade = rise * pow(1.0 - vAge, 1.3);
	float a = core * abs(vColor.a) * fade;
	vec3 c = mix(vColor.rgb, vec3(1.0, 0.97, 0.9), pow(1.0 - r, 4.0) * (1.0 - vAge));
	frag = vec4(c * a, a);
}
)";

// two thin bows, left and right of the centre: a signal going out
inline constexpr const char* PARTICLE_ARCS_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vAge;
out vec4 frag;
void main() {
	if (vAge >= 1.0) discard;
	float r = length(vUV);
	if (r >= 1.0) discard;
	float rim = smoothstep(0.88, 0.94, r) * (1.0 - smoothstep(0.95, 1.0, r));
	float side = smoothstep(0.80, 0.92, abs(vUV.x) / max(r, 0.001));
	float a = rim * side * vColor.a * smoothstep(0.0, 0.08, vAge) * (1.0 - vAge);
	if (a < 0.002) discard;
	frag = vec4(vColor.rgb * a, a);
}
)";

inline constexpr const char* PARTICLE_BUBBLE_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vAge;
out vec4 frag;
void main() {
	if (vAge >= 1.0) discard;
	float r = length(vUV);
	float rim = smoothstep(0.6, 0.9, r) * (1.0 - smoothstep(0.92, 1.0, r));
	float a = (0.15 + 0.85 * rim) * vColor.a * (1.0 - vAge);
	if (r > 1.0 || a < 0.004) discard;
	frag = vec4(vColor.rgb, a);
}
)";

} // namespace KT1::FxDraw

#endif

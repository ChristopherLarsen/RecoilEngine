/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxFields: the shield and cloak shaders, as fx_shields.lua and fx_cloak.lua had them. Included by FieldRender.cpp only.

#ifndef KT1_FIELD_SHADERS_H
#define KT1_FIELD_SHADERS_H

namespace KT1::FxFields {

inline constexpr const char* SHIELD_VS = R"(#version 330
layout (location = 0) in vec3 pos;
layout (location = 1) in vec4 posRad;    // centre (dome: base), radius
layout (location = 2) in vec4 fill;      // rgb, base alpha
layout (location = 3) in vec4 rim;       // rgb, look (0 Human, 1 Arachnid, 2 Grey, 3 Hadean)
layout (location = 4) in vec4 state;     // assemble 0..1, unused, flicker, dome (0 sphere; 1 + cut share)
layout (location = 5) in vec4 state2;    // unused, unused, health, seed
layout (location = 6) in vec4 axisX;     // the shape's half axes, of the radius (a sphere's: 1 long)
layout (location = 7) in vec4 axisY;
layout (location = 8) in vec4 axisZ;
layout (location = 9) in vec2 hits;      // its patches in hitList: the first, how many
uniform mat4 viewProj;
out vec3 vN;
out vec3 vFace;
flat out vec3 vStretch;
out vec3 vW;
flat out vec4 vFill, vRim, vState, vState2;
flat out vec2 vHits;
flat out float vR;
void main() {
	float r = posRad.w;
	vec3 w = posRad.xyz + (axisX.xyz * pos.x + axisY.xyz * pos.y + axisZ.xyz * pos.z) * r;
	gl_Position = viewProj * vec4(w, 1.0);
	vec3 l2 = vec3(dot(axisX.xyz, axisX.xyz), dot(axisY.xyz, axisY.xyz), dot(axisZ.xyz, axisZ.xyz));
	vFace = axisX.xyz * (pos.x / l2.x) + axisY.xyz * (pos.y / l2.y) + axisZ.xyz * (pos.z / l2.z);
	vec3 l = sqrt(l2);
	vStretch = l / pow(l.x * l.y * l.z, 1.0 / 3.0);
	vN = pos; vW = w; vR = r;
	vFill = fill; vRim = rim; vState = state; vState2 = state2;
	vHits = hits;
}
)";

inline constexpr const char* SHIELD_FS = R"(#version 330
in vec3 vN;                  // on the unit sphere, in the shape's own frame: the pattern and the hits
in vec3 vFace;               // the surface's own normal: the light
flat in vec3 vStretch;       // the half axes over their mean (a sphere: 1, 1, 1), so that a patch is round on a long dome
in vec3 vW;
flat in vec4 vFill, vRim, vState, vState2;
flat in vec2 vHits;
flat in float vR;
uniform float now;
uniform vec3 camPos;
uniform samplerBuffer hitList;   // a patch each: packed direction from the centre, age 0..1 (a large pulse: 2 more, Shields.h LARGE_PULSE)
uniform vec4 hitReach;       // by look: how far a hit's light runs from it, as a chord of the unit sphere
uniform vec4 hitFull;        // by look: a hit's light holds for this share of its time, then fades to nothing
out vec4 frag;

float hash(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }   // no sin
float noise(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
	           mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
// a soft, slowly drifting haze over the sphere: two octaves of smooth noise, no cells or lines (bug 18, owner 2026-12-26:
// smooth shields, no hexes). DESIGN: the scales and speeds. Reference only: the original layers slowly shifting noise
// maps under a faint alpha (effects/mesh.fx ShieldPS); this is our own formula, no texture
float haze(vec3 n, float seed, float speed) {
	return noise(n * 2.2 + vec3(seed, now * 0.05 * speed, 0.0)) * 0.65 + noise(n * 4.5 + vec3(0.0, -now * 0.08 * speed, seed)) * 0.35;
}

// Shields.cpp PackDirection undone
vec3 direction(float p) {
	vec2 e = vec2(floor(p / 4096.0), mod(p, 4096.0)) / 4095.0 * 2.0 - 1.0;
	vec3 d = vec3(e.x, 1.0 - abs(e.x) - abs(e.y), e.y);
	if (d.y < 0.0) d.xz = (1.0 - abs(d.zx)) * vec2(d.x < 0.0 ? -1.0 : 1.0, d.z < 0.0 ? -1.0 : 1.0);
	return normalize(d);
}

// how far a point is from a hit: the chord, on a sphere of radius 1
float chord(vec3 n, vec3 h) { return length((n - h) * vStretch); }

// one hit's light, at a distance from it in shares of its reach: a ring that runs out from the hit, slowing, with a weaker glow inside it
float ring(float d, float age) {
	float front = age * (2.0 - age);
	float q = (d - front) * (d < front ? 2.5 : 6.0);
	return exp(-q * q);
}
// PARITY: CzarSphereSection_lod0.scm is 4 times as wide as the patch of a hit at the edge (SphereSection01_lod0.scm)
const float LARGE_REACH = 4.0;
// DESIGN: however many hits meet at one place, they light it as two do: a dome under fire stays see-through
const float HITS_MOST = 2.0;

void main() {
	vec3 n = normalize(vN);
	bool dome = vState.w > 0.5;
	if (dome && n.y < -(vState.w - 1.0) - 0.02) discard;          // cut at the unit's ground (the centre may stand above it)
	int look = int(vRim.w + 0.5);
	float assemble = vState.x, flick = vState.z, seed = vState2.w;

	vec3 V = normalize(camPos - vW);
	vec3 face3 = normalize(vFace);
	float facing = abs(dot(face3, V));
	float fres = pow(1.0 - facing, 2.5);

	// bug 18: every look is a smooth gradient with a gentle edge glow, in the race's colours; no panels, strands or cells
	float drift = haze(n, seed, look == 3 ? 3.0 : 1.0);         // 0..1, smooth
	float theta = 0.5 - n.y * 0.5;                              // 0 at the top, 1 at the bottom (by height, no acos)

	float body = 0.0, line = 0.0;                              // DESIGN: the looks' strengths
	if (look == 0) {                                            // Human: a clear field, brighter towards the crown, a soft rim
		body = (0.45 + 0.15 * n.y) + 0.55 * fres + 0.12 * (drift - 0.5);
		line = 0.25 * pow(fres, 2.0);
	} else if (look == 1) {                                     // Arachnid: pearly silk, a soft sheen gathered at the crown
		body = 0.28 + 0.55 * fres + 0.15 * smoothstep(0.2, 1.0, n.y) + 0.10 * (drift - 0.5);
		line = 0.15 * pow(fres, 3.0);
	} else if (look == 2) {                                     // The Grey: glass, a strong smooth edge and one soft highlight
		float spec = pow(max(dot(reflect(-V, face3), normalize(vec3(0.3, 1.0, 0.2))), 0.0), 24.0);
		body = 0.30 + 1.2 * fres; line = spec * 0.8;
	} else {                                                    // Hadean: warm air, a slow soft shimmer
		body = (0.35 + 0.65 * fres) * (0.6 + 0.4 * drift);
		line = 0.2 * smoothstep(0.55, 0.9, drift) * (0.4 + 0.6 * fres);
	}

	// assemble
	float k = 1.0, front = 0.0;
	if (assemble < 1.0) {
		float lim, pos;
		if (look == 1) { lim = assemble * (dome ? 0.52 : 1.02); pos = theta; }                          // spun from the top down
		else if (look == 2) { lim = assemble * 1.05; pos = abs(n.y); }                                   // grows from the equator
		else { lim = mix(dome ? 0.0 : -1.0, 1.05, assemble); pos = n.y + noise(n * 3.0 + now) * 0.08; }  // Human, Hadean: rises from the ground
		k = 1.0 - smoothstep(lim - 0.03, lim + 0.03, pos);          // a soft front, no hard line
		float q = (pos - lim) * 20.0;
		front = exp(-q * q);
		// DESIGN: overlapping Arachnid domes sweep the same pixels together. Limit each crest
		// to +0.10 alpha before additive blending, keeping the assembly timing and hit terms.
		if (look == 1 && dome) front *= 0.125;
	}

	// flicker as health falls: whole-shield dropouts and soft patches fading in and out
	if (flick > 0.0) {
		float g = hash(vec3(floor(now * 18.0), seed, 1.0));
		k *= 1.0 - flick * 0.6 * step(g, flick * 0.7);
		k *= 1.0 - flick * smoothstep(1.0 - flick * 0.5, 1.0, noise(n * 3.0 + vec3(floor(now * 12.0), seed, 0.0)));
	}

	// hits
	float lit = 0.0, hitLight = 0.0;                            // lit: 1 is the brightest of one hit
	int first = int(vHits.x + 0.5), count = int(vHits.y + 0.5);
	for (int i = 0; i < count; i++) {
		vec2 hit = texelFetch(hitList, first + i).xy;
		bool large = hit.y > 1.5;
		float age = large ? hit.y - 2.0 : hit.y;
		float d = chord(n, direction(hit.x)) / (hitReach[look] * (large ? LARGE_REACH : 1.0));
		if (d > 1.6) continue;                                      // its light ends before
		float fade = min((1.0 - age) / (1.0 - hitFull[look]), 1.0);
		if (look == 1) lit += (1.0 - smoothstep(0.7, 1.0, d)) * (0.6 + 0.4 * ring(d, age)) * fade;   // a soft patch round the hit, standing
		else if (look != 2) lit += ring(d, age) * fade;
		else for (int j = 1; j <= 3; j++) { float q = (d - age * (2.0 - age) * float(j) / 3.0) * 9.0; lit += exp(-q * q) * fade; }   // the glass rings: three rings
	}
	lit = HITS_MOST * tanh(min(lit / HITS_MOST, 9.0));
	// The strengths: within its reach a hit of the original adds 0.06 of light in the mean at its brightest, 0.03 on an Arachnid shield
	// (its shader over its own mesh and textures); ours 0.09 and 0.04
	if (count == 0) {}
	else if (look == 0) hitLight = lit * 0.18;                 // DESIGN: a smooth glow round the hit, near the strengths above
	else if (look == 1) hitLight = lit * 0.08;
	else if (look == 2) hitLight = lit * 0.2;
	else hitLight = lit * (0.12 + 0.3 * line);                 // the shimmer glows brighter

	vec3 base = mix(vFill.rgb, vRim.rgb, clamp(fres * 1.4, 0.0, 1.0));
	float a = vFill.a * (body + line) * k + front * 0.8 + hitLight * max(k, 0.3);
	vec3 col = base + vec3(1.0) * min(hitLight * 0.5 + front * 0.5, 1.0);
	if (a <= 0.004) discard;
	frag = vec4(col, min(a, 1.0));
}
)";

inline constexpr const char* CLOAK_VS = R"(#version 330
layout (location = 0) in vec3 pos;
layout (location = 1) in vec4 posRad;    // centre, horizontal radius
layout (location = 2) in vec4 shape;     // vertical radius, mode (1 haze, 2 outline, 3 flash, 4 shockwave, 6 teleport pad bubble), amount 0..1, seed
layout (location = 3) in vec4 color;     // team colour, unused
uniform mat4 viewProj;
out vec3 vN;
out vec3 vW;
flat out vec3 vCentre;
flat out vec4 vShape, vColor;
void main() {
	float grow = shape.y > 2.5 && shape.y < 3.5 ? 1.0 + 0.5 * shape.z : 1.0;
	vec3 w = posRad.xyz + pos * vec3(posRad.w, shape.x, posRad.w) * grow;
	gl_Position = viewProj * vec4(w, 1.0);
	vN = pos; vW = w; vCentre = posRad.xyz; vShape = shape; vColor = color;
}
)";

inline constexpr const char* CLOAK_FS = R"(#version 330
in vec3 vN;
in vec3 vW;
flat in vec3 vCentre;
uniform mat4 viewProj;
flat in vec4 vShape, vColor;
uniform float now;
uniform vec3 camPos;
uniform vec4 view;            // viewport x, y, width, height
uniform float refract;        // 1 with the screen copy, 0 without
uniform sampler2D screenTex;
out vec4 frag;                // premultiplied: rgb added, alpha covers what is behind
float hash(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float noise(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
	           mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
void main() {
	vec3 n = normalize(vN);
	vec3 V = normalize(camPos - vW);
	float facing = abs(dot(normalize(vec3(n.x, n.y * 0.8, n.z)), V));
	float rim = pow(1.0 - facing, 3.0);
	int mode = int(vShape.y + 0.5);
	float amt = vShape.z, seed = vShape.w;
	if (mode == 1) {                                        // own cloak: moving light bands over the translucent skin, no refraction (as the original)
		float wob = noise(n * 4.0 + vec3(now * 1.3, now * 0.7, seed * 9.0));
		float sweep = smoothstep(0.7, 1.0, 0.5 + 0.5 * sin(n.y * 9.0 + n.x * 3.0 - now * 4.0 + seed * 6.0));
		frag = vec4(vColor.rgb * (rim * 0.8 + sweep * (0.25 + rim) * 0.5) * (0.7 + 0.6 * wob) * amt + vec3(0.12) * sweep * amt, 0.0);
	} else if (mode == 4) {                                 // shockwave: the picture behind bends at the front
		float front = (1.0 - smoothstep(0.15, 0.75, facing)) * amt;
		if (refract > 0.5 && gl_FrontFacing) {
			vec2 suv = (gl_FragCoord.xy - view.xy) / view.zw;
			float wob = noise(n * 6.0 + vec3(now * 6.0)) - 0.5;
			vec2 off = normalize(n.xy + vec2(0.001)) * (0.025 + 0.02 * wob) * front;
			frag = vec4(texture(screenTex, clamp(suv - off, vec2(0.0), vec2(1.0))).rgb * front + vColor.rgb * rim * 0.12 * amt, front);
		} else {
			frag = vec4(vColor.rgb * rim * 0.3 * amt, 0.0);
		}
	} else if (mode == 6) {                                 // a teleport pad's lens about its centre (seed: how bright its rim is, 0 round a tear); only ever drawn with the copy
		if (refract < 0.5 || !gl_FrontFacing) discard;
		vec2 suv = (gl_FragCoord.xy - view.xy) / view.zw;
		vec4 mid = viewProj * vec4(vCentre, 1.0);
		vec2 d = suv - (mid.xy / mid.w * 0.5 + 0.5);              // offsets go by this, so they shrink with the bubble on the screen
		float rho = sqrt(max(1.0 - facing * facing, 0.0));        // 0 in the middle, 1 at the outline
		float wob = noise(n * 5.0 + vec3(now * 7.0)) - 0.5;
		float bend = amt * (0.22 + 0.60 * rho * rho) * (1.0 + 0.35 * wob);
		float cover = 1.0 - smoothstep(0.93, 1.0, rho);
		vec3 c = vec3(texture(screenTex, clamp(suv - d * bend * 0.985, vec2(0.0), vec2(1.0))).r,
			texture(screenTex, clamp(suv - d * bend, vec2(0.0), vec2(1.0))).g,
			texture(screenTex, clamp(suv - d * bend * 1.015, vec2(0.0), vec2(1.0))).b);
		frag = vec4(c * cover + mix(vec3(1.0), vColor.rgb, 0.6) * smoothstep(0.80, 0.97, rho) * cover * 0.34 * amt * vShape.w, cover);
	} else if (mode == 5) {                                 // sonar ping: a thin ring where the flat shell's side is vertical
		float band = 1.0 - smoothstep(0.0, 0.3, abs(n.y));   // DESIGN
		frag = vec4(vColor.rgb * band * 1.2 * amt, 0.0);
	} else if (mode == 2) {                                 // ally: a faint outline
		frag = vec4(vColor.rgb * rim * 0.45 * amt, 0.0);
	} else {                                                // decloak flash
		float f = 1.0 - amt;
		float a = f * f * (0.35 + 1.2 * rim);
		frag = vec4(mix(vec3(1.0), vColor.rgb, 0.35) * a, 0.0);
	}
	if (frag.a <= 0.0 && dot(frag.rgb, vec3(1.0)) < 0.003) discard;
}
)";

} // namespace KT1::FxFields

#endif

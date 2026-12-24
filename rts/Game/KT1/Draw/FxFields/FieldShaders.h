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
layout (location = 4) in vec4 state;     // assemble 0..1, down progress (-1 none), flicker, dome (0 sphere; 1 + cut share)
layout (location = 5) in vec4 state2;    // down kind (1 collapse, 2 fade), up, health, seed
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
	if (state.y >= 0.0 && state2.x < 1.5) r *= 1.0 + 0.10 * state.y;      // a collapse swells as it breaks
	vec3 w = posRad.xyz + (axisX.xyz * pos.x + axisY.xyz * pos.y + axisZ.xyz * pos.z) * r;
	if (state2.y < 0.5 && state.y < 0.0 && state.w > 0.5) w = posRad.xyz + vec3(pos.x * r, 3.0 - (state.w - 1.0) * r, pos.z * r);   // down dome: a flat disc on its unit's ground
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
uniform float hitPatch;      // the hit patch radius, as a chord of the unit sphere
uniform vec4 hitFull;        // by look: a hit's light holds for this share of its time, then fades to nothing
out vec4 frag;

float hash(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }   // no sin
float noise(vec3 p) {
	vec3 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
	           mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
// hex grid: xy = offset from the cell centre, zw = cell id
const vec2 HS = vec2(1.0, 1.7320508);
vec4 hexCell(vec2 p) {
	vec4 c = floor(vec4(p, p - vec2(0.5, 1.0)) / HS.xyxy) + 0.5;
	vec4 h = vec4(p - c.xy * HS, p - (c.zw + 0.5) * HS);
	return dot(h.xy, h.xy) < dot(h.zw, h.zw) ? vec4(h.xy, c.xy) : vec4(h.zw, c.zw + 0.5);
}
float hexEdge(vec2 h) { h = abs(h); return 0.5 - max(dot(h, HS * 0.5), h.x); }

const float HIT_MOST = 0.5;   // DESIGN: the most light all hits together add at a point

// Shields.cpp PackDirection undone
vec3 direction(float p) {
	vec2 e = vec2(floor(p / 4096.0), mod(p, 4096.0)) / 4095.0 * 2.0 - 1.0;
	vec3 d = vec3(e.x, 1.0 - abs(e.x) - abs(e.y), e.y);
	if (d.y < 0.0) d.xz = (1.0 - abs(d.zx)) * vec2(d.x < 0.0 ? -1.0 : 1.0, d.z < 0.0 ? -1.0 : 1.0);
	return normalize(d);
}

// how far a point is from a hit: the chord, on a sphere of radius 1
float chord(vec3 n, vec3 h) { return length((n - h) * vStretch); }

// ripple light from one hit: a ring running out from the impact and a spot at it, both times its fade, 1 to 0
vec2 ripple(vec4 h, vec3 n, float fade) {
	float ang = chord(n, h.xyz);                                // close to the angle, no acos
	float front = h.w * 1.5;
	float dr = (ang - front) * 10.0;
	float ring = exp(-dr * dr) * fade;
	float ds = ang * 2.63;
	float spot = exp(-ds * ds) * fade;
	return vec2(ring, spot);
}

// the broad lit patch facing a hit: flat inside hitPatch, soft edge
// a large pulse lights the whole half that faces it (the Czar: its mesh spans the hull, CzarSphereSection)
float patchLight(vec4 h, vec3 n, bool large, float fade) {
	float ang = chord(n, h.xyz);
	return (large ? smoothstep(0.0, 0.1, dot(n, h.xyz)) : 1.0 - smoothstep(hitPatch * 0.6, hitPatch, ang)) * fade;
}

void main() {
	vec3 n = normalize(vN);
	bool dome = vState.w > 0.5;
	if (dome && n.y < -(vState.w - 1.0) - 0.02) discard;          // cut at the unit's ground (the centre may stand above it)
	int look = int(vRim.w + 0.5);
	float assemble = vState.x, down = vState.y, flick = vState.z;
	float downKind = vState2.x, up = vState2.y, seed = vState2.w;

	// a dome that is down and finished its effect: only a pulsing ring on the ground
	if (up < 0.5 && down < 0.0) {
		float d = length(vN.xz);                                      // the disc's radius share (flattened in the vertex shader)
		float ring = smoothstep(0.86, 0.93, d) * (1.0 - smoothstep(0.97, 1.0, d));
		float dash = step(0.35, fract(atan(vN.z, vN.x) * 24.0 / 6.2831853 + now * 0.25));
		float pulse = 0.45 + 0.3 * sin(now * 3.2 + seed);
		float a = ring * pulse * (0.5 + 0.5 * dash) + 0.05 * smoothstep(0.3, 1.0, d) * pulse;
		if (a <= 0.004) discard;
		frag = vec4(vRim.rgb, a);
		return;
	}

	vec3 V = normalize(camPos - vW);
	vec3 face3 = normalize(vFace);
	float facing = abs(dot(face3, V));
	float fres = pow(1.0 - facing, 2.5);

	// panels: hexagons on the six faces of a cube projected onto the sphere (few seams, flat-looking cells)
	vec3 an = abs(n);
	float face; vec2 uv;
	if (an.x >= an.y && an.x >= an.z) { face = n.x > 0.0 ? 0.0 : 1.0; uv = n.zy / an.x; }
	else if (an.y >= an.z)            { face = n.y > 0.0 ? 2.0 : 3.0; uv = n.xz / an.y; }
	else                              { face = n.z > 0.0 ? 4.0 : 5.0; uv = n.xy / an.z; }
	float cells = clamp(vR / 14.0, 2.5, 9.0);
	// whole cells on each side of a face's edge: the row that meets it lies half on this face and half on the next, as one cell. The
	// edge between the top and the east and west faces has the pattern turned, and stays a seam
	vec4 hc = hexCell(uv * vec2(round(cells * 2.0) * 0.5, round(cells / 0.8660254) * 0.8660254));
	vec3 cellId = vec3(hc.zw, face + seed * 7.0);
	float cellRnd = hash(cellId);
	float e = hexEdge(hc.xy);
	float aa = fwidth(e) * 1.5;
	float edge = 1.0 - smoothstep(0.02, 0.05 + aa, e);
	float theta = 0.5 - n.y * 0.5;                              // 0 at the top, 1 at the bottom (by height, no acos)

	float body = 0.0, line = 0.0;
	if (look == 0) {                                            // Human: flat hex panels
		body = 0.55 + 0.45 * fres; line = edge * 0.9;
	} else if (look == 1) {                                     // Arachnid: silk web
		float phi = atan(n.z, n.x) / 6.2831853;
		float ds = 0.5 - abs(fract(phi * 14.0) - 0.5);                         // radial strands
		float dr = 0.5 - abs(fract(theta * 18.0 + phi * 0.5) - 0.5);           // the spiral
		float strand = max(1.0 - smoothstep(0.0, 0.03 + fwidth(phi * 14.0), ds), 1.0 - smoothstep(0.0, 0.04 + fwidth(theta * 18.0), dr));
		body = 0.25 + 0.55 * fres; line = strand * 0.8;
	} else if (look == 2) {                                     // The Grey: glass
		float spec = pow(max(dot(reflect(-V, face3), normalize(vec3(0.3, 1.0, 0.2))), 0.0), 24.0);
		body = 0.30 + 1.2 * fres; line = spec * 0.8;
	} else {                                                    // Hadean: rippling hot air
		float h = noise(n * 5.0 + vec3(0.0, -now * 1.1, seed)) * 0.6 + noise(n * 11.0 + vec3(now * 0.4, -now * 2.0, 0.0)) * 0.4;
		body = (0.25 + 0.75 * h) * (0.35 + 0.65 * fres); line = smoothstep(0.62, 0.8, h) * 0.5;
	}

	// assemble
	float k = 1.0, front = 0.0;
	if (assemble < 1.0) {
		if (look == 0) {                                        // panel by panel, each flickering as it comes in
			float d = cellRnd * 0.75;
			k = smoothstep(d, d + 0.12, assemble);
			if (k > 0.0 && k < 1.0) k *= hash(cellId + floor(now * 28.0)) > 0.4 ? 1.0 : 0.25;
			front = (k > 0.0 && k < 1.0) ? 0.6 : 0.0;
		} else {
			float lim, pos;
			if (look == 1) { lim = assemble * (dome ? 0.52 : 1.02); pos = theta; }                          // spun from the top down
			else if (look == 2) { lim = assemble * 1.05; pos = abs(n.y); }                                   // grows from the equator
			else { lim = mix(dome ? 0.0 : -1.0, 1.05, assemble); pos = n.y + noise(n * 6.0 + now) * 0.12; }  // rises from the ground
			k = step(pos, lim);
			float q = (pos - lim) * 20.0;
			front = exp(-q * q);
		}
	}

	// down: collapse (flash, panels breaking away) or fade
	float flash = 0.0;
	if (down >= 0.0) {
		if (downKind < 1.5) {
			if (cellRnd < down * 1.25) discard;
			k *= 1.0 - down;
			flash = pow(1.0 - down, 3.0) * 1.4;
			line += (1.0 - down) * 0.8;
		} else {
			k *= (1.0 - down) * step(theta, 1.0 - down * 0.6);
		}
	}

	// flicker as health falls: whole-shield dropouts and single panels blinking
	if (flick > 0.0) {
		float g = hash(vec3(floor(now * 18.0), seed, 1.0));
		k *= 1.0 - flick * 0.6 * step(g, flick * 0.7);
		k *= 1.0 - flick * step(hash(cellId + floor(now * 12.0)), flick * 0.5);
	}

	// hits
	vec2 rp = vec2(0.0);
	float rr = 0.0, lit = 0.0, hitLight = 0.0;
	int first = int(vHits.x + 0.5), count = int(vHits.y + 0.5);
	for (int i = 0; i < count; i++) {
		vec2 hit = texelFetch(hitList, first + i).xy;
		bool large = hit.y > 1.5;
		vec4 h = vec4(direction(hit.x), large ? hit.y - 2.0 : hit.y);
		float fade = min((1.0 - h.w) / (1.0 - hitFull[look]), 1.0);
		rp += ripple(h, n, fade);
		lit += patchLight(h, n, large, fade);
		if (look != 2) continue;
		float ang = chord(n, h.xyz);
		for (int j = 1; j <= 3; j++) { float q = (ang - h.w * 1.6 * float(j) / 3.0) * 20.0; rr += exp(-q * q) * fade; }   // the glass rings: three rings
	}
	// The strengths: one hit of the original adds 0.02 to 0.05 of light over its patch at most (its shader over its own two textures),
	// so the hits of a whole group stay readable as hits. One hit of ours lies above that, about four times
	if (count == 0) {}
	else if (look == 0) hitLight = rp.x * (0.2 + 0.4 * edge) + rp.y * 0.12;                   // the panels round the hit light up
	else if (look == 1) hitLight = (rp.x + rp.y) * line * 0.9 + rp.y * 0.08;             // the strands glisten
	else if (look == 2) hitLight = rr * 0.25 + rp.y * 0.12;
	else hitLight = rp.y * 0.25 + rp.x * 0.15;                                        // hot air glows brighter
	hitLight += 0.03 * lit;
	// many at once level off here, so that a group's fire never hides what stands under the shield (L22071: 31 guns, solid white)
	hitLight = HIT_MOST * (1.0 - exp(-hitLight / HIT_MOST));

	vec3 base = mix(vFill.rgb, vRim.rgb, clamp(fres * 1.4, 0.0, 1.0));
	float a = vFill.a * (body + line) * k + front * 0.8 + hitLight * max(k, 0.3) + flash;
	vec3 col = base + vec3(1.0) * min(hitLight * 0.5 + front * 0.5 + flash * 0.6, 1.0);
	if (look == 3) col = mix(col, vec3(1.0, 0.82, 0.45), clamp(hitLight * 0.6, 0.0, 1.0));
	if (a <= 0.004) discard;
	frag = vec4(col, min(a, 1.0));
}
)";

inline constexpr const char* CLOAK_VS = R"(#version 330
layout (location = 0) in vec3 pos;
layout (location = 1) in vec4 posRad;    // centre, horizontal radius
layout (location = 2) in vec4 shape;     // vertical radius, mode (1 haze, 2 outline, 3 flash, 4 shockwave), amount 0..1, seed
layout (location = 3) in vec4 color;     // team colour, unused
uniform mat4 viewProj;
out vec3 vN;
out vec3 vW;
flat out vec4 vShape, vColor;
void main() {
	float grow = shape.y > 2.5 && shape.y < 3.5 ? 1.0 + 0.5 * shape.z : 1.0;
	vec3 w = posRad.xyz + pos * vec3(posRad.w, shape.x, posRad.w) * grow;
	gl_Position = viewProj * vec4(w, 1.0);
	vN = pos; vW = w; vShape = shape; vColor = color;
}
)";

inline constexpr const char* CLOAK_FS = R"(#version 330
in vec3 vN;
in vec3 vW;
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

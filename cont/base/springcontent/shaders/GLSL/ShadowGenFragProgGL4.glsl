#version 430 core

#if (GL_ARB_conservative_depth == 1)
	layout(depth_unchanged) out float gl_FragDepth;
#endif

uniform vec4 alphaCtrl = vec4(0.5, 1.0, 0.0, 0.0); // < 0.5
layout(binding = 0) uniform sampler2D tex2;

in Data {
	vec4 uvCoord;
	vec3 kt1Place; // KT1 hook: build look 4 (ShadowGenVertProgGL4.glsl)
	flat vec3 kt1Frame;
	flat int kt1Look;
};

bool AlphaDiscard(float a) {
	float alphaTestGT = float(a > alphaCtrl.x) * alphaCtrl.y;
	float alphaTestLT = float(a < alphaCtrl.x) * alphaCtrl.z;

	return ((alphaTestGT + alphaTestLT + alphaCtrl.w) == 0.0);
}

float kt1CellHash3(ivec3 p) {
	uint h = (uint(p.x) * 1597334677u) ^ (uint(p.y) * 3812015801u) ^ (uint(p.z) * 2798796415u);
	h = (h ^ (h >> 15u)) * 2246822519u;
	return float((h ^ (h >> 13u)) >> 16u) / 65535.0;
}
// KT1 hook: build look 4 (owner 2027-01-01): girders first, then plates. How far inside its plates a point lies; under 0 a girder;
// FRAME_NONE: nothing there. place: in the model; high: 0 foot, 1 top; seam: how near it is to the edge of its plate, 0 to 1.
// The model pass and the shadow pass hold the same lines
const float FRAME_NONE = -9.0;
float kt1Framed(vec3 place, float high, float built, float tall, vec3 dx, vec3 dy, float grain, out float seam, out float fine) {
	float cells = 9.0 / clamp(tall, 14.0, 60.0);
	vec3 q = place * cells, f = abs(fract(q) - 0.5) * 2.0, n = abs(cross(dx, dy));
	vec2 z = n.y > n.x && n.y > n.z ? f.xz : (n.x > n.z ? f.yz : f.xy);
	float odd = kt1CellHash3(ivec3(floor(q)) + 64) - 0.5, d = built * 1.12 - 0.02 - high - 0.16 * odd;
	seam = max(z.x, z.y);
	fine = max(length(dx), length(dy)) * cells * 2.0; // what one pixel spans of it
	if (d >= 0.0) return d;
	if (high + 0.10 * odd > built * 3.2) return FRAME_NONE;
	float bar = smoothstep(-0.5 * fine, 0.5 * fine, max(seam - 0.80, 0.13 - abs(z.x - z.y)));
	return grain < mix(bar, 0.5, smoothstep(0.5, 1.4, fine)) ? d : FRAME_NONE; // too fine to see: half of it, no shimmer
}

// KT1 hook: build look 3, a mesh that is not cut: a block not yet there casts no shadow (kt1BlockMissing in ModelFragProgGL4.glsl)
bool kt1BlockMissing(float high, float tall) {
	float size = max(tall / 5.0, 2.0);
	return high * 0.84 + 0.16 * kt1CellHash3(ivec3(floor(kt1Place / size)) + 64) > kt1Frame.x * 1.06;
}

void main() {
	vec3 kt1Dx = dFdx(kt1Place), kt1Dy = dFdy(kt1Place); // KT1 hook: build look 4: the shadow of the girders
	float kt1High = (kt1Place.y - kt1Frame.y) * kt1Frame.z;
	if (kt1Frame.x >= 0.0 && kt1Look == 3) {
		if (kt1BlockMissing(kt1High, 1.0 / kt1Frame.z)) discard;
	} else if (kt1Frame.x >= 0.0 && kt1Look == 2) { // KT1 hook: build look 2: not yet poured, only its outline there (as in the model pass)
		if (kt1Frame.x < 1.0 && kt1High > kt1Frame.x * 1.10 - 0.03) discard;
	} else if (kt1Frame.x >= 0.0) {
		float seam, fine, grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
		if (kt1Framed(kt1Place, kt1High, kt1Frame.x, 1.0 / kt1Frame.z, kt1Dx, kt1Dy, grain, seam, fine) == FRAME_NONE) discard;
	}
	if (AlphaDiscard(texture(tex2, uvCoord.xy).a))
		discard;
}

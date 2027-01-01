#version 430 core

layout(binding = 0) uniform sampler2D tex1;
layout(binding = 1) uniform sampler2D tex2;

#if (USE_SHADOWS == 1)
	layout(binding = 2) uniform sampler2DShadow shadowTex;
	layout(binding = 3) uniform sampler2D shadowColorTex;
#endif

layout(binding = 4) uniform samplerCube reflectTex;

layout(std140, binding = 1) uniform UniformParamsBuffer {
	vec3 rndVec3; //new every draw frame.
	uint renderCaps; //various render booleans

	vec4 timeInfo;     //gameFrame, drawSeconds, interpolated(unsynced)GameSeconds(synced), frameTimeOffset
	vec4 viewGeometry; //vsx, vsy, vpx, vpy
	vec4 mapSize;      //xz, xzPO2
	vec4 mapHeight;    //height minCur, maxCur, minInit, maxInit

	vec4 fogColor;  //fog color
	vec4 fogParams; //fog {start, end, 0.0, scale}

	vec4 sunDir;

	vec4 sunAmbientModel;
	vec4 sunAmbientMap;
	vec4 sunDiffuseModel;
	vec4 sunDiffuseMap;
	vec4 sunSpecularModel;
	vec4 sunSpecularMap;

	vec4 shadowDensity; // {ground, units, 0.0, 0.0}

	vec4 windInfo; // windx, windy, windz, windStrength
	vec2 mouseScreenPos; //x, y. Screen space.
	uint mouseStatus; // bits 0th to 32th: LMB, MMB, RMB, offscreen, mmbScroll, locked
	uint mouseUnused;
	vec4 mouseWorldPos; //x,y,z; w=0 -- offmap. Ignores water, doesn't ignore units/features under the mouse cursor

	vec4 teamColor[2048]; // [0..254] team colors, [255] reserved, [256..2047] custom palette
};

in Data {
	centroid vec4 uvCoord;
	vec4 teamCol;

	vec4 worldPos;
	vec3 worldNormal;

	// main light vector(s)
	vec3 worldCameraDir;
	// shadowPosition
	vec4 shadowVertexPos;
	// Auxilary
	float fogFactor;
};

uniform int shadingMode = 0; //NORMAL_SHADING

uniform vec4 alphaCtrl = vec4(0.0, 0.0, 0.0, 1.0); //always pass
uniform vec4 colorMult = vec4(1.0);
flat in vec3 kt1Tint; // KT1 hook: model tint (ModelVertProgGL4.glsl)
flat in float kt1Wreck; // KT1 hook: wreck look (ModelVertProgGL4.glsl): 0 not a wreck, else 1 + faction
in vec4 kt1ModelPlace; // KT1 hook: wreck look
flat in float kt1Dissolve; // KT1 hook: 20-037 dissolve (ModelVertProgGL4.glsl)
in vec2 kt1Build;
flat in int kt1Look; // KT1 hook: build look (ModelVertProgGL4.glsl)
flat in vec2 kt1Block; // KT1 hook: build look 3
flat in float kt1Tall; // KT1 hook: build look
flat in float kt1InWorld; // KT1 hook: underwater tint (ModelVertProgGL4.glsl)
in vec3 kt1ShadowNrm; // KT1 hook: bug 11 normal offset (ModelVertProgGL4.glsl)
uniform vec4 nanoColor = vec4(0.0);

bool AlphaDiscard(float a) {
	float alphaTestGT = float(a > alphaCtrl.x) * alphaCtrl.y;
	float alphaTestLT = float(a < alphaCtrl.x) * alphaCtrl.z;

	return ((alphaTestGT + alphaTestLT + alphaCtrl.w) == 0.0);
}

// KT1 hook: HillShade (Core/TerrainTypes/HillShade.h): the hills' own shade. r: its height in the air, g: its height over the ground
layout(binding = 28) uniform sampler2D kt1HillTex;
uniform vec4 kt1Hill; // 1 / elmos a texel, lowest height, height range (0: off), density
float kt1HillLit(vec3 p) {
	if (kt1Hill.z <= 0.0) return 1.0;
	float top = kt1Hill.y + texture(kt1HillTex, (p.xz * kt1Hill.x + 0.5) / vec2(textureSize(kt1HillTex, 0))).r * kt1Hill.z;
	return 1.0 - smoothstep(0.0, 6.0, top - p.y) * kt1Hill.w;
}

vec3 GetShadowMult(vec3 shadowCoord, float NdotL) {
	float kt1Lit = mix(1.0, kt1HillLit(worldPos.xyz), kt1InWorld);
	#if (USE_SHADOWS == 1)
		// KT1 hook (bug 11, shadow acne on models; docs/fx/SHADOWS.md): the receiver moves out along its normal by 1 to 2.5
		// shadow texels (more as the surface turns from the sun), so a face never compares against its own rasterised depth,
		// and four bilinear compares half a texel apart (a 3x3 tent) give soft edges in place of stair steps. One compare
		// with only polygon offset 1,1 on the casters put a dark diamond on every triangle and hard texel steps on edges.
		vec2 kt1Tx = 1.0 / vec2(textureSize(shadowTex, 0));
		float kt1Off = (1.0 + 1.5 * (1.0 - clamp(NdotL, 0.0, 1.0))) * kt1Tx.x;
		vec3 kt1C = shadowCoord + kt1ShadowNrm * kt1Off;
		float kt1Sh = 0.25 * (texture(shadowTex, kt1C + vec3(-0.5, -0.5, 0.0) * kt1Tx.xyx).r
		                    + texture(shadowTex, kt1C + vec3( 0.5, -0.5, 0.0) * kt1Tx.xyx).r
		                    + texture(shadowTex, kt1C + vec3(-0.5,  0.5, 0.0) * kt1Tx.xyx).r
		                    + texture(shadowTex, kt1C + vec3( 0.5,  0.5, 0.0) * kt1Tx.xyx).r);
		float sh = min(kt1Sh, smoothstep(0.0, 0.35, NdotL));
		vec3 shColor = texture(shadowColorTex, shadowCoord.xy).rgb;
		return min(mix(1.0, sh, shadowDensity.y) * shColor, vec3(kt1Lit));
	#else
		return vec3(kt1Lit);
	#endif
}

#if (DEFERRED_MODE == 1)
	// sized by the color attachment count, MISCTEX is the last color output (ZVALTEX is the depth attachment)
	out vec4 fragColor[GBUFFER_MISCTEX_IDX + 1];
#else
	out vec4 fragColor;
#endif

// KT1 hook: D06b begin: texture contract 1.0. Use the same world-space lighting inputs
// and shadow coordinates as the normal model pass (UNITDRAW correction 6).
#if (DEFERRED_MODE == 0)
layout(binding = 6) uniform sampler2D kt1NormalTex;
uniform float kt1ArtEmissive = 2.0;
uniform int kt1Faction; // KT1 hook: faction-teamcolor-strength, FactionTeamColor::Faction
uniform float kt1ArtEnv = 1.0;
#endif
uniform int kt1ArtShading = 0;

#if (DEFERRED_MODE == 0)
// KT1 hook: underwater tint (UnderwaterTint.h): PARITY depth darkening and the water's colour, before the fog
uniform vec4 kt1WaterBase = vec4(0.0); // the map's water baseColor; w: 1 over the abyss depth, 0 without water
uniform vec4 kt1WaterDeep = vec4(0.0); // its minColor; w: UnderwaterTint::FLOOR_SHADE
vec3 kt1Underwater(vec3 lit, vec3 emitted) {
	float s = clamp(-worldPos.y * kt1WaterBase.w, 0.0, 1.0) * kt1InWorld;
	if (s <= 0.0) return lit + emitted;
	float down = exp(-2.0 * s), up = exp(-s / max(normalize(worldCameraDir).y, 0.0001));
	float lost = 1.0 - down * up;
	vec3 water = mix(kt1WaterBase.rgb, kt1WaterDeep.rgb, lost) * kt1WaterDeep.w;
	return mix((lit * down + emitted) * up, water, lost);
}

// cotangent frame from screen derivatives (S3O has no tangents); built on (u, 1 - v) as the bake's tangent space
vec3 kt1PerturbNormal(vec3 N, vec3 p, vec2 uv, vec3 t) {
	vec3 dp1 = dFdx(p);
	vec3 dp2 = dFdy(p);
	vec2 duv1 = dFdx(uv);
	vec2 duv2 = dFdy(uv);
	vec3 dp2perp = cross(dp2, N);
	vec3 dp1perp = cross(N, dp1);
	vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
	vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
	float invmax = inversesqrt(max(max(dot(T, T), dot(B, B)), 1e-12));
	return normalize(mat3(T * invmax, B * invmax, N) * t);
}

// KT1 hook: HighlightShoulder.h, bugs 25 and 28 of 2027-01-01: change both together
vec3 kt1HighlightShoulder(vec3 c) {
	const float KNEE = 0.6, WHITE = 2.8;
	float peak = max(c.r, max(c.g, c.b));
	if (peak <= KNEE) return c;
	float over = min(peak, WHITE) - KNEE, room = 1.0 - KNEE, reach = WHITE - KNEE;
	return c * ((KNEE + over / (1.0 + over * (1.0 / room - 1.0 / reach))) / peak);
}

vec3 kt1ArtColor(vec4 t1, vec4 t2) {
	vec3 nm = texture(kt1NormalTex, uvCoord.xy).rgb * 2.0 - 1.0;
	float emissive = t2.r;
	float roughness = clamp(t2.g, 0.0, 1.0);
	float ao = t2.b;
	float metal = t2.a;

	vec3 Ng = normalize(worldNormal);
	// The camera is constant across the triangle, so dFdx/dFdy of -worldCameraDir give world position derivatives.
	vec3 N = kt1PerturbNormal(Ng, -worldCameraDir, vec2(uvCoord.x, 1.0 - uvCoord.y), nm);
	vec3 V = normalize(worldCameraDir);
	vec3 L = normalize(sunDir.xyz);

	// KT1 hook: faction-teamcolor-strength (FactionTeamColor.h): PARITY per-faction team colour blend
	float kt1TcW = t1.a, kt1TcK = 1.0;
	if (kt1Faction == 1) kt1TcK = 0.6;
	else if (kt1Faction == 3) { kt1TcW = clamp(t1.a * 2.5, 0.0, 1.0); kt1TcK = t1.a * 0.4; }
	else if (kt1Faction == 4) kt1TcK = clamp(dot(N, V), 0.0, 1.0);
	// KT1 hook: build-teamcolor-fade (TeamColorFade.h): PARITY no team colour until 90% built, then a 10% ramp
	float kt1TeamFade = kt1Build.x > 0.0 ? clamp(((1.0 - min(kt1Build.x, 1.0)) - 0.9) * 10.0, 0.0, 1.0) : 1.0;
	vec3 albedo = mix(t1.rgb, teamCol.rgb * kt1TcK, kt1TcW * kt1TeamFade);


	float ndl = max(dot(N, L), 0.0);
	// Match the model pass for coloured shadows as well as the depth comparison.
	// KT1 hook (bug 11): the terminator fade from the face, not the normal map (ndl already shades the bumps once)
	vec3 shadow = GetShadowMult(shadowVertexPos.xyz / shadowVertexPos.w, max(dot(Ng, L), 0.0));
	float facing = smoothstep(0.0, 0.25, dot(Ng, L));

	vec3 diffuseColor = albedo * (1.0 - metal);
	vec3 light = sunAmbientModel.rgb * ao + sunDiffuseModel.rgb * ndl * facing * shadow * mix(1.0, ao, 0.5);
	vec3 color = diffuseColor * light;

	vec3 H = normalize(L + V);
	float shininess = exp2(1.0 + 9.0 * (1.0 - roughness));
	float spec = pow(max(dot(N, H), 0.0), shininess) * (shininess + 8.0) / 25.0 * facing;
	vec3 specTint = mix(vec3(0.04), albedo, metal);
	color += sunSpecularModel.rgb * specTint * spec * shadow * (1.0 - roughness * 0.5);

	vec3 env = texture(reflectTex, reflect(-V, N)).rgb;
	float fres = pow(1.0 - max(dot(N, V), 0.0), 4.0);
	float reflectAmount = (1.0 - roughness) * (0.1 + 0.9 * metal) + fres * 0.15 * (1.0 - roughness);
	color = mix(color, env * specTint * 2.0 + color * 0.3, clamp(reflectAmount, 0.0, 1.0) * kt1ArtEnv);

	color = kt1HighlightShoulder(color); // KT1 hook: the lit paint keeps its colour instead of clipping to white

	// KT1 hook: unit-emissive-add (UnitEmissive.h): PARITY emissive light is added, not mixed over the lit colour
	color = kt1Underwater(color, albedo * kt1ArtEmissive * clamp(emissive, 0.0, 1.0)); // KT1 hook: underwater tint

	return mix(fogColor.rgb, color, fogFactor);
}
#endif
// KT1 hook: D06b end

// KT1 hook: TCB-05: an opaque model's frame alpha is its glow (BloomGlow::ModelGlow); the opaque pass does not blend
float kt1Glow(float emissive) { return clamp(emissive, 0.0, 0.99) + 0.01; }
#if (DEFERRED_MODE == 0)
// KT1 hook: TCB-06: the faction's glow from team colour (BloomGlow::FactionGlow); mask is the team-colour mask (tex1 alpha)
float kt1FactionGlow(float emissive, float mask, vec3 tc) {
	float g = emissive;
	if (kt1Faction == 4) g += mask * (1.0 - dot(tc, vec3(0.299, 0.587, 0.114))) * 0.06;
	else if (kt1Faction == 3) g += mask * 0.13;
	else if (kt1Faction == 2) g = min(g, 0.3);
	return kt1Glow(g);
}
#endif

#define NORM2SNORM(value) (value * 2.0 - 1.0)
#define SNORM2NORM(value) (value * 0.5 + 0.5)

// The completed portion keeps its material and team markings. Above the moving edge,
// a cool translucent scaffold follows the same mesh and animation, including its roof.
vec3 constructionSurface(vec3 material, float noise) {
	float remaining = kt1Build.x;
	float height = clamp(kt1Build.y, 0.0, 1.0);
	float offset = height - (1.0 - remaining);
	float width = clamp(fwidth(kt1Build.y), 0.012, 0.065);
	float shell = smoothstep(-width, width, offset) * smoothstep(0.0, 0.18, remaining) * (0.35 + 0.65 * remaining);
	float edge = (1.0 - smoothstep(0.0, 1.6 * width, abs(offset))) * smoothstep(0.0, 0.05, remaining);
	// Match the opaque pass's dither instead of adding a second blended copy of the finished model.
	if (noise < max(kt1Dissolve, 0.38 * shell * (1.0 - edge))) discard;
	float light = dot(material, vec3(0.2126, 0.7152, 0.0722));
	vec3 steel = vec3(0.32, 0.57, 0.72) * (0.32 + light);
	vec3 shellColour = mix(steel, material, 0.28);
	vec3 seam = mix(vec3(0.58, 0.87, 1.0), teamCol.rgb, 0.18);
	return mix(mix(material, shellColour, shell), seam, 0.75 * edge);
}

// KT1 hook: wreck look 2 (owner's pick 2026-12-22): a unit wreck is its own model, burnt in patches laid out in model space, so
// they are the same size on every unit and run on across texture seams. Each faction keeps its own material.
struct Kt1WreckLook {
	vec3 tint;       // the finish that is left, times the unit's own colour
	vec3 soot;       // the burnt patches
	vec3 plain;      // colour the finish is levelled to first, keeping its light and dark
	vec3 rim;        // heat stain between soot and finish
	vec2 edge;       // where the noise turns from soot into finish; closer together = harder edge
	float cellSize;  // elmos across one patch
	float level;     // how far the finish is levelled to plain
	float stain;     // strength of the rim
	float cold;      // 1: glowing seams go out and turn black
};
const vec3 KT1_SEAM = vec3(0.043, 0.039, 0.043); // #0B0A0B
const Kt1WreckLook KT1_WRECK_LOOKS[4] = Kt1WreckLook[4](
	// Human: scorched steel, rust at the edge of the soot
	Kt1WreckLook(vec3(0.62, 0.60, 0.58), vec3(0.090, 0.082, 0.059), vec3(0.0), vec3(0.353, 0.251, 0.188), vec2(0.40, 0.56), 2.9, 0.0, 0.75, 0.0),
	// Arachnid: dead brown husk, charred black
	Kt1WreckLook(vec3(0.95, 0.90, 0.84), vec3(0.078, 0.063, 0.055), vec3(0.416, 0.329, 0.267), vec3(0.627, 0.541, 0.424), vec2(0.40, 0.56), 2.1, 0.75, 0.35, 0.0),
	// The Grey: dirty ceramic, burnt off in hard-edged patches
	Kt1WreckLook(vec3(0.80, 0.77, 0.72), vec3(0.102, 0.098, 0.098), vec3(0.0), vec3(0.478, 0.416, 0.345), vec2(0.42, 0.52), 2.9, 0.0, 0.60, 0.0),
	// Hadean: grey stone, every seam cold
	Kt1WreckLook(vec3(1.05, 1.03, 1.00), vec3(0.165, 0.153, 0.145), vec3(0.486, 0.459, 0.424), vec3(0.0), vec2(0.38, 0.58), 2.9, 1.0, 0.0, 1.0)
);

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
float kt1ValueNoise3(vec3 p) {
	ivec3 i = ivec3(floor(p)) + 64;
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	vec4 x = mix(vec4(kt1CellHash3(i), kt1CellHash3(i + ivec3(0, 1, 0)), kt1CellHash3(i + ivec3(0, 0, 1)), kt1CellHash3(i + ivec3(0, 1, 1))),
	             vec4(kt1CellHash3(i + ivec3(1, 0, 0)), kt1CellHash3(i + ivec3(1, 1, 0)), kt1CellHash3(i + ivec3(1, 0, 1)), kt1CellHash3(i + ivec3(1, 1, 1))), f.x);
	vec2 y = mix(x.xz, x.yw, f.y);
	return mix(y.x, y.y, f.z);
}
// width: cells in a pixel; an octave too fine to see becomes its mean, so a distant wreck does not shimmer
float kt1WreckNoise(vec3 p, float width) {
	const vec4 SCALE = vec4(1.0, 2.1, 4.3, 9.1), WEIGHT = vec4(0.42, 0.27, 0.18, 0.13), SHIFT = vec4(0.0, 7.0, 13.0, 29.0);
	float sum = 0.0;
	for (int i = 0; i < 4; ++i)
		sum += WEIGHT[i] * mix(kt1ValueNoise3(p * SCALE[i] + SHIFT[i]), 0.5, smoothstep(0.5, 1.5, width * SCALE[i]));
	return sum;
}
// color, glow: texture 1 rgb and texture 2 red as sampled; p, dx, dy: model-space place in elmos and its screen derivatives;
// up: y of the model-space normal; faction: FactionTeamColor::Faction (0 = none looks Human). Returns the new texture 1 rgb.
vec3 kt1WreckColor(vec3 color, float glow, vec3 p, vec3 dx, vec3 dy, float up, int faction) {
	Kt1WreckLook k = KT1_WRECK_LOOKS[clamp(faction, 1, 4) - 1];
	float width = max(length(dx), length(dy)) / k.cellSize;
	float n = kt1WreckNoise(p / k.cellSize, width);
	float g = kt1WreckNoise(p / (k.cellSize * 0.22) + 50.0, width / 0.22);
	float seam = k.cold * max(smoothstep(0.08, 0.30, glow), smoothstep(0.45, 0.65, color.r - color.b)); // lit, or painted as magma
	vec3 finish = mix(color, k.plain * (0.35 + 1.3 * dot(color, vec3(1.0 / 3.0))), k.level);
	float left = smoothstep(k.edge.x, k.edge.y, n + 0.25 * (g - 0.5) - 0.10 * (max(up, 0.0) - 0.5)); // 0 burnt, 1 finish left
	vec3 c = mix(k.soot * (0.55 + 0.9 * g), finish * k.tint * (0.75 + 0.5 * g), left);
	float b = (left - 0.5) / 0.28;
	c = mix(c, k.rim * (0.6 + 0.8 * g), exp(-b * b) * k.stain);
	return mix(c, KT1_SEAM, seam);
}

// KT1 hook: a wreck that dissolves as it is reclaimed (KT1 RaceWork.cpp EatenLayer, owner 2026-12-31): kt1Build.x is -(1 + what is
// left), or -(3 + what is left) in amber; y is the height in the model, 0..1. Gone above an uneven edge that gives light.
bool kt1Eaten() { return kt1Build.x < -0.5; }
float kt1EatenEdge(vec3 p, vec3 dx, vec3 dy) { // over 0: gone
	float code = -kt1Build.x;
	float left = code - (code > 2.5 ? 3.0 : 1.0);
	float uneven = kt1WreckNoise(p / 2.6, max(length(dx), length(dy)) / 2.6) - 0.5;
	return kt1Build.y - left - 0.16 * uneven * smoothstep(0.0, 0.1, 1.0 - left);
}
vec3 kt1EatenLight(vec3 color, float edge) {
	vec3 light = -kt1Build.x > 2.5 ? vec3(1.0, 0.68, 0.12) : vec3(0.30, 0.72, 1.0);
	float seam = smoothstep(-0.05, 0.0, edge), near = smoothstep(-0.22, 0.0, edge);
	return mix(color + light * 0.45 * near * near, mix(light, vec3(1.0), 0.45 * seam), seam);
}

#if (DEFERRED_MODE == 0)
// KT1 hook: build look (owner 2027-01-01; Core/UnitMaterial/BuildLook.h): each race's own way to come into being. The light is
// added to the lit model as in linear colour, and goes into the glow mask.
const vec3 KT1_SITE_INK[5] = vec3[5](vec3(1.0, 0.155, 0.012), vec3(1.0, 0.03, 0.01), vec3(1.0, 0.40, 0.014), vec3(0.03, 0.68, 0.62), vec3(1.0, 0.155, 0.012));
const vec3 KT1_SITE_PALE[5] = vec3[5](vec3(1.0, 0.55, 0.16), vec3(1.0, 0.45, 0.35), vec3(1.0, 0.80, 0.35), vec3(0.45, 1.0, 0.95), vec3(1.0, 0.55, 0.16));
vec3 kt1SiteHeat(float h) {
	int f = clamp(kt1Faction, 0, 4);
	h = clamp(h, 0.0, 1.0);
	return KT1_SITE_INK[f] * 2.4 * h * h + KT1_SITE_PALE[f] * 2.2 * pow(h, 6.0);
}
vec3 kt1SiteLit(vec3 c, vec3 heat) {
	return pow(1.0 - (1.0 - pow(clamp(c, 0.0, 1.0), vec3(2.2))) * exp(-heat), vec3(1.0 / 2.2));
}
// three octaves, 0..1, mostly near the middle; one too fine to see is left out, so far away it costs little and does not shimmer
float kt1SiteNoise(vec3 p, float width) {
	float sum = 0.5 * kt1ValueNoise3(p);
	sum += 0.3 * (width * 2.1 < 1.0 ? kt1ValueNoise3(p * 2.1 + 7.0) : 0.5);
	return sum + 0.2 * (width * 4.3 < 1.0 ? kt1ValueNoise3(p * 4.3 + 13.0) : 0.5);
}
// it rises out of the fire: hot where it leaves it, with glowing veins that cool on the way up
vec3 kt1RaisedSurface(vec3 c, vec3 p, float width, out float glow) {
	float live = smoothstep(0.0, 0.08, kt1Build.x), y = max(kt1Build.y, 0.0), t = mod(timeInfo.y, 512.0);
	float hot = clamp(1.0 - y / 0.42, 0.0, 1.0) * live;
	glow = 0.0;
	if (hot <= 0.0) return c;
	float cells = 18.0 / clamp(kt1Tall, 12.0, 45.0);
	width *= cells;
	float cr = width < 1.0 ? kt1SiteNoise(p * cells + vec3(0.0, t * 0.5, 0.0), width) : 0.5;
	float vein = smoothstep(0.07, 0.0, abs(cr - 0.5 + 0.02 * sin(t * 3.0))) * (1.0 - smoothstep(0.3, 1.0, width));
	float h = hot * hot * (0.60 + 0.5 * cr) + vein * (hot * 0.9 + 0.2 * live * exp(-y * 2.0)) + smoothstep(0.05, 0.0, y) * live * 0.9;
	glow = 0.7 * min(h, 1.0);
	return kt1SiteLit(c * mix(vec3(1.0), vec3(0.58, 0.49, 0.46), hot), kt1SiteHeat(h) * 0.84);
}
// it is filled from below and cools; above the glowing edge only its outline shows, in dots, so nothing is drawn twice
vec3 kt1PouredSurface(vec3 c, vec3 p, float width, float grain, out float glow) {
	float built = 1.0 - kt1Build.x, t = mod(timeInfo.y, 512.0), d = built * 1.10 - 0.03 - kt1Build.y;
	float cells = 12.0 / clamp(kt1Tall, 10.0, 45.0);
	if (abs(d) < 0.06)
		d += 0.10 * smoothstep(0.0, 0.08, built) * (1.0 - smoothstep(0.93, 1.0, built))
			* (width * cells < 1.0 ? kt1SiteNoise(vec3(p.x * 0.5, p.y * 0.35, p.z * 0.5) * cells + vec3(0.0, 40.0 - t * 0.07, 0.0), width * cells) - 0.5 : 0.0);
	if (d < 0.0) {
		float rows = kt1Build.y * clamp(kt1Tall * 0.45, 5.0, 16.0), fine = fwidth(rows);
		float ring = mix(smoothstep(0.80, 0.98, abs(fract(rows - t * 0.25) - 0.5) * 2.0), 0.12, smoothstep(0.25, 0.6, fine));
		float rim = 1.0 - abs(dot(normalize(worldNormal), normalize(worldCameraDir)));
		float shown = (ring * 0.45 + rim * rim * 0.75) * (0.45 + 0.55 * exp(d * 3.2)) * (1.0 - 0.4 * built);
		if (grain >= min(shown, 0.75)) discard;
		glow = 0.35;
		return pow(1.0 - exp(-(KT1_SITE_INK[clamp(kt1Faction, 0, 4)] * 1.3 + 0.1)), vec3(1.0 / 2.2));
	}
	float live = 1.0 - smoothstep(0.93, 1.0, built), cool = clamp(1.0 - d / 0.34, 0.0, 1.0) * live;
	glow = 0.0;
	if (cool <= 0.0) return c;
	cells = 26.0 / clamp(kt1Tall, 14.0, 60.0);
	width *= cells;
	float cr = width < 1.0 ? kt1SiteNoise(p * cells + vec3(0.0, t * 0.25, 0.0), width) : 0.5;
	float vein = smoothstep(0.10, 0.0, abs(cr - 0.5)) * (1.0 - smoothstep(0.3, 1.0, width));
	float h = max(cool * cool * (0.58 + 0.45 * cr) + vein * cool * 0.75, smoothstep(0.03, 0.0, d) * 0.92 * live);
	glow = 0.7 * min(h, 1.0);
	return kt1SiteLit(c * mix(vec3(1.0), vec3(0.50, 0.55, 0.56), smoothstep(0.0, 0.55, cool)), kt1SiteHeat(h) * 0.84);
}
// it comes together from blocks: one on its way glows, its inside most of all; in its place it flashes once and cools
vec3 kt1BlockSurface(vec3 c, vec3 p, float width, out float glow) {
	float built = 1.0 - kt1Build.x, cells = 22.0 / clamp(kt1Tall, 14.0, 60.0);
	width *= cells;
	float cr = width < 1.0 ? kt1SiteNoise(p * cells, width) : 0.5;
	bool whole = kt1Block.x < 0.0, going = kt1Block.x >= 0.0 && kt1Block.x < 1.0;
	if (going && dot(normalize(worldNormal), normalize(worldCameraDir)) < -0.1) { glow = 0.5; return kt1SiteLit(vec3(0.0), kt1SiteHeat(0.38 + 0.35 * cr)); }
	// far off the mesh is not cut: the front is blocky instead
	float cooled = whole ? clamp((built * 1.2 - kt1Build.y) / 0.25, 0.0, 1.0) : kt1Block.y;
	float hot = (going ? 0.62 : 1.0 - cooled) * (1.0 - smoothstep(0.95, 1.0, built));
	float vein = smoothstep(0.13, 0.0, abs(cr - 0.5)) * (1.0 - smoothstep(0.3, 1.0, width));
	float flash = going || whole ? 0.0 : exp(-cooled * 9.0) * (1.0 - smoothstep(0.95, 1.0, built));
	glow = 0.6 * min(hot * (0.3 + 0.55 * vein) + flash * 0.5, 1.0);
	return kt1SiteLit(c * mix(vec3(1.0), vec3(0.6, 0.55, 0.5), hot * 0.8), kt1SiteHeat(hot * (0.30 + 0.55 * vein)) * 0.84 + KT1_SITE_PALE[clamp(kt1Faction, 0, 4)] * flash * 0.5);
}
// its girders are bare steel, red-hot where the next plate comes; a new plate glows along its welds and cools
vec3 kt1FramedSurface(vec3 c, float d, float seam, float fine, out float glow) {
	float live = smoothstep(0.0, 0.06, kt1Build.x), h;
	vec3 N = normalize(worldNormal);
	bool inside = dot(N, normalize(worldCameraDir)) < 0.0;
	if (d < 0.0) {
		vec3 L = normalize(sunDir.xyz);
		float ndl = max(dot(inside ? -N : N, L), 0.0);
		vec3 shadow = GetShadowMult(shadowVertexPos.xyz / shadowVertexPos.w, ndl);
		c = kt1Underwater(vec3(0.42, 0.43, 0.47) * (inside ? 0.6 : 1.0) * (sunAmbientModel.rgb + sunDiffuseModel.rgb * ndl * shadow), vec3(0.0));
		h = exp(d * 14.0) * live;
		glow = 0.4 * h;
		return kt1SiteLit(c, KT1_SITE_INK[clamp(kt1Faction, 0, 4)] * 2.0 * h);
	}
	float fresh = 1.0 - smoothstep(0.0, 0.20, d), weld = mix(smoothstep(0.80, 0.97, seam), 0.2, smoothstep(0.3, 1.0, fine));
	h = weld * fresh * live;
	float front = exp(-d * 55.0) * live;
	glow = 0.6 * min(h + 0.5 * front, 1.0);
	c *= mix(vec3(1.0), vec3(0.80, 0.81, 0.85), fresh * 0.8) * (inside ? 0.4 : 1.0);
	return kt1SiteLit(c, KT1_SITE_INK[clamp(kt1Faction, 0, 4)] * (3.0 * h + 1.5 * front) + KT1_SITE_PALE[clamp(kt1Faction, 0, 4)] * 0.5 * h * fresh);
}
#endif
// the far mesh of look 3: a block not yet there
bool kt1BlockMissing() {
	if (kt1Look != 3 || kt1Block.x >= 0.0) return false;
	float size = max(kt1Tall / 5.0, 2.0);
	return kt1Build.y * 0.84 + 0.16 * kt1CellHash3(ivec3(floor(kt1ModelPlace.xyz / size)) + 64) > (1.0 - kt1Build.x) * 1.06;
}

void main(void)
{
	if (kt1BlockMissing()) discard; // KT1 hook: build look 3
	if (kt1Look == 1 && kt1Build.y * kt1Tall < -0.3) discard; // KT1 hook: build look: still under the fire
	vec3 kt1Dx = dFdx(kt1ModelPlace.xyz), kt1Dy = dFdy(kt1ModelPlace.xyz); // KT1 hook: wreck look: before any discard or branch
	float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	if (grain < kt1Dissolve) discard;
	float kt1Plated = 0.0, kt1Seam = 0.0, kt1Fine = 0.0; // KT1 hook: build look 4
	if (kt1Look == 4 && (kt1Plated = kt1Framed(kt1ModelPlace.xyz, kt1Build.y, 1.0 - kt1Build.x, kt1Tall, kt1Dx, kt1Dy, grain, kt1Seam, kt1Fine)) == FRAME_NONE) discard;
	float eaten = -1.0;
	if (kt1Eaten() && (eaten = kt1EatenEdge(kt1ModelPlace.xyz, kt1Dx, kt1Dy)) > 0.0) discard;
	vec4 texColor1 = texture(tex1, uvCoord.xy);
	vec4 texColor2 = texture(tex2, uvCoord.xy);

	float alpha = teamCol.a * float(texColor2.a >= 0.5);
	// KT1 hook: D06b: our texture 2 alpha is metalness, not a cut-out; the opaque, finished model only
	bool kt1Art = kt1ArtShading != 0 && shadingMode == 0 && teamCol.a > 0.999 && nanoColor.a == 0.0; // interpolated 1
	bool constructing = kt1Art && kt1ArtShading == 2 && kt1Build.x > 0.0;
	if (kt1Art) alpha = 1.0;
	if (AlphaDiscard(alpha))
		discard;
	if (kt1Wreck > 0.5) { // KT1 hook: wreck look: dead, so no team colour, no lights, no shine
		texColor1 = vec4(kt1WreckColor(texColor1.rgb, texColor2.r, kt1ModelPlace.xyz, kt1Dx, kt1Dy, kt1ModelPlace.w, int(kt1Wreck + 0.5) - 1), 0.0);
		texColor2.r = 0.0;
		texColor2.g = kt1ArtShading != 0 ? max(texColor2.g, 0.85) : 0.0; // our textures: roughness; others: reflection
		if (kt1ArtShading != 0) texColor2.a = 0.0; // metalness: a metal wreck would lose its colour. Only after alpha is taken
	}

#if (DEFERRED_MODE == 0)
	if (kt1Art) { // KT1 hook: D06b
		fragColor = vec4(kt1ArtColor(texColor1, texColor2), 1.0) * colorMult;
		fragColor.a = kt1FactionGlow(texColor2.r, texColor1.a, teamCol.rgb); // KT1 hook: TCB-05/06 glow mask (BloomGlow.h)
		if (constructing && kt1Look == 0) fragColor.rgb = constructionSurface(fragColor.rgb, grain);
		if (constructing && kt1Look > 0) { // KT1 hook: build look
			float glow, width = max(length(kt1Dx), length(kt1Dy));
			fragColor.rgb = kt1Look == 1 ? kt1RaisedSurface(fragColor.rgb, kt1ModelPlace.xyz, width, glow)
				: kt1Look == 2 ? kt1PouredSurface(fragColor.rgb, kt1ModelPlace.xyz, width, grain, glow)
				: kt1Look == 4 ? kt1FramedSurface(fragColor.rgb, kt1Plated, kt1Seam, kt1Fine, glow)
				: kt1BlockSurface(fragColor.rgb, kt1ModelPlace.xyz, width, glow);
			fragColor.a = max(fragColor.a, kt1Glow(glow));
		}
		if (kt1Eaten()) fragColor.rgb = kt1EatenLight(fragColor.rgb, eaten);
		fragColor.rgb *= kt1Tint;
		return;
	} // KT1 hook: D06b end
#endif

	texColor1.rgb = mix(texColor1.rgb, teamCol.rgb, texColor1.a);
	vec3 finalColor = texColor1.rgb;

	if (shadingMode == 0) { // NORMAL_SHADING
		vec3 L = normalize(sunDir.xyz);
		vec3 V = normalize(worldCameraDir);
		vec3 H = normalize(L + V); //half vector
		vec3 N = normalize(worldNormal);
		vec3 R = -reflect(V, N);

		vec3 reflColor = texture(reflectTex, R).rgb;

		float NdotL = clamp(dot(N, L), 0.0, 1.0);
		float HdotN = clamp(dot(N, H), 0.0, 1.0);

		vec3 shadowMult = GetShadowMult(shadowVertexPos.xyz / shadowVertexPos.w, NdotL);

		vec3 light = sunAmbientModel.rgb + (NdotL * sunDiffuseModel.rgb);

		// A general rule of thumb is to set Blinn-Phong exponent between 2 and 4 times the Phong shininess exponent.
		vec3 specular = sunSpecularModel.rgb * min(pow(HdotN, 2.5 * sunSpecularModel.a) + 0.3 * pow(HdotN, 2.0 * 3.0), 1.0);
		specular *= (texColor2.g * 4.0);

		// no highlights if in shadow; decrease light to ambient level
		specular *= shadowMult;

		light = mix(sunAmbientModel.rgb, light, shadowMult);
		light = mix(light, reflColor, texColor2.g); // reflection

		#if (DEFERRED_MODE == 0)
			finalColor = kt1Underwater(finalColor * light + specular, finalColor * texColor2.r); // KT1 hook: underwater tint; self-illum apart
		#else
			light += texColor2.rrr; // self-illum
			finalColor = finalColor * light + specular;
		#endif
	}

	#if (DEFERRED_MODE == 1)
		vec4 diffColor = colorMult * vec4(mix(texColor1.rgb, nanoColor.rgb, nanoColor.a), alpha);
		if (constructing && kt1Look == 2 && kt1Build.y > (1.0 - kt1Build.x) * 1.10 - 0.03) discard; // KT1 hook: build look: only its outline there
		if (constructing && kt1Look == 0) diffColor.rgb = constructionSurface(diffColor.rgb, grain);
		if (kt1Eaten()) diffColor.rgb = kt1EatenLight(diffColor.rgb, eaten);
		fragColor[GBUFFER_NORMTEX_IDX] = vec4(SNORM2NORM(worldNormal), 1.0);
		fragColor[GBUFFER_DIFFTEX_IDX] = vec4(diffColor.rgb * kt1Tint, diffColor.a); // KT1 hook: model tint
		fragColor[GBUFFER_SPECTEX_IDX] = vec4(texColor2.rgb, alpha);
		fragColor[GBUFFER_EMITTEX_IDX] = vec4(0.0, 0.0, 0.0, 0.0);
		fragColor[GBUFFER_MISCTEX_IDX] = vec4(0.0, 0.0, 0.0, 0.0);
	#else
		fragColor.rgb = mix(finalColor.rgb, fogColor.rgb, (1.0 - fogFactor) * int(shadingMode == 0) );
		fragColor.rgb = mix(fragColor.rgb ,  nanoColor.rgb, nanoColor.a * int(shadingMode == 0));
		fragColor.a   = alpha;
		fragColor *= colorMult;
		if (kt1Eaten()) fragColor.rgb = kt1EatenLight(fragColor.rgb, eaten);
		fragColor.rgb *= kt1Tint; // KT1 hook: model tint: the final colour (after fog), as a multiply pass over the drawn model gives
		if (shadingMode == 0 && teamCol.a > 0.999 && nanoColor.a == 0.0) fragColor.a = kt1Glow(texColor2.r); // KT1 hook: TCB-05 opaque: self-illum as glow
	#endif
}

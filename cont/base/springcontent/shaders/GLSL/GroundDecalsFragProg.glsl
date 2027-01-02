#version 400 compatibility

#ifdef HIGH_QUALITY
	uniform sampler2DMS depthTex;
#else
	uniform sampler2D   depthTex;
#endif

#ifdef USE_TEXTURE_ARRAY
	uniform sampler2DArray atlasTex;
#else
	uniform sampler2D      atlasTex;
#endif

uniform sampler2D groundNormalTex;
uniform sampler2D miniMapTex;
uniform sampler2D infoTex;

uniform vec4 mapDims; //mapxy; 1.0 / mapxy
uniform vec4 kt1PlayableRect; // KT1 hook: terrain inset, zero when inactive
uniform vec4 mapDimsPO2; //mapxyPO2; 1.0 / mapxyPO2
uniform float infoTexIntensityMul;

uniform vec4 groundAmbientColor; // + groundShadowDensity
uniform vec3 groundDiffuseColor;

#ifdef SMF_WATER_ABSORPTION
uniform vec3 waterMinColor;
uniform vec3 waterBaseColor;
uniform vec3 waterAbsorbColor;
#endif

uniform vec3 sunDir;

uniform vec2 screenSizeInverse; // 1/X, 1/Y

#ifdef HAVE_SHADOWS
uniform sampler2DShadow shadowTex;
uniform sampler2D shadowColorTex;
uniform mat4 shadowMatrix;
#endif

uniform float curAdjustedFrame;

flat in vec4 vTranformedPos[5]; // midpos + 4 transformed vertices around midpos

flat in vec4 vuvMain;
flat in vec4 vuvNorm;

     in vec4 vData1;
flat in vec4 vData2;
flat in vec4 vData3;
flat in vec4 vData4;
flat in vec3 vMarkOrMask; // KT1: map dressing flags or preceding tarmac mask, mutually exclusive
flat in vec4 vTarmac; // KT1: bug 3 faction tarmac (world tile period, mask core, roughness, shape); x = 0: none

flat in mat3 vRotMat;
#ifdef KT1_LEAN
flat in vec4 vAcross;   // KT1: see the vertex stage
flat in vec4 vAlong;
#endif

out vec4 fragColor;

#define uvMainTL vuvMain.xy
#define uvMainTR vuvMain.zy
#define uvMainBR vuvMain.zw
#define uvMainBL vuvMain.xw

#define uvNormTL vuvNorm.xy
#define uvNormTR vuvNorm.zy
#define uvNormBR vuvNorm.zw
#define uvNormBL vuvNorm.xw

/////////////////////////////////////////////////////////

#define midPoint          vTranformedPos[0]

#define vAlpha            vData1.x
#define vGlow             vData1.y
#define vDotElimExp       vData1.z
#define vRelief vData1.w // KT1: RND-006 R5
#define vHeight           vData2.x
#define vUVWrapDist       vData2.y
#define vUVOffset         vData2.z
#define vDecalType        vData2.w

#define vTintColor        vData3
#define vGlowColor        vData4

/////////////////////////////////////////////////////////

#define NORM2SNORM(value) (value * 2.0 - 1.0)
#define SNORM2NORM(value) (value * 0.5 + 0.5)

#line 200084

vec3 GetTriangleBarycentric(vec3 p, vec3 p0, vec3 p1, vec3 p2) {
    vec3 v0 = p2 - p0;
    vec3 v1 = p1 - p0;
    vec3 v2 = p - p0;

    float dot00 = dot(v0, v0);
    float dot01 = dot(v0, v1);
    float dot02 = dot(v0, v2);
    float dot11 = dot(v1, v1);
    float dot12 = dot(v1, v2);

    float invDenom = 1.0 / (dot00 * dot11 - dot01 * dot01);

    float s = (dot11 * dot02 - dot01 * dot12) * invDenom;
    float t = (dot00 * dot12 - dot01 * dot02) * invDenom;
    float q = 1.0 - s - t;
    return vec3(s, t, q);
}

// https://www.shadertoy.com/view/MslSDl
vec3 BlackBody(float t)
{
	float u = (0.860117757 + 1.54118254e-4 * t + 1.28641212e-7 * t * t)
		/ (1.0 + 8.42420235e-4 * t + 7.08145163e-7 * t * t);

	float v = (0.317398726 + 4.22806245e-5 * t + 4.20481691e-8 * t * t)
		/ (1.0 - 2.89741816e-5 * t + 1.61456053e-7 * t * t);

	float x = 3.0 * u / (2.0 * u - 8.0 * v + 4.0);
	float y = 2.0 * v / (2.0 * u - 8.0 * v + 4.0);
	float z = 1.0 - x - y;

	float Y = 1.0;
	float X = (Y/y) * x;
	float Z = (Y/y) * z;

	mat3 XYZtosRGB = mat3(
		 3.2404542,-1.5371385,-0.4985314,
		-0.9692660, 1.8760108, 0.0415560,
		 0.0556434,-0.2040259, 1.0572252
	);

	vec3 RGB = vec3(X,Y,Z) * XYZtosRGB;
	return RGB * pow(0.0004 * t, 4.0);
}

vec3 GetFragmentNormal(vec2 wxz) {
	vec3 normal;
	normal.xz = textureLod(groundNormalTex, wxz * mapDims.zw, 0.0).ra;
	normal.y  = sqrt(1.0 - dot(normal.xz, normal.xz));
	return normal;
}

// Shadow mapping functions (HighQ)

//const float goldenAngle = PI * (3.0 - sqrt(5.0));
const float goldenAngle = 2.3999632297286533222315555066336;
//const float PI = acos(0.0) * 2.0;
const float PI = 3.1415926535897932384626433832795;

// http://blog.marmakoide.org/?p=1
vec2 SpiralSNorm(int i, int N) {
	float theta = float(i) * goldenAngle;
	float r = sqrt(float(i)) / sqrt(float(N));
	return vec2 (r * cos(theta), r * sin(theta));
}

float hash12L(vec2 p) {
	const float HASHSCALE1 = 0.1031;
	vec3 p3  = fract(vec3(p.xyx) * HASHSCALE1);
	p3 += dot(p3, p3.yzx + 19.19);
	return fract((p3.x + p3.y) * p3.z);
}
// Derivatives of light-space depth with respect to texture2D coordinates
vec2 DepthGradient(vec3 xyz) {
	vec2 dZduv = vec2(0.0, 0.0);

	vec3 dUVZdx = dFdx(xyz);
	vec3 dUVZdy = dFdy(xyz);

	dZduv.x  = dUVZdy.y * dUVZdx.z;
	dZduv.x -= dUVZdx.y * dUVZdy.z;

	dZduv.y  = dUVZdx.x * dUVZdy.z;
	dZduv.y -= dUVZdy.x * dUVZdx.z;

	float det = (dUVZdx.x * dUVZdy.y) - (dUVZdx.y * dUVZdy.x);

	return dZduv / det;
}

float BiasedZ(float z0, vec2 dZduv, vec2 offset) {
	//return z0 + dot(dZduv, offset);
	return z0;
}

// KT1 hook: HillShade (Core/TerrainTypes/HillShade.h): the hills' own shade. r: its height in the air, g: its height over the ground
uniform sampler2D kt1HillTex;
uniform vec4 kt1Hill; // 1 / elmos a texel, lowest height, height range (0: off), density
float kt1HillLit(vec2 xz) {
	if (kt1Hill.z <= 0.0) return 1.0;
	float over = (texture(kt1HillTex, (xz * kt1Hill.x + 0.5) / vec2(textureSize(kt1HillTex, 0))).g * 2.0 - 1.0) * 32.0;
	return 1.0 - smoothstep(0.0, 6.0, over) * kt1Hill.w;
}

vec3 GetShadowColor(vec3 worldPos, float NdotL) {
#ifdef HAVE_SHADOWS
	vec4 shadowPos = shadowMatrix * vec4(worldPos, 1.0);
	shadowPos.xy += vec2(0.5);
	shadowPos /= shadowPos.w;

	vec3 shadowColor = texture(shadowColorTex, shadowPos.xy).rgb;
	#ifndef HIGH_QUALITY
		float shadowFactor = texture(shadowTex, shadowPos.xyz);
	#else
		const int shadowSamples = 3;
		const float samplingRandomness = 0.4;
		const float samplingDistance = 1.0;

		vec2 dZduv = DepthGradient(shadowPos.xyz);

		float rndRotAngle = NORM2SNORM(hash12L(gl_FragCoord.xy)) * PI / 2.0 * samplingRandomness;

		vec2 vSinCos = vec2(sin(rndRotAngle), cos(rndRotAngle));
		mat2 rotMat2d = mat2(vSinCos.y, -vSinCos.x, vSinCos.x, vSinCos.y);

		vec2 filterSize = vec2(samplingDistance / vec2(textureSize(shadowTex, 0)));

		float shadowFactor = 0.0;
		for (int i = 0; i < shadowSamples; ++i) {
			// SpiralSNorm return low discrepancy sampling vec2
			vec2 offset = (rotMat2d * SpiralSNorm( i, shadowSamples )) * filterSize;

			vec3 shadowSamplingCoord = vec3(shadowPos.xy, 0.0) + vec3(offset, BiasedZ(shadowPos.z, dZduv, offset));
			shadowSamplingCoord.xy += offset;

			shadowFactor += texture(shadowTex, shadowSamplingCoord);
		}
		shadowFactor /= float(shadowSamples);
	#endif
	shadowFactor = min(shadowFactor, smoothstep(0.0, 0.35, NdotL));

	return mix(vec3(1.0), shadowFactor * shadowColor, groundAmbientColor.w);
#else
	return vec3(1.0);
#endif
}


// Calculate out of the fragment in screen space the view space position.
vec3 GetWorldPos(vec2 texCoord, float sampledDepth) {
	vec4 projPosition = vec4(0.0, 0.0, 0.0, 1.0);

	//texture space [0;1] to NDC space [-1;1]
	#ifdef DEPTH_CLIP01
		//don't transform depth as it's in the same [0;1] space
		projPosition.xyz = vec3(NORM2SNORM(texCoord), sampledDepth);
	#else
		projPosition.xyz = NORM2SNORM(vec3(texCoord, sampledDepth));
	#endif

	vec4 pos = gl_ModelViewProjectionMatrixInverse * projPosition;

	return pos.xyz / pos.w;
}

vec3 GetFragmentWorldPos() {
	#ifdef HIGH_QUALITY
		float depthZO = texelFetch(depthTex, ivec2(gl_FragCoord.xy), gl_SampleID).x;
	#else
		float depthZO = texelFetch(depthTex, ivec2(gl_FragCoord.xy),           0).x;
	#endif

	return GetWorldPos(gl_FragCoord.xy * screenSizeInverse, depthZO);
}

vec3 RotateByNormalVector(vec3 p, vec3 newUpDir, vec3 rotAxis) {
	#define px (p.x)
	#define py (p.y)
	#define pz (p.z)

	#define yx (newUpDir.x)
	#define yy (newUpDir.y)
	#define yz (newUpDir.z)

	#define nx (rotAxis.x)
	#define ny (rotAxis.y)
	#define nz (rotAxis.z)

	vec3 cm = vec3(
		yy,
		sqrt(yx * yx + yz * yz),
		(nx * px + ny * py + nz * pz)* (1.0 - yy)
	);

	return vec3(
		dot(cm, vec3(px, (ny * pz - nz * py), nx)),
		dot(cm, vec3(py, (nz * px - nx * pz), ny)),
		dot(cm, vec3(pz, (nx * py - ny * px), nz))
	);

	#undef px
	#undef py
	#undef pz

	#undef yx
	#undef yy
	#undef yz

	#undef nx
	#undef ny
	#undef nz
}

const vec3 all0 = vec3(0.0);
const vec3 all1 = vec3(1.0);
// returns if the fragment is within the quadrilateral
bool ProjectOntoPlane(vec3 worldPos, vec3 BL, vec3 TL, vec3 TR, vec3 BR, vec3 projPlane, float u, out vec4 relUV) {
	vec3 worldPosProj = worldPos - dot(worldPos - midPoint.xyz, projPlane) * projPlane;
	{
		vec3 bc = GetTriangleBarycentric(worldPosProj, BL, TL, TR);
		if (all(greaterThanEqual(bc, all0)) && all(lessThanEqual(bc, all1))) {
			relUV = bc.x * vec4(0, u, 0, 1) + bc.y * vec4(0, 0, 0, 0) + bc.z * vec4(1, 0, 1, 0);
			return true;
		}
	}
	{
		vec3 bc = GetTriangleBarycentric(worldPosProj, TR, BR, BL);
		if (all(greaterThanEqual(bc, all0)) && all(lessThanEqual(bc, all1))) {
			relUV = bc.x * vec4(1, 0, 1, 0) + bc.y * vec4(1, u, 1, 1) + bc.z * vec4(0, u, 0, 1);
			return true;
		}
	}
	return false;
}

#ifdef USE_TEXTURE_ARRAY
vec4 GetColorByRelUV(vec2 uvTL, vec2 uvBL, vec2 uvTR, vec2 uvBR, vec4 relUV) {
	float layer = floor(uvTL.x);
	uvTL.x = fract(uvTL.x);
	uvBL.x = fract(uvBL.x);

	vec2 uv = mix(
		mix(uvTL, uvBL, relUV.x),
		mix(uvTR, uvBR, relUV.x),
	relUV.y);

	return texture(atlasTex, vec3(uv, layer));
}
#else
vec4 GetColorByRelUV(vec2 uvTL, vec2 uvBL, vec2 uvTR, vec2 uvBR, vec4 relUV) {
	vec2 uv = mix(
		mix(uvTL, uvBL, relUV.x),
		mix(uvTR, uvBR, relUV.x),
	relUV.y);

	return texture(atlasTex, uv);
}
#endif


// KT1 (bug 3): one texel of an atlas entry tiled in world space. TL = (left, top), BR = (right, bottom) of the entry;
// the gradients are those of the continuous tile coordinate, so the wrap at the tile edge picks no wrong mip level.
vec4 SampleAtlasTile(vec2 TL, vec2 BR, vec2 tile, vec2 gx, vec2 gy) {
	tile = clamp(tile, vec2(0.002), vec2(0.998)); // keep bilinear taps inside the entry
#ifdef USE_TEXTURE_ARRAY
	float layer = floor(TL.x);
	TL.x = fract(TL.x);
	vec2 span = BR - TL;
	return textureGrad(atlasTex, vec3(TL + tile * span, layer), gx * span, gy * span);
#else
	vec2 span = BR - TL;
	return textureGrad(atlasTex, TL + tile * span, gx * span, gy * span);
#endif
}

bool IsInEllipsoid(vec3 xyz, vec3 abc) {
#if 1
	float A = xyz.x * abc.y * abc.z;
	float B = xyz.y * abc.x * abc.z;
	float C = xyz.z * abc.x * abc.y;
	float D = abc.x * abc.y * abc.z;

	return A * A + B * B + C * C <= D * D;
#else
	return ((xyz.x*xyz.x) / (abc.x*abc.x) + (xyz.y*xyz.y) / (abc.y*abc.y) + (xyz.z*xyz.z) / (abc.z*abc.z) <= 1.0);
#endif
}

float EllipsoidRedunction(vec3 xyz, vec3 abc) {
	float s = (xyz.x*xyz.x) / (abc.x*abc.x) + (xyz.y*xyz.y) / (abc.y*abc.y) + (xyz.z*xyz.z) / (abc.z*abc.z);
	return 2.0 - max(s, 1.0);
}

const float DECAL_EXPLOSION = 2.0;

const float SMF_INTENSITY_MULT = 210.0 / 255.0;
const float SMF_SHALLOW_WATER_DEPTH     = 10.0;
const float SMF_SHALLOW_WATER_DEPTH_INV = 1.0 / SMF_SHALLOW_WATER_DEPTH;

const float EPS = 3e-3;


// supcom: fog of war as a map-space mask (Spring.SupComSetFogMask): signed distance in elmos to the vision edge, factor outside
uniform sampler2D fogMaskTex;
uniform vec4 fogMaskRect;   // x0, z0, 1/(x1-x0), 1/(z1-z0)
uniform float fogMaskFactor; // 1: off
float SupComFogMul(vec2 xz) {
	if (fogMaskFactor >= 1.0) return 1.0;
	float v = texture2D(fogMaskTex, (xz - fogMaskRect.xy) * fogMaskRect.zw).r;
	float px = max(length(dFdx(xz)), length(dFdy(xz)));
	return mix(fogMaskFactor, 1.0, clamp(0.5 + v / max(px, 0.02), 0.0, 1.0));
}

// Same world-space grunge sample for both masks. The prior plate's albedo
// and normal are already on screen, so only the missing coverage is needed.
const float TARMAC_CORE_ALPHA = 0.96;
float TarmacCoverage(vec2 q, float grunge) {
	float d = pow(pow(q.x, vTarmac.w) + pow(q.y, vTarmac.w), 1.0 / vTarmac.w);
	float cover = 1.0 - smoothstep(vTarmac.y, 0.97, d + grunge);
	return TARMAC_CORE_ALPHA * cover * (1.0 - smoothstep(0.92, 1.0, max(q.x, q.y)));
}

void main() {
	vec3 worldPos = GetFragmentWorldPos();
	vec3 vTerrainMark = vTarmac.x > 0.0 ? vec3(0.0) : vMarkOrMask;
	if (vTerrainMark.y > 0.5 && worldPos.y > 0.0) {
		fragColor = vec4(0.0);
		return;
	}

	vec4 uvBL = vec4(uvMainBL, uvNormBL);
	vec4 uvTL = vec4(uvMainTL, uvNormTL);
	vec4 uvTR = vec4(uvMainTR, uvNormTR);
	vec4 uvBR = vec4(uvMainBR, uvNormBR);

	float u = 1.0;
	if (vUVWrapDist > 0.0) {
		u = distance((vTranformedPos[1].xyz + vTranformedPos[2].xyz) * 0.5, (vTranformedPos[3].xyz + vTranformedPos[4].xyz) * 0.5) / vUVWrapDist;
	}

	vec4 relUV;
#ifdef KT1_LEAN
	bool even = vAcross.xyz != vec3(0.0);   // a parallelogram: the same place as ProjectOntoPlane's, without its two triangles
	if (even) {
		vec3 fromMid = worldPos - midPoint.xyz;
		vec2 at = vec2(dot(fromMid, vAcross.xyz) + vAcross.w, dot(fromMid, vAlong.xyz) + vAlong.w);
		relUV = vec4(at.x, at.y * u, at);       // before the return: the neighbours on the rim take their mip level from it
		if (any(lessThan(at, vec2(0.0))) || any(greaterThan(at, vec2(1.0)))) {
			fragColor = vec4(0.0);
			return;
		}
	} else
#endif
	if (!ProjectOntoPlane(worldPos, vTranformedPos[1].xyz, vTranformedPos[2].xyz, vTranformedPos[3].xyz, vTranformedPos[4].xyz, vRotMat[1], u, relUV)) {
		fragColor = vec4(0.0);
		return;
	}

	if (vUVWrapDist > 0.0) {
		relUV.y = mod(vUVOffset / vUVWrapDist + relUV.y, 1.0);
	}

	float alpha = clamp(vAlpha, 0.0, 1.0);
	float glow  = clamp(vGlow , 0.0, 1.0);

	vec4 mainCol, normVal;

	// KT1 (bug 3): a faction tarmac takes its colour and relief from the faction tile in WORLD space, so plates that
	// overlap draw the same texel and the same light: their union shows no seam and no doubled pattern. The plate's own
	// part is only coverage: a soft superellipse whose fade the tile's alpha (world-space grunge) breaks up.
	vec2 tarmacW  = worldPos.xz / max(vTarmac.x, 1.0);
	vec2 tarmacGx = dFdx(tarmacW);
	vec2 tarmacGy = dFdy(tarmacW);
	if (vTarmac.x > 0.0) {
		vec2 tile = fract(tarmacW);
		mainCol = SampleAtlasTile(uvTL.xy, uvBR.xy, tile, tarmacGx, tarmacGy);
		normVal = SampleAtlasTile(uvTL.zw, uvBR.zw, tile, tarmacGx, tarmacGy);
		vec2 q = relUV.xy * 2.0 - 1.0;
		float grunge = (mainCol.a - 0.5) * vTarmac.z;
		mainCol.a = TarmacCoverage(abs(q), grunge);
		vec3 vPriorMask = vMarkOrMask;
		vec2 prior = abs(q + vPriorMask.xy);
		bool fadingMiddle = vUVWrapDist == -1.0;
		if ((vPriorMask.z > 0.0 || fadingMiddle) && max(prior.x, prior.y) < 1.0) {
			float tint = 2.0 * vTintColor.a;
			float p = TarmacCoverage(prior, grunge) * vPriorMask.z * tint;
			float outer = p;
			vec2 stepUV = abs(vPriorMask.xy);
			// A and C overlap only inside B. B is half a step from A
			// and uses the close-pair maximum, even on its last frame.
			if (fadingMiddle) {
				stepUV *= 2.0;
				vec2 first = abs(q + 2.0 * vPriorMask.xy);
				outer = max(first.x, first.y) < 1.0 ? TarmacCoverage(first, grunge) * alpha * tint : 0.0;
				p = max(p, outer);
			}
			float a = mainCol.a * alpha * tint;
			float target = a;
			// When centres are more than a half-side apart, two soft rims
			// can leave a grass stripe. Blend towards their ordinary union
			// by 5/8 spacing. Keep a solid core and its zoom fade unchanged.
			float spacing = max(stepUV.x, stepUV.y);
			if (spacing > 1.0) {
				float scale = fadingMiddle ? alpha : max(alpha, vPriorMask.z);
				float joined = min(TARMAC_CORE_ALPHA * tint * scale, a + outer * (1.0 - a / max(scale, 1e-7)));
				target = mix(a, joined, smoothstep(1.0, 1.25, spacing));
			}
			// p + (1-p) * extra = max(p, target). Only emit missing coverage.
			alpha *= max(0.0, target - p) / max(1e-7, a * (1.0 - p));
		}
	} else {
		mainCol = GetColorByRelUV(uvTL.xy, uvBL.xy, uvTR.xy, uvBR.xy, relUV);
		normVal = GetColorByRelUV(uvTL.zw, uvBL.zw, uvTR.zw, uvBR.zw, relUV);
	}

	// Authored glow masks cover the ground only at the opaque core. Test before tint
	// quantization so that a solid texel at the default map alpha survives the cutoff.
	bool cutout = vTerrainMark.z > 0.0;
	if (cutout && mainCol.a * alpha < vTerrainMark.z) {
		fragColor = vec4(0.0);
		return;
	}
	mainCol *= 2.0 * vTintColor;
#ifdef KT1_EARLY_OUT
	// KT1: a pixel this decal can't change skips the ground's light and shadow. Every later factor of the alpha is at most 1,
	// and 0.001 is far under half a step of 8 bits. A return, not a discard, and after both atlas reads: anything else
	// changed the neighbours' mip levels (QA/2026-12-30/frame-rate/card/gl_decals.py).
	if (!cutout && mainCol.a * alpha < 0.001) {
		fragColor = vec4(0.0);
		return;
	}
#endif

#ifdef KT1_LEAN
	// KT1 (KT1DecalLean): what only explosion marks, glowing or slope-faded marks need is worked out for those alone. Same picture
	if (vDecalType == DECAL_EXPLOSION) mainCol.rgb *= 2.0 * textureLod(miniMapTex, worldPos.xz * mapDims.zw, 0.0).rgb;
#else
	vec3 mapDiffuse = textureLod(miniMapTex, worldPos.xz * mapDims.zw, 0.0).rgb;
	#if 0
		const vec3 LUMA = vec3(0.2125, 0.7154, 0.0721);
		vec3 mapDecalMix = mix(mainCol.rgb, mapDiffuse.rgb, smoothstep(0.0, 0.6, dot(mainCol.rgb, LUMA)));
	#else
		vec3 mapDecalMix = 2.0 * mainCol.rgb * mapDiffuse.rgb;
	#endif
	mainCol.rgb = mix(mainCol.rgb, mapDecalMix, float(vDecalType == DECAL_EXPLOSION)); //only apply mapDecalMix for explosions
#endif

	vec3 N = GetFragmentNormal(worldPos.xz);
	vec3 tanDir = vTarmac.x > 0.0 ? vec3(1.0, 0.0, 0.0) : vRotMat[0]; // KT1 (bug 3): tarmac relief is world-aligned
	vec3 T = normalize(tanDir - N * dot(tanDir,  N));
	vec3 B = normalize(cross(N, T)); // ex. (0,0,1)x(1,0,0)=(0,1,0) - righthanded coord system

	mat3 TBN = mat3(T, B, N);

	vec3 detailTex = NORM2SNORM(normVal.xyz);
	if (vTarmac.x > 0.0) detailTex.y = -detailTex.y; // KT1 (bug 3): the tile's green is world +z; B here is -z
	vec3 detail = mix(vec3(0.0, 0.0, 1.0), detailTex, vRelief);
	vec3 decalNormal = normalize(TBN * detail);
	float NdotL = max(dot(sunDir, decalNormal), 0.0);
	vec3 diffuseTerm = NdotL * groundDiffuseColor;

	vec3 lightCol = diffuseTerm * min(GetShadowColor(worldPos.xyz, dot(sunDir, N)), vec3(kt1HillLit(worldPos.xz))) + groundAmbientColor.rgb;

	fragColor.rgb = mainCol.rgb * lightCol;
	
	if (vTerrainMark.x > 0.5) {
		// Authored terrain glow emits its own colour across the painted area.
		// Keep texture and distance alpha below. The explosion response depends on a
		// normal texture's alpha, which is zero on a colour-only terrain decal.
		fragColor.rgb = mix(fragColor.rgb, mainCol.rgb, glow);
		// KT1 hook: match terrain_stack_pilot.frag on the painted source, leaving coverage intact.
		if (kt1PlayableRect.z > kt1PlayableRect.x && (any(lessThan(worldPos.xz, kt1PlayableRect.xy)) || any(greaterThan(worldPos.xz, kt1PlayableRect.zw))))
			fragColor.rgb *= 0.45;
#ifdef KT1_LEAN
	} else if (vGlowColor.a == 0.0 && glow <= 0.0) {
		// nothing glows: the sum below adds nothing
#endif
	} else if (vGlowColor.a == 0.0) {
		// overglow
		glow += smoothstep(0.75, 1.0, glow) * 0.2 * abs(sin(0.02 * curAdjustedFrame));

		// distance based glow adjustment
		float relDistance = distance(worldPos.xyz, midPoint.xyz) / midPoint.w;

		relDistance = smoothstep(0.9, 0.1, relDistance);
		glow *= pow(relDistance, 7.0); // artistic choice to keep the glow centered
		glow *= smoothstep(-SMF_SHALLOW_WATER_DEPTH, 0.0, worldPos.y);

		float t = mix(1.0, 3700.0, glow);
		fragColor.rgb += BlackBody(normVal.w * t) * glow;
	} else {
		// alpha mixed
		fragColor.rgb  = mix(fragColor.rgb, vGlowColor.rgb * normVal.w * glow, vGlowColor.a);
		// alpha added
		//fragColor.rgb += vGlowColor.rgb * normVal.w * glow * vGlowColor.a;
	}

	// adaptation from SMFFragProg.glsl
	#ifdef SMF_WATER_ABSORPTION
	if (worldPos.y <= 0.0 && vDecalType == DECAL_EXPLOSION) {
		vec3 waterShadeInt = waterBaseColor;

		float waterShadeAlpha  = -worldPos.y * SMF_SHALLOW_WATER_DEPTH_INV;
		float waterShadeDecay  = 0.2 + (waterShadeAlpha * 0.1);
		float vertexStepHeight = min(1023.0, -worldPos.y);
		float waterLightInt    = min(NdotL * 2.0 + 0.4, 1.0);

		// vertex below shallow water depth --> alpha=1
		// vertex above shallow water depth --> alpha=waterShadeAlpha
		waterShadeAlpha = min(1.0, waterShadeAlpha + float(worldPos.y <= -SMF_SHALLOW_WATER_DEPTH));

		waterShadeInt -= (waterAbsorbColor * vertexStepHeight);
		waterShadeInt  = max(waterMinColor, waterShadeInt);
		waterShadeInt *= vec3(SMF_INTENSITY_MULT * waterLightInt);

		// make shadowed areas darker over deeper water
		waterShadeInt *= (1.0 - waterShadeDecay);

		// if depth is greater than _SHALLOW_ depth, select waterShadeInt
		// otherwise interpolate between groundShadeInt and waterShadeInt
		// (both are already cosine-weighted)
		fragColor.rgb = mix(fragColor.rgb, fragColor.rgb * waterShadeInt, waterShadeAlpha);
	}
	#endif

	fragColor.a = cutout ? 1.0 : mainCol.a * alpha;

#ifdef KT1_LEAN
	if (vDecalType == DECAL_EXPLOSION) {
#endif
	vec3 rotWorldPos = transpose(vRotMat) * (worldPos - midPoint.xyz);
	//fragColor.xyz=vec3(1);
	vec3 ellipseAxes = vec3(vTranformedPos[1].w, vHeight, vTranformedPos[2].w);
	fragColor.a *= mix(1.0, EllipsoidRedunction(rotWorldPos, ellipseAxes), float(vDecalType == DECAL_EXPLOSION));
#ifdef KT1_LEAN
	}
	if (vDotElimExp > 0.0)
#endif
	// artistic adjustments
	fragColor  *= mix(1.0, pow(max(dot(vRotMat[1], N), 0.0), vDotElimExp), float(vDotElimExp > 0.0));

	fragColor.a *=
		smoothstep(0.0, EPS, relUV.x) * (1.0 - smoothstep(1.0 - EPS, 1.0, relUV.x)) *
		smoothstep(0.0, EPS, relUV.y) * (1.0 - smoothstep(1.0 - EPS, 1.0, relUV.y));

	fragColor.rgb *= SupComFogMul(worldPos.xz); // supcom
}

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
flat in float kt1Wreck; // KT1 hook: wreck-burn (ModelVertProgGL4.glsl)
flat in float kt1Dissolve; // KT1 hook: 20-037 dissolve (ModelVertProgGL4.glsl)
in vec2 kt1Build;
uniform vec4 nanoColor = vec4(0.0);

bool AlphaDiscard(float a) {
	float alphaTestGT = float(a > alphaCtrl.x) * alphaCtrl.y;
	float alphaTestLT = float(a < alphaCtrl.x) * alphaCtrl.z;

	return ((alphaTestGT + alphaTestLT + alphaCtrl.w) == 0.0);
}

vec3 GetShadowMult(vec3 shadowCoord, float NdotL) {
	#if (USE_SHADOWS == 1)
		float sh = min(texture(shadowTex, shadowCoord).r, smoothstep(0.0, 0.35, NdotL));
		vec3 shColor = texture(shadowColorTex, shadowCoord.xy).rgb;
		return mix(1.0, sh, shadowDensity.y) * shColor;
	#else
		return vec3(1.0);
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
	vec3 shadow = GetShadowMult(shadowVertexPos.xyz / shadowVertexPos.w, ndl);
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

	// KT1 hook: unit-emissive-add (UnitEmissive.h): PARITY emissive light is added, not mixed over the lit colour
	color += albedo * kt1ArtEmissive * clamp(emissive, 0.0, 1.0);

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

// KT1 hook: wreck-burn: a unit wreck is its own model, charred in patches (as the original: same mesh, burnt material).
// The same function and numbers as burn() in the game's tools/art/wrecks/wreck_sheet.py: change both together.
float kt1CellHash(ivec2 p) {
	uint h = (uint(p.x) * 1597334677u) ^ (uint(p.y) * 3812015801u);
	h = (h ^ (h >> 15u)) * 2246822519u;
	return float(h >> 16u) / 65535.0;
}
float kt1ValueNoise(vec2 p) {
	ivec2 i = ivec2(floor(p));
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(kt1CellHash(i), kt1CellHash(i + ivec2(1, 0)), f.x),
	           mix(kt1CellHash(i + ivec2(0, 1)), kt1CellHash(i + ivec2(1, 1)), f.x), f.y);
}
float kt1WreckBurn(vec2 uv, vec2 dx, vec2 dy) {
	const float CELLS = 24.0; // DESIGN: noise cells across a texture
	float width = max(length(dx), length(dy)) * CELLS; // cells in a pixel: an octave too fine to see becomes its mean
	float coarse = mix(kt1ValueNoise(uv * CELLS), 0.5, smoothstep(0.5, 1.5, width));
	float fine = mix(kt1ValueNoise(uv * CELLS * 4.0 + 17.0), 0.5, smoothstep(0.5, 1.5, width * 4.0));
	return mix(0.35, 1.35, smoothstep(0.15, 0.85, 0.55 * coarse + 0.45 * fine)); // DESIGN: charred to scorched
}

void main(void)
{
	vec2 kt1UvDx = dFdx(uvCoord.xy), kt1UvDy = dFdy(uvCoord.xy); // KT1 hook: wreck-burn: before any discard or branch
	float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
	if (grain < kt1Dissolve) discard;
	vec4 texColor1 = texture(tex1, uvCoord.xy);
	vec4 texColor2 = texture(tex2, uvCoord.xy);

	float alpha = teamCol.a * float(texColor2.a >= 0.5);
	// KT1 hook: D06b: our texture 2 alpha is metalness, not a cut-out; the opaque, finished model only
	bool kt1Art = kt1ArtShading != 0 && shadingMode == 0 && teamCol.a > 0.999 && nanoColor.a == 0.0; // interpolated 1
	bool constructing = kt1Art && kt1ArtShading == 2 && kt1Build.x > 0.0;
	if (kt1Art) alpha = 1.0;
	if (AlphaDiscard(alpha))
		discard;
	if (kt1Wreck > 0.5) { // KT1 hook: wreck-burn: dead, so no team colour, no lights, no shine
		texColor1 = vec4(texColor1.rgb * kt1WreckBurn(uvCoord.xy, kt1UvDx, kt1UvDy), 0.0);
		texColor2.r = 0.0;
		texColor2.g = kt1ArtShading != 0 ? max(texColor2.g, 0.85) : 0.0; // our textures: roughness; others: reflection
	}

#if (DEFERRED_MODE == 0)
	if (kt1Art) { // KT1 hook: D06b
		fragColor = vec4(kt1ArtColor(texColor1, texColor2), 1.0) * colorMult;
		fragColor.a = kt1FactionGlow(texColor2.r, texColor1.a, teamCol.rgb); // KT1 hook: TCB-05/06 glow mask (BloomGlow.h)
		if (constructing) fragColor.rgb = constructionSurface(fragColor.rgb, grain);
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
		light += texColor2.rrr; // self-illum

		finalColor = finalColor * light + specular;
	}

	#if (DEFERRED_MODE == 1)
		vec4 diffColor = colorMult * vec4(mix(texColor1.rgb, nanoColor.rgb, nanoColor.a), alpha);
		if (constructing) diffColor.rgb = constructionSurface(diffColor.rgb, grain);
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
		fragColor.rgb *= kt1Tint; // KT1 hook: model tint: the final colour (after fog), as a multiply pass over the drawn model gives
		if (shadingMode == 0 && teamCol.a > 0.999 && nanoColor.a == 0.0) fragColor.a = kt1Glow(texColor2.r); // KT1 hook: TCB-05 opaque: self-illum as glow
	#endif
}

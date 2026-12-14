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
flat in float kt1Dissolve; // KT1 hook: 20-037 dissolve (ModelVertProgGL4.glsl)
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

// KT1 hook: D06b begin: our unit shading, game-build code/shaders/art_unit.frag (texture contract 1.0) on this pass's
// inputs. As there, position and normal are in eye space while the sun, camera position and shadow matrix are in world
// space (game-build correction note UNITDRAW 6, kept so the engine's picture is the Lua material's).
#if (DEFERRED_MODE == 0)
layout(binding = 6) uniform sampler2D kt1NormalTex;
uniform float kt1ArtEmissive = 2.0;
uniform float kt1ArtEnv = 1.0;
in vec3 kt1EyePos;
in vec3 kt1EyeNormal;
flat in vec3 kt1CamPos;
in vec4 kt1ArtShadow;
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

	vec3 Ng = normalize(kt1EyeNormal);
	vec3 N = kt1PerturbNormal(Ng, kt1EyePos, vec2(uvCoord.x, 1.0 - uvCoord.y), nm);
	vec3 V = normalize(kt1CamPos - kt1EyePos);
	vec3 L = normalize(sunDir.xyz);

	vec3 albedo = mix(t1.rgb, teamCol.rgb, t1.a);

	float shadow = 1.0;
	#if (USE_SHADOWS == 1)
		shadow = mix(1.0 - shadowDensity.y, 1.0, textureProj(shadowTex, kt1ArtShadow));
	#endif
	float ndl = max(dot(N, L), 0.0);
	float facing = smoothstep(0.0, 0.25, dot(Ng, L));

	vec3 diffuseColor = albedo * (1.0 - metal);
	vec3 light = sunAmbientModel.rgb * ao + sunDiffuseModel.rgb * ndl * facing * shadow * mix(1.0, ao, 0.5);
	vec3 color = diffuseColor * light;

	vec3 H = normalize(L + V);
	float shininess = exp2(1.0 + 9.0 * (1.0 - roughness));
	float spec = pow(max(dot(N, H), 0.0), shininess) * (shininess + 8.0) / 25.0 * facing * shadow;
	vec3 specTint = mix(vec3(0.04), albedo, metal);
	color += sunSpecularModel.rgb * specTint * spec * (1.0 - roughness * 0.5);

	vec3 env = texture(reflectTex, reflect(-V, N)).rgb;
	float fres = pow(1.0 - max(dot(N, V), 0.0), 4.0);
	float reflectAmount = (1.0 - roughness) * (0.1 + 0.9 * metal) + fres * 0.15 * (1.0 - roughness);
	color = mix(color, env * specTint * 2.0 + color * 0.3, clamp(reflectAmount, 0.0, 1.0) * kt1ArtEnv);

	color = mix(color, albedo * kt1ArtEmissive, clamp(emissive, 0.0, 1.0));

	return mix(fogColor.rgb, color, fogFactor);
}
#endif
// KT1 hook: D06b end

#define NORM2SNORM(value) (value * 2.0 - 1.0)
#define SNORM2NORM(value) (value * 0.5 + 0.5)

void main(void)
{
	if (kt1Dissolve > 0.0 && fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) < kt1Dissolve) discard; // KT1 hook: 20-037 dissolve (dithered)
	vec4 texColor1 = texture(tex1, uvCoord.xy);
	vec4 texColor2 = texture(tex2, uvCoord.xy);

	float alpha = teamCol.a * float(texColor2.a >= 0.5);
	// KT1 hook: D06b: our texture 2 alpha is metalness, not a cut-out; the opaque, finished model only
	bool kt1Art = kt1ArtShading != 0 && shadingMode == 0 && teamCol.a > 0.999 && nanoColor.a == 0.0; // interpolated 1
	if (kt1Art) alpha = 1.0;
	if (AlphaDiscard(alpha))
		discard;

#if (DEFERRED_MODE == 0)
	if (kt1Art) { // KT1 hook: D06b
		fragColor = vec4(kt1ArtColor(texColor1, texColor2), 1.0) * colorMult;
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
	#endif
}
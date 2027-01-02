#version 130
/**
 * @project Spring RTS
 * @file bumpWaterFS.glsl
 * @brief An extended bumpmapping water shader
 * @author jK
 *
 * Copyright (C) 2008-2012.  Licensed under the terms of the
 * GNU GPL, v2 or later.
 */

#line 20012

#define CausticDepth 0.5
#define CausticRange 0.45

//////////////////////////////////////////////////
// Uniforms + Varyings

uniform sampler2D normalmap;
uniform sampler2D heightmap;
uniform sampler2D caustic;
uniform sampler2D foam;
uniform sampler2D reflection;
uniform vec2 waterFresnel;
uniform sampler2D refraction;
uniform sampler2D coastmap;
uniform sampler2D depthmap;
uniform sampler2D waverand;
uniform float frame;
uniform vec3 eyePos;
uniform vec3 waterSunDir;
uniform vec4 drawView; // x, y of the view in the picture being drawn, 1 / its width, 1 / its height

in float eyeVertexZ;
in vec3 eyeVec;
in vec3 ligVec;
in vec3 worldPos;
in vec4 texCoords[6];


vec2 clampedWorldPos = clamp(worldPos.xz, vec2(0.0), (vec2(1.0) / TexGenPlane.xy));

//////////////////////////////////////////////////
// Screen Coordinates (normalized and screen dimensions)

vec2 screencoord = (gl_FragCoord.xy - drawView.xy) * drawView.zw;
vec2 reftexcoord = screencoord;

//////////////////////////////////////////////////
// Depth conversion
#ifdef opt_depth
  float pm14 = gl_ProjectionMatrix[3].z;
  float pm10 = gl_ProjectionMatrix[2].z;

  float ConvertDepthToEyeZ(float d) {
    #ifdef DEPTH_CLIP01
      return pm14 / (-d - pm10);
    #else
      return pm14 / (1.0 - 2.0 * d - pm10);
    #endif
  }
#endif


//////////////////////////////////////////////////
// shorewaves functions
#ifdef opt_shorewaves
float InvWavesLength = 1.0 / max(WaveLength, 0.0001);

float smoothlimit(const float x, const float edge) {
	float limitcurv = edge - (mod(x,edge) * edge) / (1.0 - edge);
	return mix(x, limitcurv, step(edge, x));
}

vec4 waveIntensity(const vec4 v) {
	vec4 front = vec4(1.0)-(abs(v - vec4(0.85)))/vec4(1.0-0.85);
	bvec4 bs = lessThan(v, vec4(0.85));
	front = max(front, vec4(bs) * v * 0.5);
	return front;
}

#endif


//////////////////////////////////////////////////
// Shadow

#ifdef opt_shadows
  uniform mat4 shadowMatrix;
  uniform float waterShadowDensity;
  uniform sampler2DShadow shadowmap;
  uniform sampler2D shadowColorTex;
#endif

// KT1 hook: HillShade (Core/TerrainTypes/HillShade.h): the hills' own shade. r: its height in the air, g: its height over the ground
uniform sampler2D kt1HillTex;
uniform vec4 kt1Hill; // 1 / elmos a texel, lowest height, height range (0: off), density
float kt1HillLit(vec3 p) {
	if (kt1Hill.z <= 0.0) return 1.0;
	float top = kt1Hill.y + texture(kt1HillTex, (p.xz * kt1Hill.x + 0.5) / vec2(textureSize(kt1HillTex, 0))).r * kt1Hill.z;
	return 1.0 - smoothstep(0.0, 6.0, top - p.y) * kt1Hill.w;
}

vec3 GetShadowOcclusion(vec3 worldPos) {
	float hill = kt1HillLit(worldPos);
#ifdef opt_shadows
	vec4 vertexShadowPos = shadowMatrix * vec4(worldPos, 1.0);
	vertexShadowPos.xy += vec2(0.5, 0.5); // shadowParams.xy
	float sh = shadow2DProj(shadowmap, vertexShadowPos).r;
	vec3 shColor = texture2D(shadowColorTex, vertexShadowPos.xy).rgb;
	return min(mix(1.0, sh, waterShadowDensity) * shColor, vec3(hill));
#endif
	return vec3(hill);
}


//////////////////////////////////////////////////
// infotex

#ifdef opt_infotex
  uniform sampler2D infotex;
#endif

vec3 GetInfoTex() {
	vec3 info = vec3(0.0);
#ifdef opt_infotex
	vec2 clampedPotCoords = ShadingPlane.xy * clampedWorldPos;
	info = (texture2D(infotex, clampedPotCoords).rgb - 0.5) * 0.5;
#endif
	return info;
}


//////////////////////////////////////////////////
// Helpers

void GetWaterHeight(out float waterdepth, out float invwaterdepth, inout vec2 coastdist)
{
#ifdef opt_shorewaves
	vec3 coast = texture2D(coastmap, texCoords[0].st).rgb;
	coastdist = coast.rg;
	invwaterdepth = coast.b;
#else
	invwaterdepth = texture2D(heightmap, texCoords[0].st).a; // heightmap in alpha channel
#endif

	waterdepth = 1.0 - invwaterdepth;
}


vec3 GetNormal(out vec3 octave)
{
	vec3 octave1 = texture2D(normalmap, texCoords[1].st).rgb;
	vec3 octave2 = texture2D(normalmap, texCoords[1].pq).rgb;
	vec3 octave3 = texture2D(normalmap, texCoords[2].st).rgb;
	vec3 octave4 = texture2D(normalmap, texCoords[2].pq).rgb;

	float a = PerlinAmp;
	octave1 = (octave1 * 2.0 - 1.0) * a;
	octave2 = (octave2 * 2.0 - 1.0) * a * a;
	octave3 = (octave3 * 2.0 - 1.0) * a * a * a;
	octave4 = (octave4 * 2.0 - 1.0) * a * a * a * a;

	vec3 normal = octave1 + octave2 + octave3 + octave4;
	normal = dot(normal, normal) > 1e-12 ? normalize(normal).xzy : vec3(0.0, 1.0, 0.0);

	octave = octave3;

	return normal;
}


float GetWaterDepthFromDepthBuffer(float waterdepth)
{
#ifdef opt_depth
	// calculate difference between texel-z and fragment-z; convert
	// since both are non-linear mappings from 0=dr.min to 1=dr.max
	// absolute differences larger than 3 elmos are clamped to 1
	float  texZ = ConvertDepthToEyeZ(texture2D(depthmap, screencoord).r);
	float fragZ = ConvertDepthToEyeZ(gl_FragCoord.z);
	#if 0
	float fragZ = eyeVertexZ;
	#endif
	float diffZ = abs(texZ - fragZ) * 0.05; // supcom TER-008 H: fade in over about 20 elmos of depth (stock 0.333: 3 elmos, a hard step at the water line)

	return clamp(diffZ, 0.0, 1.0);
#else
	return waterdepth;
#endif
}


vec3 GetShorewaves(vec2 coast, vec3 octave, float waterdepth , float invwaterdepth)
{
	vec3 color = vec3(0.0, 0.0, 0.0);
#ifdef opt_shorewaves
	float coastdist = coast.g + octave.x * 0.1;
	if (coastdist > 0.0 && WaveLength > 0.0) {
		// no shorewaves/foam under terrain (is 0.0 underground, 1.0 else)
		float underground = 1.0 - step(1.0, invwaterdepth);

		vec3 wavefoam = texture2D(foam, texCoords[3].st + octave.xy * WaveFoamDistortion).rgb;
		wavefoam += texture2D(foam, texCoords[3].pq + octave.xy * WaveFoamDistortion).rgb;
		wavefoam *= WaveFoamIntensity;

		// shorewaves
		vec4 waverands = texture2D(waverand, texCoords[4].pq);

		vec4 fi = vec4(0.25, 0.50, 0.75, 1.00);
		vec4 f = fract(fi + frame * 50.0 + (texCoords[1].x + texCoords[1].y) * WaveOffsetFactor);
		f = f * 1.4 - vec4(coastdist);
		f = vec4(1.0) - f * InvWavesLength;
		f = clamp(f, 0.0, 1.0);
		f = waveIntensity(f);
		float intensity = dot(f, waverands) * coastdist;

		float iwd = smoothlimit(invwaterdepth, 0.8);
		intensity *= iwd * 1.5;

		color += wavefoam * underground * intensity;

		// cliff foam
		color += (wavefoam * wavefoam) * (underground * 5.5 * (coast.r * coast.r * coast.r) * (coastdist * coastdist * coastdist * coastdist));
	}
#endif
	return color;
}


vec3 GetReflection(float angle, vec3 normal, inout float fresnel)
{
 	vec3 reflColor = vec3(0.0, 0.0, 0.0);
#ifdef opt_reflection
	if (waterFresnel.x == 0.0 && waterFresnel.y == 0.0) return reflColor;
	// we have to mirror the Y-axis
	reftexcoord  = vec2(reftexcoord.x, 1.0 - reftexcoord.y);
	reftexcoord += vec2(0.0, 3.0 * ScreenInverse.y) + normal.xz * 0.09 * ReflDistortion;

	reflColor = texture2D(reflection, reftexcoord).rgb;

  #ifdef opt_blurreflection
	vec2  v = BlurBase;
	float s = BlurExponent;
	reflColor += texture2D(reflection, reftexcoord.st + v).rgb;
	reflColor += texture2D(reflection, reftexcoord.st + v *s).rgb;
	reflColor += texture2D(reflection, reftexcoord.st + v *s*s).rgb;
	reflColor += texture2D(reflection, reftexcoord.st + v *s*s*s).rgb;
	reflColor += texture2D(reflection, reftexcoord.st + v *s*s*s*s).rgb;
	reflColor += texture2D(reflection, reftexcoord.st + v *s*s*s*s*s).rgb;
	reflColor += texture2D(reflection, reftexcoord.st + v *s*s*s*s*s*s).rgb;
	reflColor *= 0.125;
  #endif

	fresnel = clamp(waterFresnel.x + waterFresnel.y * pow(clamp(angle, 0.0, 1.0), FresnelPower), 0.0, 1.0);
#endif
	return reflColor;
}

//////////////////////////////////////////////////
// MAIN()


// supcom: fog of war as a map-space mask (Spring.SupComSetFogMask): signed distance in elmos to the vision edge, factor outside
uniform sampler2D fogMaskTex;
uniform vec4 fogMaskRect;   // x0, z0, 1/(x1-x0), 1/(z1-z0)
uniform float fogMaskFactor; // 1: off
uniform float fogWaterLead;  // KT1 (RND-002 v7 R6): elmos of depth the water surface runs ahead of ground
float SupComFogMul(vec2 xz) {
	if (fogMaskFactor >= 1.0) return 1.0;
	float v = texture2D(fogMaskTex, (xz - fogMaskRect.xy) * fogMaskRect.zw).r;
	float px = max(length(dFdx(xz)), length(dFdy(xz)));
	return mix(fogMaskFactor, 1.0, clamp(0.5 + v / max(px, 0.02), 0.0, 1.0));
}

void main()
{
   gl_FragColor.a = 1.0; //note: only rendered with blending iff !opt_refraction

//#define dbg_coastmap
#ifdef dbg_coastmap
    gl_FragColor = vec4(texture2D(coastmap, texCoords[0].st).g);
    return;
#endif


  // GET WATERDEPTH
    vec2 coast = vec2(0.0, 0.0);
    float waterdepth, invwaterdepth;
    GetWaterHeight(waterdepth, invwaterdepth, coast);
    float shallowScale = GetWaterDepthFromDepthBuffer(waterdepth);

  // NORMALMAP
    vec3 octave;
    vec3 normal = GetNormal(octave);

    vec3  eVec = normalize(eyeVec);
    float eyeNormalCos = dot(-eVec, normal);
    float angle = (1.0 - abs(eyeNormalCos));

  // SHADOW
    vec3 shadowOcc = GetShadowOcclusion(worldPos + vec3(normal.x, 0.0, normal.z) * 10.0);

  // AMBIENT & DIFFUSE
    vec3 reflectDir   = reflect(normalize(-ligVec), normal);
    float specular    = angle * pow( max(dot(reflectDir, eVec), 0.0) , SpecularPower) * SpecularFactor * shallowScale;
    vec3 SunLow       = waterSunDir * vec3(1.0, 0.1, 1.0);
    float diffuse     = pow( max( dot(normal, SunLow), 0.0), 3.0) * DiffuseFactor;
    float ambient     = smoothstep(-1.3, 0.0, eyeNormalCos) * AmbientFactor;
    vec3 waterSurface = SurfaceColor.rgb + DiffuseColor * diffuse + vec3(ambient);
    float surfaceMix  = (SurfaceColor.a + diffuse) * shallowScale;
    float refractDistortion = 60.0 * (1.0 - pow(gl_FragCoord.z, 80.0)) * shallowScale;

  // INFOTEX
    waterSurface += GetInfoTex();

  // REFRACTION
#ifdef opt_refraction
    vec2 refrUV = screencoord + normal.xz * refractDistortion * ScreenInverse;

    // Sample the screencopy for refraction at the distorted UV coordinate:
    vec3 refrColor = texture2D(refraction, refrUV).rgb;

  #ifdef opt_depth
    // Look up the depth of the distorted UV coordinate
    float  texZ = ConvertDepthToEyeZ(texture2D(depthmap, refrUV).r);
    float fragZ = ConvertDepthToEyeZ(gl_FragCoord.z);

   // If the distorted coordinate is closer to the screen in Z, then set the mixback to 1.0
    float mixback = clamp(texZ - fragZ, 0.0, 1.0);

    // Sample the undistorted refraction screencopy, so we know what to replace it with. 
    vec3 origRefrColor = texture2D(refraction, screencoord).rgb;

    // Replace the distorted screencopy with the original if the fragment is above the water. 
    refrColor = mix(refrColor, origRefrColor, mixback);
  #endif

    gl_FragColor.rgb = mix(refrColor, waterSurface, (0.1 + surfaceMix * 0.100) * shallowScale); // supcom TER-008 H: no surface tint at depth 0 (no hard step at the water line)
#else
    gl_FragColor.rgb = waterSurface;
    gl_FragColor.a   = surfaceMix + specular;
#endif



  // CAUSTICS
    if (waterdepth > 0.0) {
      vec3 caust = texture2D(caustic, texCoords[0].pq * CausticsResolution).rgb;
  #ifdef opt_refraction
      float caustBlend = 1.0 - smoothstep(0.0, max(CausticRange, 0.0001), abs(waterdepth - CausticDepth));
      gl_FragColor.rgb += caust * caustBlend * CausticsStrength;
  #else
      gl_FragColor.a *= min(waterdepth * 4.0, 1.0);
      gl_FragColor.rgb += caust * (1.0 - waterdepth) * 7.5 * CausticsStrength;
  #endif
    }



  // SHORE WAVES
    gl_FragColor.rgb += shadowOcc * GetShorewaves(coast, octave, waterdepth, invwaterdepth);

  // REFLECTION
    // Schlick's approx. for Fresnel term
    float fresnel = 0.0;
    vec3 reflColor = GetReflection(angle, normal, fresnel);
    gl_FragColor.rgb = mix(gl_FragColor.rgb, reflColor, fresnel * shallowScale);

  // SPECULAR
    gl_FragColor.rgb += shadowOcc * specular * SpecularColor;

  // FOG
    float fog = max(clamp( (gl_Fog.end - (abs(gl_FogFragCoord) + fogWaterLead)) * gl_Fog.scale ,0.0,1.0), 1.0 - gl_Fog.density);   // KT1 (RND-002 v7 R6): water runs ahead by fogWaterLead; capped
    gl_FragColor.rgb = mix(gl_Fog.color.rgb, gl_FragColor.rgb, fog );
    gl_FragColor.rgb *= SupComFogMul(worldPos.xz); // supcom
}

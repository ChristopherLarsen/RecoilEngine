/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS draw: the ground quad shaders, as the project's LuaUI/fx/gl4_ground.lua has them (LUA-FREE D15). Included
// by FxGroundRender.cpp only.

#ifndef KT1_FX_GROUND_SHADERS_H
#define KT1_FX_GROUND_SHADERS_H

namespace KT1::FxDraw {

inline constexpr const char* GROUND_VS = R"(#version 330
layout (location = 0) in vec2 corner;
layout (location = 1) in vec4 posSize;   // x, z, halfX, halfZ
layout (location = 2) in vec4 color;
layout (location = 3) in vec4 timing;    // birth, life, bright, attack (share of life rising to full)
uniform mat4 viewProj;
uniform sampler2D heightTex;
uniform vec2 mapSize;
uniform float lift;
uniform int wave;
out float vGround;
out vec2 vUV;
out vec4 vColor;
flat out vec4 vTiming;
void main() {
	vec2 offset = corner * posSize.zw;
	if (wave != 0) {
		float c = cos(timing.w), s = sin(timing.w);
		offset = mat2(c, s, -s, c) * offset;
	}
	vec2 xz = posSize.xy + offset;
	vec2 hs = vec2(textureSize(heightTex, 0));
	vec2 huv = clamp(xz / mapSize, 0.0, 1.0) * (hs - 1.0) / hs + 0.5 / hs;
	vGround = texture(heightTex, huv).r;
	float h = wave != 0 ? 0.0 : max(vGround, 0.0);
	gl_Position = viewProj * vec4(xz.x, h + lift, xz.y, 1.0);
	vUV = corner;
	vColor = color;
	vTiming = timing;
}
)";

// A travelling crest. Angle rotates its mesh. The ripple phase advances at the
// generator's sampled rate and the envelope softens both ends of its lifetime.
inline constexpr const char* GROUND_WAVE_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
in float vGround;
flat in vec4 vTiming;
uniform float now;
out vec4 frag;
void main() {
	if (vGround >= 0.0 || vTiming.y <= 0.0) discard;
	float age = now - vTiming.x;
	float t = clamp(age / vTiming.y, 0.0, 1.0);
	float phase = age * vTiming.z;
	float x = vUV.x;
	float ripple = sin(x * 17.0 + phase) * 0.035 + sin(x * 41.0 - phase) * 0.018;
	float crest = vUV.y + x * x * 0.19 + ripple;
	float foam = 1.0 - smoothstep(0.02, 0.16, abs(crest));
	foam += 0.35 * (1.0 - smoothstep(0.0, 0.13, abs(crest + 0.24)));
	float envelope = smoothstep(0.0, 0.16, t) * (1.0 - smoothstep(0.45, 1.0, t));
	frag = vec4(vColor.rgb, vColor.a * foam * envelope * (1.0 - smoothstep(0.55, 1.0, abs(x))));
}
)";

inline constexpr const char* GROUND_GLOW_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
flat in vec4 vTiming;
uniform float now;
out vec4 frag;
void main() {
	float age = vTiming.y > 0.0 ? (now - vTiming.x) / vTiming.y : 0.0;
	if (age >= 1.0 || age < -0.05) discard;
	// fast attack, soft decay: the same curve as fx/muzzle.lua M.Envelope (decay power 1.5)
	float t = clamp(age, 0.0, 1.0);
	float atk = vTiming.w;
	float env = (atk > 0.0 && t < atk) ? t / atk : pow(1.0 - (t - atk) / (1.0 - atk), 1.5);
	float r = length(vUV);
	float a = pow(max(1.0 - r, 0.0), 2.0) * env * vTiming.z * vColor.a;
	frag = vec4(vColor.rgb * a, a);
}
)";

inline constexpr const char* GROUND_FRAME_FS = R"(#version 330
in vec2 vUV;
in vec4 vColor;
flat in vec4 vTiming;
uniform float now;
out vec4 frag;
void main() {
	float e = max(abs(vUV.x), abs(vUV.y));
	float edge = smoothstep(0.86, 0.93, e) * (1.0 - smoothstep(0.98, 1.0, e));
	float pulse = 0.75 + 0.25 * sin((now - vTiming.x) * 3.0);
	float a = (0.10 + 0.75 * edge * pulse) * vColor.a;
	frag = vec4(vColor.rgb, a);
}
)";

} // namespace KT1::FxDraw

#endif

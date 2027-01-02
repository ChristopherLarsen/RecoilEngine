#version 130

// The 3D picture drawn smaller (KT1SceneShare), scaled up to the view: bicubic in five reads, then a little contrast, never
// past what the four pixels round it hold, so no edge gets a halo.

uniform sampler2D scene;
uniform vec4 view; // x, y, width, height of the view in the window

out vec4 fragColor;

const float SHARP = 0.35;

void main()
{
	vec2 size = vec2(textureSize(scene, 0));
	vec2 at = (gl_FragCoord.xy - view.xy) / view.zw * size;
	vec2 c = floor(at - 0.5) + 0.5;
	vec2 f = at - c;

	vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	vec2 w3 = f * f * (-0.5 + 0.5 * f);
	vec2 w12 = w1 + w2;
	vec2 p0 = (c - 1.0) / size;
	vec2 p3 = (c + 2.0) / size;
	vec2 p12 = (c + w2 / w12) / size;

	vec3 mid   = textureLod(scene, p12, 0.0).rgb;
	vec3 left  = textureLod(scene, vec2(p0.x, p12.y), 0.0).rgb;
	vec3 right = textureLod(scene, vec2(p3.x, p12.y), 0.0).rgb;
	vec3 down  = textureLod(scene, vec2(p12.x, p0.y), 0.0).rgb;
	vec3 up    = textureLod(scene, vec2(p12.x, p3.y), 0.0).rgb;
	float kMid = w12.x * w12.y, kLeft = w0.x * w12.y, kRight = w3.x * w12.y, kDown = w12.x * w0.y, kUp = w12.x * w3.y;
	vec3 cubic = (mid * kMid + left * kLeft + right * kRight + down * kDown + up * kUp) / (kMid + kLeft + kRight + kDown + kUp);

	ivec2 last = ivec2(size) - 1;
	ivec2 i = ivec2(floor(c));
	vec3 a = texelFetch(scene, clamp(i, ivec2(0), last), 0).rgb;
	vec3 b = texelFetch(scene, clamp(i + ivec2(1, 0), ivec2(0), last), 0).rgb;
	vec3 d = texelFetch(scene, clamp(i + ivec2(0, 1), ivec2(0), last), 0).rgb;
	vec3 e = texelFetch(scene, clamp(i + ivec2(1, 1), ivec2(0), last), 0).rgb;

	vec3 crisp = cubic + SHARP * (cubic - 0.25 * (left + right + down + up));
	fragColor = vec4(clamp(crisp, min(min(a, b), min(d, e)), max(max(a, b), max(d, e))), 1.0);
}

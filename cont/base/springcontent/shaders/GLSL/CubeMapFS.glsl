#version 130

uniform samplerCube skybox;
uniform vec4 planeColor; // .w signals if enabled
uniform vec4 kt1Horizon;     // KT1 (SFL-02): horizon colour, .w its strength (0 = off, the sky unchanged)
uniform vec2 kt1HorizonBand; // KT1: elevation band begin, end (sine of the view angle above the horizon)

in vec3 uvw;
out vec4 fragColor;

void main()
{    
    vec4 texColor = texture(skybox, normalize(uvw));
	// KT1 (SFL-02): the same weight as KT1::SkyHorizon::Weight; uvw.y points down in the sky box
	float kt1T = clamp((-normalize(uvw).y - kt1HorizonBand.x) / max(kt1HorizonBand.y - kt1HorizonBand.x, 1e-4), 0.0, 1.0);
	texColor.rgb = mix(texColor.rgb, kt1Horizon.rgb, kt1Horizon.w * (1.0 - kt1T));
	fragColor = mix(texColor, vec4(planeColor.rgb, 1.0), smoothstep(0.0, 0.5, uvw.y) * planeColor.w);
}
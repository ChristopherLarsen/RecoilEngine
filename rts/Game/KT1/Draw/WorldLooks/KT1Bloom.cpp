/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: Bloom (version 1), WORLDDRAW family: the only full-screen pass (TER-008 v3 R7).
//
// Replaces:   gfx_fx_post.lua (its per-effect glow prototype, off unless KardashevFxGlow = 1, is not ported). Stand-down
//             (game side): the widget's DrawScreenEffects returns early while Spring.KT1.Enabled("Bloom") is true.
// Switch:     mod option kt1_bloom, family kt1_fam_worlddraw. Unsynced: draw only.
// Player:     KardashevFxBloom (off by default); the frame rate guard fades it out.
// Glow:       PARITY (TCB-05): what blooms is the opaque models' glow mask (BloomGlow.h), taken after the opaque models;
//             a frame without a mask yet uses the brightness pass.
// Draws:      ScreenEffects, at every zoom level: the bright parts of the frame, at a quarter of the resolution, blurred and
//             added back. A frame whose view changed draws none (white-band guard, owner 2026-11-12).
// Doc:        game-build docs/engine/rules/worldlooks.md

#include <algorithm>
#include <array>
#include <string>

#include "LookConfig.h"
#include "BloomGlow.h"

#include "Game/KT1/Draw/Common/DrawTarget.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Rendering/GL/SceneTarget.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "Bloom";
constexpr const char* DOWN = "BloomDown";
constexpr const char* BLUR = "BloomBlur";
constexpr float THRESHOLD = 0.72f;   // DESIGN: brightness (0 to 1, the brightest channel) above which a pixel blooms
constexpr float GAIN = 1.6f;         // DESIGN: strength of the bright pass
constexpr float GLOW_GAIN = 1.0f;    // DESIGN: strength of the glow pass (the original adds its blurred glow 1:1)
constexpr int SHRINK = 4;            // DESIGN: the buffers are at a quarter of the resolution
constexpr float TAPS = 1.5f;         // DESIGN: between source texels, so four linear taps read 4 x 4
constexpr float FADE_S = 0.5f;       // DESIGN: seconds to fade in or out with the guard
constexpr float MAX_DT = 0.1f;       // DESIGN
constexpr float POLL_S = 0.5f;       // DESIGN: seconds between two reads of the settings
constexpr int MAX_LEVEL = 7;         // DESIGN (bug 34, 2027-01-01): every zoom level, so no step changes the glow

constexpr const char* DOWN_FS = R"(
#define BLOOM_CAP 0.85
uniform sampler2D tex0;
uniform vec2 texel;
uniform float threshold;
uniform float gain;
uniform sampler2D glow;
uniform float useGlow;   // 1: weight by the glow mask (BloomGlow::Mask), 0: the brightness pass
vec4 tap(vec2 uv) {
	vec4 c = texture2D(tex0, uv);
	return vec4(c.rgb * clamp((texture2D(glow, uv).a - 0.02) * 2.0, 0.0, 1.0), 0.0);
}
void main() {
	vec2 uv = gl_TexCoord[0].st;
	if (useGlow > 0.5) {
		vec3 g = (tap(uv + texel * vec2(-1.0, -1.0)) + tap(uv + texel * vec2(1.0, -1.0)) + tap(uv + texel * vec2(-1.0, 1.0))
			+ tap(uv + texel * vec2(1.0, 1.0))).rgb * 0.25;
		gl_FragColor = vec4(clamp(g * gain, 0.0, BLOOM_CAP), 1.0);
		return;
	}
	vec3 c = texture2D(tex0, uv + texel * vec2(-1.0, -1.0)).rgb + texture2D(tex0, uv + texel * vec2(1.0, -1.0)).rgb
		+ texture2D(tex0, uv + texel * vec2(-1.0, 1.0)).rgb + texture2D(tex0, uv + texel * vec2(1.0, 1.0)).rgb;
	c *= 0.25;
	float l = max(c.r, max(c.g, c.b));
	float k = threshold > 0.0 ? max(l - threshold, 0.0) / max(l, 0.0001) * gain : 1.0;
	gl_FragColor = vec4(clamp(c * k, 0.0, BLOOM_CAP), 1.0);   // the bright pass never exceeds the cap (white-band guard)
}
)";
constexpr const char* BLUR_FS = R"(
uniform sampler2D tex0;
uniform vec2 dir;
void main() {
	vec2 uv = gl_TexCoord[0].st;
	vec4 c = texture2D(tex0, uv) * 0.2270270270;
	c += (texture2D(tex0, uv + dir * 1.3846153846) + texture2D(tex0, uv - dir * 1.3846153846)) * 0.3162162162;
	c += (texture2D(tex0, uv + dir * 3.2307692308) + texture2D(tex0, uv - dir * 3.2307692308)) * 0.0702702703;
	gl_FragColor = c;
}
)";

using ViewKey = std::array<int, 4>;   // DESIGN: size and place of the view

class BloomRule;
BloomRule* the = nullptr;   // TCB-05: the registered rule, for the world drawer's two hooks

class BloomRule: public Rule, public DrawSystem {
public:
	BloomRule(): Rule({NAME, 1, false, "gfx_fx_post", false, true}) { the = this; }
	~BloomRule() override { if (the == this) the = nullptr; }

	void Start() override {
		if (!Looks::FrontEnd()) DrawPhases::Add(this);
	}
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::ScreenEffects); }
	int Order() const override { return 7420; }   // DESIGN: WORLDDRAW, over the projectile dots as the widgets' layers
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	void Resumed() override { ready = false; }

	// TCB-05: the frame alpha to 0 before the opaque models, which then write their glow into it
	void GlowClear() {
		glowNow = on && ready && !failed && fade > 0.0f && Active();
		if (!glowNow) return;
		GLfloat clear[4];
		glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glClearColor(clear[0], clear[1], clear[2], clear[3]);
	}
	// TCB-05: keep the mask before the alpha pass (water, particles) writes over the frame alpha
	void GlowSnapshot() {
		if (!glowNow) return;
		glowNow = false;
		const auto view = sceneTarget.DrawRect();   // KT1SceneShare: the mask is as large as the picture it is taken from
		if (maskSize != std::array<int, 2>{view[2], view[3]}) {
			maskSize = {view[2], view[3]};
			if (!mask.Make(view[2], view[3], GL_RGBA8, false)) {
				maskSize = {};
				return;
			}
		}
		ScopedSceneReadResolve sceneRead(GL_COLOR_BUFFER_BIT);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, mask.Texture());
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, view[0], view[1], view[2], view[3]);
		glBindTexture(GL_TEXTURE_2D, 0);
		glowFrame = true;
	}

	void Draw(const DrawContext& ctx) override {
		const spring_time now = spring_gettime();
		if (!polledOnce || (now - polled).toSecsf() >= POLL_S) {
			polled = now;
			polledOnce = true;
			on = Looks::SettingOn("KardashevFxBloom", false);
			mix = Looks::BloomMix(Looks::SettingNumber("KardashevBloomStrength", 100.0f));
			limits = Looks::GuardLimits();
		}
		if (!on || failed || ZoomGates::Level(ctx.facts) > MAX_LEVEL) {
			ready = false;
			return;
		}
		const float dt = timed ? std::min((now - last).toSecsf(), MAX_DT) : 0.0f;
		last = now;
		timed = true;
		const float step = dt / FADE_S;
		fade = limits ? std::max(0.0f, fade - step) : std::min(1.0f, fade + step);
		if (fade <= 0.0f || !Init()) return;
		const ViewKey key = {globalRendering->viewSizeX, globalRendering->viewSizeY, globalRendering->viewPosX, globalRendering->viewPosY};
		if (key[0] <= 0 || key[1] <= 0) {   // A minimized window is temporary. Never turn off bloom for it.
			ready = false;
			return;
		}
		if (!ready || key != made) {   // a changed frame: no copy, no add
			ready = key == made || Make(key);
			return;
		}
		Paint(static_cast<float>(key[0]), static_cast<float>(key[1]));
	}
	void Kill() override {
		DrawGl::Release(DOWN, down);
		DrawGl::Release(BLUR, blur);
		for (DrawTarget* t: {&screen, &mask, &a, &b}) t->Kill();
		made = {};
		maskSize = {};
		ready = failed = timed = polledOnce = glowNow = glowFrame = false;
	}

private:
	bool Init() {
		if (down == nullptr) down = DrawGl::Program(DOWN, "", DOWN_FS);
		if (blur == nullptr && down != nullptr) blur = DrawGl::Program(BLUR, "", BLUR_FS);
		failed = down == nullptr || blur == nullptr;
		return !failed;
	}
	bool Make(const ViewKey& key) {
		made = key;
		const int w = std::max(1, key[0] / SHRINK), h = std::max(1, key[1] / SHRINK);
		glowFrame = false;
		maskSize = {key[0], key[1]};
		failed = !screen.Make(key[0], key[1], GL_RGBA8, true) || !mask.Make(key[0], key[1], GL_RGBA8, false) || !a.Make(w, h, GL_RGBA8, true) || !b.Make(w, h, GL_RGBA8, true);
		if (failed) LOG_L(L_WARNING, "[FXPOST] no render targets: bloom off");
		return !failed;
	}

	static void Full() { DrawGl::TexRect(-1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f); }

	void Pass(DrawTarget& from, DrawTarget& to) {
		DrawGl::Texture(0, from.Texture());
		to.Begin();
		glDisable(GL_BLEND);
		Full();
		to.End();
		DrawGl::Texture(0, 0);
	}
	void Smooth() {
		blur->Enable();
		blur->SetUniform("tex0", 0);
		blur->SetUniform("dir", static_cast<float>(SHRINK) / made[0], 0.0f);
		Pass(a, b);
		blur->SetUniform("dir", 0.0f, static_cast<float>(SHRINK) / made[1]);
		Pass(b, a);
		blur->Disable();
	}

	void Paint(float w, float h) {
		using namespace GL::State;
		auto state = GL::SubState(DepthTest(GL_FALSE), DepthMask(GL_FALSE), Culling(GL_FALSE), Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE));
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, screen.Texture());
		glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, made[2], made[3], made[0], made[1]);   // DESIGN: the key's places
		down->Enable();
		down->SetUniform("tex0", 0);
		down->SetUniform("texel", TAPS / w, TAPS / h);
		down->SetUniform("threshold", THRESHOLD);
		down->SetUniform("gain", glowFrame ? GLOW_GAIN : GAIN);
		down->SetUniform("glow", 1);
		down->SetUniform("useGlow", glowFrame ? 1.0f : 0.0f);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, mask.Texture());
		glActiveTexture(GL_TEXTURE0);
		Pass(screen, a);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
		glowFrame = false;
		down->Disable();
		Smooth();
		Smooth();
		const float add = mix * fade;
		glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT);
		glEnable(GL_TEXTURE_2D);
		glEnable(GL_BLEND);
		glBlendFunc(GL_ONE, GL_ONE);
		glColor4f(add, add, add, 1.0f);
		glBindTexture(GL_TEXTURE_2D, a.Texture());
		DrawGl::PushIdentity();
		Full();
		DrawGl::PopIdentity();
		glBindTexture(GL_TEXTURE_2D, 0);
		glPopAttrib();
	}

	Shader::IProgramObject* down = nullptr;
	Shader::IProgramObject* blur = nullptr;
	DrawTarget screen, mask, a, b;
	ViewKey made = {};
	std::array<int, 2> maskSize = {};
	spring_time last, polled;
	float fade = 0.0f, mix = 0.0f;
	bool on = false, limits = false, ready = false, failed = false, timed = false, polledOnce = false;
	bool glowNow = false, glowFrame = false;   // TCB-05: cleared this frame; a mask taken this frame
};

} // namespace

namespace BloomGlow {
void GlowClear() { if (the != nullptr) the->GlowClear(); }
void GlowSnapshot() { if (the != nullptr) the->GlowSnapshot(); }
}

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(Bloom, 7420, BloomRule)

} // namespace KT1

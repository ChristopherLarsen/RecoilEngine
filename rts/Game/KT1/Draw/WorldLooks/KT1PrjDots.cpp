/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: PrjDots (version 1), WORLDDRAW family (D18): projectile dots in the far view (WVFX-PRJDOT-001 v2).
//
// Replaces:   gfx_prjdot.lua, LuaUI/fx/prjdot.lua (its rules: Draw/ShotFollower/PrjDot.h). Stand-down (game side): the
//             widget's DrawScreenEffects returns early while Spring.KT1.Enabled("PrjDots") is true.
// Switch:     mod option kt1_prjdots, family kt1_fam_worlddraw. Unsynced: draw only.
// Config:     the match's table gamedata/fx_prjdot (data/tables/sets/<set>, baked)
// Player:     KardashevPrjDots, KardashevPrjDotYellow, KardashevPrjDotIcons, KardashevPrjDotGlow, KardashevPrjDotScale
// Draws:      ScreenEffects: at and above the camera gate one instanced draw of every visible shot's square or icon.
//             MiniMap: the same for the region the minimap shows, over the unit icons (RR-16).
// Doc:        game-build docs/engine/rules/worldlooks.md

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "LookConfig.h"

#include "Game/KT1/Draw/ShotFollower/PrjDot.h"   // before Camera.h, whose macro is its parameter's name

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Core/IconLexicon/IconMinimapState.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"
#include "Game/KT1/Draw/FxCommon/FxGl.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawShots.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/KT1Register.h"
#include "Game/UI/MiniMap.h"
#include "Game/UI/SupComMiniMapZoom.h"
#include "Rendering/GL/SubState.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Misc/SpringTime.h"
#include "System/float3.h"

namespace KT1 {
namespace {

namespace SF = ShotFollower;

constexpr const char* NAME = "PrjDots";
constexpr int CAPACITY = 8192;          // DESIGN: dots a frame
constexpr float POLL_S = 0.5f;          // DESIGN: seconds between two reads of the settings
constexpr float CELLS = 3.0f;           // DESIGN: cells of the icon atlas
constexpr float HALF = 0.5f;            // DESIGN: the view's middle

constexpr const char* VS = R"(#version 330
layout (location = 0) in vec2 quad;  // -1..1
layout (location = 1) in vec4 a;     // x, y (px), side (px), mode (0 dot, k icon cell k)
layout (location = 2) in vec4 b;     // r, g, b, glow alpha
uniform vec2 viewSize;
uniform float cells;
out vec2 lp;
flat out vec4 vcol;
flat out float vmode;
void main() {
	float wide = a.w > 0.5 ? 2.0 : 1.0;                     // an icon's quad leaves room for its glow
	lp = quad * wide;                                       // -1..1 over the icon itself
	gl_Position = vec4((a.xy + quad * 0.5 * a.z * wide) / viewSize * 2.0 - 1.0, 0.0, 1.0);
	vcol = b;
	vmode = a.w;
}
)";
constexpr const char* FS = R"(#version 330
uniform sampler2D atlas;
uniform float cells;
in vec2 lp;
flat in vec4 vcol;
flat in float vmode;
out vec4 frag;
void main() {
	if (vmode < 0.5) { frag = vec4(vcol.rgb, 1.0); return; }       // the default dot: a solid square (R4)
	vec4 t = vec4(0.0);
	if (abs(lp.x) <= 1.0 && abs(lp.y) <= 1.0) t = texture(atlas, vec2((vmode - 1.0 + (lp.x * 0.5 + 0.5)) / cells, 0.5 - lp.y * 0.5));
	float g = vcol.a * clamp(1.0 - length(lp) / 2.0, 0.0, 1.0);    // the pulsing glow (R6) around the icon
	float alpha = max(t.a, g);
	frag = vec4(vec3(1.0) * alpha, alpha);                          // untinted, premultiplied
}
)";

struct Dot {
	float x, y, side, mode;
	float rgba[4];
};

void Number(const Data::Node* node, float& out) {
	if (node == nullptr) return;
	if (node->kind == Data::Node::Kind::Number) Data::ReadNumber(node->text, out);
	if (node->kind == Data::Node::Kind::Bool) out = node->boolean ? 1.0f : 0.0f;
}
void Flag(const Data::Node* node, bool& out) {
	float value = out ? 1.0f : 0.0f;
	Number(node, value);
	out = value != 0.0f;
}

// the table as the Lua widget read it (gamedata/fx_prjdot.lua); none: the design defaults of PrjDotConfig
SF::PrjDotConfig ReadDotConfig() {
	SF::PrjDotConfig c;
	const Data::Node* t = HudData::Table("gamedata/fx_prjdot");
	if (t == nullptr) return c;
	Number(t->Find("gate"), c.gate);
	Number(t->Find("iconScale"), c.icon_scale);
	Number(t->Find("sizeField"), c.size_field);
	Number(t->Find("iconPx"), c.icon_px);
	Flag(t->Find("forceYellow"), c.force_yellow);
	Flag(t->Find("iconsOn"), c.icons_on);
	if (const auto* colour = t->Find("colour"); colour != nullptr) {
		for (size_t i = 0; i < std::min(colour->items.size(), std::size(c.colour)); ++i) Number(&colour->items[i], c.colour[i]);
	}
	if (const auto* glow = t->Find("glow"); glow != nullptr) {
		Flag(glow->Find("on"), c.glow_on);
		Number(glow->Find("min"), c.glow_min);
		Number(glow->Find("max"), c.glow_max);
		Number(glow->Find("period"), c.glow_period_s);
	}
	if (const auto* atlas = t->Find("atlas"); atlas != nullptr) c.atlas = atlas->text;
	if (const auto* cell = t->Find("cell"); cell != nullptr) {
		for (size_t i = 0; i < cell->keys.size(); ++i) {
			float at = 1.0f;
			Number(&cell->items[i], at);
			c.icons.push_back({cell->keys[i], static_cast<int>(at)});
		}
	}
	std::unordered_map<std::string, SF::PrjDotWeapon> rows;
	if (const auto* sizes = t->Find("sizeOf"); sizes != nullptr) {
		for (size_t i = 0; i < sizes->keys.size(); ++i) Number(&sizes->items[i], rows[sizes->keys[i]].size);
	}
	if (const auto* icons = t->Find("iconOf"); icons != nullptr) {
		for (size_t i = 0; i < icons->keys.size(); ++i) rows[icons->keys[i]].icon = icons->items[i].text;
	}
	for (auto& [name, row]: rows) {
		row.weapon = name;
		c.weapons.push_back(row);
	}
	return c;
}

class PrjDotsRule: public Rule, public DrawSystem {
public:
	PrjDotsRule(): Rule({NAME, 1, false, "gfx_prjdot", false, true}) {}

	void Start() override {
		if (!Looks::FrontEnd()) DrawPhases::Add(this);
	}
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::ScreenEffects) | PhaseBit(DrawPhase::MiniMap); }
	int Order() const override { return 7410; }   // DESIGN: WORLDDRAW, under the bloom pass as the widgets' layers
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }

	void Draw(const DrawContext& ctx) override {
		ReadSettings();
		if (!on || failed) return;
		const CameraFacts& cam = ctx.facts.Camera();
		const bool overview = ctx.phase == DrawPhase::MiniMap;
		if (overview && !SetOverview(ctx)) return;
		const float zoom = overview ? OverviewZoom() : Zoom(ctx, cam);
		if (!SF::PrjDotOn(base, zoom)) return;                 // R1: one hard gate, no fade
		const ViewerView who = ctx.view.Viewer();
		DrawShots::Visible(who.fullView ? -1 : who.allyTeam, ctx.facts.StepFraction(), shots, overview);
		Fill(ctx, overview);
		if (dots.empty() || !Init()) return;
		using namespace GL::State;
		auto state = GL::SubState(Blending(GL_TRUE), BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), DepthTest(GL_FALSE),
			DepthMask(GL_FALSE), Culling(GL_FALSE));
		FxDraw::UploadFx(*gl, dots.data(), 0, static_cast<int32_t>(dots.size()));
		gl->shader->Enable();
		gl->shader->SetUniform("atlas", 0);
		if (overview) gl->shader->SetUniform("viewSize", map.w, map.h);
		else gl->shader->SetUniform("viewSize", static_cast<float>(cam.viewW), static_cast<float>(cam.viewH));
		gl->shader->SetUniform("cells", CELLS);
		FxDraw::DrawFx(*gl, static_cast<int32_t>(dots.size()));
		gl->shader->Disable();
	}
	void Kill() override {
		FxDraw::KillFxGl(gl);
		failed = loaded = false;
		weapons.clear();
	}

private:
	struct Weapon {
		float side = 0.0f;
		const SF::PrjDotIcon* icon = nullptr;
	};

	void ReadSettings() {
		const spring_time now = spring_gettime();
		if (loaded && (now - polled).toSecsf() < POLL_S) return;
		polled = now;
		if (!loaded) base = ReadDotConfig();
		loaded = true;
		on = Looks::SettingNumber("KardashevPrjDots", 1.0f) != 0.0f;
		base.force_yellow = Setting("KardashevPrjDotYellow", base.force_yellow);
		base.icons_on = Setting("KardashevPrjDotIcons", true);
		base.glow_on = Setting("KardashevPrjDotGlow", base.glow_on);
		scale = Looks::SettingNumber("KardashevPrjDotScale", base.icon_scale);
		weapons.clear();
	}
	static bool Setting(const char* key, bool fallback) { return Looks::SettingNumber(key, fallback ? 1.0f : 0.0f) != 0.0f; }

	float Zoom(const DrawContext& ctx, const CameraFacts& cam) const {
		const float own = ctx.facts.ZoomDist(), none[3] = {};
		if (own >= 0.0f) return SF::PrjDotGateZoom(base, own, none, none);
		const RayHit hit = ctx.view.Trace(static_cast<int>(cam.viewW * HALF), static_cast<int>(cam.viewH * HALF));
		if (!hit.hasGround) return std::numeric_limits<float>::max();   // looking past the map: as far out
		const float eye[] = {cam.pos.x, cam.pos.y, cam.pos.z}, at[] = {hit.ground.x, hit.ground.y, hit.ground.z};
		return SF::PrjDotZoom(base, eye, at);
	}

	const Weapon& Of(int def) {
		const auto found = weapons.find(def);
		if (found != weapons.end()) return found->second;
		const std::string name = DrawShots::WeaponName(def);
		Weapon w;
		w.side = SF::PrjDotPixels(base, scale, name);
		if (const std::string own = DrawShots::WeaponParam(def, "prjdot_size"); !own.empty()) {
			float field = 0.0f;
			if (Data::ReadNumber(own, field) == Data::NumberError::Ok) w.side = field * scale;
		}
		w.icon = SF::PrjDotIconOf(base, name);
		return weapons.emplace(def, w).first->second;
	}

	// the minimap's rectangle and region, as the unit icons take them (MinimapUnits)
	float OverviewZoom() const {   // after SetOverview
		const auto& play = Core::TerrainTypes::PathBounds();
		const float w = play.bounded ? play.x1 - play.x0 : float3::maxxpos + 1.0f, d = play.bounded ? play.z1 - play.z0 : float3::maxzpos + 1.0f;
		return SF::PrjDotOverviewZoom(base, w, d, map.w / map.h, SupComMiniMapZoom::Zoom());
	}
	bool SetOverview(const DrawContext& ctx) {
		if (ctx.miniMapW <= 0 || ctx.miniMapH <= 0) return false;
		map.w = static_cast<float>(ctx.miniMapW);
		map.h = static_cast<float>(ctx.miniMapH);
		float cx = HALF, cy = HALF;
		SupComMiniMapZoom::Unzoom(cx, cy);
		map.SetMap(float3::maxxpos + 1.0f, float3::maxzpos + 1.0f, minimap->GetRotationOption(), SupComMiniMapZoom::Zoom(), cx, cy);
		return true;
	}
	bool Place(const float3& pos, bool overview, float& x, float& y) const {
		if (overview) {
			map.Point({pos.x, pos.y, pos.z, 0.0f}, x, y);
			return x >= 0.0f && y >= 0.0f && x <= map.w && y <= map.h;
		}
		const float3 at = camera->CalcViewPortCoordinates(pos);
		x = at.x;
		y = at.y;
		return at.z < 1.0f;
	}

	void Fill(const DrawContext& ctx, bool overview) {
		dots.clear();
		const float glow = SF::PrjDotGlow(base, Looks::AnimationSeconds(ctx.facts.Step(), ctx.facts.StepFraction()));
		const float iconSide = SF::PrjIconPixels(base, scale);
		for (const DrawShots::Shot& shot: shots) {
			if (dots.size() >= CAPACITY) break;
			float x = 0.0f, y = 0.0f;
			if (!Place(shot.pos, overview, x, y)) continue;
			const Weapon& w = Of(shot.weaponDefId);
			Dot dot = {x, y, w.side, 0.0f, {1.0f, 1.0f, 1.0f, 0.0f}};
			if (w.icon != nullptr) {
				dot.side = iconSide;
				dot.mode = static_cast<float>(w.icon->cell);
				dot.rgba[3] = glow;   // DESIGN: the fourth channel
			} else {
				float team[4] = {};   // DESIGN: four channels
				const bool army = !base.force_yellow && ctx.view.TeamColour(shot.team, team);
				SF::PrjDotColour(base, army ? team : nullptr, dot.rgba);
				dot.rgba[3] = 0.0f;   // DESIGN: the fourth channel
			}
			dots.push_back(dot);
		}
	}

	bool Init() {
		if (gl != nullptr) return true;
		gl = FxDraw::MakeFxGl("PrjDots", VS, FS, CAPACITY, sizeof(Dot), FxDraw::FX_QUAD);
		failed = gl == nullptr;
		if (!failed) gl->texture = base.atlas;
		return !failed;
	}

	SF::PrjDotConfig base;
	Core::IconLexicon::MinimapView map;   // of the current minimap redraw
	std::unique_ptr<FxDraw::FxGl> gl;
	std::unordered_map<int, Weapon> weapons;
	std::vector<DrawShots::Shot> shots;
	std::vector<Dot> dots;
	spring_time polled;
	float scale = 1.0f;
	bool on = true, loaded = false, failed = false;
};

} // namespace

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(PrjDots, 7410, PrjDotsRule)

} // namespace KT1

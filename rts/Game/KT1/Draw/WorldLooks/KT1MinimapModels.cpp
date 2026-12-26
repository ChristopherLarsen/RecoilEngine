/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: MinimapModels (version 1), WORLDDRAW family: unit and prop models on the overview map at reduced
// detail, from straight above, under the fog and the icons. As the original's cartographic mesh pass (mesh.fx,
// CartographicUnit and CartographicFeature): a unit in its team colour, see-through where it faces up; a prop in the map's
// height ramp, shaded in four steps; nothing under the water surface.
//
// Replaces:   gfx_minimap_models.lua, LuaUI/lib/mm_models.lua. Stand-down (game side): the widget's DrawInMiniMap returns
//             early while Spring.KT1.Enabled("MinimapModels") is true.
// Switch:     mod option kt1_minimapmodels, family kt1_fam_worlddraw. Unsynced: draw only.
// Draws:      MiniMap, hosted: kt1_icons_bridge calls Draw(hidden) at its layer, first; else in the phase. One redraw is
//             spread over SPREAD drawn frames into a back texture, shown when whole; a redraw that changes nothing rests.
// Lua:        Spring.KT1.MinimapModels.SetHosted(on), Draw(hidden), Count()
// Doc:        game-build docs/engine/rules/worldlooks.md

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "LookConfig.h"

#include "Game/KT1/Core/DrawHost/MinimapModel.h"
#include "Game/KT1/Draw/Common/DrawFeed.h"
#include "Game/KT1/Draw/Common/DrawTarget.h"
#include "Game/KT1/Draw/FarView/FarViewConfig.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Draw/ViewSettings/ZoomGatesApi.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawShape.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/Rules/Common/MapOverlay.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaOpenGL.h"
#include "Lua/LuaUtils.h"
#include "Map/ReadMap.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Shaders/Shader.h"
#include "System/Log/ILog.h"
#include "System/MathConstants.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "MinimapModels";
constexpr float MIN_PX = 2.0f;            // DESIGN: a smaller model is not drawn (its icon carries it)
constexpr size_t MOST = 800;              // DESIGN: models a redraw, largest first
constexpr int SPREAD = 4;                 // DESIGN: drawn frames one redraw is spread over
constexpr float DEPTH = 0.001f;           // DESIGN: model height squeezed into the flat map
constexpr int IDLE_RECHECK = 30;          // KT1 lint: allow frame-literal DESIGN: drawn frames between checks while at rest, not sim steps
constexpr int FEATURE_FRAMES = 600;       // DESIGN: drawn frames between two lists of the big props
constexpr int NEAR_LEVELS = 4;            // DESIGN: zoom levels 0 to 3 redraw at the near pace
constexpr unsigned NEAR_GAP = 8, FAR_GAP = 16;   // DESIGN: drawn frames between two redraws
constexpr float PROP[] = {0.55f, 0.55f, 0.5f};   // DESIGN: props, a neutral grey
constexpr float QUARTER_TURN = 90.0f;     // DESIGN: world y up to the viewer, world z down
constexpr float TWO = 2.0f;               // DESIGN: a diameter; clip space; half pixels in the signature

struct Item {
	int id = -1, defId = 0;
	float radius = 0.0f;
	bool unit = false;
};

class MinimapModelsRule;
MinimapModelsRule* current = nullptr;
bool hosted = false;

// the texture onto the map, by a program of our own as the fog's: the fixed stage drew it nowhere (UI22, L22931 and L22990:
// 19 models drawn, no pixel of the map changed, while Lua drew the same model into a texture of its own)
constexpr const char* COPY = "MinimapModelsCopy";
constexpr const char* COPY_FS = R"(
uniform sampler2D modelTex;
void main() { gl_FragColor = texture2D(modelTex, gl_TexCoord[0].st); }
)";
// the models into their texture as the original's cartographic mesh pass (community mesh.fx CartographicVS, CartographicPS,
// techniques CartographicUnit and CartographicFeature). The modelview holds only a piece's own pose; the model's spot on the
// texture comes in `place`
constexpr const char* PAINT = "MinimapModelsPaint";
constexpr const char* PAINT_VS = R"(#version 120
uniform mat4 place;      // the model's spot, size and heading on the texture
uniform vec2 turn;       // cosine and sine of its heading: model axes to the world's
uniform float baseY;     // the model's height in the world, elmos
varying vec3 normal;     // world axes
varying float elevation; // elmos
void main() {
	vec4 p = gl_ModelViewMatrix * gl_Vertex;
	vec3 n = mat3(gl_ModelViewMatrix) * gl_Normal;
	normal = vec3(n.x * turn.x + n.z * turn.y, n.y, n.z * turn.x - n.x * turn.y);
	elevation = p.y + baseY;
	gl_FrontColor = gl_Color;
	gl_Position = gl_ProjectionMatrix * place * p;
}
)";
constexpr const char* PAINT_FS = R"(#version 120
uniform int prop;        // 1: a prop, in the height ramp; 0: a unit, in its team colour
uniform vec3 rampLow, rampHigh;
uniform vec3 band;       // the water surface, the ramp's low and high heights, elmos
varying vec3 normal;
varying float elevation;
void main() {
	if (elevation < band.x) discard;   // under the water surface
	vec3 n = normalize(normal);
	if (n.y < 0.0) discard;            // turned down: from above, the faces the original culls
	if (prop == 1) {
		vec3 c = mix(rampLow, rampHigh, clamp((elevation - band.y) / max(band.z - band.y, 1.0), 0.0, 1.0));
		float tone = dot(n, normalize(vec3(-1.0, 3.0, -1.0)));
		float lit = 0.25 + (tone > 0.21 ? 0.25 : 0.0) + (tone > 0.66 ? 0.5 : 0.0);
		gl_FragColor = vec4(c * lit + vec3(tone > 0.95 ? 0.1 : 0.0), 1.0);
	} else {
		gl_FragColor = vec4(gl_Color.rgb, clamp(1.0 - n.y, 0.5, 1.0));
	}
}
)";
constexpr int CHANNELS = 4;        // DESIGN: RGBA
constexpr int ALPHA = 3;           // DESIGN: RGBA's last
constexpr int LATER_LOOK = 30;     // KT1 lint: allow frame-literal DESIGN: drawn copies, not sim steps: a redraw or two have been shown by then

constexpr int MOST_UNITS = 8;      // DESIGN: texture units cleared before a plain draw (fixed function has 4 to 8)
constexpr int CLIP_PLANES = 6;     // DESIGN: GL's own guaranteed count of user clip planes

// Fixed-function drawing with nothing inherited. The minimap's layers drawn before this one (terrain lines, marks, pings)
// may leave a program, a vertex array object, a blend, lights, a texture or a texture matrix set; any one of them makes the
// models draw nothing into their texture, or the texture show nothing on the map (UI22, L22776: 19 drawn, no pixel).
class PlainGl {
public:
	explicit PlainGl(bool target) {
		glGetIntegerv(GL_CURRENT_PROGRAM, &program);
		glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vaoWas);
		glUseProgram(0);
		if (target) {
			if (vao == 0) glGenVertexArrays(1, &vao);
			glBindVertexArray(vao);            // ours, no array enabled: a foreign generic array can stand in for the colour
		}
		glPushAttrib(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT | GL_CURRENT_BIT | GL_LIGHTING_BIT | GL_TEXTURE_BIT | GL_POLYGON_BIT | GL_FOG_BIT);
		for (const GLenum off: {GL_LIGHTING, GL_FOG, GL_COLOR_MATERIAL, GL_DEPTH_TEST, GL_CULL_FACE}) glDisable(off);
		if (target) for (int p = 0; p < CLIP_PLANES; ++p) glDisable(GL_CLIP_PLANE0 + p);   // the minimap's, in its own eye space
		GLint units = 0;
		glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
		for (int u = std::min(units, MOST_UNITS) - 1; u >= 0; --u) {   // ends on unit 0
			glActiveTexture(GL_TEXTURE0 + u);
			glDisable(GL_TEXTURE_2D);
			for (const GLenum gen: {GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_TEXTURE_GEN_R, GL_TEXTURE_GEN_Q}) glDisable(gen);
		}
		glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
		glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		glBlendEquation(GL_FUNC_ADD);
		if (target) {
			glDisable(GL_BLEND);                  // a model's pixels replace the cleared ones
		} else {
			glEnable(GL_BLEND);
			glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			glMatrixMode(GL_TEXTURE);
			glPushMatrix();
			glLoadIdentity();
			glMatrixMode(GL_MODELVIEW);
		}
		blit = !target;
	}
	~PlainGl() {
		if (blit) {
			glMatrixMode(GL_TEXTURE);
			glPopMatrix();
			glMatrixMode(GL_MODELVIEW);
		}
		glPopAttrib();
		glBindVertexArray(static_cast<GLuint>(vaoWas));
		glUseProgram(static_cast<GLuint>(program));
	}
	PlainGl(const PlainGl&) = delete;
	PlainGl& operator=(const PlainGl&) = delete;
	static void Release() {
		if (vao != 0) glDeleteVertexArrays(1, &vao);
		vao = 0;
	}

private:
	static inline GLuint vao = 0;
	GLint program = 0, vaoWas = 0;
	bool blit = false;
};

class MinimapModelsRule: public Rule, public DrawSystem {
public:
	MinimapModelsRule(): Rule({NAME, 1, false, "gfx_minimap_models", false, true}) {}
	~MinimapModelsRule() override {
		current = nullptr;
		hosted = false;
	}

	void Start() override {
		current = this;
		if (Looks::FrontEnd()) return;
		DrawPhases::Add(this);
		using DrawFeed::Kind;
		DrawFeed::Mask kinds = 0;
		for (const Kind k: {Kind::UnitCreated, Kind::UnitDestroyed, Kind::UnitGiven, Kind::UnitTaken, Kind::UnitEnteredLos,
			Kind::UnitLeftLos, Kind::FeatureCreated, Kind::FeatureDestroyed, Kind::PlayerChanged}) kinds |= DrawFeed::Bit(k);
		DrawFeed::Listen(kinds, [](const DrawFeed::Event&) {
			if (current != nullptr) current->resting = false, current->woken = true;
		});
	}
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::MiniMap); }
	int Order() const override { return -1; }     // DESIGN: under the fog and the unit layer
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }
	void Resumed() override { front.Kill(); }

	void Draw(const DrawContext& ctx) override {
		view = &ctx.view;
		width = ctx.miniMapW;
		height = ctx.miniMapH;
		level = ZoomGates::Level(ctx.facts);
		if (!hosted) Paint(false);
	}
	void Kill() override {
		front.Kill();
		back.Kill();
		PlainGl::Release();
		DrawGl::Release(COPY, copy);
		copyTried = false;
		DrawGl::Release(PAINT, paint);
		paintTried = false;
		if (query != 0) glDeleteQueries(1, &query);
		query = 0;
		props.clear();
		view = nullptr;
	}
	void PushLua(lua_State* L) override;

	void Paint(bool hiddenByPlayer) {
		const auto& options = Icons::Options();
		const char* why = !Active() ? "switched off" : view == nullptr ? "no drawn view" : width <= 0 || height <= 0 ? "no minimap size"
			: hiddenByPlayer ? "hidden by the option" : options.hidden ? "the interface is hidden" : options.minimapHidden ? "the minimap is closed" : nullptr;
		Say(why);
		if (why != nullptr) return;
		if (front.Width() != width || front.Height() != height || !front.Valid()) {
			if (!front.Make(width, height, GL_RGBA8, false) || !back.Make(width, height, GL_RGBA8, false)) {
				Say("no texture");
				return;
			}
			Pick();
			PaintInto(front, true, list.size());   // the first redraw is drawn whole
			Finish();
			lastSignature = 0;
			resting = false;
		}
		if (resting && ++restAge >= IDLE_RECHECK) resting = false;
		Advance();
		Copy();
	}
	int Shown() const { return shown; }
	// once for each change of what stops the drawing (nullptr: it draws), so a run's log tells why the map shows no model
	void Say(const char* why) {
		if (why == said || (why != nullptr && said != nullptr && std::strcmp(why, said) == 0)) return;
		said = why;
		LOG("[KT1] MinimapModels: %s (map %d x %d px)", why != nullptr ? why : "drawing", width, height);
		if (why == nullptr) copies = 0;
	}

	bool resting = false, woken = false;

private:
	float MapX() const { return float3::maxxpos + 1.0f; }
	float MapZ() const { return float3::maxzpos + 1.0f; }
	bool Big(float radius) const { return TWO * radius / MapX() * width >= MIN_PX; }

	void Copy() {
		if (!copyTried) {
			copyTried = true;
			copy = DrawGl::Program(COPY, "", COPY_FS);
		}
		const PlainGl plain(false);
		++copies;
		const bool look = copies == 1 || copies == LATER_LOOK;   // twice a drawing spell, the log says what reached the map
		if (look) {
			if (query == 0) glGenQueries(1, &query);
			glBeginQuery(GL_SAMPLES_PASSED, query);
		}
		if (copy != nullptr) {
			copy->Enable();
			copy->SetUniform("modelTex", 0);
		} else {
			glEnable(GL_TEXTURE_2D);
		}
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
		DrawGl::Texture(0, front.Texture());
		// as the Lua drew it: gl.TexRect's default flips the texture, so the models stand mirrored north to south (port first)
		DrawGl::TexRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f, 1.0f, 0.0f);
		DrawGl::Texture(0, 0);
		if (copy != nullptr) copy->Disable();
		if (!look) return;
		glEndQuery(GL_SAMPLES_PASSED);
		GLuint samples = 0;
		glGetQueryObjectuiv(query, GL_QUERY_RESULT, &samples);
		GLint fbo = 0;
		glGetIntegerv(GL_FRAMEBUFFER_BINDING_EXT, &fbo);
		const auto on = [](GLenum cap) { return glIsEnabled(cap) == GL_TRUE ? "on" : "off"; };
		LOG("[KT1] MinimapModels: copy %d: %d of %d texels lit, %u samples passed (%s program, framebuffer %d, scissor %s, stencil %s, alpha test %s)",
			copies, LitTexels(front), width * height, samples, copy != nullptr ? "own" : "no", fbo, on(GL_SCISSOR_TEST), on(GL_STENCIL_TEST), on(GL_ALPHA_TEST));
	}
	// texels of a target with any alpha: what the models left in it
	static int LitTexels(const DrawTarget& target) {
		std::vector<uint8_t> texels(static_cast<size_t>(target.Width()) * static_cast<size_t>(target.Height()) * CHANNELS);
		GLint texWas = 0, packWas = 0;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &texWas);
		glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packWas);
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
		glBindTexture(GL_TEXTURE_2D, target.Texture());
		glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
		glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texWas));
		glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packWas));
		int lit = 0;
		for (size_t i = ALPHA; i < texels.size(); i += CHANNELS) lit += texels[i] > 0 ? 1 : 0;
		return lit;
	}

	// the redraw in progress goes on by one slice; a whole one is shown
	void Advance() {
		if (resting) return;
		const unsigned frame = globalRendering->drawFrame;
		const bool fresh = !running;
		if (fresh) {
			if (frame - startFrame < (level < NEAR_LEVELS ? NEAR_GAP : FAR_GAP)) return;
			startFrame = frame;
			Pick();
		}
		const size_t slice = (list.size() + SPREAD - 1) / SPREAD;
		PaintInto(back, fresh, slice);
		if (at < list.size()) return;
		std::swap(front, back);
		const bool same = signature == lastSignature && !woken;
		Finish();
		if (same) {
			resting = true;
			restAge = 0;
		}
	}
	void Finish() {
		running = false;
		lastSignature = signature;
		shown = drawn;
	}

	void Pick() {
		running = true;
		woken = false;
		at = 0;
		drawn = 0;
		list.clear();
		const ViewerView who = view->Viewer();
		int seen = 0, small = 0, off = 0;
		for (const int id: view->UnitIds()) {
			UnitView u;
			if (!view->Unit(id, u)) continue;
			++seen;
			if (!Big(u.radius)) { ++small; continue; }
			const bool inSight = who.fullView || u.allyTeam == who.allyTeam || u.inLos;
			if (!Core::DrawHost::OnMinimap({u.hidden, u.noMinimap, inSight})) { ++off; continue; }
			UnitStatus s;
			if (view->Status(id, s) && s.defId > 0) list.push_back({id, s.defId, u.radius, true});
		}
		const Picked now = list.empty() ? Picked::None : Picked::Some;
		if (seen > 0 && now != picked) {
			picked = now;
			LOG("[KT1] MinimapModels: %zu units picked of %d (%d under %.0f px, %d off the map)", list.size(), seen, small, MIN_PX, off);
		}
		ListProps();
		list.insert(list.end(), props.begin(), props.end());
		signature = static_cast<uint32_t>(list.size());
		std::sort(list.begin(), list.end(), [](const Item& a, const Item& b) {
			if (a.radius != b.radius) return a.radius > b.radius;
			return (a.unit ? a.id : -a.id) < (b.unit ? b.id : -b.id);
		});
		if (list.size() > MOST) list.resize(MOST);
	}
	void ListProps() {
		const unsigned frame = globalRendering->drawFrame;
		if (propWidth == width && frame - propFrame < FEATURE_FRAMES) return;
		propWidth = width;
		propFrame = frame;
		props.clear();
		view->FeatureIds(featureIds);
		for (const int id: featureIds) {
			FeatureView f;
			if (view->Feature(id, f) && Big(f.radius) && Core::DrawHost::OnMinimap({f.hidden, false, true})) props.push_back({id, f.defId, f.radius, false});
		}
	}

	struct Place {
		float x = 0.0f, z = 0.0f, degrees = 0.0f;
		int team = 0;
		float y = 0.0f;
	};
	bool PlaceOf(const Item& item, Place& p) const {
		if (item.unit) {
			UnitStatus s;
			if (!view->Status(item.id, s)) return false;
			p = {s.drawPos.x, s.drawPos.z, view->Heading(item.id), s.team, s.drawPos.y};
			return true;
		}
		FeatureView f;
		if (!view->Feature(item.id, f)) return false;
		p = {f.pos.x, f.pos.z, f.heading, std::max(f.team, 0), f.pos.y};
		return true;
	}

	void PaintInto(DrawTarget& target, bool clear, size_t count) {
		const float sx = static_cast<float>(width), sy = static_cast<float>(height);
		target.Begin();
		{
			const PlainGl plain(true);
			if (clear) {
				glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
				glClear(GL_COLOR_BUFFER_BIT);
			}
			glTranslatef(-1.0f, -1.0f, 0.0f);
			glScalef(TWO / sx, TWO / sy, 1.0f);
			const bool own = StartPaint();
			const size_t last = std::min(list.size(), at + count);
			for (; at < last; ++at) {
				const Item& item = list[at];
				Place p;
				if (PlaceOf(item, p)) PaintOne(item, p, sx, sy, own);
			}
			if (own) paint->Disable();
		}
		target.End();
	}
	// the paint program on, with the map's ramp and heights; false: the plain fixed stage paints
	bool StartPaint() {
		if (!paintTried) {
			paintTried = true;
			paint = DrawGl::Program(PAINT, PAINT_VS, PAINT_FS);
			LOG("[KT1] MinimapModels: paint %s", paint != nullptr ? "by the cartographic program" : "in flat colours (no program)");
		}
		if (paint == nullptr) return false;
		// the original's land band: from the water surface (the lowest ground on a dry map) to the highest ground
		const FarViewConfig fallback;
		const MapOverlay::Row& map = MapOverlay::Current();
		const float* low = map.ramp_dark[0] >= 0.0f ? map.ramp_dark : fallback.rampDark;
		const float* high = map.ramp_light[0] >= 0.0f ? map.ramp_light : fallback.rampLight;
		const float surface = readMap->HasVisibleWater() ? fallback.waterLevel : readMap->GetCurrMinHeight();
		paint->Enable();
		paint->SetUniform("rampLow", low[0], low[1], low[2]);
		paint->SetUniform("rampHigh", high[0], high[1], high[2]);
		paint->SetUniform("band", surface, surface, std::max(readMap->GetCurrMaxHeight(), surface));
		return true;
	}
	void PaintOne(const Item& item, const Place& p, float sx, float sy, bool own) {
		const float px = p.x / MapX() * sx, py = (1.0f - p.z / MapZ()) * sy;
		Mix(static_cast<int>(px * TWO));
		Mix(static_cast<int>(py * TWO));
		Mix(static_cast<int>(p.degrees));
		Mix(p.team);
		Mix(item.defId);
		float rgba[4] = {PROP[0], PROP[1], PROP[2], 1.0f};   // DESIGN: the channels
		if (item.unit) view->TeamColour(p.team, rgba);
		glPushMatrix();
		glTranslatef(px, py, 0.0f);
		glScalef(sx / MapX(), sy / MapZ(), DEPTH);
		glRotatef(QUARTER_TURN, 1.0f, 0.0f, 0.0f);
		glRotatef(p.degrees, 0.0f, 1.0f, 0.0f);
		glColor4f(rgba[0], rgba[1], rgba[2], 1.0f);          // DESIGN: the channels
		if (own) {   // the spot goes to the program; the modelview keeps only the pieces' poses
			float place[16];   // DESIGN: a 4 x 4 matrix
			glGetFloatv(GL_MODELVIEW_MATRIX, place);
			paint->SetUniformMatrix4x4("place", false, place);
			paint->SetUniform("turn", std::cos(p.degrees * math::DEG_TO_RAD), std::sin(p.degrees * math::DEG_TO_RAD));
			paint->SetUniform("baseY", p.y);
			paint->SetUniform("prop", item.unit ? 0 : 1);
			glLoadIdentity();
		}
		if (item.unit) DrawShape::UnitDef(item.defId, p.team, true, true);
		else DrawShape::FeatureDef(item.defId, p.team, true, true);
		glPopMatrix();
		++drawn;
	}
	void Mix(int value) {
		constexpr uint32_t STEP = 16777619u;   // DESIGN: the FNV prime
		signature = (signature ^ static_cast<uint32_t>(value)) * STEP;
	}

	const DrawView* view = nullptr;
	DrawTarget front, back;
	std::vector<Item> list, props;
	std::vector<int> featureIds;
	size_t at = 0;
	int width = 0, height = 0, propWidth = 0, level = 0, restAge = 0, drawn = 0, shown = 0;
	unsigned startFrame = 0, propFrame = 0;
	uint32_t signature = 0, lastSignature = 0;
	bool running = false;
	enum class Picked { Unknown, None, Some };
	const char* said = "";
	Shader::IProgramObject* copy = nullptr;
	bool copyTried = false;
	Shader::IProgramObject* paint = nullptr;
	bool paintTried = false;
	GLuint query = 0;
	int copies = 0;
	Picked picked = Picked::Unknown;
};

int LSetHosted(lua_State* L) {
	hosted = lua_toboolean(L, 1);
	return 0;
}
int LDraw(lua_State* L) {
	if (current == nullptr || !hosted || !LuaOpenGL::IsDrawingEnabled(L)) return 0;
	SCOPED_TIMER("KT1::MinimapModels");
	current->Paint(lua_toboolean(L, 1));
	return 0;
}
int LCount(lua_State* L) {
	lua_pushinteger(L, current != nullptr ? current->Shown() : 0);
	return 1;
}

void MinimapModelsRule::PushLua(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;
	LuaPushRawNamedCFunc(L, "SetHosted", LSetHosted);
	LuaPushRawNamedCFunc(L, "Draw", LDraw);
	LuaPushRawNamedCFunc(L, "Count", LCount);
}

} // namespace

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(MinimapModels, 7430, MinimapModelsRule)

} // namespace KT1

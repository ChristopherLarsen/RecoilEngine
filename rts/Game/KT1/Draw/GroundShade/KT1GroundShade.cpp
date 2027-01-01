/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: GroundShade (version 1). The layers shaded onto the terrain: wetness, biome detail, battle scorch
// and the glow round the viewer's side's buildings (LUA-FREE D08).
//
// Replaces:   the drawing of LuaUI/Widgets/gfx_ground_shade.lua. With the rule on the widget only hosts the draw at its
//             own layer, hands over the frame rate guard and forwards WG.groundShade; in capture mode (kt1_capture) it
//             runs whole and draws its own picture while the rule is off in the A/B.
// Switch:     mod option kt1_groundshade (empty: the family's, kt1_fam_effects), default off. Unsynced: draw only.
// Config:     data/kt1/groundshade.json (ShadeLayers.h ShadeConfig). Level: mod option ground_shade, else the setting
//             KardashevGroundShade, read once; Spring.KT1.GroundShade.SetLevel changes it.
// Reads:      DrawView, FrameFacts, Core::Fx::Death display events and the Snapshot of Core::Fx::UnitDefFx (both from
//             the fxevents system: without it this system draws nothing and the widget draws). Map/ for the ground's
//             normals and the map's name. No Sim/ include.
// Draws:      WorldPreUnit (unhosted, up to the config's zoom level), or the hosting widget's Draw call
// Lua:        Spring.KT1.GroundShade (GroundShadeBridge.h)
// Timer:      KT1::GroundShade
// Doc:        game-build docs/engine/rules/groundshade.md

#include "Game/KT1/Draw/FxGuard/FxGuard.h"
#include "Game/KT1/Draw/GroundShade/GroundShadeSystem.h"

#include <algorithm>
#include <string>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/FxEvents/FxSamples.h"
#include "Game/KT1/Data/DataEngine.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/GroundShade/GroundShadeBridge.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Map/MapInfo.h"
#include "Map/ReadMap.h"
#include "System/Config/ConfigHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"
#include "System/Misc/SpringTime.h"

namespace KT1 {
namespace GroundShade {
namespace {

constexpr const char* NAME = "GroundShade";
constexpr int DRAW_ORDER = 6200;          // DESIGN: the system's run order is also its place among the draw systems
constexpr int DETAIL_LEVEL = 1;           // DESIGN: from this level the terrain is shaded
constexpr const char* DEBUG_SUFFIX = "_debug";
constexpr const char* FAKE_PARAM = "spc_blip";   // gamedata/fake_units.lua: a jammer's fake contact

std::string ModOption(const std::string& key) {
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find(key);
	return (it != options.end()) ? it->second : std::string();
}

// data/map_list.json's rows, as far as the biome needs them
std::vector<MapRow> ReadMapRows() {
	std::vector<MapRow> rows;
	CFileHandler file("data/map_list.json", SPRING_VFS_ZIP);
	std::string text, error;
	if (!file.FileExists() || !file.LoadStringData(text)) return rows;
	Data::Node root;
	if (!Data::ReadObject("{\"list\":" + text + "}", root, error)) return rows;   // its root is a list
	const auto field = [](const Data::Node& m, const char* key) {
		const Data::Node* v = m.Find(key);
		return v == nullptr ? std::string() : v->text;
	};
	for (const Data::Node& m : root.items[0].items) rows.push_back({field(m, "name"), field(m, "title"), field(m, "biome")});
	return rows;
}

} // namespace

System::System() : Rule({NAME, 1, false, "LuaUI/Widgets/gfx_ground_shade.lua", false, false}) {}

Data::Report System::ReadConfig(std::string_view text, Data::Strictness strictness) {
	return Data::ParseInto(text, strictness, config);
}

void System::Start() {
	Ensure();
	DrawPhases::Add(this);
	// kept also while the A/B has the system off, as the widget's own queue is
	DisplaySink::Listen<Core::Fx::Death>([this](const Core::Fx::Death& d) {
		if (SwitchMode() == Mode::On) deaths.push_back(d);
	});
}

// the level asked for stays; the shader, the mesh and the textures are made anew
void System::ConfigReloaded() {
	renderer.Kill();
	if (ensured) biome = BiomeOf(config, BiomeOfMap(ReadMapRows(), mapInfo->map.name));
	dirty = true;
}

const char* System::Name() const { return NAME; }
unsigned System::Phases() const { return PhaseBit(DrawPhase::Update) | PhaseBit(DrawPhase::WorldPreUnit); }
int System::Order() const { return DRAW_ORDER; }

void System::Ensure() {
	if (ensured) return;
	ensured = true;
	const int setting = configHandler->GetIntSafe(config.setting, config.level);
	state.level = LevelAsked(ModOption(config.mod_option), setting);
	debug = DebugOf(ModOption(config.mod_option + DEBUG_SUFFIX));
	biome = BiomeOf(config, BiomeOfMap(ReadMapRows(), mapInfo->map.name));
	LOG("[GROUND-SHADE] ready: level %d, on the ground's triangles, biome amp %.2f", state.level, biome.amp);
}

// the widget's Setup: a shader that fails turns the shading off, textures that fail leave level 1
void System::Setup() {
	dirty = false;
	if (state.level >= DETAIL_LEVEL && !renderer.HasShader()) {
		if (!renderer.BuildShader(config)) {
			state.level = 0;
			return;
		}
		renderer.Measure();
	}
	if (state.level > DETAIL_LEVEL && !renderer.HasTextures()) {
		if (!renderer.BuildTextures(config)) {
			state.level = DETAIL_LEVEL;
			LOG_L(L_WARNING, "[GROUND-SHADE] textures unavailable: level 1");
		}
		state.glowDirty = true;
	}
}

bool System::CanDraw() const {
	const Rule* events = Registry::Get().Find("FxEvents");
	if (events == nullptr || events->SwitchMode() != Mode::On) return false;
	const Snapshot<Core::Fx::UnitDefFx>* defs = SnapshotBoard::Get().Find<Core::Fx::UnitDefFx>();
	return defs != nullptr && defs->Ready();
}

// the widget's UnitDestroyed, with what it asks at the time: the level, the viewer and the unit's type
void System::Drain() {
	if (view == nullptr || deaths.empty()) return;
	const Snapshot<Core::Fx::UnitDefFx>* defs = view->Snapshots<Core::Fx::UnitDefFx>();
	if (defs != nullptr && EffectiveLevel(state) > DETAIL_LEVEL) {
		const ViewerView viewer = view->Viewer();
		for (const Core::Fx::Death& d : deaths) {
			if (d.quiet != 0) continue;   // reclaimed or captured: nothing burnt here
			const bool seen = Core::Fx::Sees(d.seen, viewer.allyTeam, viewer.fullView);
			if (!ViewerMarks(d.allyTeam, seen, viewer.allyTeam, viewer.fullView)) continue;
			const Core::Fx::UnitDefFx* def = defs->Current(d.defId);
			if (def == nullptr) continue;
			QueueDeath(state, config, d.pos.x, d.pos.z, d.radius, (def->flags & Core::Fx::UnitDefFlag::Building) != 0);
		}
	}
	deaths.clear();
}

// the rings of the buildings of the viewer's ally team's teams, in their team colours
void System::CollectGlows() {
	state.glows.clear();
	const Snapshot<Core::Fx::UnitDefFx>* defs = view->Snapshots<Core::Fx::UnitDefFx>();
	if (defs == nullptr) return;
	const int ally = view->Viewer().allyTeam;
	for (const int id : view->UnitIds()) {
		int defId = 0;   // the type before the full read: most units are no building
		if (!view->SeenDefId(id, defId)) continue;
		const Core::Fx::UnitDefFx* def = defs->Current(defId);
		if (def == nullptr || (def->flags & Core::Fx::UnitDefFlag::Building) == 0) continue;
		UnitStatus unit;
		if (!view->Status(id, unit) || view->TeamAllyTeam(unit.team) != ally) continue;
		std::string_view fake;
		if (view->UnitDefParam(unit.defId, FAKE_PARAM, fake) && fake == "1") continue;   // the script's unit lists leave them out
		float rgba[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // DESIGN: white for a team without a colour
		view->TeamColour(unit.team, rgba);
		const float rgb[3] = {rgba[0], rgba[1], rgba[2]};   // DESIGN: red, green, blue
		state.glows.push_back(BuildingGlow(config, unit.pos.x, unit.pos.z, def->xsize, def->zsize, rgb));
	}
}

// the widget's PaintScorch and its glow period
bool System::Paint(float now) {
	bool painted = false;
	const bool decay = DecayDue(state, config, now);
	if (decay || !state.blobs.empty()) {
		if (decay) state.lastDecay = now;
		renderer.PaintScorch(config, state.blobs, decay, !hosted, state.vertices);
		state.blobs.clear();
		painted = true;
	}
	if (GlowDue(state, config, now)) {
		state.lastGlow = now;
		CollectGlows();
		renderer.PaintGlow(config, state.glows, !hosted, state.vertices);
		painted = true;
	}
	return painted;
}

ShadeUniforms System::Uniforms(int level) const {
	const float3& at = DrawPhases::Facts().Camera().pos;
	const float eye[3] = {at.x, at.y, at.z};   // DESIGN: x, y, z
	// the overlay (ground_shade_debug) runs the full level; only mode 1 draws the scorch stronger
	return UniformsOf(config, biome, debug.full ? LEVEL_MAX : level, debug.scorch, eye);
}

System::FrameResult System::Frame(float now, bool show) {
	FrameResult result;
	if (view == nullptr || !CanDraw()) return result;
	Ensure();
	Drain();
	if (dirty) Setup();
	const int level = EffectiveLevel(state);
	if (level < DETAIL_LEVEL || !renderer.Ready()) return result;
	if (level == DETAIL_LEVEL && !debug.full && biome.amp <= 0.0f && biome.wet <= 0.0f) return result;   // nothing to shade: no second pass over the ground
	const spring_time start = spring_gettime();
	if (level > DETAIL_LEVEL && renderer.HasTextures()) result.painted = Paint(now);
	if (!show) return result;
	renderer.Draw(Uniforms(level), !hosted);
	state.costMs += (spring_gettime() - start).toMilliSecsf();
	state.costFrames++;
	result.drawn = true;
	return result;
}

void System::Draw(const DrawContext& ctx) {
	view = &ctx.view;
	if (ctx.phase == DrawPhase::Update) {
		if (FxGuard::Running()) SetLimited(FxGuard::Limiting());
		Drain();
		return;
	}
	// hosted: the widget calls at its own layer; unhosted: the widget's zoom gate is the system's
	if (hosted || (ctx.facts.ZoomLevel() != FrameFacts::ZOOM_UNKNOWN && ctx.facts.ZoomLevel() > config.max_zoom_level)) return;
	Frame(spring_gettime().toSecsf(), true);
}

void System::Kill() {
	renderer.Kill();
	state = ShadeState();
	deaths.clear();
	view = nullptr;
	ensured = hosted = false;
	dirty = true;
}

void System::SetLevel(int level) {
	Ensure();
	state.level = std::clamp(level, 0, LEVEL_MAX);
	dirty = true;
}

int System::Level() {
	Ensure();
	return state.level;
}

int System::Effective() {
	Ensure();
	return EffectiveLevel(state);
}

void System::SetLimited(bool limited) { state.limited = limited; }

int System::BlobCount() {
	Drain();
	return static_cast<int>(state.blobs.size());
}

void System::Add(float x, float z, float radius, float strength) {
	Drain();
	AddBlob(state, config, {x, z, radius, strength});
}

float System::CostMs() const {
	return (state.costFrames > 0) ? state.costMs / static_cast<float>(state.costFrames) : 0.0f;
}

void System::ResetCost() {
	state.costMs = 0.0f;
	state.costFrames = 0;
}

System* System::Running() {
	System* s = static_cast<System*>(Registry::Get().Find(NAME));
	return (s != nullptr && s->SwitchMode() == Mode::On) ? s : nullptr;
}

void System::PushLua(lua_State* L) { PushGroundShadeBridge(L); }

} // namespace GroundShade

KT1_REGISTER_SYSTEM(GroundShade, 6200, GroundShade::System)   // DESIGN: run order, docs/engine/families/EFFECTS.spec.json

} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system OrderLines, D13: both looks from game-build hud_orderribbons.lua drawn by the engine.
//
// Replaces:   hud_orderribbons' Draw for both looks: its queue reads, grouping, slots and GL4 draw. The widget stays loaded:
//             its Draw (called from hud_orderlines DrawWorld, the place the Lua drew) calls DrawRibbons while the system is on,
//             and the engine draws the move preview after them (RibbonPreviewDraw.cpp); its UnitCommand, UnitCmdDone, UnitIdle and UnitDestroyed hand the event over (RibbonEvent), and
//             its UnitCreated of a ferry beacon (RibbonEvent with beacon true). Part 2: the ferry routes (ScanFerries, EmitFerry).
//             Part 3: the Path look follows the first estimated leg and rounds mixed-order joints.
// Reads:      DrawView (TeamUnits, Status, UnitCommands, UnitDefInfo, UnitDefParam place_x/place_z, UnitDefModelRadius, the
//             ord_stop_x/z and ferry_ex/ez/transport/end rules params, GroundHeight, Visible, Feature), FrameFacts (selection,
//             step, pointer) and DrawOrderReads (the team's ferry beacons, estimated paths and the visible goal's terrain).
// Draws:      the book's buffer (Core/OrderGeom/RibbonBook.h) with the widget's GLSL (RibbonShader.cpp), state and uniforms:
//             depth test LEQUAL, no depth write, no culling, alpha blending, the shadow map on unit 4 when Shadows is on; one
//             instanced triangle strip of 4 corners per instance over the slots, as the Lua's gl4_units layer draws.
// Work:       the Lua widget's WORK_MS credit limits measured slot rebuilds (including GL upload), queue reads and path polling.
// Differs:    (1) the credit measures native work; Lua reads and submission have different costs. (2) fan cells and their
//             groups are visited in ascending order (the Lua: hash-table order), so the queue order of rebuilt neighbours may
//             differ. (3) the path signature includes the fine-level length used to detect a short path. (4) the hover
//             pick reads the frame's pointer ray (a unit under the pointer; else the ground under it). (5) the dev checks'
//             forced hover (WG.hudOrderRibbons.hoverUnit, hoverWaypoint) is not honoured: run those with the switch off.
//             (6) the HUD icon atlas is not bound: both looks use decals and dots.
//             (7) on a switch from the engine to the Lua and back each side reads every queue again (both start from the same
//             unit list, so their slots match).
//             (8) a dead group's handle is reused by the next new group (the Lua makes a new table): the draw order is the
//             slots' and is unchanged. (9) the minimap's pointer is not read for the hover (the Lua's IsAbove does).
//             (10) the dev checks read the Lua's book, which stands still while the engine draws. (11) the lines and rallies
//             counts handed back (hud_orderlines' Drawn) are counted every draw (the Lua: every 15 draws). (12) ferry routes are
//             visited in ascending beacon ids where the Lua walks its table (only drops and re-keys; the scan keeps the beacons'
//             order), and a beacon dropped and found again while its rebuild waits keeps its place in the queue.
// Falls back: no GL4 shader (compile or link failure): DrawRibbons returns nothing and the widget draws them.
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D13)

#include "Game/KT1/Draw/OrderLines/FactoryRally.h"
#include "Game/KT1/Draw/OrderLines/RibbonDraw.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesPort.h"

#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/OrderGeom/DragPreview.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"
#include "Game/KT1/Core/OrderGeom/RibbonBook.h"
#include "Game/KT1/Draw/Common/FrameFacts.h"
#include "Game/KT1/Draw/OrderLines/RibbonPreviewDraw.h"
#include "Game/KT1/Draw/OrderLines/RibbonShader.h"
#include "Game/KT1/Draw/OrderLines/RibbonSubmission.h"
#include "Game/KT1/Host/Capture/KT1Capture.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawOrderReads.h"
#include "Game/KT1/Host/DrawView.h"
#include "Lua/LuaHandle.h"
#include "lib/lua/include/LuaInclude.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Rendering/ShadowHandler.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Shaders/ShaderHandler.h"
#include "Rendering/UniformConstants.h"
#include "System/creg/creg_cond.h"
#include "Rendering/Models/ModelsMemStorageDefs.h"   // after creg_cond: it declares a creg struct
#include "System/Log/ILog.h"
#include "System/SpringMath.h"

namespace KT1 {
namespace OrderLinesRibbons {

namespace {

namespace OG = Core::OrderGeom;
using OG::LuaNumber;

LuaNumber EngPow(LuaNumber a, LuaNumber b) { return math::pow(a, b); }   // the Lua's `^` (luai_numpow)

constexpr int MAX_UNITS = 1000;       // PLACEHOLDER (hud_orderlines MAX_UNITS_GL4): units the ribbon look draws
constexpr int GUARD = 25;             // DESIGN: the engine's CMD.GUARD
constexpr size_t STRIDE = RIBBON_INSTANCE_STRIDE;
constexpr const char* PROGRAM = "KT1 OrderRibbons";

// UI-153 v10 R18: the queued move line's colour and opacity, parity pack G0-ORDLINE [move_line] (internal builds only)
constexpr float MOVE_RGB[3] = {2.0f / 255.0f, 242.0f / 255.0f, 241.0f / 255.0f};   // PARITY:G0-ORDLINE move_line.colour_rgb [2, 242, 241]
constexpr float MOVE_OPACITY_SELECTED = 0.44f;   // PARITY:G0-ORDLINE move_line.opacity_selected
constexpr float MOVE_OPACITY_NORMAL = 0.1f;      // PARITY:G0-ORDLINE move_line.opacity_normal
// UI-153 v11 R22, pack G0-ORDLINE release 2 order_lines.cg08.width_px_2160: the width at 2160 lines fits 1272 / zoom + 2.4 px, a fixed
// ground width (1272 / zoom px at 2160 lines is 2.65 elmos at any zoom) plus 2.4 px of edge whatever the zoom
constexpr float LINE_GROUND_HALF = 1.325f;   // PARITY:G0-ORDLINE order_lines.cg08 (elmos, half the ground width)
constexpr float LINE_EDGE_HALF_PX = 1.2f;    // PARITY:G0-ORDLINE order_lines.cg08 (px at 2160 lines, half the screen part)
// moveL: ground half width (elmos), edge half width (px at 2160 lines), opacity normal, selected; moveC: the move colour
void MoveUniforms(Shader::IProgramObject* s) {
	s->SetUniform("moveL", LINE_GROUND_HALF, LINE_EDGE_HALF_PX, MOVE_OPACITY_NORMAL, MOVE_OPACITY_SELECTED);
	s->SetUniform("moveC", MOVE_RGB[0], MOVE_RGB[1], MOVE_RGB[2], 0.0f);
}

// Lua tonumber of a def's custom parameter: a whole number in the string (spaces around allowed), else none
bool ParseLuaNumber(std::string_view s, float& out) {
	const std::string text(s);
	char* end = nullptr;
	const float v = std::strtof(text.c_str(), &end);
	if (end == text.c_str()) return false;
	while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r') ++end;
	if (*end != '\0') return false;
	out = v;
	return true;
}

// hud_orderribbons' reads through the draw door
class ViewReader final : public OG::RibbonReader {
public:
	ViewReader(const DrawView& v, const FrameFacts& f, int beaconDef, OG::RibbonReplayTrace* trace = nullptr)
		: view(v), facts(f), markerDef(beaconDef), trace(trace) {}
	// GetTeamUnitsByDefs(GetMyTeamID(), ord_ferry_marker): the team's beacons in the engine's team list order
	void FerryMarkers(std::vector<int>& out) const override {
		out.clear();
		if (markerDef > 0) DrawOrderReads::TeamUnitsOfDef(view.Viewer().team, markerDef, out);
	}
	// a beacon's ferry_ex, ferry_ez, ferry_transport, ferry_end rules params and its place
	bool Ferry(int m, OG::RFerryFacts& out) const override {
		out = OG::RFerryFacts{};
		float ex = 0.0f, ez = 0.0f, t = 0.0f, em = 0.0f;
		const bool hx = view.UnitRulesParam(m, "ferry_ex", ex), hz = view.UnitRulesParam(m, "ferry_ez", ez);
		out.hasEnds = hx && hz; out.ex = ex; out.ez = ez;
		out.hasT = view.UnitRulesParam(m, "ferry_transport", t); out.t = static_cast<int>(t);
		float n = 0.0f;
		if (view.UnitRulesParam(m, "ferry_n", n)) for (int i = 1; i <= static_cast<int>(n); ++i) {
			const std::string at = "ferry_" + std::to_string(i);
			float x = 0.0f, z = 0.0f;
			if (view.UnitRulesParam(m, (at + "_x").c_str(), x) && view.UnitRulesParam(m, (at + "_z").c_str(), z)) out.via.push_back({x, 0, z});
		}
		out.hasEm = view.UnitRulesParam(m, "ferry_end", em); out.em = static_cast<int>(em);
		UnitStatus s;
		out.hasPos = view.Status(m, s);
		out.sx = s.pos.x; out.sz = s.pos.z;
		// MO11: the line begins at the beacon's order; a dragged beacon follows it between two legs
		float bx = 0.0f, bz = 0.0f, single = 0.0f;
		if (view.UnitRulesParam(m, "ferry_bx", bx) && view.UnitRulesParam(m, "ferry_bz", bz)) { out.sx = bx; out.sz = bz; }
		out.single = view.UnitRulesParam(m, "ferry_single", single) && single > 0.0f;
		// bug 26: a dragged point of the route is read at the pointer (0 the beacon, then the points, then the end)
		const auto& drag = OG::TheDragPreview();
		drag.Ferry(m, 0, out.sx, out.sz);
		for (size_t i = 0; i < out.via.size(); ++i) drag.Ferry(m, static_cast<int>(i) + 1, out.via[i].x, out.via[i].z);
		if (out.hasEnds) drag.Ferry(m, static_cast<int>(out.via.size()) + 1, out.ex, out.ez);
		return true;
	}
	void EstimatedPath(int unit, OG::RibbonPath& path) const override {
		UnitStatus s;
		if (!view.Status(unit, s) || !s.readAsAlly) return;
		path.present = DrawOrderReads::EstimatedPath(unit, estimated, path.fineCount);
		path.points.reserve(estimated.size());
		for (const auto& p : estimated) path.points.push_back({p.x, p.y, p.z});
	}
	bool GoalBlocked(int unit, const OG::P3& goal) const override {
		UnitStatus s;
		if (!view.Status(unit, s) || !s.readAsAlly) return false;
		return DrawOrderReads::GoalBlocked(s.defId, {goal.x, goal.y, goal.z});
	}
	LuaNumber Height(LuaNumber x, LuaNumber z) const override { return view.GroundHeight(x, z); }
	bool UnitPos(int unit, LuaNumber& x, LuaNumber& z) const override {
		UnitStatus s;
		if (!view.Status(unit, s)) return false;
		x = s.pos.x; z = s.pos.z;
		return true;
	}
	bool Stop(int unit, LuaNumber& x, LuaNumber& z) const override {
		float a = 0.0f, b = 0.0f;
		if (!view.UnitRulesParam(unit, "ord_stop_x", a) || !view.UnitRulesParam(unit, "ord_stop_z", b)) return false;
		x = a; z = b;
		return true;
	}
	bool Radius(int unit, LuaNumber& r) const override {   // UnitDefs[GetUnitDefID(u)].radius: the model's
		UnitStatus s;
		if (!view.Status(unit, s) || s.defId <= 0) return false;
		r = view.UnitDefModelRadius(s.defId);
		return true;
	}
	void Footprint(int defId, LuaNumber& hx, LuaNumber& hz) const override {
		UnitDefView d;
		const bool has = view.UnitDefInfo(defId, d);
		std::string_view s;
		float px = 0.0f, pz = 0.0f;
		const bool ox = view.UnitDefParam(defId, "place_x", s) && ParseLuaNumber(s, px);
		const bool oz = view.UnitDefParam(defId, "place_z", s) && ParseLuaNumber(s, pz);
		hx = (ox ? px : static_cast<LuaNumber>(has ? d.xsize : 2) * 8) / 2;   // DESIGN: the Lua's (place_x or xsize * 8) / 2, 2 without a def
		hz = (oz ? pz : static_cast<LuaNumber>(has ? d.zsize : 2) * 8) / 2;   // DESIGN: the same in z
	}
	bool Selected(int unit) const override { return facts.IsSelected(unit); }

	// hud_orderribbons Target: a queued order's place
	bool Target(const CommandView& c, LuaNumber& x, LuaNumber& y, LuaNumber& z) const {
		if (c.nParams >= 3) { x = c.params[0]; y = c.params[1]; z = c.params[2]; return true; }   // DESIGN: the Lua's #p >= 3
		if (c.nParams != 1) return false;
		const int id = static_cast<int>(c.params[0]);
		if (view.Visible(id)) {
			UnitStatus s;
			if (!view.Status(id, s)) return false;
			x = s.pos.x; y = s.pos.y; z = s.pos.z;
			return true;
		}
		FeatureView fv;
		if (!view.Feature(id - view.UnitCapacity(), fv)) return false;
		x = fv.pos.x; y = fv.pos.y; z = fv.pos.z;
		return true;
	}

	bool Entry(int unit, int maxCmds, OG::REntry& out) const override {
		UnitStatus s;
		const bool visible = view.Status(unit, s);
		bool rally = false;
		if (visible && view.UnitCommands(unit, maxCmds, cmds) && port != nullptr) {
			rally = Draw::FactoryRallyCommands(view, unit, maxCmds, cmds);
			port->pending.Apply(unit, maxCmds, cmds, rally);
		}
		if (visible) OG::TheDragPreview().Apply(unit, cmds, INTERNAL_ORDER, rally);   // bug 26: a dragged waypoint is read at the pointer
		if (trace != nullptr) {
			trace->Add("read=" + std::to_string(unit) + "," + std::to_string(maxCmds) + "," + std::to_string(visible));
			if (visible) for (const CommandView& c : cmds) {
				std::string command = "cmd=" + std::to_string(c.id) + "," + std::to_string(c.options) + "," + std::to_string(c.nParams);
				for (int i = 0; i < std::min(c.nParams, CommandView::PARAMS); ++i)
					command += "," + OG::RibbonReplayTrace::Number(c.params[i]);
				trace->Add(command);
			}
		}
		if (!visible || cmds.empty()) return false;
		out = OG::REntry{};
		// bug-queue-lines: on patrol a unit walks to the point at the queue's back, as the internal fight leading the queue
		bool patrolNext = false;
		for (const CommandView& c : cmds) {
			if ((c.options & INTERNAL_ORDER) == 0) break;
			if (c.id != CMD_FIGHT || c.nParams < 3) continue;
			const CommandView& b = cmds.back();
			patrolNext = b.id == CMD_PATROL && b.nParams >= 3 && b.params[0] == c.params[0] && b.params[2] == c.params[2];
			break;
		}
		for (const CommandView& c : cmds) {
			// UI-153 v10 R9 (L16437): the orders rule's waypoint step (OrderEvents.h ID_STEP) is the player's move in its rule form: it draws
			// and is labelled as a move; every other internal step stays undrawn
			const int id = OG::VisibleOrder(c.id, c.options);
			OG::Fam fam = OG::FamilyOf(id);
			LuaNumber x = 0, y = 0, z = 0;
			const bool at = Target(c, x, y, z);
			if (fam != OG::Fam::None && at) {                   // path-decals item 8: no line to a factory or silo site, a commander
				UnitDefView d;
				bool has = false;
				if (c.id < 0) has = view.UnitDefInfo(-c.id, d);
				else if (c.id == GUARD && c.nParams >= 1) {
					UnitStatus t;
					has = view.Status(static_cast<int>(c.params[0]), t) && view.UnitDefInfo(t.defId, d);
				}
				const bool cmdr = has && d.name.find("_cmd_") != std::string_view::npos;
				// UnitDefs[].canStockpile is nil in this engine (LuaUnitDefs.cpp lists it inside a comment): the Lua excludes factories only
				if (OG::ExcludedTarget(c.id, has, has && d.isFactory, false, cmdr)) fam = OG::Fam::None;
			}
			if (fam == OG::Fam::None || !at) continue;
			OG::RLeg l;
			l.id = id; l.fam = fam; l.x = x; l.y = y; l.z = z;
			float cx = 0.0f, cz = 0.0f;   // UI-153 R27: a formation slot leg draws at the move's centre, shared by the formation
			if (c.nParams >= 3 && OG::FormationCentres::Shared().Centre(unit, x, z, cx, cz)) { l.x = cx; l.z = cz; l.centred = true; }
			l.hasTarget = c.nParams == 1;
			l.target = c.params[0];
			l.shape = OG::ShapeOf(id);
			l.build = c.id < 0;
			out.legs.push_back(l);
		}
		// UI-153 R27: a cut slot move's route steps (each unit's own) are not drawn ahead of the formation's shared leg
		if (const size_t head = OG::FormationCentres::RouteHead(out.legs, CMD_MOVE); head > 0)
			out.legs.erase(out.legs.begin(), out.legs.begin() + static_cast<std::ptrdiff_t>(head));
		if (out.legs.empty()) return false;
		if (patrolNext) OG::PatrolNext(out.legs);
		OG::RLeg closing;
		if (OG::PatrolClosing(out.legs, closing)) out.legs.push_back(closing);
		UnitDefView d;
		if (view.UnitDefInfo(s.defId, d)) {
			out.factory = d.isFactory;
			if (d.canFly) {                                     // aircraft: their flight height, at most AIR_MAX
				out.hasAir = true;
				out.air = (look.airMax < d.wantedHeight) ? look.airMax : d.wantedHeight;
			}
		}
		out.rally = rally && s.team == view.Viewer().team;      // the teams RallyFrame draws
		out.unit = unit; out.x = s.pos.x; out.z = s.pos.z; out.defId = s.defId;
		out.sel = facts.IsSelected(unit);
		return true;
	}

private:
	const DrawView& view;
	const OrderLinesPort* port = OrderLinesPort::Get();
	const FrameFacts& facts;
	const int markerDef;   // ord_ferry_marker's def id, 0: none
	OG::RibbonReplayTrace* const trace;
	const OG::RibbonLook look;
	mutable std::vector<CommandView> cmds;
	mutable std::vector<float3> estimated;
};

// the engine's per-unit uniform block as an array (LuaUI/Include/gl4_units.lua UnitDataGLSL); empty when not as expected
std::string UnitBlock() {
	const std::string& def = ModelUniformData::GetGLSLDefinition();
	const size_t buffer = def.find("buffer");
	const size_t open = buffer == std::string::npos ? buffer : def.find('{', buffer);
	const size_t close = def.rfind('}');
	if (open == std::string::npos || close == std::string::npos || close < open) return {};
	const std::string members = def.substr(open, close - open + 1);
	if (members.find("drawPos") == std::string::npos) return {};
	return "struct UnitUniforms " + members + ";\nlayout (std140, binding = 1) readonly buffer UnitUniformsBuffer { UnitUniforms uni[]; };\n";
}

void LogReplayTrace(const FrameFacts& facts, const OG::RibbonReplayTrace& trace) {
	constexpr size_t CHUNK = 768; // keep each trace record within the logger's line buffer
	for (size_t i = 0; i < trace.text.size(); i += CHUNK) {
		LOG("[D13TRACE] arm=native frame=%d draw=%u part=%zu/%zu data=%s", facts.Step(), facts.Frame(),
			i / CHUNK + 1, (trace.text.size() + CHUNK - 1) / CHUNK, trace.text.substr(i, CHUNK).c_str());
	}
}

void ReplaceFirst(std::string& s, const std::string& mark, const std::string& with) {
	const size_t at = s.find(mark);
	if (at != std::string::npos) s.replace(at, mark.size(), with);
}

} // namespace

struct Ribbons::Impl {
	const OG::Pow pw{EngPow};
	OG::RibbonBook book{pw};
	std::vector<int> units, teamUnits;
	std::vector<uint8_t> bytes;
	Shader::IProgramObject* shader = nullptr;
	bool shaderShadow = false, failed = false;
	GLuint vao = 0, quad = 0, inst = 0;
	int lastStep = -1;
	uint32_t lastProbeDraw = 0;
	uint32_t lastShotDraw = 0;   // bug-queue-lines: the capture draw last sampled
	uint32_t lastSel = 0;
	bool selSeen = false;
	std::array<int, 4> logged{-1, -1, -1, -1};
	int markerDef = -1;    // ord_ferry_marker's def id (by name, as the widget finds it); -1 not looked up, 0 none
	int epoch = 0;         // buffers made so far (the previews write their ranges again into a new one)
	Previews previews;

	int BeaconDef(const DrawView& view) {
		if (markerDef >= 0) return markerDef;
		markerDef = 0;
		for (int d = 1; d <= view.UnitDefCount(); ++d) {   // UnitDefInfo refuses an id past the last
			UnitDefView v;
			if (view.UnitDefInfo(d, v) && v.name == "ord_ferry_marker") { markerDef = d; break; }
		}
		return markerDef;
	}

	bool InitGL(bool shadows) {
		if (shader != nullptr && shaderShadow == shadows) return true;
		if (failed) return false;
		KillGL();
		failed = true;
		const std::string block = UnitBlock();
		if (block.empty()) { LOG_L(L_WARNING, "[KT1] OrderLines ribbons: no engine unit uniform block with drawPos"); return false; }
		std::string vs = RibbonVS(shadows), fs = RibbonFS(shadows);
		ReplaceFirst(vs, "%UBO%", UniformConstants::GetInstance().GetGLSLDefinition(0));
		ReplaceFirst(vs, "//UNIT_DATA", block);
		shader = shaderHandler->CreateProgramObject("[KT1]", PROGRAM);
		shader->AttachShaderObject(shaderHandler->CreateShaderObject(vs, "", GL_VERTEX_SHADER));
		shader->AttachShaderObject(shaderHandler->CreateShaderObject(fs, "", GL_FRAGMENT_SHADER));
		shader->Link();
		if (!shader->IsValid()) {
			LOG_L(L_WARNING, "[KT1] OrderLines ribbons shader: %s", shader->GetLog().c_str());
			shaderHandler->ReleaseProgramObject("[KT1]", PROGRAM);
			shader = nullptr;
			return false;
		}
		shaderShadow = shadows;
		shader->Enable();
		shader->SetUniform("icons", 0);
		if (shadows) shader->SetUniform("shadowTex", 4);   // DESIGN: the widget's uniformInt (texture unit 4)
		shader->Disable();
		// the Lua layer: a 4-corner quad (0,0) (1,0) (0,1) (1,1) drawn as a strip, and the instance buffer (p0, p1, col, par, ext,
		// then instData as unsigned ints), zeroed
		static const float CORNERS[8] = {0, 0, 1, 0, 0, 1, 1, 1};
		glGenVertexArrays(1, &vao);
		glGenBuffers(1, &quad);
		glGenBuffers(1, &inst);
		glBindVertexArray(vao);
		glBindBuffer(GL_ARRAY_BUFFER, quad);
		glBufferData(GL_ARRAY_BUFFER, sizeof(CORNERS), CORNERS, GL_STATIC_DRAW);
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
		glBindBuffer(GL_ARRAY_BUFFER, inst);
		const std::vector<uint8_t> zero(STRIDE * static_cast<size_t>(book.look.maxInst), 0);
		glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(zero.size()), zero.data(), GL_DYNAMIC_DRAW);
		for (int a = 0; a < 5; ++a) {   // DESIGN: the layer's five vec4 attributes (p0, p1, col, par, ext) at locations 1-5
			glEnableVertexAttribArray(1 + a);
			glVertexAttribPointer(1 + a, 4, GL_FLOAT, GL_FALSE, STRIDE, reinterpret_cast<const void*>(static_cast<uintptr_t>(16 * a)));
			glVertexAttribDivisor(1 + a, 1);
		}
		glEnableVertexAttribArray(6);   // DESIGN: instData, location 6, after the 80 bytes of floats
		glVertexAttribIPointer(6, 4, GL_UNSIGNED_INT, STRIDE, reinterpret_cast<const void*>(static_cast<uintptr_t>(80)));
		glVertexAttribDivisor(6, 1);
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		book.uploads.clear();
		book.ForceRegroup();                                   // a new buffer holds nothing: every slot written again
		epoch += 1;
		failed = false;
		return true;
	}

	void KillGL() {
		if (shader != nullptr) shaderHandler->ReleaseProgramObject("[KT1]", PROGRAM);
		shader = nullptr;
		if (vao != 0) glDeleteVertexArrays(1, &vao);
		if (quad != 0) glDeleteBuffers(1, &quad);
		if (inst != 0) glDeleteBuffers(1, &inst);
		vao = quad = inst = 0;
	}

	// the written ranges into the buffer; instance data of each instance's unit (its uniform slot: InstanceDataFromUnitIDs)
	void Upload(const DrawView& view) {
		if (book.uploads.empty()) return;
		glBindBuffer(GL_ARRAY_BUFFER, inst);
		for (const OG::UploadRange& r : book.uploads) {
			bytes.assign(STRIDE * static_cast<size_t>(r.count), 0);
			for (int i = 0; i < r.count; ++i) {
				uint8_t* o = bytes.data() + STRIDE * static_cast<size_t>(i);
				std::memcpy(o, book.inst[r.first + i].data(), 20 * 4);   // DESIGN: the 20 floats
				if (!r.units) continue;
				UnitStatus s;
				const uint32_t data[4] = {0, view.Status(book.unitOf[r.first + i], s) ? static_cast<uint32_t>(s.uniformSlot) : 0u, 0, 0};
				std::memcpy(o + 80, data, sizeof(data));   // DESIGN: instData after the floats
			}
			glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(STRIDE * static_cast<size_t>(r.first)), static_cast<GLsizeiptr>(bytes.size()),
			                bytes.data());
		}
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		book.uploads.clear();
	}

};

Ribbons::Ribbons() : impl(std::make_unique<Impl>()) {}
Ribbons::~Ribbons() = default;
void Ribbons::Event(int unit, bool gone) { impl->book.Event(unit, gone); }
void Ribbons::BeaconCreated() { impl->book.BeaconCreated(); }
int Ribbons::Ferries() const { return impl->book.ferryCount; }
const std::vector<OG::Instance>& Ribbons::BookInstances() const { return impl->book.inst; }
const std::vector<int>& Ribbons::BookUnits() const { return impl->book.unitOf; }
int Ribbons::HoverKey() const { return impl->book.HoverKey(); }
int Ribbons::HoverLeg() const { return impl->book.HoverLeg(); }
unsigned Ribbons::WaypointRevision() const { return impl->book.waypointRevision; }

// UI-153 R9: labels follow the visible ribbon's actual waypoints, including
// short stops and fan lanes. A closing patrol leg adds no second label.
std::vector<OG::Group> Ribbons::LabelGroups(const DrawView& view, const FrameFacts& facts,
		std::vector<OG::Entry>& entries, int hover) const {
	const auto& groups = impl->book.grouper;
	std::vector<OG::Group> out;
	entries.clear();
	for (const int handle : groups.list) {
		const auto& g = groups.pool[handle];
		if (g.first < 0 || g.n <= 0 || g.waypoints.empty()) continue;
		if (std::none_of(g.members.begin(), g.members.end(), [&](int u) { return u == hover || facts.IsSelected(u); })) continue;
		if (groups.entries.at(g.leader).factory) continue;
		OG::Group line;
		for (const int unit : g.members) {
			UnitStatus status;
			if (!view.Status(unit, status)) continue;
			line.members.push_back(static_cast<int>(entries.size()));
			auto& entry = entries.emplace_back();
			entry.unit = unit;
			entry.x = status.pos.x;
			entry.z = status.pos.z;
			line.x += entry.x;
			line.z += entry.z;
		}
		if (line.members.empty()) continue;
		line.n = static_cast<int>(line.members.size());
		line.x /= line.n;
		line.z /= line.n;
		line.leader = line.members.front();
		for (const auto& p : g.waypoints) line.legs.push_back({p.command, OG::FamilyOf(p.command), p.x, 0, p.z});
		out.push_back(std::move(line));
	}
	return out;
}
void Ribbons::Resume() { impl->book.ForceRegroup(); impl->logged = {-1, -1, -1, -1}; }   // the proof line prints again after a switch
void Ribbons::Kill() { impl->KillGL(); impl->failed = false; impl->book.ForceRegroup(); impl->markerDef = -1; }
Previews& Ribbons::Preview() { return impl->previews; }
bool Ribbons::Ready(bool shadows) { return impl->InitGL(shadows); }
int Ribbons::Epoch() const { return impl->epoch; }

void Ribbons::WriteRange(int first, const std::vector<OG::Instance>& v) {
	Impl& m = *impl;
	if (m.inst == 0 || v.empty()) return;
	m.bytes.assign(STRIDE * v.size(), 0);
	for (size_t i = 0; i < v.size(); ++i) std::memcpy(m.bytes.data() + STRIDE * i, v[i].data(), 20 * 4);   // DESIGN: the 20 floats
	glBindBuffer(GL_ARRAY_BUFFER, m.inst);
	glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(STRIDE * static_cast<size_t>(first)), static_cast<GLsizeiptr>(m.bytes.size()), m.bytes.data());
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// a preview's range, as the widget draws it: its state, the given uniforms and the selected intensity for every state
void Ribbons::DrawRange(int first, int count, const RangeUniforms& u, bool shadows) {
	Impl& m = *impl;
	if (count <= 0 || !m.InitGL(shadows)) return;
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_FALSE);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	if (shadows) {
		glActiveTexture(GL_TEXTURE4);
		glBindTexture(GL_TEXTURE_2D, shadowHandler.GetShadowTextureID());
		shadowHandler.SetupShadowTexSamplerRaw();
		glActiveTexture(GL_TEXTURE0);
	}
	m.shader->Enable();
	m.shader->SetUniform("params", u.params[0], u.params[1], u.params[2], u.params[3]);
	m.shader->SetUniform("zoom", u.zoom[0], u.zoom[1], u.zoom[2], u.zoom[3]);
	m.shader->SetUniform("tune", u.tune[0], u.tune[1], u.tune[2], u.tune[3]);
	m.shader->SetUniform("look", u.look[0], u.look[1], u.look[2], u.look[3]);
	m.shader->SetUniform("lineI", 0.6f, 0.6f, 0.6f, 0.0f);       // DESIGN: Intensities(true): normal and hovered take the selected
	m.shader->SetUniform("glowI", 0.06f, 0.06f, 0.06f, 0.0f);    // DESIGN: the same for the glow
	m.shader->SetUniform("markI", 0.533f, 0.533f, 0.533f, 0.0f); // DESIGN: the same for the markers
	m.shader->SetUniform("atlas", 402.0f, 452.0f, 48.0f, 0.0f);  // DESIGN: GEOM.ICON_ATLAS w, h, cell
	MoveUniforms(m.shader);
	glBindVertexArray(m.vao);
	glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, count, static_cast<GLuint>(first));
	glBindVertexArray(0);
	m.shader->Disable();
	if (shadows) {
		glActiveTexture(GL_TEXTURE4);
		shadowHandler.ResetShadowTexSamplerRaw();
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}
	glDisable(GL_DEPTH_TEST);
}
int Ribbons::Lines() const { return impl->book.lines; }
int Ribbons::Rallies() const { return impl->book.rallies; }
int Ribbons::Instances() const { return impl->book.instances; }
int Ribbons::GroupKeyOf(int unit) const { return impl->book.GroupKeyOf(unit); }

int Ribbons::Draw(const DrawView& view, const FrameFacts& facts, const Inputs& in) {
	Impl& m = *impl;
	if (!m.InitGL(in.shadows)) return -1;
	OG::RibbonBook& book = m.book;
	if (in.fresh) {
		if (in.sameWidget) book.ForceRegroup();  // Lua Regroup keeps NewPaths, hover and work credit.
		else book.Reset();                      // a new Lua widget also starts a new path cache
	}
	book.WatchFirstLeg(in.probePathUnit, facts.Step(), facts.Frame());
	if (!in.replay.frozen) {
		for (int s = m.lastStep < 0 ? facts.Step() : m.lastStep + 1; s <= facts.Step(); ++s) book.Step(s);   // GameFrame's sync beat
		m.lastStep = facts.Step();
		if (m.selSeen && facts.SelectionChanges() != m.lastSel) book.SelectionChanged();
		m.lastSel = facts.SelectionChanges(); m.selSeen = true;
	}
	m.units.clear();
	if (in.replay.active) {
		m.units = in.replay.units;
	} else if (in.shown) {                                    // GEOM.ShownUnits: the army's units, at most MAX_UNITS
		const int me = view.Viewer().team;
		// PARITY audit-command-queue-display allied-lines: the allies' queues too, as in the classic look
		for (const int t: OG::QueueTeams(me, view.TeamCount(), [&](int t) { return view.TeamsAllied(me, t); })) {
			view.TeamUnits(t, m.teamUnits);
			m.units.insert(m.units.end(), m.teamUnits.begin(), m.teamUnits.end());
		}
		const auto& hit = facts.Pointer().hit;
		OG::LimitArmy(m.units, MAX_UNITS, hit.kind == RayHit::Unit ? hit.unitId : -1, [&](int unit) { return facts.IsSelected(unit); });
	}
	book.rallyMarkers = in.rallyMarkers;
	OG::RibbonReplayTrace trace;
	const ViewReader reader(view, facts, m.BeaconDef(view), in.replay.active && !in.replay.frozen ? &trace : nullptr);
	const auto upload = [&] { m.Upload(view); };
	bool any = book.slots.high > 0;
	if (!in.replay.active) {
		any = book.Frame(m.units, in.oldHues, reader, in.pathLook, OG::RibbonBook::WorkClock::now, upload);
	} else if (!in.replay.frozen) {
		size_t cursor = 0;
		bool matched = true;
		any = book.FrameMeasured(m.units, in.oldHues, reader, in.pathLook,
			[&](OG::RibbonBook::Work kind, const auto& perform) {
				using Clock = OG::RibbonBook::WorkClock;
				const int key = perform();
				if (cursor >= in.replay.debits.size()) {
					matched = false;
					return Clock::duration::zero();
				}
				const ReplayDebit& item = in.replay.debits[cursor++];
				if (item.kind != static_cast<int>(kind) || item.key != key) {
					if (matched) {
						LOG("[D13WORK-DIFF] draw=%u item=%zu lua=%d:%d native=%d:%d", facts.Frame(), cursor,
							item.kind, item.key, static_cast<int>(kind), key);
					}
					matched = false;
				}
				return std::chrono::round<Clock::duration>(std::chrono::duration<double, std::milli>(item.milliseconds));
			}, upload, &trace);
		LogReplayTrace(facts, trace);
		LOG("[D13WORK] arm=native frame=%d draw=%u units=%zu consumed=%zu provided=%zu match=%d pending=%zu dirty=%zu",
			facts.Step(), facts.Frame(), m.units.size(), cursor, in.replay.debits.size(),
			matched && cursor == in.replay.debits.size(), book.PendingSlots(), book.DirtyReads());
	}
	const auto hover = [&] {
		const PointerFacts& p = facts.Pointer();
		book.Hover(p.hit.kind == RayHit::Unit ? p.hit.unitId : -1, p.hit.hasGround, p.hit.ground.x, p.hit.ground.z, in.lepp, in.width);
	};
	if (any && in.replay.active && !in.replay.submit && !in.replay.frozen) hover();
	if (in.replay.active && !in.replay.submit && Capture::DueDraw() == facts.Frame()) {
		LOG("[D13SUPPRESS] arm=native frame=%d draw=%u slots=%d", facts.Step(), facts.Frame(), book.slots.high);
	}
	if (any && (!in.replay.active || in.replay.submit)) {
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LEQUAL);
		glDepthMask(GL_FALSE);
		glDisable(GL_CULL_FACE);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		if (in.shadows) {
			glActiveTexture(GL_TEXTURE4);
			glBindTexture(GL_TEXTURE_2D, shadowHandler.GetShadowTextureID());
			shadowHandler.SetupShadowTexSamplerRaw();
			glActiveTexture(GL_TEXTURE0);
		}
		if (!in.replay.frozen) hover();
		const OG::RibbonLook& look = book.look;
		m.shader->Enable();
		m.shader->SetUniform("params", in.time, in.pathLook ? 0.0f : 1.0f, 2.6f, static_cast<float>(book.HoverLeg()));   // look and GLOW_W (DESIGN)
		m.shader->SetUniform("zoom", 1.5f * in.epp, OG::ThinHalf(16, look), in.viewH / 1440.0f, 0.0f);   // DESIGN: the widget's numbers
		m.shader->SetUniform("tune", in.width, in.opacity, in.anim, 0.0f);
		m.shader->SetUniform("look", static_cast<float>(book.HoverKey()), in.lepp, book.markPxLo, book.markPxHi);
		m.shader->SetUniform("lineI", 0.20f, 0.6f, 1.0f, 0.0f);   // DESIGN: GEOM.INTENSITY line (normal, selected, hovered)
		m.shader->SetUniform("glowI", 0.0f, 0.06f, 0.12f, 0.0f);   // DESIGN: GEOM.INTENSITY glow
		m.shader->SetUniform("markI", 0.267f, 0.533f, 1.0f, 0.0f);   // DESIGN: GEOM.INTENSITY marker
		m.shader->SetUniform("atlas", 402.0f, 452.0f, 48.0f, 0.0f);   // DESIGN: GEOM.ICON_ATLAS w, h, cell
		MoveUniforms(m.shader);
		glBindVertexArray(m.vao);
		glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, book.slots.high, 0);
		glBindVertexArray(0);
		m.shader->Disable();
		if (in.shadows) {
			glActiveTexture(GL_TEXTURE4);
			shadowHandler.ResetShadowTexSamplerRaw();
			glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(GL_TEXTURE0);
		}
		glDisable(GL_DEPTH_TEST);
		const uint32_t captureDraw = (in.probeCaptureQueues || in.probeMidInstances) ? Capture::DueDraw() : 0;
		if (captureDraw != 0 && captureDraw == facts.Frame() && captureDraw != m.lastProbeDraw) {
			m.lastProbeDraw = captureDraw;
			LogRibbonSubmission(captureDraw, m.inst, book, in.probeMidInstances);
		}
	}
	const int drawn = any ? book.instances : 0;
	const std::array<int, 4> counts{drawn, book.lines, any ? book.ferryCount : 0, any ? book.pathLegs : 0};
	// bug-queue-lines: a proof sample at each capture shot (once per shot, whether or not the counts changed)
	if (const uint32_t shot = Capture::DueDraw(); shot != 0 && shot == facts.Frame() && shot != m.lastShotDraw) {
		m.lastShotDraw = shot;
		LOG("[KT1ORD] shot frame %d ribbons %d lines %d groups %d", facts.Step(), drawn, any ? book.lines : 0, any ? book.groups : 0);
	}
	if (counts != m.logged) {   // proof subjects: report changes in drawn instances, lines, ferries or estimated legs
		m.logged = counts;
		LOG("[KT1ORD] ribbons %d lines %d ferries %d path legs %d", counts[0], counts[1], counts[2], counts[3]);
	}
	return any ? 1 : 0;
}

// DrawRibbons{ hues, width, opacity, anim, time, epp, lepp, viewH, rally, shadows, shown, fresh, pathLook } -> lines, rallies
// (nothing: the engine cannot draw them, the widget draws). Absent pathLook keeps the Ribbon look for older callers.
int LuaDrawRibbons(lua_State* L, Ribbons& r, const DrawView* view, bool active) {
	if (CLuaHandle::GetHandleSynced(L) || view == nullptr || !active || !lua_istable(L, 1)) return 0;
	Inputs in;
	if (Capture::RibbonScheduleReplay()) {
		lua_getfield(L, 1, "scheduleReplay");
		if (!lua_istable(L, -1)) { lua_pop(L, 1); return 0; }
		const int config = lua_gettop(L);
		in.replay.active = true;
		lua_getfield(L, config, "frozen"); in.replay.frozen = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, config, "submit"); in.replay.submit = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, config, "units");
		if (!lua_istable(L, -1) || lua_objlen(L, -1) > MAX_UNITS) { lua_pop(L, 2); return 0; }
		for (int i = 1, n = static_cast<int>(lua_objlen(L, -1)); i <= n; ++i) {
			lua_rawgeti(L, -1, i);
			in.replay.units.push_back(lua_toint(L, -1));
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		lua_getfield(L, config, "debits");
		// DESIGN: four slot rebuilds, eight queue rereads and one path charge per draw.
		constexpr int MAX_DEBITS = 13;
		if (!lua_istable(L, -1) || lua_objlen(L, -1) > MAX_DEBITS) { lua_pop(L, 2); return 0; }
		for (int i = 1, n = static_cast<int>(lua_objlen(L, -1)); i <= n; ++i) {
			lua_rawgeti(L, -1, i);
			if (!lua_istable(L, -1)) { lua_pop(L, 3); return 0; }
			lua_rawgeti(L, -1, 1); lua_rawgeti(L, -2, 2); lua_rawgeti(L, -3, 3);
			const double cost = lua_tonumber(L, -1);
			if (!lua_isnumber(L, -1) || !std::isfinite(cost) || cost < 0.0f || cost > 60000.0f) {
				lua_pop(L, 6); return 0;  // DESIGN: an invalid or hung measurement cannot be replayed.
			}
			in.replay.debits.push_back({static_cast<int>(lua_tointeger(L, -3)), static_cast<int>(lua_tointeger(L, -2)), cost});
			lua_pop(L, 4);
		}
		lua_pop(L, 2);
	}
	auto num = [L](const char* k, float def) { lua_getfield(L, 1, k); const float v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : def; lua_pop(L, 1); return v; };
	auto flag = [L](const char* k) { lua_getfield(L, 1, k); const bool v = lua_toboolean(L, -1); lua_pop(L, 1); return v; };
	lua_getfield(L, 1, "hues"); in.oldHues = lua_isstring(L, -1) && std::string(lua_tostring(L, -1)) == "old"; lua_pop(L, 1);
	in.width = num("width", 1.0f); in.opacity = num("opacity", 1.0f); in.anim = num("anim", 1.0f);
	in.time = num("time", 0.0f); in.epp = num("epp", 0.0f); in.lepp = num("lepp", 0.0f); in.viewH = num("viewH", 0.0f);
	in.rallyMarkers = flag("rally"); in.shadows = flag("shadows"); in.shown = flag("shown"); in.fresh = flag("fresh");
	in.sameWidget = flag("sameWidget");
	in.drawPathPreview = flag("drawPathPreview"); in.pathPreview = flag("pathPreview");
	in.queue = flag("queue"); in.pathLook = flag("pathLook");
	in.probeCaptureQueues = flag("probeCaptureQueues");
	in.probeMidInstances = flag("probeMidInstances");
	if (in.probeCaptureQueues) in.probePathUnit = static_cast<int>(num("probePathUnit", -1.0f));
	lua_getfield(L, 1, "previewInputVersion"); in.previewCommand.version = lua_toint(L, -1); lua_pop(L, 1);
	lua_getfield(L, 1, "previewCommand");
	in.previewCommand.handed = lua_toint(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "previewSelected");
	if (lua_istable(L, -1)) {
		const int limit = static_cast<int>(lua_objlen(L, -1));
		in.previewSelection.reserve(limit);
		for (int i = 1; i <= limit; ++i) {
			lua_rawgeti(L, -1, i);
			in.previewSelection.push_back(lua_isnumber(L, -1) ? lua_toint(L, -1) : -1);
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, 1, "previewAt");                               // checks: { cmdID, x, z } instead of the pointer
	if (lua_istable(L, -1)) {
		lua_rawgeti(L, -1, 1); lua_rawgeti(L, -2, 2); lua_rawgeti(L, -3, 3);
		if (lua_isnumber(L, -3) && lua_isnumber(L, -2) && lua_isnumber(L, -1)) {
			in.forced = true; in.previewCommand.forced = lua_toint(L, -3);
			in.forcedX = static_cast<float>(lua_tonumber(L, -2)); in.forcedZ = static_cast<float>(lua_tonumber(L, -1));
		}
		lua_pop(L, 3);
	}
	lua_pop(L, 1);
	if (r.Draw(*view, DrawPhases::Facts(), in) < 0) return 0;
	if (!in.replay.active) r.Preview().MoveFrame(r, *view, DrawPhases::Facts(), in);   // the widget's MovePreview, drawn after the ribbons
	lua_pushnumber(L, r.Lines());
	lua_pushnumber(L, r.Rallies());
	return 2;
}

// RibbonEvent(unit, gone, beacon): the widget's UnitCommand, UnitCmdDone, UnitIdle (gone false) and UnitDestroyed (gone true);
// beacon true: UnitCreated of a ferry beacon (the routes are read again; the unit is not read)
int LuaRibbonEvent(lua_State* L, Ribbons& r) {
	if (CLuaHandle::GetHandleSynced(L)) return 0;
	const int unit = luaL_checkint(L, 1);
	if (lua_toboolean(L, 3)) r.BeaconCreated(); else r.Event(unit, lua_toboolean(L, 2));
	return 0;
}

} // namespace OrderLinesRibbons
} // namespace KT1

/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw system: OrderLines (version 1), WORLDDRAW family (D12/D13). Its first part: the factory rally decal.
//
// Replaces:   the drawing of hud_rally.lua (DrawWorldPreUnit). The order lines, waypoints, acknowledgement marks, queue
//             feedback and ribbons follow (hud_orderlines, hud_queuefeedback, hud_orderribbons). Stand-down (game side): with
//             the system on ("on" mode), hud_rally's DrawWorldPreUnit skips its decals while Spring.KT1.Enabled("OrderLines") is
//             true (its rise bookkeeping goes on, as here);
// Switch:     kt1_orderlines = 0 / 1 / check (Lua draws in check), then kt1_fam_worlddraw, then default on. Unsynced.
// Reads:      DrawView (UnitCapacity, Alive, Status, Feature, UnitRulesParam, GroundHeight) and FrameFacts (selection,
//             step and fraction). No Sim/ include. Numbers: the Lua's float (DetMath::LuaNumber), trig math::cos/sin.
// Draws:      WorldPreUnit: per selected factory with a rally (the rally gadget's rules params rally_n, rally_<i>_cmd, _t,
//             _x, _y, _z) a ground-draped white ring and flag at its last rally order (Core/OrderGeom/RallyDecal.h), with
//             the Lua's GL calls and state (depth test, no depth write, polygon offset -2 -2, no culling).
// Marks:      drawn inside UI/HudOrderLines' world call-in, after the lines, ribbons and site previews; Core/OrderGeom/AckMark.h.
// Queue:      hud_queuefeedback's ghosts and append rings (Core/OrderGeom/QueueFeedback.h): the selected units' routes are
//             read natively each frame (Genesis phase, after the Lua Update the widget read them in); the widget hands
//             each order event (QueueCommand) and draws through DrawQueueFeedback from its DrawWorld, so the layer is its
//             own. Its "+n" labels stay Lua (text).
//             Differs: past 48 selected units the watched ones are the lowest ids (the Lua: GetSelectedUnits order); while
//             the system is off its routes are not read (a capture turns it off only at a held frame).
// Differs:    (1) the Lua also restarts the rise when an order is given to the factory (its UnitCommand) without changing
//             the rally; here the rise starts only when the drawn rally changes (no command events on the draw side yet).
//             (2) a factory's remembered rally is forgotten on the first drawn frame it is no longer alive (the Lua: on
//             UnitDestroyed). (3) the 64-factory cap takes the selection in ascending id order (the Lua: GetSelectedUnits
//             order), so past 64 selected factories the drawn subset may differ. (4) the decal draws before every Lua DrawWorldPreUnit (gfx_vision at layer -60 drew under
//             it): the same place once D09's vision overlay is native (order 7300 < 7310).
// Ribbons:    D13, hud_orderribbons' ribbon look (RibbonDraw.cpp, Core/OrderGeom/RibbonBook.h): Spring.KT1.OrderLines.DrawRibbons
//             from the widget's Draw, RibbonEvent from its unit call-ins.
// Doc:        game-build docs/engine/families/WORLDDRAW.md (D12, D13)

#include <set>
#include <algorithm>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#include "Game/KT1/Draw/OrderLines/FactoryRally.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"
#include "Game/KT1/Core/OrderGeom/AckMark.h"
#include "Game/KT1/Core/OrderGeom/ClassicLines.h"
#include "Game/KT1/Core/OrderGeom/QueueFeedback.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesGL.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesLua.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesPort.h"
#include "Game/KT1/Draw/OrderLines/RibbonDraw.h"
#include "Game/KT1/Draw/OrderLines/RibbonPreviewDraw.h"
#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include "Game/GameSetup.h"
#include "Rendering/GL/glExtra.h"
#include "Sim/Misc/GlobalConstants.h"
#include "System/Color.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/UiLooks.h"
#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Rendering/GL/myGL.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/Log/ILog.h"
#include "System/SpringMath.h"
#include "System/float4.h"

namespace KT1 {
namespace {

constexpr const char* NAME = "OrderLines";
constexpr float STEPS_PER_S = ::GAME_SPEED;   // steps a second (the Lua's sim time base)

namespace OG = Core::OrderGeom;
using OG::LuaNumber;
using OrderLinesLua::Mark;
using OrderLinesLua::ReadAckValues;
using OrderLinesLua::ReadMarks;

LuaNumber EngCos(LuaNumber a) { return math::cos(a); }   // the Lua's math.cos
LuaNumber EngSin(LuaNumber a) { return math::sin(a); }
LuaNumber EngLog(LuaNumber a) { return math::log(a); }   // the Lua's math.log

class OrderLines : public Rule, public DrawSystem, public OrderLinesPort {
public:
	// On by default. Check mode leaves presentation to the Lua renderer.
	OrderLines() : Rule({NAME, 1, false, "hud_rally", true, true}) {}

	void Start() override { DrawPhases::Add(this); }

	// DrawSystem
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return PhaseBit(DrawPhase::Genesis) | PhaseBit(DrawPhase::WorldPreUnit) | PhaseBit(DrawPhase::World); }
	int Order() const override { return 7310; }   // DESIGN: WORLDDRAW, after the vision overlay's 7300
	bool Active() const override { return Enabled() && SwitchMode() == Mode::On; }   // check: the Lua draws alone (a draw system compares by capture)
	// the rise bookkeeping is kept (an A/B capture turns the system off for one side of a held shot; clearing it would
	// drop a rise the Lua side, which keeps counting while it stands down, still draws); the proof line prints again
	void Resumed() override { loggedRallies = -1; loggedSegs = -1; loggedMarks = -1; loggedGhosts = -1; loggedAppends = -1; ribbons.Resume(); }
	void Kill() override { ribbons.Kill(); drawView = nullptr; }

	// Spring.KT1.OrderLines.SetView{ hidden, held, force, style, hues }: hud_orderlines' state each frame (its Update), so the
	// engine draws exactly what the widget would: hidden (hud.hidden or its off switch), held (QueueKey), force (forceAll),
	// style (Style()), hues (the profile's orderhues). Before the first call: the mod options and the Shift key.
	// Spring.KT1.OrderLines.SetMarkValues(V): ack_mark.lua's V, once (Initialize). Spring.KT1.OrderLines.SetMarks(list): the
	// acknowledgement marks of this frame, each { x, y, z, kind, alpha, scale, dx, dz, hasDir, inFog }, from hud_orderlines'
	// DrawWorld; drawn there and then, so they keep the Lua's place (after the lines, ribbons and site previews).
	void PushLua(lua_State* L) override {
		LuaPushRawNamedCFunc(L, "SetView", LSetView);
		LuaPushRawNamedCFunc(L, "SetMarkValues", LSetMarkValues);
		LuaPushRawNamedCFunc(L, "SetMarks", LSetMarks);
		LuaPushRawNamedCFunc(L, "SetQueueFeedback", LSetQueueFeedback);
		LuaPushRawNamedCFunc(L, "QueueCommand", LQueueCommand);
		LuaPushRawNamedCFunc(L, "DrawQueueFeedback", LDrawQueueFeedback);
		LuaPushRawNamedCFunc(L, "DrawRibbons", LDrawRibbons);
		LuaPushRawNamedCFunc(L, "HasQueuedPath", LHasQueuedPath);
		LuaPushRawNamedCFunc(L, "RibbonEvent", LRibbonEvent);
	}

	// OrderLinesPort
	bool On() const override { return Active() && drawView != nullptr && DrawPhases::Facts().Valid(); }
	const DrawView* View() const override { return drawView; }
	void SetView(const WidgetView& v) override { view = v; }
	const OG::AckValues& MarkValues() const override { return markValues; }
	OrderLinesRibbons::Ribbons& Ribbon() override { return ribbons; }
	bool Place(const CommandView& c, float3& p) const override { return drawView != nullptr && Target(*drawView, c, p.x, p.y, p.z); }
	OG::QueueFeedback& Queue() override { return queue; }
	void QueueOn(bool on) override { queueOn = on; queue.last.clear(); queue.ghosts.clear(); queue.appends.clear(); }

	void Draw(const DrawContext& ctx) override {
		drawView = &ctx.view;   // the ribbons' reads, for DrawRibbons (called from the widget's DrawWorld)
		if (ctx.phase == DrawPhase::WorldPreUnit) DrawRallies(ctx);
		else if (ctx.phase == DrawPhase::World) DrawClassic(ctx);
		else if (ctx.phase == DrawPhase::Genesis && queueOn) ReadRoutes(ctx);   // after every Lua Update, as the widget read them; also when the frame draws no world
	}

private:
	// ---- classic order lines and waypoint decals (hud_orderlines DrawWorld, its classic part) ----
	static constexpr int MAX_UNITS = 300;   // PLACEHOLDER (hud_orderlines MAX_UNITS): units drawn while Shift shows everything
	static constexpr int MAX_CMDS = 24;     // PLACEHOLDER (MAX_CMDS): queued orders drawn per unit
	static constexpr LuaNumber WAYPOINT_R = 7.0f;   // DESIGN (WAYPOINT_R), elmos

	// mod options read once: ui_orderlines (the look) and ui_orderlines_hash (the shown/hidden check)
	void ReadOptions() {
		if (optionsRead) return;
		optionsRead = true;
		const auto& o = CGameSetup::GetModOptions();
		const auto s = o.find("ui_orderlines");
		classicOption = s != o.end() && s->second == "classic";
		const auto h = o.find("ui_orderlines_hash");
		hideAll = h != o.end() && h->second == "hide";
		forceAll = h != o.end() && h->second == "show";
	}

	// hud_orderlines Target: the place of a queued order, false for none
	bool Target(const DrawView& view, const CommandView& c, LuaNumber& x, LuaNumber& y, LuaNumber& z) const {
		if (c.nParams >= 3) { x = c.params[0]; y = c.params[1]; z = c.params[2]; return true; }   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (c.nParams != 1) return false;
		const int id = static_cast<int>(c.params[0]);
		if (view.Visible(id)) {
			UnitStatus us;
			if (!view.Status(id, us)) return false;
			x = us.pos.x; y = us.pos.y; z = us.pos.z;
			return true;
		}
		FeatureView fv;
		if (!view.Feature(id - view.UnitCapacity(), fv)) return false;
		x = fv.pos.x; y = fv.pos.y; z = fv.pos.z;
		return true;
	}

	// hud_orderlines Entries
	void Entries(const DrawView& view, const std::vector<int>& list, std::vector<OG::Entry>& out) override {
		out.clear();
		for (const int u : list) {
			UnitStatus us;
			if (!view.Status(u, us)) continue;
			UnitDefView def;
			const bool hasDef = view.UnitDefInfo(us.defId, def);
			if (view.UnitCommands(u, MAX_CMDS, cmds)) pending.Apply(u, MAX_CMDS, cmds, Draw::FactoryRallyCommands(view, u, MAX_CMDS, cmds));
			OG::Entry e;
			for (const CommandView& c : cmds) {
				// UI-153 v10 R9 (L16491): the orders rule's waypoint step is the player's move in its rule form; its label is a move's
				const int id = OG::VisibleOrder(c.id, c.options);
				const OG::Fam fam = OG::FamilyOf(id);
				LuaNumber x = 0.0f, y = 0.0f, z = 0.0f;
				if (fam == OG::Fam::None || !Target(view, c, x, y, z)) continue;
				OG::Leg l;
				l.id = id; l.fam = fam; l.x = x; l.y = y; l.z = z;
				l.hasTarget = c.nParams == 1;
				l.target = c.params[0];
				e.legs.push_back(l);
			}
			if (e.legs.empty()) continue;
			e.unit = u; e.x = us.pos.x; e.y = us.pos.y; e.z = us.pos.z;
			e.factory = hasDef && def.isFactory;
			e.air = hasDef && def.canFly;
			out.push_back(std::move(e));
		}
	}

	// hud_orderlines DestinationDecal, in the colour already set (col, 0.9)
	void DestinationDecal(const OG::Leg& l, const SColor& col) const {
		const OG::MarkKind kind = OG::MarkKindOf(l.id);
		const std::vector<OG::Seg> segs = kind == OG::MarkKind::None ? std::vector<OG::Seg>{} : OG::Segs(kind, WAYPOINT_R, segTrig);
		const float3 p(l.x, l.y, l.z);
		if (kind == OG::MarkKind::None || (segs.empty() && !OG::Ringed(kind))) { glSurfaceCircleLua(p, WAYPOINT_R, col, 10); return; }   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (OG::Ringed(kind) || kind == OG::MarkKind::Move || kind == OG::MarkKind::AMove) glSurfaceCircleLua(p, WAYPOINT_R, col, 16);   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (kind == OG::MarkKind::Patrol) glSurfaceCircleLua(p, WAYPOINT_R * 0.55f, col, 12);   // DESIGN: the Lua's numbers (params, segments, offsets)
		if (!segs.empty()) {
			glBegin(GL_LINES);
			for (const OG::Seg& q : segs) { glVertex3f(l.x + q.x1, l.y + 2, l.z + q.z1); glVertex3f(l.x + q.x2, l.y + 2, l.z + q.z2); }   // DESIGN: the Lua's numbers (params, segments, offsets)
			glEnd();
		}
	}

	void DrawClassic(const DrawContext& ctx) {
		ReadOptions();
		int segs = 0;
		const bool shown = view.set ? (!view.hidden && view.classic && (view.held || view.force))
		                            : (!hideAll && classicOption && (ctx.facts.Pointer().shift || forceAll));   // GEOM.ShownUnits (UI-150 v2 R1, R2)
		if (shown) {
			const DrawView& dv = ctx.view;
			units.clear();
			const int me = dv.Viewer().team;
			for (const int t: OG::QueueTeams(me, dv.TeamCount(), [&](int t) { return dv.TeamsAllied(me, t); })) {
				dv.TeamUnits(t, teamUnits);
				units.insert(units.end(), teamUnits.begin(), teamUnits.end());
			}
			const auto& hit = ctx.facts.Pointer().hit;
			OG::LimitArmy(units, MAX_UNITS, hit.kind == RayHit::Unit ? hit.unitId : -1, [&](int unit) { return ctx.facts.IsSelected(unit); });
			Entries(dv, units, entries);
			if (!entries.empty()) {
				const std::vector<OG::Group> groups = OG::Groups(entries);
				saved.Save();
				glDisable(GL_DEPTH_TEST);
				glDisable(GL_POLYGON_OFFSET_FILL);
				glDisable(GL_POLYGON_OFFSET_LINE);
				glDisable(GL_POLYGON_OFFSET_POINT);
				glLineWidth(2.0f);   // DESIGN: the Lua's gl.LineWidth(2)
				for (const OG::Group& g : groups) {
					LuaNumber px = 0.0f, py = 0.0f, pz = 0.0f;
					if (g.n > 1) {   // PARITY: the line starts at the mean of the units' own places, height too
						px = g.x; pz = g.z;
						for (const int i : g.members) py += entries[i].y;
						py /= static_cast<LuaNumber>(g.members.size());
					}
					else { const OG::Entry& m = entries[g.members[0]]; px = m.x; py = m.y; pz = m.z; }
					for (const OG::Leg& l : g.legs) {
						const auto& c = view.oldHues ? OG::PaletteOld(l.fam) : OG::PaletteNew(l.fam);
						glColor4f(c[0], c[1], c[2], 0.75f);   // DESIGN: the Lua's line alpha
						glBegin(GL_LINES);
						glVertex3f(px, py + 4, pz);   // DESIGN: the Lua's numbers (params, segments, offsets)
						glVertex3f(l.x, l.y + 4, l.z);   // DESIGN: the Lua's numbers (params, segments, offsets)
						glEnd();
						const float rgba[4] = {c[0], c[1], c[2], 0.9f};   // DESIGN: the Lua's waypoint alpha
						glColor4fv(rgba);
						DestinationDecal(l, SColor(rgba));
						segs += 1;
						px = l.x; py = l.y; pz = l.z;
					}
				}
				saved.Restore();
			}
		}
		if (segs != loggedSegs) {   // proof subject (lf_proof draw): classic legs drawn, on change only
			loggedSegs = segs;
			LOG("[KT1ORD] lines %d", segs);
		}
	}

	// ---- acknowledgement marks (hud_orderlines DrawMark, UI-156 v2) ----

	// Spring.WorldToScreenCoords (CCamera::CalcViewPortCoordinates) with the frame's camera
	static void ToScreen(const CameraFacts& c, LuaNumber x, LuaNumber y, LuaNumber z, LuaNumber out[2]) {
		const float4 p = c.viewProj * float4(x, y, z, 1.0f);
		const float3 clip = float3(p) / p.w;
		out[0] = c.viewW * (clip.x + 1.0f) * 0.5f;   // DESIGN: CCamera::CalcViewPortCoordinates
		out[1] = c.viewH * (clip.y + 1.0f) * 0.5f;   // DESIGN: CCamera::CalcViewPortCoordinates
	}

	// UiLooks CHECK: no corner of a mark left out is in the view
	static bool MarkUnseen(const CameraFacts& c, const Mark& m, LuaNumber r) {
		constexpr int CORNERS = 28;           // DESIGN: as the ring drawn
		for (int i = 0; i < CORNERS; ++i) {
			const float at = math::TWOPI * i / CORNERS, x = m.x + r * math::cos(at), z = m.z + r * math::sin(at);
			for (const float y : {static_cast<float>(m.y), CGround::GetHeightAboveWater(x, z, false)}) {
				const float4 p = c.viewProj * float4(x, y, z, 1.0f);
				if (p.w > 0.0f && std::fabs(p.x) <= p.w && std::fabs(p.y) <= p.w) return false;
			}
		}
		return true;
	}

	// the number of marks, those off the view too (0 when the system is off: the widget draws them)
	int DrawMarks(const std::vector<Mark>& list) override {
		int drawn = 0;
		if (Active() && marksSet && DrawPhases::Facts().Valid()) {
			const CameraFacts& cam = DrawPhases::Facts().Camera();
			bool stateSet = false;
			const auto looks = UiLooks::Now();
			constexpr float LIFT = 16.0f;         // DESIGN: more than the lines stand above the ground
			const float low = readMap->GetCurrMinHeight() - LIFT, high = std::max(readMap->GetCurrMaxHeight(), 0.0f) + LIFT;
			for (const Mark& m : list) {
				LuaNumber s0[2], s1[2], s2[2];
				ToScreen(cam, m.x, m.y, m.z, s0);
				ToScreen(cam, m.x + 8, m.y, m.z, s1);   // DESIGN: the Lua's 8-elmo probe
				ToScreen(cam, m.x, m.y, m.z + 8, s2);   // DESIGN: the Lua's 8-elmo probe
				OG::MarkSize sz;
				if (!OG::SizeOf(m.kind, m.scale, s0, s1, s2, static_cast<LuaNumber>(cam.viewH), markValues, logFn, sz)) continue;
				if (looks != UiLooks::PLAIN && OG::OutOfView(cam.viewProj.m, m.x, m.z, sz.r, std::min(low, static_cast<float>(m.y)), std::max(high, static_cast<float>(m.y) + LIFT))) {
					if (looks == UiLooks::CHECK) UiLooks::Compared("order marks off the view", MarkUnseen(cam, m, sz.r));
					drawn += 1;
					continue;
				}
				if (!stateSet) {
					saved.Save();
					glDisable(GL_DEPTH_TEST);
					glDisable(GL_POLYGON_OFFSET_FILL);
					glDisable(GL_POLYGON_OFFSET_LINE);
					glDisable(GL_POLYGON_OFFSET_POINT);
					glLineWidth(2.5f);   // DESIGN: the Lua's gl.LineWidth(2.5)
					stateSet = true;
				}
				const std::array<float, 3> c = OG::Rgb(m.kind, markValues);
				const float rgba[4] = {c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, m.alpha * OG::Fog(m.inFog, markValues)};   // DESIGN: 8-bit colour channels
				glColor4fv(rgba);
				{   // UI-156 L diagnosis: each mark once, whether the engine counts its point in sight and the alpha it draws with
					static std::set<std::pair<int, int>> logged;
					if (logged.size() < 256 && logged.insert({static_cast<int>(m.x), static_cast<int>(m.z)}).second) {
						GLboolean blend = GL_FALSE;
						glGetBooleanv(GL_BLEND, &blend);
						LOG("[ACKFOG] mark at %.0f,%.0f kind %d inFog %d alpha %.3f fog %.3f drawn alpha %.3f blend %d",
							m.x, m.z, static_cast<int>(m.kind), m.inFog ? 1 : 0, static_cast<float>(m.alpha),
							static_cast<float>(markValues.fog), rgba[3], blend ? 1 : 0);
					}
				}
				const float3 p(m.x, m.y + 2, m.z);   // DESIGN: the Lua's lift
				if (OG::AckRinged(m.kind)) glSurfaceCircleLua(p, sz.r, SColor(rgba), 28);   // DESIGN: the Lua's numbers (segments)
				if (m.kind == OG::AckKind::Patrol) glSurfaceCircleLua(p, sz.r * 0.55f, SColor(rgba), 20);   // DESIGN: the Lua's numbers (inner ring)
				const std::vector<OG::Seg> segs = OG::AckSegs(m.kind, sz.r, m.hasDir, m.dx, m.dz, markValues, segTrig);
				if (!segs.empty()) {
					glBegin(GL_LINES);
					for (const OG::Seg& q : segs) { glVertex3f(m.x + q.x1, m.y + 2, m.z + q.z1); glVertex3f(m.x + q.x2, m.y + 2, m.z + q.z2); }   // DESIGN: the Lua's lift
					glEnd();
				}
				drawn += 1;
			}
			if (stateSet) saved.Restore();
		}
		if (drawn != loggedMarks) {   // proof subject (lf_proof draw): marks drawn, on change only
			loggedMarks = drawn;
			LOG("[KT1ORD] marks %d", drawn);
		}
		return drawn;
	}

	// ---- queue feedback (hud_queuefeedback) ----
	// hud_queuefeedback PointOf for a queued order: a place, a feature's or a unit's position
	bool QueuePoint(const DrawView& view, const CommandView& c, OG::QPoint& p) const {
		if (c.nParams >= 3) { p.x = c.params[0]; p.y = c.params[1]; p.z = c.params[2]; return true; }   // DESIGN: the Lua table layout (indices)
		if (c.nParams != 1) return false;
		const int id = static_cast<int>(c.params[0]);
		if (id >= view.UnitCapacity()) {
			FeatureView fv;
			if (!view.Feature(id - view.UnitCapacity(), fv)) return false;
			p.x = fv.pos.x; p.y = fv.pos.y; p.z = fv.pos.z;
			return true;
		}
		UnitStatus us;
		if (!view.Visible(id) || !view.Status(id, us)) return false;
		p.x = us.pos.x; p.y = us.pos.y; p.z = us.pos.z;
		return true;
	}

	// hud_queuefeedback Update: the routes of the first maxUnits selected units
	void ReadRoutes(const DrawContext& ctx) {
		const DrawView& view = ctx.view;
		queue.last.clear();
		int n = 0;
		for (const int u : ctx.facts.Selected()) {
			if (n >= queue.look.maxUnits) break;
			n += 1;
			UnitStatus us;
			if (!view.Status(u, us)) continue;
			if (us.team != view.Viewer().team && !view.Viewer().fullView) continue;   // ENEMY-ORDERS: our own units' routes only, as the original
			OG::Route r;
			r.push_back({us.pos.x, us.pos.y, us.pos.z});
			view.UnitCommands(u, queue.look.maxPoints, cmds);
			for (const CommandView& c : cmds) {
				OG::QPoint p;
				if (c.id >= 0 && QueuePoint(view, c, p)) r.push_back(p);
			}
			queue.last[u] = std::move(r);
		}
	}

	// hud_queuefeedback DrawWorld: ghosts then appends, newest first; prunes either way
	void DrawQueue(LuaNumber now) override {
		const bool draw = Active() && DrawPhases::Facts().Valid();
		int ghosts = 0, appends = 0;
		bool stateSet = false;
		auto begin = [&]() {
			if (stateSet) return;
			saved.Save();
			glDisable(GL_DEPTH_TEST);
			glDisable(GL_POLYGON_OFFSET_FILL);
			glDisable(GL_POLYGON_OFFSET_LINE);
			glDisable(GL_POLYGON_OFFSET_POINT);
			stateSet = true;
		};
		const auto& look = queue.look;
		queue.Visit(now,
			[&](const OG::Ghost& g, const OG::GhostFrame& f) {
				if (!draw) return;
				begin();
				const float rgba[4] = {look.ghost[0], look.ghost[1], look.ghost[2], f.alpha};
				glColor4fv(rgba);
				glLineWidth(2.0f);   // DESIGN: the Lua's gl.LineWidth(2)
				glBegin(GL_LINE_STRIP);
				for (const OG::QPoint& p : g.pts) glVertex3f(p.x, p.y + f.sink, p.z);
				glEnd();
				for (size_t j = 1; j < g.pts.size(); ++j) glSurfaceCircleLua(float3(g.pts[j].x, g.pts[j].y, g.pts[j].z), f.ringR, SColor(rgba), 10);   // DESIGN: the Lua's ring segments
				ghosts += 1;
			},
			[&](const OG::Append& a, const OG::AppendFrame& f) {
				if (!draw) return;
				begin();
				const float rgba[4] = {look.append[0], look.append[1], look.append[2], f.alpha};
				glColor4fv(rgba);
				glLineWidth(2.0f);   // DESIGN: the Lua's gl.LineWidth(2)
				glSurfaceCircleLua(float3(a.x, a.y, a.z), f.r, SColor(rgba), 20);   // DESIGN: the Lua's ring segments
				appends += 1;
			});
		if (stateSet) saved.Restore();
		if (ghosts != loggedGhosts || appends != loggedAppends) {   // proof subject (lf_proof draw): ghosts and append rings drawn, on change only
			loggedGhosts = ghosts; loggedAppends = appends;
			LOG("[KT1ORD] queue ghosts %d appends %d items %d", ghosts, appends, ghosts + appends);
		}
	}

	// hud_rally Orders + PointOf: the factory's rally orders with their points, from the rally gadget's rules params
	void Orders(const DrawView& view, int fac, std::vector<OG::RallyOrder>& out) {
		out.clear();
		float n = 0.0f;
		if (!view.UnitRulesParam(fac, "rally_n", n)) n = 0.0f;
		const int maxUnits = view.UnitCapacity();
		for (int i = 1; i <= static_cast<int>(n); ++i) {
			const std::string p = "rally_" + std::to_string(i) + "_";
			float cmd = 0.0f;
			if (!view.UnitRulesParam(fac, p + "cmd", cmd)) continue;
			float t = 0.0f;
			if (!view.UnitRulesParam(fac, p + "t", t)) t = 0.0f;
			OG::RallyOrder o;
			o.cmd = static_cast<int>(cmd);
			if (t != 0.0f) {
				const int id = static_cast<int>(t);
				if (id >= maxUnits) {
					FeatureView fv;
					if (view.Feature(id - maxUnits, fv)) { o.hasPoint = true; o.x = fv.pos.x; o.y = fv.pos.y; o.z = fv.pos.z; }
				} else {
					UnitStatus us;
					if (view.Status(id, us)) { o.hasPoint = true; o.x = us.pos.x; o.y = us.pos.y; o.z = us.pos.z; }
				}
			} else {
				float x = 0.0f, y = 0.0f, z = 0.0f;
				if (view.UnitRulesParam(fac, p + "x", x) && view.UnitRulesParam(fac, p + "y", y) && view.UnitRulesParam(fac, p + "z", z)) {
					o.hasPoint = true; o.x = x; o.y = y; o.z = z;
				}
			}
			out.push_back(o);
		}
	}

	// not hot: at most 64 selected factories a frame (the Lua's cap)
	void DrawRallies(const DrawContext& ctx) {
		const DrawView& view = ctx.view;
		for (auto it = lastKey.begin(); it != lastKey.end(); ) { if (view.Alive(it->first)) ++it; else it = lastKey.erase(it); }
		for (auto it = risen.begin(); it != risen.end(); ) { if (view.Alive(it->first)) ++it; else it = risen.erase(it); }

		const LuaNumber now = (static_cast<LuaNumber>(ctx.facts.Step()) + ctx.facts.StepFraction()) / STEPS_PER_S;   // the Lua's Now()
		int drawn = 0;
		bool stateSet = false;
		for (const int u : ctx.facts.Selected()) {
			if (drawn >= look.maxFactories) break;
			Orders(view, u, orders);
			const OG::Rally r = OG::RallyOf(orders);
			const std::string key = OG::RallyKey(r);
			const auto lk = lastKey.find(u);
			if (lk != lastKey.end() && lk->second != key && r.set) risen[u] = now;
			lastKey[u] = key;
			if (!r.set) continue;
			LuaNumber k = 1.0f;
			const auto rs = risen.find(u);
			if (rs != risen.end()) {
				const OG::Rise rise = OG::RiseAt(now - rs->second, look);
				if (rise.done) risen.erase(rs); else k = rise.k;
			}
			if (!stateSet) { BeginState(); stateSet = true; }
			DrawDecal(view, r.x, r.z, k);
			drawn += 1;
		}
		if (stateSet) saved.Restore();
		DrawRallyLines(ctx);
		if (drawn != loggedRallies) {   // proof subject (lf_proof draw): rally decals drawn, on change only
			loggedRallies = drawn;
			LOG("[KT1ORD] rallies %d", drawn);
		}
	}

	// OWNER CHOICE 2026-12-19 (beyond the original, which shows only the rally orders' own marks): a white line from each
	// selected factory through its rally points to where new units go; with Shift held, every factory of our own team.
	// Our team only (selection and TeamUnits), so an enemy factory never shows one.
	void DrawRallyLines(const DrawContext& ctx) {
		const DrawView& view = ctx.view;
		lineFacs.assign(ctx.facts.Selected().begin(), ctx.facts.Selected().end());
		if (ctx.facts.Pointer().shift) {
			view.TeamUnits(view.Viewer().team, units);
			for (const int u : units) if (std::find(lineFacs.begin(), lineFacs.end(), u) == lineFacs.end()) lineFacs.push_back(u);
		}
		bool stateSet = false;
		int drawn = 0;
		for (const int u : lineFacs) {
			if (drawn >= look.maxFactories) break;
			UnitStatus us;
			if (!view.Status(u, us) || us.team != view.Viewer().team) continue;
			Orders(view, u, orders);
			if (std::none_of(orders.begin(), orders.end(), [](const OG::RallyOrder& o) { return o.hasPoint; })) continue;
			if (!stateSet) {
				saved.Save();
				glDisable(GL_DEPTH_TEST);
				glLineWidth(2.0f);   // DESIGN: as the order lines
				glColor4f(1.0f, 1.0f, 1.0f, 0.8f);   // DESIGN: owner: white
				stateSet = true;
			}
			glBegin(GL_LINE_STRIP);
			glVertex3f(us.pos.x, us.pos.y + 4, us.pos.z);   // DESIGN: the order lines' lift
			for (const OG::RallyOrder& o : orders) if (o.hasPoint) glVertex3f(o.x, std::max(view.GroundHeight(o.x, o.z), 0.0f) + 4, o.z);
			glEnd();
			drawn += 1;
		}
		if (stateSet) { glLineWidth(1.0f); saved.Restore(); }
	}
	std::vector<int> lineFacs;


	// the Lua's state for the decals (LuaOpenGL::ResetGLState, then DepthTest(true), DepthMask(false), PolygonOffset(-2, -2),
	// Culling(false)); restored after
	void BeginState() {
		saved.Save();
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glEnable(GL_POLYGON_OFFSET_LINE);
		glEnable(GL_POLYGON_OFFSET_POINT);
		glPolygonOffset(-2.0f, -2.0f);   // DESIGN: the Lua's gl.PolygonOffset(-2, -2)
		glColor4f(1.0f, 1.0f, 1.0f, look.alpha);
	}


	void DrawDecal(const DrawView& view, LuaNumber x, LuaNumber z, LuaNumber k) {
		auto height = [&view, this](LuaNumber px, LuaNumber pz) {   // the Lua's H(x, z): math.max(ground, 0) + LIFT
			const LuaNumber h = view.GroundHeight(px, pz);
			return std::max(h, 0.0f) + look.lift;
		};
		auto begin = [](OG::DecalPrim p) {
			glBegin(p == OG::DecalPrim::Strip ? GL_TRIANGLE_STRIP : (p == OG::DecalPrim::Quads ? GL_QUADS : GL_TRIANGLES));
		};
		auto vertex = [](LuaNumber vx, LuaNumber vy, LuaNumber vz) { glVertex3f(vx, vy, vz); };
		auto end = []() { glEnd(); };
		OG::EmitDecal(x, z, k, look, trig, height, begin, vertex, end);
	}


	OG::RallyLook look;
	const OG::Trig trig{EngCos, EngSin, math::PI};
	const OG::SegTrig segTrig{EngCos, EngSin, math::PI};
	WidgetView view;
public:
	static OrderLines* Self() { return static_cast<OrderLines*>(Registry::Get().Find(NAME)); }

private:
	static int LSetView(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || !lua_istable(L, 1)) return 0;
		WidgetView v;
		v.set = true;
		lua_getfield(L, 1, "hidden"); v.hidden = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, 1, "held"); v.held = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, 1, "force"); v.force = lua_toboolean(L, -1); lua_pop(L, 1);
		lua_getfield(L, 1, "style"); v.classic = lua_isstring(L, -1) && std::string(lua_tostring(L, -1)) == "classic"; lua_pop(L, 1);
		lua_getfield(L, 1, "hues"); v.oldHues = lua_isstring(L, -1) && std::string(lua_tostring(L, -1)) == "old"; lua_pop(L, 1);
		r->view = v;
		return 0;
	}
	// true when taken (the widget then leaves the marks to the engine while it is on)
	static int LSetMarkValues(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || CLuaHandle::GetHandleSynced(L) || !lua_istable(L, 1)) { lua_pushboolean(L, false); return 1; }
		OG::AckValues v;
		ReadAckValues(L, 1, v);
		r->markValues = v;
		r->marksSet = true;
		lua_pushboolean(L, true);
		return 1;
	}
	// the number of marks drawn; call it only from a world draw call-in (hud_orderlines DrawWorld)
	static int LSetMarks(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || CLuaHandle::GetHandleSynced(L) || !lua_istable(L, 1)) { lua_pushnumber(L, 0); return 1; }
		std::vector<Mark>& list = r->marks;
		ReadMarks(L, 1, list);
		lua_pushnumber(L, r->DrawMarks(list));
		return 1;
	}
	// SetQueueFeedback(on): the widget's queue feedback is native while the system is on; true when taken
	static int LSetQueueFeedback(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || CLuaHandle::GetHandleSynced(L)) { lua_pushboolean(L, false); return 1; }
		r->QueueOn(lua_toboolean(L, 1));   // a reloaded widget starts with empty lists
		lua_pushboolean(L, true);
		return 1;
	}
	// QueueCommand(unitID, shift, buildOrder, x, y, z, queued, now): an order event (the widget's UnitCommand after its own
	// team and state filter); x, y, z nil for no point. True when a ghost or an append ring was added.
	static int LQueueCommand(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || CLuaHandle::GetHandleSynced(L) || !r->queueOn) { lua_pushboolean(L, false); return 1; }
		OG::QPoint p;
		const bool hasPoint = lua_isnumber(L, 4) && lua_isnumber(L, 5) && lua_isnumber(L, 6);   // DESIGN: the call's argument positions
		if (hasPoint) { p.x = lua_tonumber(L, 4); p.y = lua_tonumber(L, 5); p.z = lua_tonumber(L, 6); }   // DESIGN: the call's argument positions
		const bool added = r->queue.Command(luaL_checkint(L, 1), lua_toboolean(L, 2), lua_toboolean(L, 3), hasPoint, p,
		                                    luaL_optint(L, 7, 0), static_cast<LuaNumber>(luaL_checknumber(L, 8)));   // DESIGN: the call's argument positions
		lua_pushboolean(L, added);
		return 1;
	}
	// DrawQueueFeedback(now): from the widget's DrawWorld; draws while the system is on, prunes either way
	static int LDrawQueueFeedback(lua_State* L) {
		OrderLines* r = Self();
		if (r == nullptr || CLuaHandle::GetHandleSynced(L) || !r->queueOn) return 0;
		r->DrawQueue(static_cast<LuaNumber>(luaL_checknumber(L, 1)));
		return 0;
	}
	// DrawRibbons{ ... } -> lines, rallies: the ribbons drawn now (nothing returned while the system is off)
	static int LHasQueuedPath(lua_State* L) { lua_pushboolean(L, true); return 1; }
	static int LDrawRibbons(lua_State* L) {
		OrderLines* r = Self();
		return r == nullptr ? 0 : OrderLinesRibbons::LuaDrawRibbons(L, r->ribbons, r->drawView, r->Active() && DrawPhases::Facts().Valid());
	}
	static int LRibbonEvent(lua_State* L) { OrderLines* r = Self(); return r == nullptr ? 0 : OrderLinesRibbons::LuaRibbonEvent(L, r->ribbons); }
	OrderLinesRibbons::Ribbons ribbons;
	const DrawView* drawView = nullptr;
	OG::QueueFeedback queue;
	bool queueOn = false;
	int loggedGhosts = -1, loggedAppends = -1;
	OG::AckValues markValues;
	bool marksSet = false;
	std::vector<Mark> marks;
	int loggedMarks = -1;
	const OG::LogFn logFn{EngLog};
	bool optionsRead = false, classicOption = false, hideAll = false, forceAll = false;
	std::vector<int> units, teamUnits;
	std::vector<CommandView> cmds;
	std::vector<OG::Entry> entries;
	int loggedSegs = -1;
	std::unordered_map<int, std::string> lastKey;   // factory id -> its rally as last drawn (a change raises the flag)
	std::unordered_map<int, LuaNumber> risen;          // factory id -> drawn sim time of the last rise
	std::vector<OG::RallyOrder> orders;
	OrderLinesGL::State saved;
	int loggedRallies = -1;
};

} // namespace

OrderLinesPort* OrderLinesPort::Get() { return OrderLines::Self(); }

// ORDER: the draw range (KT1Register.h), WORLDDRAW
KT1_REGISTER_SYSTEM(OrderLines, 7310, OrderLines)

} // namespace KT1

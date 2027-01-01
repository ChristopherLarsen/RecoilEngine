/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Order lines, acknowledgement marks, ETA labels and queue feedback (hud_orderlines.lua, hud_orderribbons.lua,
// hud_queuefeedback.lua; UI-150, UI-153, UI-156, UI-148): the events and the frame's inputs of the draw system OrderLines, whose
// drawing runs here, in the widgets' world call-in, so the layer is theirs.

#include "Game/KT1/Core/HudKit/Format.h"
#include "Game/KT1/Core/HudMarks/MarkHeight.h"
#include "Game/KT1/Core/OrderGeom/DragPreview.h"
#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/OrderGeom/OrderEvents.h"
#include "Game/KT1/Core/OrderGeom/PlayersOrder.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Game/KT1/Draw/OrderLines/OrderLinesPort.h"
#include "Game/KT1/Draw/OrderLines/RibbonPreviewDraw.h"
#include "Game/KT1/Host/DrawOrderReads.h"
#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/Host/DrawShape.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/HudSites.h"
#include "Game/KT1/Host/HudUnitReads.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/Host/ScreenTexts.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Map/Ground.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Textures/NamedTextures.h"
#include "System/SpringMath.h"
#include "System/float4.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <limits>
#include <set>

namespace KT1 {
namespace {

namespace OG = Core::OrderGeom;
namespace M = HudMatch;
namespace U = HudUnits;
using OG::LuaNumber;

constexpr int MAX_UNITS = 300;          // PLACEHOLDER: units whose queues the labels read
constexpr int MAX_UNITS_SITES = 1000;   // PLACEHOLDER: units whose queued sites show
constexpr int MAX_SITES = 32;           // PLACEHOLDER
constexpr float SITE_ALPHA = 0.45f;   // DESIGN
constexpr float SQUARE = 8.0f, HALF = 2.0f;        // DESIGN: elmos a footprint square
constexpr int ETA_EVERY = 15, ETA_MAX = 64;        // DESIGN: frames between two reads of the labels; labels
constexpr float ETA_LIFT = 28.0f, ETA_SIZE = 18.0f, ETA_ALPHA = 1.0f;   // DESIGN: elmos, dp (owner 2027-01-01, item 13: big enough to read)
constexpr float ACK_SIZE = 160.0f * 0.125f;        // DESIGN: elmos, a typed order's symbol
constexpr float MINUTE = 60.0f;         // DESIGN: seconds
constexpr HudDraw::Rgba APPEND = {0.95f, 0.9f, 0.6f, 1.0f};   // PLACEHOLDER (sand)
constexpr const char* ATLAS = "LuaUI/skin/img/hudicons.png";
constexpr float ATLAS_W = 402.0f, ATLAS_H = 452.0f, ATLAS_CELL = 48.0f;   // DESIGN: the HUD icon atlas
constexpr int HOVERED = 0, SELECTED = 1, OTHERS = 2;   // DESIGN: the labels' order

LuaNumber Cos(LuaNumber a) { return math::cos(a); }
LuaNumber Sin(LuaNumber a) { return math::sin(a); }
const OG::SegTrig TRIG{Cos, Sin, math::PI};

struct Screen { float x, y, z; };
Screen ToScreen(const CameraFacts& c, const float3& at) {     // Spring.WorldToScreenCoords
	const float4 p = c.viewProj * float4(at, 1.0f);
	const float3 clip = float3(p) / p.w;
	return {c.viewW * (clip.x + 1.0f) * 0.5f, c.viewH * (clip.y + 1.0f) * 0.5f, (clip.z + 1.0f) * 0.5f};   // DESIGN: CCamera::CalcViewPortCoordinates
}
std::vector<int> Army(const DrawView& view, int most) {
	std::vector<int> out, team;
	const int me = M::MyTeam();
	for (const int t: OG::QueueTeams(me, view.TeamCount(), [&](int t) { return view.TeamsAllied(me, t); })) {
		view.TeamUnits(t, team);
		out.insert(out.end(), team.begin(), team.end());
	}
	const auto& facts = DrawPhases::Facts();
	const auto& hit = facts.Pointer().hit;
	OG::LimitArmy(out, most, hit.kind == RayHit::Unit ? hit.unitId : -1, [&](int unit) { return facts.IsSelected(unit); });
	return out;
}
// width and waypoint clamps use the measured scale at the view's centre (owner review 2026-11-13)
float CentreScale() {
	const auto v = HudKit::ViewSize();
	const int x = static_cast<int>(v.width / HALF), y = static_cast<int>(v.height / HALF);
	const auto p = U::Ground(x, static_cast<int>(v.height) - 1 - y);
	if (!p) return 0.0f;
	const auto& cam = DrawPhases::Facts().Camera();
	const auto a = ToScreen(cam, {p->x, p->y, p->z}), b = ToScreen(cam, {p->x + SQUARE, p->y, p->z});
	const float d = math::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
	constexpr float LEAST = 0.01f;            // DESIGN: pixels
	return d > LEAST ? SQUARE / d : 0.0f;
}
void Shape(int def, int team, float x, float y, float z, int facing = 0) {
	glEnable(GL_DEPTH_TEST);
	glPushMatrix();
	glTranslatef(x, y, z);
	glRotatef(90.0f * static_cast<float>(facing), 0.0f, 1.0f, 0.0f);
	DrawShape::UnitDef(def, team, false, false);
	glPopMatrix();
	glDisable(GL_DEPTH_TEST);
}
void Vertex(const float3& p) { glVertex3f(p.x, p.y, p.z); }

// a build order's unit, or the order's own symbol: an icon of the atlas or a polygon, facing the camera
void OlderMark(const OG::Ack& m, float k) {
	constexpr float RISE = 8.0f, LIFT = 0.6f;     // DESIGN
	const float alpha = 1.0f - k;
	glColor4f(1.0f, 1.0f, 1.0f, alpha);
	if (m.def != 0) {
		Shape(m.def, m.team, m.x, m.y + RISE * k, m.z, m.facing);
		return;
	}
	const auto& cam = DrawPhases::Facts().Camera();
	const float3 r = cam.right * ACK_SIZE, u = cam.up * ACK_SIZE;
	const float3 c(m.x, m.y + ACK_SIZE * (1.0f + LIFT * k), m.z);
	const auto glyph = OG::GlyphOf(m.cmd);
	if (const auto icon = OG::IconOf(glyph)) {
		const float u0 = icon->x / ATLAS_W, v0 = icon->y / ATLAS_H, u1 = (icon->x + ATLAS_CELL) / ATLAS_W, v1 = (icon->y + ATLAS_CELL) / ATLAS_H;
		glEnable(GL_TEXTURE_2D);
		CNamedTextures::Bind(ATLAS);
		glColor4f(1.0f, 1.0f, 1.0f, alpha);
		glBegin(GL_QUADS);
		glTexCoord2f(u0, v0); Vertex(c - r + u);
		glTexCoord2f(u1, v0); Vertex(c + r + u);
		glTexCoord2f(u1, v1); Vertex(c + r - u);
		glTexCoord2f(u0, v1); Vertex(c - r - u);
		glEnd();
		glBindTexture(GL_TEXTURE_2D, 0);
		glDisable(GL_TEXTURE_2D);
		return;
	}
	const auto poly = OG::PolygonOf(glyph, TRIG);
	glBegin(GL_TRIANGLE_FAN);
	Vertex(c);
	for (size_t i = 0; i <= poly.size(); ++i) Vertex(c + r * poly[i % poly.size()][0] + u * poly[i % poly.size()][1]);
	glEnd();
}

static_assert(OG::ID_PICKUP == ::KT1::Core::Orders::CUSTOM_PICKUP);
class HudOrderLines final: public HudKit::Panel {
public:
	HudOrderLines(): Panel(PanelInfo("HudOrderLines", "LuaUI/Widgets/hud_orderlines.lua")) {}

protected:
	HudKit::Entry Doors() const override {
		const std::vector<const char*> view = {"hudOrderLines.off", "hudOrderLines.QueueKey", "hudOrderLines.forceAll", "hudOrderLines.style",
			"stratZoom.ElmosPerPixel", "hudRally"};
		return {-48, {   // DESIGN: the widget's layer
			{"lua", "orderlines", ""},
			{"start", "", "queueon"},
			{"step", "", "", view},
			{"callin", "DrawGenesis", "genesis", view},
			{"callin", "DrawWorld", "drawall", view},
			{"callin", "DrawScreen", "screen", {"hudOrderLines.off"}},
			{"callin", "UnitCommand", "command", {"~8"}},
			{"callin", "CommandNotify", "predict", {"~3"}},
			{"callin", "UnitCmdDone", "queue"},
			{"callin", "UnitIdle", "queue"},
			{"callin", "UnitDestroyed", "gone"},
			{"callin", "UnitCreated", "created"},
			{"callin", "TextCommand", "text"},
			{"shutdown", "", "end"},
			{"api", "hudOrderLines.Ack", "ack"},
			{"api", "hudOrderLines.Order", "order"},
			{"api", "hudOrderLines.Acks", "acks"},
			{"api", "hudOrderLines.Drawn", "drawn"},
			{"api", "hudOrderLines.Legs", "legs"},       // checks: the drawn ribbon instances (UI-153 dev readback)
			{"api", "hudOrderLines.Labels", "labels"},   // checks: the ETA labels
			{"api", "hudOrderLines.Style", "style", {"=", "=", "=", "hudOrderLines.style"}},
			{"api", "hudOrderLines.DrawStyle", "style", {"=", "=", "=", "hudOrderLines.style"}},
			{"api", "hudQueueFeedback.Counts", "counts"},
		}};
	}
	void Update(float dt) override {
		if (auto* port = OrderLinesPort::Get()) {
			port->pending.Age(dt, [port](int unit) { port->Ribbon().Event(unit, false); });
			DragLines(*port, dt);
		}
		if (hidden || ArgBool(OFF) || !ArgBool(HELD)) {
			labels.clear();
			etaRefresh.remaining = 0;
		}
	}
	int Event(const std::string& name) override {
		auto* port = OrderLinesPort::Get();
		if (port == nullptr) return 0;
		if (etaClassic && (name == "command" || name == "queue" || name == "gone")
				&& (Int(0) == etaRefresh.hover || U::Selected(Int(0)))) etaRefresh.remaining = 0;
		if (name == "genesis") {
			const auto in = Inputs();
			port->SetView({true, in.hidden, in.held, in.force, in.style == "classic", OldHues()});
		} else if (name == "world") {
			if (!port->On()) return 0;
			World(*port, Inputs());
			lua_pushboolean(L, true);
			return 1;
		} else if (name == "drawall") {
			if (!port->On()) return 0;
			World(*port, Inputs());
			Queue(*port);
		} else if (name == "screen") DrawText(*port);
		else if (name == "command") Command(*port);
		else if (name == "order") Order(*port);
		else if (name == "predict") Predict(*port);
		else if (name == "queue") port->Ribbon().Event(Int(0), false);
		else if (name == "gone") { port->pending.Forget(Int(0)); port->Ribbon().Event(Int(0), true); }
		else if (name == "created") {
			const auto* def = U::Find(Int(1));
			if (def != nullptr && def->name == "ord_ferry_marker") port->Ribbon().BeaconCreated();
		} else if (name == "queueon") {
			port->QueueOn(true);
			queueOn = true;
		} else if (name == "end") {
			port->pending = {};
			port->QueueOn(false);
			Call("WG.hudOrderLines.End");
			Panel::Command("cmdcolors cmdcolors.txt");
		} else if (name == "ack") Formation();
		else return Query(*port, name);
		return 0;
	}

private:
	struct In { bool hidden = false, held = false, force = false, rally = false; std::string style; float epp = 0.0f; };
	enum Place { OFF, HELD, FORCE, STYLE, EPP, RALLY };   // the pass values' places
	In Inputs() { return {hidden || ArgBool(OFF), ArgBool(HELD), ArgBool(FORCE), ArgBool(RALLY), Style(), ArgNumber(EPP)}; }
	int Int(int i) const { return static_cast<int>(ArgNumber(i)); }
	// the look: the checks' choice, the mod option, the player's, else ribbon; classic while the ribbons cannot draw
	std::string Style() const {
		auto s = ArgString(STYLE);
		if (s.empty()) s = M::ModOption("ui_orderlines");
		if (s.empty()) s = ProfileString("orderlines");
		if (s.empty()) s = "ribbon";
		auto* port = OrderLinesPort::Get();
		return port != nullptr && port->On() && (s == "ribbon" || s == "path") ? s : "classic";
	}
	bool OldHues() const { return ProfileString("orderhues") == "old"; }
	static float Now() { return (static_cast<float>(M::Frame()) + globalRendering->timeOffset) / M::FramesPerSecond(); }   // drawn sim time

	int Query(OrderLinesPort& port, const std::string& name) {
		if (name == "text") {                     // /ringscheme: the two range ring colour schemes, for the owner's review
			if (ArgString(0) != "ringscheme") return 0;
			M::SetConfig("HudRingScheme", M::Config("HudRingScheme") == "0" ? "1" : "0");
			Call("Spring.SendCommands", {std::string("luaui reload")});
			lua_pushboolean(L, true);
		} else if (name == "style") HudKit::PushValue(L, Style());
		else if (name == "drawn") {
			lua_pushinteger(L, lines);
			lua_pushinteger(L, rallies);
			lua_pushinteger(L, port.Ribbon().Preview().RallyCount());   // bug 27: the rally ribbons' instances
			return 3;                             // DESIGN: results
		} else if (name == "legs") {          // UI-153 dev readback: one row per live instance, the 20 floats named
			static const char* const NAMES[20] = {"x0", "y0", "z0", "u0", "x1", "y1", "z1", "u1", "r", "g", "b", "a",
				"width", "kind", "anim", "follow", "leg", "shape", "style", "key"};   // RibbonGeom.h's instance layout
			const auto& inst = port.Ribbon().BookInstances();
			const auto& units = port.Ribbon().BookUnits();
			lua_newtable(L);
			int n = 0;
			for (size_t i = 0; i < inst.size(); ++i) {
				const auto& v = inst[i];
				if (v[12] == 0.0f && v[11] == 0.0f) continue;   // DESIGN: an empty slot (no width, no alpha)
				lua_newtable(L);
				for (int k = 0; k < 20; ++k) { lua_pushnumber(L, v[static_cast<size_t>(k)]); lua_setfield(L, -2, NAMES[k]); }
				lua_pushinteger(L, i < units.size() ? units[i] : -1);
				lua_setfield(L, -2, "unit");
				lua_pushinteger(L, static_cast<int>(i));
				lua_setfield(L, -2, "slot");
				lua_pushinteger(L, i < units.size() ? port.Ribbon().GroupKeyOf(units[i]) : 0);
				lua_setfield(L, -2, "group");   // (slot + 1) of the unit's group, + selected, - normal
				lua_rawseti(L, -2, ++n);
			}
			lua_pushinteger(L, port.Ribbon().HoverKey()); lua_setfield(L, -2, "hoverKey");
			lua_pushinteger(L, port.Ribbon().HoverLeg()); lua_setfield(L, -2, "hoverLeg");
		} else if (name == "labels") {        // UI-153 dev readback: the ETA labels drawn now
			lua_newtable(L);
			int n = 0;
			for (const auto& l: labels) {
				lua_newtable(L);
				lua_pushnumber(L, l.at.x); lua_setfield(L, -2, "x");
				lua_pushnumber(L, l.at.y); lua_setfield(L, -2, "y");
				lua_pushnumber(L, l.at.z); lua_setfield(L, -2, "z");
				lua_pushstring(L, l.text.c_str()); lua_setfield(L, -2, "text");
				lua_rawseti(L, -2, ++n);
			}
		} else if (name == "counts") {
			auto t = std::make_shared<HudKit::Table>();
			t->fields = {{"replaced", static_cast<float>(port.Queue().replaced)}, {"appended", static_cast<float>(port.Queue().appended)}};
			HudKit::PushValue(L, t);
		} else if (name == "acks") {
			lua_newtable(L);
			int i = 0;
			for (const auto& m: book.list) {
				auto t = std::make_shared<HudKit::Table>();
				t->fields = {{"x", m.x}, {"y", m.y}, {"z", m.z}, {"t", m.t}, {"cmd", static_cast<float>(m.cmd)}, {"team", static_cast<float>(m.team)}, {"ground", m.ground}};
				if (m.def != 0) t->fields["def"] = static_cast<float>(m.def);
				HudKit::PushValue(L, t);
				lua_rawseti(L, -2, ++i);          // DESIGN: the table under the row
			}
		} else return 0;
		return 1;
	}

	// ---- events ----
	void Command(OrderLinesPort& port) {          // the call-in: unit, def, team, order, parameters, options, tag, player
		constexpr int TEAM = 2, ORDER = 3, FIRST_PARAMETER = 4;   // DESIGN: argument places
		std::vector<float> params;
		int n = FIRST_PARAMETER;
		while (!ArgNil(n)) params.push_back(ArgNumber(n++));
		const auto last = [&params](int none) {
			if (params.empty()) return none;
			const int v = static_cast<int>(params.back());
			params.pop_back();
			return v;
		};
		const int player = OG::PlayersOrder::Giver(last(-1));
		last(0);                                  // the tag
		const int options = last(0);
		port.Ribbon().Event(Int(0), false);
		if (Int(TEAM) != M::MyTeam()) return;
		if ((options & INTERNAL_ORDER) == 0 || Int(ORDER) == OG::ID_STEP) {
			const int id = OG::VisibleOrder(Int(ORDER), options);
			const auto click = id == CMD_MOVE && params.size() >= 3 ? DrawOrderReads::MoveClick(Int(0), params[0], params[2]) : std::nullopt;
			port.pending.Echo(Int(0), id, params, click);
		}
		if ((options & INTERNAL_ORDER) != 0) return;   // UI-156 G: a rule's own order (the pickup's walk to the transport) is no click
		if (queueOn) QueueOrder(port, Int(0), Int(ORDER), params, (options & SHIFT_KEY) != 0);
		if (!OG::LeavesMark(player, Int(ORDER), OG::FormationCentres::Shared().Answering() || OG::PlayersOrder::Clicked())) return;
		// UI-156 G: the pickup rule takes over a cargo's load onto a transport and gives the transport its pickup order; the
		// click's mark is the load mark on the transport; a transport's own load order the rule took over keeps it on the cargo
		if (Int(ORDER) == ::KT1::Core::Orders::CUSTOM_PICKUP) {
			const auto sel = M::Selection();
			const bool ownClick = std::find(sel.begin(), sel.end(), Int(0)) != sel.end();
			return Acknowledge(port, Int(0), ownClick ? CMD_LOAD_UNITS : CMD_LOAD_ONTO, ownClick ? params : std::vector<float>{static_cast<float>(Int(0))});
		}
		Acknowledge(port, Int(0), Int(ORDER), params);
	}
	// port 11-124: the click's mark shows as the order is given; the sim's echo of it lands on the same mark
	void Predict(OrderLinesPort& port) {          // the call-in: order, parameters, options
		std::vector<float> params;
		for (int n = 1; !ArgNil(n); ++n) params.push_back(ArgNumber(n));
		const int options = params.empty() ? 0 : static_cast<int>(params.back());
		if (!params.empty()) params.pop_back();
		const auto sel = M::Selection();
		if (sel.empty() || ArgNil(0)) return;
		const int id = Int(0);
		Acknowledge(port, sel.front(), id, params);
		const auto family = OG::FamilyOf(id);
		if ((options & INTERNAL_ORDER) != 0 || family == OG::Fam::Default) return; // toggles and queue edits
		if (id != CMD_STOP && (family == OG::Fam::None || (params.size() != 1 && params.size() < 3))) return;
		CommandView cmd;
		cmd.id = id;
		cmd.options = static_cast<uint8_t>(options);
		cmd.nParams = static_cast<int>(params.size());
		std::copy_n(params.begin(), std::min(cmd.nParams, CommandView::PARAMS), cmd.params);
		for (const int unit : sel) {
			if (U::TeamOf(unit) != M::MyTeam()) continue;
			port.pending.Give(unit, cmd, id != CMD_STOP && (options & SHIFT_KEY) != 0);
			port.Ribbon().Event(unit, false);
		}
	}
	void Order(OrderLinesPort& port) {            // an order carried out at once, with a place: unit, order, x, y, z, team
		constexpr int X = 2, TEAM = 5;            // DESIGN: argument places
		if (Int(TEAM) == M::MyTeam()) Acknowledge(port, Int(0), Int(1), {ArgNumber(X), ArgNumber(X + 1), ArgNumber(X + 2)});   // DESIGN: x, y, z
	}
	static bool At(const OrderLinesPort& port, const std::vector<float>& params, float3& out) {
		CommandView c;
		c.nParams = static_cast<int>(params.size());
		for (int i = 0; i < std::min(c.nParams, CommandView::PARAMS); ++i) c.params[i] = params[i];
		return port.Place(c, out);
	}
	void Acknowledge(OrderLinesPort& port, int unit, int cmd, const std::vector<float>& given) {
		const float now = Now();
		if (book.Slot(unit, cmd, now)) return;    // a formation's slot order: the one mark is at the press point
		const auto order = OG::Acknowledged(cmd, given);
		if (!order || order->cmd == OG::ID_RECLAIM) return;   // DESIGN (owner 2026-11-14): no fading mark on a reclaim click
		const auto fam = OG::FamilyOf(order->cmd);
		float3 at;
		if (fam == OG::Fam::None || !At(port, order->params, at)) return;
		// UI-153 R27: a formation slot order given without the press event (a synced formation order) marks the move's
		// centre once, not each slot (book.Same takes the repeats)
		float cx = 0.0f, cz = 0.0f;
		if (order->params.size() >= 3 && OG::FormationCentres::Shared().Centre(unit, order->params[0], order->params[2], cx, cz)) {
			at.x = cx;
			at.z = cz;
			at.y = Core::HudMarks::MarkHeight(CGround::GetHeightReal(cx, cz, false));
		}
		const int facing = order->cmd < 0 && order->params.size() >= 4 ? static_cast<int>(order->params[3]) : 0;
		if (order->cmd < 0 && U::Find(-order->cmd) != nullptr) {
			const auto site = HudSites::Snap(-order->cmd, at.x, at.z, facing);
			at = {site.x, HudSites::DrawHeight(site.def, site.x, site.z), site.z};
		}
		if (book.Same(at.x, at.z, now)) return;
		OG::Ack m{at.x, at.y, at.z, now, fam, order->cmd, std::max(0, -order->cmd), M::MyTeam(), order->params.size() >= 3};   // DESIGN: a place
		m.facing = facing;
		const auto kind = OG::MarkKindOf(order->cmd);
		if (kind == OG::MarkKind::Move || kind == OG::MarkKind::AMove) {   // the chevron points away from the selected units' centre
			std::vector<std::array<LuaNumber, 2>> from;
			UnitStatus us;
			for (const int u: M::Selection()) if (port.View()->Status(u, us)) from.push_back({us.pos.x, us.pos.z});
			if (from.empty() && port.View()->Status(unit, us)) from.push_back({us.pos.x, us.pos.z});
			OG::Direction(from, m);
		}
		book.list.push_back(m);
	}
	void Formation() {                            // order, x, y, z, team, the units: one mark at the press point
		constexpr int X = 1, TEAM = 4, UNITS = 5; // DESIGN: argument places
		if (Int(TEAM) != M::MyTeam()) return;     // ENEMY-ORDERS: another team's formation leaves no mark
		const float now = Now();
		auto fam = OG::FamilyOf(Int(0));
		if (fam == OG::Fam::None) fam = OG::Fam::Movement;
		book.list.push_back({ArgNumber(X), ArgNumber(X + 1), ArgNumber(X + 2), now, fam, Int(0), 0, Int(TEAM)});   // DESIGN: x, y, z
		for (int i = UNITS; !ArgNil(i); ++i) book.formed[Int(i)] = now;
	}
	void QueueOrder(OrderLinesPort& port, int unit, int cmd, const std::vector<float>& params, bool shift) {
		static const std::set<std::string> STATES = {"FIRE_STATE", "MOVE_STATE", "REPEAT", "ONOFF", "CLOAK", "TRAJECTORY", "IDLEMODE", "INSERT", "REMOVE"};
		if (STATES.contains(U::CommandName(cmd))) return;   // state toggles and queue edits replace nothing
		float3 at;
		const bool has = shift && cmd >= 0 && At(port, params, at);
		const int queued = has ? static_cast<int>(U::Orders(L, unit).size()) : 0;
		port.Queue().Command(unit, shift, cmd < 0, has, {at.x, at.y, at.z}, queued, static_cast<float>(M::Frame()) / M::FramesPerSecond());
	}

	// bug 26: while a waypoint is dragged (and while its drop reads back) the lines of every list holding it are read again
	// whenever the point moves, so the legs into and out of it follow the pointer
	void DragLines(OrderLinesPort& port, float dt) {
		auto& drag = Core::OrderGeom::TheDragPreview();
		drag.Age(dt);
		if (drag.Revision() == dragRevision) return;
		dragRevision = drag.Revision();
		for (const int u: drag.Units()) port.Ribbon().Event(u, false);
		for (const int u: drag.LastUnits()) port.Ribbon().Event(u, false);
		if (drag.Ferries()) port.Ribbon().BeaconCreated();
	}

	// ---- drawing, in the widgets' call-ins ----
	void World(OrderLinesPort& port, const In& in) {
		lines = rallies = 0;
		if (in.hidden) {
			labels.clear();
			etaRefresh.remaining = 0;
			port.DrawMarks({});
			port.Ribbon().Preview().RallyHidden();
			return;
		}
		if (in.style == "classic") fresh = true;
		else Ribbons(port, in);
		port.Ribbon().Preview().RallyFrame(port.Ribbon(), *port.View(), DrawPhases::Facts(), RibbonInputs(in));   // bug 27
		Labels(port, in);
		glDisable(GL_DEPTH_TEST);
		glLineWidth(2.0f);                        // DESIGN: the widget's
		if (in.held) Sites(port);
		Marks(port);
		glLineWidth(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}
	void Ribbons(OrderLinesPort& port, const In& in) {
		const OrderLinesRibbons::Inputs r = RibbonInputs(in);
		fresh = port.Ribbon().Draw(*port.View(), DrawPhases::Facts(), r) < 0;
		if (fresh) return;
		port.Ribbon().Preview().MoveFrame(port.Ribbon(), *port.View(), DrawPhases::Facts(), r);
		lines = port.Ribbon().Lines();
		rallies = port.Ribbon().Rallies();
	}
	OrderLinesRibbons::Inputs RibbonInputs(const In& in) {
		OrderLinesRibbons::Inputs r;
		r.pathLook = in.style == "path";
		r.oldHues = OldHues();
		r.width = ProfileNumber("orderwidth", 1.0f);
		r.opacity = ProfileNumber("orderopacity", 1.0f);
		r.anim = ProfileNumber("orderanim", 1.0f);
		r.time = ProfileIs("reducemotion", true) ? 0.0f : Now();
		r.epp = in.epp;
		r.lepp = CentreScale();
		r.viewH = HudKit::ViewSize().height;
		r.rallyMarkers = !in.rally;
		r.shadows = std::atoi(M::Config("Shadows").c_str()) > 0;
		r.shown = in.held || in.force;
		r.fresh = fresh;
		r.queue = in.held;
		r.previewCommand.version = 2;             // DESIGN: the inputs' version
		r.drawPathPreview = ProfileIs("drawpathpreview", true);      // PARITY:ui_DrawPathPreview, off unless chosen
		r.pathPreview = ProfileIs("pathpreview", true);              // PARITY:ui_PathPreview, off unless chosen
		if (r.drawPathPreview && r.queue) {
			// the line's look is the right button's order: Move while an order is armed, else the default order under the pointer
			const auto plain = U::ActiveId() ? std::optional<int>{} : Input::DefaultCommand();
			r.previewCommand.handed = plain.value_or(CMD_MOVE);
			const auto sel = M::Selection();
			r.previewSelection.assign(sel.begin(), sel.end());
		}
		return r;
	}
	// UI-153 v6 R13: a queued build order shows the structure at its site, translucent; bug 29 (owner 2026-12-26): no footprint box
	void Sites(OrderLinesPort& port) {
		// The site panel already draws snapped, oriented models and
		// footprints once per shared queue site, excluding work in progress.
		const auto* sites = Registry::Get().Find("HudBuildSites");
		if (sites != nullptr && sites->Enabled() && sites->SwitchMode() == Rule::Mode::On) return;
		const auto& view = *port.View();
		port.Entries(view, Army(view, MAX_UNITS_SITES), entries);
		int drawn = 0;
		for (const auto& e: entries) {
			for (const auto& l: e.legs) {
				UnitDefView def;
				if (l.id >= 0 || !view.UnitDefInfo(-l.id, def)) continue;
				if (drawn++ >= MAX_SITES) return;
				glColor4f(1.0f, 1.0f, 1.0f, SITE_ALPHA);
				Shape(-l.id, M::MyTeam(), l.x, HudSites::DrawHeight(-l.id, l.x, l.z), l.z);
			}
		}
	}
	// INT-54, UI-156: the acknowledgement marks, newest first; older kinds and build orders draw here
	void Marks(OrderLinesPort& port) {
		const float now = Now();
		const auto& values = port.MarkValues();
		std::vector<OrderLinesLua::Mark> marks;
		for (int i = static_cast<int>(book.list.size()) - 1; i >= 0; --i) {
			auto& m = book.list[i];
			if (!m.drawn) {                       // UI-156 R4: the first drawn frame is full strength, however late it comes
				m.t = now;
				m.drawn = true;
			}
			const float age = now - m.t;
			const auto kind = m.def != 0 ? OG::AckKind::None : OG::AckKindOf(m.cmd, m.ground, values);
			const float life = m.def != 0 ? OG::BUILD_LIFE : OG::AckLife(kind, values);
			if (age > life) book.list.erase(book.list.begin() + i);
			else if (kind == OG::AckKind::None) {
				if (!marks.empty() && port.DrawMarks(marks) > 0) {   // the marks so far first, in the list's order
					glDisable(GL_DEPTH_TEST);
					glLineWidth(1.0f);
					glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
				}
				marks.clear();
				OlderMark(m, age / life);
			} else if (OG::AckFrame f; OG::FrameAt(kind, age, values, f)) {
				marks.push_back({m.x, m.y, m.z, f.alpha, f.scale, m.dx, m.dz, kind, m.hasDir, !DrawSight::PosSeen(m.x, std::max(m.y, 0.0f), m.z)});
			}
		}
		port.DrawMarks(marks);
	}
	static void Queue(OrderLinesPort& port) {
		glDisable(GL_DEPTH_TEST);
		port.DrawQueue(Now());
		glLineWidth(1.0f);
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	}

	// item 12 (Option ordereta): above each waypoint the time to reach it, minutes and seconds; above the building in work the
	// time until it stands (playtest 1291 item 13)
	struct Label { float3 at; std::string text; };
	struct Ranked { OG::Group group; int rank; };
	std::vector<Ranked> Ranks(std::vector<OG::Group> groups, int hover) const {
		std::vector<Ranked> list;
		for (auto& g: groups) {
			int rank = OTHERS;
			for (const int i: g.members) {
				if (entries[i].unit == hover) rank = HOVERED;
				else if (rank == OTHERS && DrawPhases::Facts().IsSelected(entries[i].unit)) rank = SELECTED;
			}
			list.push_back({std::move(g), rank});
		}
		std::stable_sort(list.begin(), list.end(), [](const Ranked& a, const Ranked& b) { return a.rank < b.rank; });
		return list;
	}
	void Labels(OrderLinesPort& port, const In& in) {
		const auto& facts = DrawPhases::Facts();
		const auto& hit = facts.Pointer().hit;
		const int hover = hit.kind == RayHit::Unit ? hit.unitId : -1;
		const bool classic = in.style == "classic";
		const bool visible = in.held && !ProfileIs("ordereta", false) && (classic || !fresh);
		const auto revision = classic ? 0u : port.Ribbon().WaypointRevision();
		if (revision != etaRevision || classic != etaClassic) etaRefresh.remaining = 0;
		etaRevision = revision;
		etaClassic = classic;
		if (!visible) labels.clear();
		if (!etaRefresh.Due(visible, facts.SelectionChanges(), hover, ETA_EVERY)) return;
		labels.clear();
		const auto& view = *port.View();
		if (classic) port.Entries(view, Army(view, MAX_UNITS), entries);
		auto groups = classic ? OG::Groups(entries) : port.Ribbon().LabelGroups(view, facts, entries, hover);
		for (const auto& [g, rank]: Ranks(std::move(groups), hover)) {
			if (rank == OTHERS || g.leader < 0 || entries[g.leader].factory) continue;   // UI-153 v10 R18: an unselected unit's line has no labels (R9)
			std::vector<OG::Pt> pts = {g.n == 1 ? OG::Pt{entries[g.members[0]].x, entries[g.members[0]].z} : OG::Pt{g.x, g.z}};
			float speed = std::numeric_limits<float>::max(), power = 0.0f;
			for (const int i: g.members) {
				UnitStatus us;
				UnitDefView def;
				const bool known = view.Status(entries[i].unit, us) && view.UnitDefInfo(us.defId, def);
				speed = std::min(speed, known ? def.speed : 0.0f);
				if (known) power += def.buildSpeed;
			}
			std::optional<float> inWork;          // the first building, begun: its seconds to go
			for (const auto& l: g.legs) {
				OG::Pt point{l.x, l.z};
				if (UnitDefView built; l.id < 0 && power > 0.0f && view.UnitDefInfo(-l.id, built)) {
					point.workSeconds = built.buildTime / power;
					UnitStatus site;
					if (pts.size() == 1 && view.Status(HudSites::Started(L, {l.x, l.y, l.z, -l.id}), site) && site.hasBuild) {
						inWork = point.workSeconds *= 1.0f - std::clamp(site.buildProgress, 0.0f, 1.0f);
					}
				}
				pts.push_back(point);
			}
			const auto eta = OG::Eta(pts, speed);
			for (size_t i = 0; i < eta.size(); ++i) {
				if (static_cast<int>(labels.size()) >= ETA_MAX) return;
				const auto& l = g.legs[i];
				const float t = i == 0 && inWork ? *inWork : eta[i];
				labels.push_back({{l.x, Core::HudMarks::MarkHeight(view.GroundHeight(l.x, l.z)) + ETA_LIFT, l.z},
					Core::HudKit::Fmt("%d:%02d", static_cast<int>(t / MINUTE), static_cast<int>(std::fmod(t, MINUTE)))});
			}
		}
	}
	void DrawText(OrderLinesPort& port) {
		ScreenTexts::times.clear();
		if (!port.On()) return;
		const auto& cam = DrawPhases::Facts().Camera();
		if (!hidden && !ArgBool(OFF)) {
			constexpr float UNDER_LINE = 0.25f;   // DESIGN: of the size, room under the line of writing
			const float size = ETA_SIZE * HudKit::DpRatio();   // in the interface's measure: fixed pixels were unreadable at 5120x2880
			for (const auto& l: labels) {
				const auto p = ToScreen(cam, l.at);
				if (!(p.z < 1.0f)) continue;
				HudDraw::Text(l.text, p.x, p.y, size, {1.0f, 1.0f, 1.0f, ETA_ALPHA}, HudDraw::Align::Centre);
				const float half = HudDraw::TextWidth(l.text) * size * 0.5f;
				ScreenTexts::times.push_back({p.x - half, p.y - UNDER_LINE * size, p.x + half, p.y + size});
			}
		}
		if (queueOn) {                            // the appended orders' places in the queue
			constexpr float RIGHT = 10.0f, UP = 8.0f, CLIMB = 14.0f, SIZE = 14.0f;   // DESIGN: pixels
			const float now = Now(), s = Scale();
			const auto& q = port.Queue();
			for (const auto& a: q.appends) {
				const float f = (now - a.t) / q.look.appendS;
				if (f >= 1.0f) continue;
				const auto p = ToScreen(cam, {a.x, a.y, a.z});
				HudDraw::Text("+" + std::to_string(a.n), p.x + RIGHT * s, p.y + (UP + CLIMB * f) * s, SIZE * s, {APPEND.r, APPEND.g, APPEND.b, 1.0f - f});
			}
		}
		HudDraw::End();
	}

	static constexpr int SHIFT_KEY = 32;          // DESIGN: the engine's queue option bit
	OG::AckBook book;
	std::vector<OG::Entry> entries;
	std::vector<Label> labels;
	bool fresh = true, queueOn = false;
	int lines = 0, rallies = 0;
	unsigned dragRevision = 0;            // bug 26: the drag preview's revision last seen
	OG::EtaRefresh etaRefresh;
	unsigned etaRevision = 0;
	bool etaClassic = false;
};

} // namespace

KT1_REGISTER_SYSTEM(HudOrderLines, 8014, HudOrderLines)

} // namespace KT1

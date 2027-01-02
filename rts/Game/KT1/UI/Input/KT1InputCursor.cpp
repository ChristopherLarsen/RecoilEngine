/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The cursor set (code/LuaUI/Widgets/hud_cursor.lua; UI-SPEC 6.3 INT-32/33, UI-143): our images in every engine cursor slot, the
// cursor the state under the pointer asks for, and what the pointer is over (WG.hudCursor.Hover).

#include "InputPanel.h"

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Front/OptionChoices.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/Input/Cursor.h"
#include "Game/KT1/Core/Input/CursorArt.h"
#include "Game/KT1/Core/Input/Queue.h"
#include "Game/KT1/Core/Input/Split.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudDraw.h"
#include "Game/KT1/Host/HudMarks.h"
#include "Game/KT1/Host/InputWorld.h"
#include "Game/KT1/KT1Register.h"
#include "Game/UI/MouseHandler.h"
#include "System/Config/ConfigHandler.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Sim/Misc/GlobalSynced.h"

#include <map>

namespace KT1 {
namespace {

namespace I = Core::Input;
namespace M = HudMatch;
namespace U = HudUnits;

constexpr char NAME[] = "InputCursor";
constexpr float SLACK = 1.2f, PICK = 48.0f;                // PLACEHOLDER: shield bubble share; elmos
constexpr int HOPS = 4;                   // PLACEHOLDER: transports inside transports
constexpr float BOX = 26.0f;                               // PLACEHOLDER (playtest): dp, only where the icon set draws no icon for the unit
constexpr HudDraw::Rgba OUTLINE{0.88f, 0.95f, 1.0f, 0.9f}; // DESIGN

struct Pair { const char* slot; const char* kind; };
// engine cursor file -> our kind; every image has its hot spot at the centre
constexpr Pair FILES[] = {{"cursornormal", "normal"}, {"cursornumber", "normal"}, {"cursormove", "move"}, {"cursorgather", "move"}, {"cursorcentroid", "move"},
	{"cursorattack", "attack_red"}, {"cursorareaattack", "attack_ground_red"}, {"cursormanfire", "attack_red"}, {"cursordgun", "attack_red"}, {"cursorfight", "fight"},
	{"cursorattackbad", "notallowed"}, {"cursorselfd", "notallowed"}, {"cursorbuildgood", "normal"}, {"cursorbuildbad", "normal"}, {"cursorreclamate", "reclaim"},
	{"cursorrepair", "repair"}, {"cursorrestore", "repair"}, {"cursorrevive", "repair"}, {"cursorpatrol", "patrol"}, {"cursordefend", "guard"}, {"cursorcapture", "capture"},
	{"cursorpickup", "load"}, {"cursorunload", "unload"}, {"cursorwait", "busy"}, {"cursortime", "busy"}, {"cursordwatch", "busy"}};
// engine cursor names the orders use
constexpr Pair NAMES[] = {{"Normal", "normal"}, {"Move", "move"}, {"Attack", "attack_red"}, {"Area attack", "attack_ground_red"}, {"DGun", "attack_red"}, {"Fight", "fight"},
	{"AttackBad", "notallowed"}, {"BuildGood", "normal"}, {"BuildBad", "normal"}, {"Reclaim", "reclaim"}, {"Repair", "repair"}, {"Restore", "repair"}, {"Resurrect", "repair"},
	{"Patrol", "patrol"}, {"Guard", "guard"}, {"Capture", "capture"}, {"Load units", "load"}, {"Unload units", "unload"}, {"Wait", "busy"}, {"TimeWait", "busy"},
	{"DeathWait", "busy"}, {"SelfD", "notallowed"}, {"Gather", "move"}, {"Centroid", "move"}};
constexpr const char* OWN[] = {"select", "attack_ground_red", "reclaim_unavailable", "shot_kill", "shot_nokill", "shot_unknown", "reticle_red", "reticle_b_red", "buildline",
	"buildline_bad", "guard_ally", "repair_ally", "grab", "waypoint_hover", "waypoint_drag", "draw", "erase", "ping", "busy", "notallowed", "scroll_n", "scroll_ne", "scroll_e",
	"scroll_se", "scroll_s", "scroll_sw", "scroll_w", "scroll_nw",
	"sacrifice", "ferry", "teleport"};   // UI23: their own slots (CUR-014, CUR-022, CUR-023); a stand-in image until the art comes (Core/Input/CursorArt.h)
// an armed order's action -> its cursor
constexpr Pair ACTIONS[] = {{"missilelaunch", "SpReticleRed"}, {"strategiclaunch", "SpReticleRed"}, {"sacrifice", "SpSacrifice"}, {"dock", "SpGuardAlly"}, {"callcarrier", "SpGuardAlly"}, {"ferry", "SpFerry"}, {"cmd_teleport", "SpTeleport"}};   // UI-T6: the ferry order takes a friendly beacon target; UI23: sacrifice, ferry and teleport have their own

constexpr int DOTS = 6;                                  // DESIGN: the aid's dots, and half their size in pixels
constexpr float DOT = 1.5f, END_DOT = 3.0f;
const HudDraw::Rgba WET{0.45f, 0.75f, 1.0f, 0.9f};        // DESIGN
const HudDraw::Rgba HIGH{1.0f, 0.85f, 0.4f, 0.9f};        // DESIGN
// DESIGN: the blast rings: red means harm (docs/ui/RANGE-RING-COLOURS.md, E8322A); elmos over the ground, depth bias
const HudDraw::Rgba BLAST{0.91f, 0.196f, 0.165f, 0.95f}, BLAST_EDGE{0.0f, 0.0f, 0.0f, 0.55f}, NO_EDGE{0.0f, 0.0f, 0.0f, 0.0f};
constexpr float BLAST_LIFT = 1.5f, BLAST_OFFSET = -4.0f;
constexpr float TURN = 6.2831853f;
constexpr float JUMP_X = 24.0f, JUMP_Y = 8.0f, JUMP_SIZE = 16.0f;   // PLACEHOLDER: pixels, the jump readout's place and size
// PARITY: lua.nx2:lua/ui/controls/reticles/teleport.lua:39-55: 19 px icons, 4 px from the pointer and between the lines, text 2 px on
constexpr float ICON = 19.0f, ICON_GAP = 4.0f, TEXT_GAP = 2.0f;
const HudDraw::Rgba ENERGY{0.969f, 0.780f, 0.059f, 1.0f}, WHITE{1.0f, 1.0f, 1.0f, 1.0f};   // PARITY: fff7c70f, economy_mini's energy
constexpr int UPGRADE_ORDER = 39300;                      // DESIGN (order id), as UI/HudBuild

class InputCursor final: public InputPanel {
public:
	InputCursor(): InputPanel(PanelInfo(NAME, "LuaUI/input/input_cursor.lua (hud_cursor)")) {}

protected:
	HudKit::Entry Doors() const override {
		if (SwitchMode() != Mode::On) return {};
		return {-15, {                    // DESIGN: the widget's layer
			{"step", "", "", {"hudCursor.forced", "hudCursor.mode", "hudQueueEdit.Dragging", "hudQueueEdit.Hovering", "hudQueueEdit.PatrolDrop"}},
			{"start", "", "apply"},
			{"on", "options", "apply"},
			{"callin", "CommandNotify", "order", {"~3"}},
			{"callin", "DrawScreen", "draw"},
			{"callin", "DrawWorldPreUnit", "blast"},
			{"api", "hudCursor.Apply", "force"},
			{"api", "hudCursor.Restore", "restore"},
			{"api", "hudCursor.Hover", "hover"},
			{"api", "hudCursor.HoverMark", "mark"},
		}};
	}
	// leaf 17-063: the hardware cursor and clip-to-window options, put on the engine's HardwareCursor setting and window input grab
	void SyncDevice() {
		const bool hw = ProfileIs("hwcursor", true), clip = ProfileIs("cursorclip", true);
		if (hw != hwOn) {
			hwOn = hw;
			mouse->ToggleHwCursor(hw);
			configHandler->Set("HardwareCursor", hw);
		}
		if (clip != clipOn) {
			clipOn = clip;
			globalRendering->SetWindowInputGrabbing(clip);
		}
	}
	void Taken() override {
		size = 0;
		mark.reset();
		rows.clear();
		attackPointer = false;
		hold = {};
		ReadShot();
		ReadJump();
	}
	void Update(float) override {
		CaptureTest();
		constexpr int MODE = 1, DRAGGING = 2, HOVERING = 3, PATROL_DROP = 4;                    // DESIGN: pass places
		if (size != Wanted()) Apply(false);
		SyncDevice();
		mark.reset();
		attackPointer = false;
		I::CursorFacts s;
		s.forced = ArgString(0);
		const bool mode = !ArgNil(MODE);
		s.ping = mode && ArgString(MODE) == "ping";
		s.forceFight = s.forced.empty() && !mode && Forced();
		HoldArmed(s.forceFight);
		if (s.forced.empty() && !mode && HudKit::OverHud()) return;
		const auto m = Input::Mouse();
		s.middle = m.middle;
		s.left = m.left;
		const auto active = U::ActiveId();
		s.active = active;
		if (s.forced.empty() && !mode && !m.middle) {
			s.wpDrag = ArgBool(DRAGGING);
			s.wpHover = !m.left && active.value_or(0) == 0 && ArgBool(HOVERING);
			s.wpPatrol = (s.wpDrag || !m.left) && ArgBool(PATROL_DROP);   // the queue's door knows which orders can be armed
			if (s.wpHover) s.active.reset();
			Gather(s, m, active);
		}
		const auto name = I::PickCursor(s);
		attackPointer = name == "Attack" && !active;
		if (name.empty()) return;
		const bool whole = !s.forced.empty() || name == "Normal" || name == "Fight" || name == "Attack" || name == "Move" || name == "Patrol" || name == "Reclaim" || name.starts_with("Sp");
		Call("Spring.SetMouseCursor", {whole ? name : I::CursorName(name)});
	}
	int Event(const std::string& name) override {
		if (name == "hover") {
			const auto& [kind, id] = Over();
			if (kind == I::HoverKind::None) return 0;
			lua_pushstring(L, kind == I::HoverKind::Unit ? "unit" : kind == I::HoverKind::Contact ? "contact" : "feature");
			lua_pushnumber(L, id);
			return 2;                      // DESIGN: results
		}
		if (name == "mark") {
			if (!mark) return 0;
			lua_pushnumber(L, mark->id);
			return 1;
		}
		if (name == "order") return Answer(Order());
		if (name == "apply") Apply(false);
		else if (name == "force") Apply(true);
		else if (name == "restore") {
			for (const auto& f: FILES) Call("Spring.ReplaceMouseCursor", {std::string(f.slot), std::string(f.slot), std::string(f.slot) == "cursornormal"});
			size = 0;
		} else if (name == "draw") Draw();
		else if (name == "blast") Blast();
		return 0;
	}

private:
	void HoldArmed(bool forced) {          // DS-000219: a click while Alt forces attack-move must not give the armed order
		const auto act = hold.Step(forced, U::ActiveId());
		if (act == I::ForcedHold::Act::Clear) Input::Disarm();
		if (act != I::ForcedHold::Act::Restore) return;
		for (const auto& b: U::ActiveButtons()) if (b.id == *hold.held && !b.disabled) return U::Arm(b.index);
	}

	struct Mark { int id = 0; bool box = false; };         // box: an icon or a radar blip

	int Wanted() const { return I::CursorSize(HudKit::ViewSize().height, Scale()); }
	void Apply(bool force) {
		const int want = Wanted();
		if (want == size && !force) return;
		size = want;
		const auto file = [&](const char* kind) { return "sp_" + std::string(kind) + "_" + std::to_string(size); };
		for (const auto& f: FILES) Call("Spring.ReplaceMouseCursor", {std::string(f.slot), file(f.kind), false});
		for (const auto& n: NAMES) Call("Spring.AssignMouseCursor", {std::string(n.slot), file(n.kind), true, false});
		for (const char* kind: OWN) Call("Spring.AssignMouseCursor", {I::CursorName(kind), file(kind), true, false});
		for (const char* kind: I::HOVER_KINDS) Call("Spring.AssignMouseCursor", {I::CursorName(kind), file(kind), true, false});
	}
	void ReadShot() {                      // gamedata/cmd_values.lua shot
		shot.reset();
		const auto* table = HudData::Table("gamedata/cmd_values");
		const auto* t = table == nullptr ? nullptr : table->Find("shot");
		if (t == nullptr) return;
		const auto num = [&](const char* key) {
			const auto* n = t->Find(key);
			return n == nullptr ? 0.0f : std::strtof(n->text.c_str(), nullptr);
		};
		shot = I::ShotValues{num("vs_structure"), num("vs_command"), num("energy_fraction"), num("energy_per_damage"), num("dmg_min"), num("dmg_max"), num("min_stored")};
	}

	// ---- what the pointer is over: nothing under fog, a contact never its real unit, cargo as its transport ----
	struct Under { I::HoverKind kind = I::HoverKind::None; int id = 0; };
	const Under& Over() {
		if (hoverFrame != globalRendering->drawFrame) {
			hoverFrame = globalRendering->drawFrame;
			over = Resolve();
		}
		return over;
	}
	Under Resolve() const {
		if (HudKit::OverHud()) return {};
		const auto m = Input::Mouse();
		const auto t = Input::TraceAt(m.x, m.y);
		if (t.kind == Input::Hit::Feature) {
			const auto p = Input::FeaturePlace(L, t.id);
			if (M::FullView() || (p && Input::PosInLos(L, p->x, p->y, p->z))) return {I::HoverKind::Feature, t.id};
			return {};
		}
		if (t.kind != Input::Hit::Unit) return {};
		int id = t.id;
		if (Input::ShieldUp(L, id)) {      // the ray stopped at a bubble: the unit really under the pointer
			const auto g = Input::GroundAt(m.x, m.y);
			const auto p = HudSites::Place(L, id);
			if (g && p && I::BubbleOnly(g->x - p->x, g->z - p->z, Input::RadiusOf(id), SLACK)) {
				const auto near = Near(m, *g, id);
				if (!near) return {};
				id = *near;
			}
		}
		id = Input::Carrier(id, HOPS);
		const auto sight = Input::SightOf(id);
		const auto kind = I::Classify({Input::Carried(id), M::FullView(), Input::Allied(id), sight.los, sight.radar, Input::Cloaked(id)});
		return {kind, id};
	}
	std::optional<int> Near(const Input::Pointer& m, const U::Spot& g, int skip) const {
		std::optional<int> best;
		float least = 0.0f;
		for (const int u: Input::UnitsNear(L, g.x, g.z, PICK)) {
			const auto p = u == skip ? std::nullopt : HudSites::Place(L, u);
			if (!p) continue;
			const auto at = HudSites::OnScreen(p->x, p->y, p->z);
			const float d = SquareTo(at.x, at.y, m.x, m.y);
			if (best && d >= least) continue;
			best = u;
			least = d;
		}
		return best;
	}

	// true, false ("not allowed"), nothing: the armed order over the thing
	std::optional<bool> Valid(int cmd, int type, I::HoverKind kind, int id) const {
		I::TargetFacts t;
		t.kind = kind;
		if (kind == I::HoverKind::Feature) t.featureReclaimable = Input::FeatureReclaimable(id);
		else if (kind == I::HoverKind::Unit) {
			const int def = U::Seen(id).def;
			const auto* d = U::Find(def);
			const auto off = [&](const char* key) { return d != nullptr && d->Param(key) == "0"; };
			t.allied = Input::Allied(id);
			t.own = Input::Own(id);
			t.hasDef = Input::TargetDef(def, t.repairable, t.reclaimable, t.capturable);
			t.ecoReclaimable = !off("eco_reclaimable");
			t.airborne = cmd == Input::RECLAIM && Input::NoReclaimInAir(id);
			const auto selected = M::Selection();
			t.self = cmd == Input::RECLAIM && selected.size() == 1 && selected.front() == id;         // ECO-019 R3
			if (cmd == Input::LOAD) for (const int u: selected) t.canLoad = t.canLoad || (u != id && Input::CanLoad(u, def));
			if (cmd == Input::CAPTURE && (off("eco_capturable") || U::Seen(id).beingBuilt)) return false;   // ECO-010 case E; DS-000115: no capture of a nanoframe
			if (cmd == Input::ATTACK && !t.allied && std::none_of(selected.begin(), selected.end(), [id](int u) { return Input::CanAttack(u, id); }))
				return false;                                                                          // port 17-157
		}
		return I::ValidTarget(cmd, {Input::ATTACK, Input::MANUALFIRE, Input::CAPTURE, Input::RECLAIM, Input::REPAIR, Input::LOAD}, t, Input::UnitCommand(type));
	}
	void Gather(I::CursorFacts& s, const Input::Pointer& m, std::optional<int> active) {
		const auto [kind, id] = Over();
		const bool unit = kind == I::HoverKind::Unit;
		if (unit) mark = Mark{id, Input::Icon(id)};
		else if (kind == I::HoverKind::Contact) mark = Mark{id, true};
		const auto keys = U::Keys();
		s.alt = keys.alt;
		s.ctrl = keys.ctrl;
		if (active && *active > 0) return Armed(s, *active, kind, id);
		if (active) return;
		s.hover = unit || kind == I::HoverKind::Contact;
		const bool enemy = s.hover && !M::FullView() && !(unit && Input::Allied(id));
		const auto smart = Input::DefaultCommand();
		s.altFight = keys.alt && I::AltCursor(keys.alt, keys.ctrl, !M::Selection().empty(), I::NoOrder(smart), AltMove(m.x, m.y));
		s.move = smart == Input::MOVE || smart == Input::STOP;   // PARITY (UI2a): Stop is no order, never the stop pointer
		s.hostile = enemy && smart == Input::ATTACK;
		if (s.hostile) s.valid = Valid(Input::ATTACK, -1, kind, id);
		s.reclaim = kind == I::HoverKind::Feature && smart == Input::RECLAIM;
		if (s.reclaim) s.reclaimFar = ReclaimFar();
		if (smart && !s.hostile && !s.reclaim) {   // audit-order-cursors: capture, reclaim, repair, guard, transport on hover
			if (*smart == Input::RECLAIM) s.reclaimFar = ReclaimFar();
			s.hoverOrder = I::HoverOrderCursor(*smart, s.reclaimFar);
		}
	}
	void Armed(I::CursorFacts& s, int cmd, I::HoverKind kind, int id) {
		int type = -1;
		for (const auto& b: U::ActiveButtons()) if (b.id == cmd) {
			type = b.type;
			for (const auto& a: ACTIONS) if (b.action == a.slot) s.actionKind = a.kind;
			break;
		}
		s.valid = Valid(cmd, type, kind, id);
		if (cmd == Input::RECLAIM) s.reclaimFar = ReclaimFar();
		if (cmd == Input::MANUALFIRE) {    // UI-143 v5 G
			auto target = I::ShotTarget::None;
			const auto seen = kind == I::HoverKind::Unit && !Input::Allied(id) ? U::Seen(id) : U::Facts{};
			if (const auto* d = seen.valid ? U::Find(seen.def) : nullptr)
				target = d->CommandUnit() ? I::ShotTarget::Command : d->Structure() ? I::ShotTarget::Structure : I::ShotTarget::Mobile;
			const auto energy = M::Resources(L, M::MyTeam(), false);
			s.shot = I::ShotCursor(shot ? &*shot : nullptr, energy ? std::optional<float>(energy->current) : std::nullopt, target, seen.health);
		}
		s.groundAttack = kind == I::HoverKind::None && (cmd == Input::ATTACK || cmd == Input::AREA_ATTACK || cmd == Input::MANUALFIRE);
	}

	// an order on cargo goes to its transport; a capture that the rules will refuse says so
	bool ReclaimFar() const {
		const float limit = ProfileNumber("reclaimzoom", I::RECLAIM_FAR_ZOOM);
		if (limit <= 0.0f) return false;
		const auto cam = M::CameraState();
		const auto zoom = cam.state.find("zoom");
		if (cam.name == "kardashev" && zoom != cam.state.end()) return I::ReclaimTooFar(zoom->second, limit);
		const auto c = Input::CameraPosition();
		return c.y - std::max(0.0f, U::Height(c.x, c.z)) > I::RECLAIM_FAR_HEIGHT * limit / I::RECLAIM_FAR_ZOOM;
	}
	bool Order() {
		constexpr int ALL = 3;             // DESIGN: the order, one target, the options
		if (Args() >= 1 && static_cast<int>(ArgNumber(0)) == Input::RECLAIM && ReclaimFar()) {   // 19-071: refused zoomed far out
			Call("WG.hudAlerts.Raise", {std::string("refused"), std::string("attack"), HudData::T("hud.order.reclaim_far"), std::string("caution")});
			return true;
		}
		if (Args() != ALL) return false;
		const int cmd = static_cast<int>(ArgNumber(0)), target = static_cast<int>(ArgNumber(1));
		if (target < 0 || target >= Input::MaxUnits() || !U::Valid(target)) return false;
		if (Input::Carried(target)) {
			Input::Give(L, M::Selection(), cmd, {static_cast<float>(Input::Carrier(target, HOPS))}, static_cast<unsigned char>(ArgNumber(2)));   // DESIGN: argument place
			return true;
		}
		if (cmd == Input::GUARD && CopyAssist(target, static_cast<unsigned char>(ArgNumber(2)))) return true;
		if (cmd == Input::GUARD || cmd == Input::REPAIR) {
			const bool start = cmd == Input::GUARD && Upgrade(target);
			Unpause(target, start);
			if (start) U::Give(L, {target}, UPGRADE_ORDER);
		}
		if (cmd == Input::CAPTURE && U::Seen(target).def > 0 && Valid(cmd, -1, I::HoverKind::Unit, target) == false)
			Call("WG.hudAlerts.Raise", {std::string("refused"), std::string("attack"), std::string("Cannot be captured"), std::string("caution")});
		return false;
	}
	// ports 17-073 and 17-065, both off as in the original: dots under the pointer show the water's depth, and the height
	// a lone selected bomber flies at
	void Aids() {
		Jump();
		Capture();
		const auto choice = Profile("depthcursor");
		const auto* depth = std::get_if<std::string>(&choice);
		const bool bomber = ProfileIs("bombercursor", true);
		if ((depth == nullptr || *depth == "off") && !bomber) return;
		if (HudKit::OverHud()) return;
		const auto m = Input::Mouse();
		const auto g = Input::GroundAt(m.x, m.y);
		if (!g) return;
		const float ground = U::Height(g->x, g->z);
		const int active = U::ActiveId().value_or(0);
		if (depth != nullptr && ground < 0.0f && (*depth == "on" || (*depth == "building" && active < 0) || (*depth == "commands" && active != 0)))
			Column(g->x, g->z, ground, 0.0f, WET);
		if (!bomber) return;
		const auto selected = M::Selection();
		const float height = selected.size() == 1 ? Input::BomberHeight(U::Seen(selected.front()).def) : 0.0f;
		if (height <= 0.0f) return;
		const float floor = std::max(0.0f, ground);
		Column(g->x, g->z, floor, floor + height, HIGH);
	}
	void Column(float x, float z, float from, float to, const HudDraw::Rgba& colour) const {
		for (int i = 0; i <= DOTS; ++i) {
			const auto at = HudSites::OnScreen(x, from + (to - from) * static_cast<float>(i) / DOTS, z);
			const float h = (i == 0 || i == DOTS ? END_DOT : DOT) * Scale();
			HudDraw::Rect(colour, {at.x - h, at.y - h, at.x + h, at.y + h});
		}
		HudDraw::End();
	}
	// port 17-072, UI23 (CUR-015): while the teleport order is armed, the energy of every jumping unit's jump to the pointer summed,
	// with its rate, and the longest time, each worked out as the abilities rule does when the jump starts (CMD-008 v4 R5). As the
	// original, with Shift a unit jumps from its last queued move or jump.
	void Jump() const {
		constexpr int TELEPORT = 39260;    // DESIGN: the abilities rule's order id (Abilities::TELEPORT)
		if (!jump || U::ActiveId().value_or(0) != TELEPORT || HudKit::OverHud()) return;
		const auto m = Input::Mouse();
		const auto g = Input::GroundAt(m.x, m.y, true);
		const auto map = Input::MapSize();
		const bool onMap = g && g->x >= 0.0f && g->z >= 0.0f && g->x <= map.x && g->z <= map.z;
		const bool shift = U::Keys().shift;
		std::vector<I::Jump> jumps;
		for (const int u: M::Selection()) {
			if (!U::EnabledButton(L, u, TELEPORT)) continue;
			auto from = HudSites::Place(L, u);
			if (!from) continue;
			if (shift) for (const auto& o: U::Orders(L, u)) if ((o.id == TELEPORT || o.id == Input::MOVE) && o.params.size() >= 3) {
				from->x = o.params[0];
				from->z = o.params[2];
			}
			const float dx = onMap ? g->x - from->x : 0.0f, dz = onMap ? g->z - from->z : 0.0f;
			const float d = std::sqrt(dx * dx + dz * dz) / Core::HudKit::ELMOS_PER_MU;
			jumps.push_back({std::min(jump->flat + jump->kE * std::pow(d, jump->exponent), jump->capE),
				std::min(jump->delay + jump->kT * std::pow(d, jump->exponent), jump->capT)});
		}
		if (const auto r = I::TeleportReadout(jumps, onMap)) Lines(*r, m);
	}
	// UI23: the readout beside the pointer, the original's two lines: an energy icon and the energy in yellow, a clock and the time.
	// Our own icons: tools/ui/make_readout_icons.py in the game repository.
	void Lines(const I::Readout& r, const Input::Pointer& m) const {
		const float s = Scale(), icon = ICON * s, x = m.x + JUMP_X * s, top = m.y - JUMP_Y * s;
		const float low = top - icon - ICON_GAP * s, text = x + icon + TEXT_GAP * s;
		HudDraw::Image("LuaUI/skin/img/readout_energy.png", {x, top - icon, x + icon, top});
		HudDraw::Image("LuaUI/skin/img/readout_clock.png", {x, low - icon, x + icon, low});
		HudDraw::Text(r.energy, text, top - icon * 0.8f, JUMP_SIZE * s, ENERGY);
		HudDraw::Text(r.time, text, low - icon * 0.8f, JUMP_SIZE * s, WHITE);
		HudDraw::End();
	}
	// port 17-066: while the capture order is armed over another army's unit, its energy cost and the capture time, worked out as
	// the original's capture cost does: time = build time / (the selected capturers' summed capture rate) / 2, energy as built
	void Capture() {
		if (U::ActiveId().value_or(0) != Input::CAPTURE || HudKit::OverHud()) return;
		// Use the same visible target and eligibility as the cursor, including
		// transport and shield resolution. A radar return has no known cost.
		const auto [kind, target] = Over();
		if (kind != I::HoverKind::Unit || !Valid(Input::CAPTURE, -1, kind, target).value_or(false)) return;
		const auto m = Input::Mouse();
		const auto* d = U::Find(U::Seen(target).def);
		if (d == nullptr) return;
		float rate = 0.0f;
		for (const int u: M::Selection()) {
			const auto* c = U::Find(U::Seen(u).def);
			if (c != nullptr && c->captureSpeed > 0.0f && U::EnabledButton(L, u, Input::CAPTURE)) rate += c->captureSpeed;
		}
		if (const auto r = CaptureText(d, rate)) Lines(*r, m);
	}
	// UI23 (CUR-016): the readout as the original's: energy with the drain a second, then the capture time as mm:ss
	template <class D> static std::optional<I::Readout> CaptureText(const D* d, float rate) {
		return d == nullptr ? std::nullopt : I::CaptureReadout(d->buildTime, d->energyCost, rate);
	}
	// test only (mod option kt1_portleavestest 17-066): the readout for one of the player's own defs at rate 1 and rate 2 halves the time
	bool capTestDone = false;
	void CaptureTest() {
		if (capTestDone || gs->frameNum < Core::Rate::Steps(2.0)) return;   // DESIGN: seconds, units are in
		capTestDone = true;
		const auto v = HudMatch::ModOption("kt1_portleavestest");
		if (!(v == "1" || v == "17-066")) return;
		const auto team = U::OfTeam(M::MyTeam());
		const auto* d = team.empty() ? nullptr : U::Find(U::Seen(team.front()).def);
		bool ok = d != nullptr && !CaptureText(d, 0.0f);
		const auto one = ok ? CaptureText(d, 1.0f) : std::nullopt, two = ok ? CaptureText(d, 2.0f) : std::nullopt;
		const float base = d == nullptr ? 0.0f : (d->buildTime > 0.0f ? d->buildTime : 10.0f) / 2.0f;
		const long secs = std::lround(base);
		const auto clock = I::Formatted("%02.0f:%02.0f", static_cast<double>(secs / 60), static_cast<double>(secs % 60));
		ok = ok && one && two && one->time != two->time && one->time == clock && one->energy != two->energy;
		const std::string a = one ? one->energy + " " + one->time : std::string(), b = two ? two->energy + " " + two->time : std::string();
		LOG("[PL17] 17-066 capture readout %s (%s | %s)", ok ? "ok" : "FAIL", a.c_str(), b.c_str());
	}
	void ReadJump() {                      // gamedata/cmd_values teleport (older data: upgrades.TELE): the jump's cost and time
		jump.reset();
		const auto* table = HudData::Table("gamedata/cmd_values");
		const auto* ups = table == nullptr ? nullptr : table->Find("upgrades");
		const auto* own = table == nullptr ? nullptr : table->Find("teleport");
		const auto* t = own != nullptr ? own : ups == nullptr ? nullptr : ups->Find("TELE");
		if (t == nullptr) return;
		const auto num = [&](const char* key) {
			const auto* n = t->Find(key);
			return n == nullptr ? 0.0f : std::strtof(n->text.c_str(), nullptr);
		};
		jump = JumpValues{num("flat"), num("k_e"), num("exponent"), num("cap_e"), num("delay"), num("k_t"), num("cap_t")};
	}
	// ---- the blast rings of the aimed order, on the ground under the pointer (Core AimModeOf) ----
	const I::AimRow& Row(int def) {        // gamedata/aim_rings; a unit without a row has no ring
		const auto [at, fresh] = rows.try_emplace(def);
		const auto* d = fresh ? U::Find(def) : nullptr;
		const auto* table = d == nullptr ? nullptr : HudData::Table("gamedata/aim_rings");
		const auto* t = table == nullptr ? nullptr : table->Find(d->name);
		if (t == nullptr) return at->second;
		const auto num = [&](const char* key) {
			const auto* n = t->Find(key);
			return n == nullptr ? 0.0f : std::strtof(n->text.c_str(), nullptr);
		};
		return at->second = {num("attack"), num("tactical"), num("inner"), num("outer"), num("overcharge")};
	}
	void Blast() {
		constexpr I::AimIds IDS{Input::ATTACK, Input::AREA_ATTACK, Input::MANUALFIRE, Core::HudOrders::TACTICAL, Core::HudOrders::STRATEGIC};
		const auto mode = I::AimModeOf(U::ActiveId().value_or(0), IDS, attackPointer, ProfileIs("splashcursor", true));
		if (mode == I::AimMode::None || HudKit::OverHud()) return;
		I::AimRings rings;
		for (const int u: M::Selection()) rings.Include(mode, Row(U::Seen(u).def));
		if (rings.outer <= 0 && rings.inner <= 0) return;
		const auto m = Input::Mouse();
		const auto g = Input::GroundAt(m.x, m.y, true);
		if (!g) return;
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(BLAST_OFFSET, BLAST_OFFSET);
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		const float pixel = HudMarks::PixelWidth({g->x, std::max(0.0f, U::Height(g->x, g->z)), g->z});
		if (rings.outer > 0) Ring(g->x, g->z, rings.outer, I::AimLineOf(rings.outer, pixel, false));
		if (rings.inner > 0) Ring(g->x, g->z, rings.inner, I::AimLineOf(rings.inner, pixel, true));
		glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
		glDisable(GL_POLYGON_OFFSET_FILL);
		glDisable(GL_DEPTH_TEST);
	}
	// the line's outside lies on the radius; a dark edge on both sides keeps it legible on light ground
	static void Ring(float cx, float cz, float radius, const I::AimLine& line) {
		const float in = radius - line.width;
		Band(cx, cz, in - line.edge, in, NO_EDGE, BLAST_EDGE);
		Band(cx, cz, radius, radius + line.edge, BLAST_EDGE, NO_EDGE);
		Band(cx, cz, in, radius, BLAST, BLAST);
	}
	static void Band(float cx, float cz, float from, float to, const HudDraw::Rgba& a, const HudDraw::Rgba& b) {
		const auto put = [cx, cz](float r, float c, float s, const HudDraw::Rgba& colour) {
			const float x = cx + r * c, z = cz + r * s;
			glColor4f(colour.r, colour.g, colour.b, colour.a);
			glVertex3f(x, std::max(0.0f, U::Height(x, z)) + BLAST_LIFT, z);
		};
		const int steps = I::AimSteps(to);
		glBegin(GL_TRIANGLE_STRIP);
		for (int i = 0; i <= steps; ++i) {
			const float t = TURN * static_cast<float>(i % steps) / static_cast<float>(steps), c = std::cos(t), s = std::sin(t);
			put(from, c, s, a);
			put(to, c, s, b);
		}
		glEnd();
	}
	// port 17-039, both off as in the original: assisting my extractor or radar starts its upgrade
	bool Upgrade(int target) const {
		const auto seen = U::Seen(target);
		if (seen.team != M::MyTeam() || seen.beingBuilt) return false;
		const auto grows = Input::GrowsAs(seen.def);
		if (grows == Input::Grows::No) return false;
		const auto choice = Profile(grows == Input::Grows::Extractor ? "assistupgrade" : "assistupgraderadar");
		const auto* most = std::get_if<std::string>(&choice);
		const auto* d = U::Find(seen.def);
		if (most == nullptr || *most == "off" || d == nullptr || !U::HasButton(L, target, UPGRADE_ORDER)) return false;
		const char* bonus = grows == Input::Grows::Extractor ? "kt1_adj_mass_gain" : "kt1_adj_upkeep_saving";
		return I::AssistUpgrade(Core::HudBuild::MenuTier(*d), *most, U::Rule(target, bonus).value_or(0) > 0,
			U::Rule(target, "eco_upgrade_state").value_or(0) > 0);
	}
	// port 17-037, off as in the original: with ctrl held, assisting an engineer of mine copies its queue instead;
	// PARITY: the third state also adds the assisted engineer to the selection
	bool CopyAssist(int target, unsigned char options) const {
		const auto copy = Core::Front::CopyChoice(ProfileChoice("assistcopy"));
		if (copy == Core::Front::CopyQueue::Off || !U::Keys().ctrl || U::Seen(target).team != M::MyTeam()) return false;
		const auto engineer = [this](int u) {
			const auto* d = U::Of(L, u);
			return d != nullptr && I::KindOf(*d, {Input::CanAssist(d->id)}).engineer;
		};
		if (!engineer(target)) return false;
		const auto queue = I::Reissued(Copyable(L, target));
		std::vector<int> units, others;
		for (const int u : M::Selection()) if (u != target) (engineer(u) ? units : others).push_back(u);
		if (queue.empty() || units.empty()) return false;
		if (!others.empty()) Input::Give(L, others, Input::GUARD, {static_cast<float>(target)}, options);
		for (const auto& g: I::CopyPlan(queue, units, false, (options & Input::SHIFT) != 0))
			for (const auto& o: g.orders) Input::Give(L, {g.unit}, o.order.id, o.order.params, o.Options());
		if (copy == Core::Front::CopyQueue::EngineersAddToSelection) U::Select(L, {target}, true);
		return true;
	}
	// port 17-038, off as in the original: assisting a paused structure of mine lets it work again;
	// PARITY: the middle state unpauses only upgradeable extractors and radars
	void Unpause(int target, bool startingUpgrade) const {
		const auto seen = U::Seen(target);
		const bool enabled = Core::Front::UnpauseAllowed(Core::Front::UnpauseChoice(ProfileChoice("assistunpause")),
			Input::GrowsAs(seen.def) != Input::Grows::No);
		if (!enabled && !startingUpgrade) return;
		const auto* d = U::Find(seen.def);
		if (d == nullptr || seen.team != M::MyTeam()) return;
		const auto queue = d->factory ? U::FactoryOrders(L, target, 1) : U::Orders(L, target, 1);
		if (I::AssistResumes(seen.team == M::MyTeam(), d->Structure(),
			!queue.empty() && queue.front().id == U::CMD_WAIT_ID, enabled, startingUpgrade))
			U::Give(L, {target}, U::CMD_WAIT_ID);
	}
	// a strategic icon or a radar blip: a light frame round it on screen
	void Draw() {
		Aids();
		const auto p = mark && mark->box && U::Valid(mark->id) ? HudSites::Place(L, mark->id) : std::nullopt;
		if (!p) return;
		constexpr float FRAME = Core::IconLexicon::FRAME_PX;
		Core::IconLexicon::IconRect r;
		if (!Icons::Frame(mark->id, r)) {
			const auto at = HudSites::OnScreen(p->x, p->y, p->z);
			r.x = at.x;
			r.y = at.y;
			r.w = r.h = BOX * Scale();
		}
		const float x0 = r.x - r.w * 0.5f, x1 = r.x + r.w * 0.5f, y0 = r.y - r.h * 0.5f, y1 = r.y + r.h * 0.5f;   // DESIGN: half
		HudDraw::Rect(OUTLINE, {x0, y1 - FRAME, x1, y1});
		HudDraw::Rect(OUTLINE, {x0, y0, x1, y0 + FRAME});
		HudDraw::Rect(OUTLINE, {x0, y0 + FRAME, x0 + FRAME, y1 - FRAME});   // between the two: no corner drawn twice
		HudDraw::Rect(OUTLINE, {x1 - FRAME, y0 + FRAME, x1, y1 - FRAME});
		HudDraw::End();
	}

	struct JumpValues { float flat, kE, exponent, capE, delay, kT, capT; };
	std::optional<JumpValues> jump;
	std::optional<I::ShotValues> shot;
	std::map<int, I::AimRow> rows;        // by definition
	bool attackPointer = false;           // the pointer says attack though no order is armed
	std::optional<Mark> mark;
	Under over;
	unsigned hoverFrame = ~0u;
	I::ForcedHold hold;
	int size = 0;
	bool hwOn = false, clipOn = false;   // what SyncDevice last applied
};

} // namespace

KT1_REGISTER_SYSTEM(InputCursor, 8310, InputCursor)

} // namespace KT1
